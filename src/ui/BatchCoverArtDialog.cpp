#include "ui/BatchCoverArtDialog.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPixmap>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>

#include <taglib/attachedpictureframe.h>
#include <taglib/flacfile.h>
#include <taglib/flacpicture.h>
#include <taglib/id3v2tag.h>
#include <taglib/mpegfile.h>

namespace honeycomb {

namespace {

QString cacheArtBytes(const QByteArray& bytes, const QString& artCacheDir) {
    if (bytes.isEmpty() || artCacheDir.isEmpty()) return {};
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex());
    QDir().mkpath(artCacheDir);
    const QString dest = artCacheDir + "/" + hash + ".jpg";
    if (!QFileInfo::exists(dest)) {
        QFile f(dest);
        if (f.open(QIODevice::WriteOnly)) f.write(bytes);
    }
    return hash;
}

void embedCoverInFile(const QString& filePath, const QByteArray& bytes) {
    if (bytes.isEmpty() || filePath.startsWith("cue://")) return;
    const QString ext = QFileInfo(filePath).suffix().toLower();
    if (ext == "flac") {
        TagLib::FLAC::File flac(filePath.toUtf8().constData());
        if (flac.isValid()) {
            flac.removePictures();
            auto* pic = new TagLib::FLAC::Picture();
            pic->setType(TagLib::FLAC::Picture::FrontCover);
            pic->setMimeType("image/jpeg");
            pic->setData(TagLib::ByteVector(bytes.constData(), static_cast<unsigned int>(bytes.size())));
            flac.addPicture(pic);
            flac.save();
        }
    } else if (ext == "mp3") {
        TagLib::MPEG::File mp3(filePath.toUtf8().constData());
        if (mp3.isValid()) {
            TagLib::ID3v2::Tag* id3 = mp3.ID3v2Tag(true);
            if (id3) {
                id3->removeFrames("APIC");
                auto* frame = new TagLib::ID3v2::AttachedPictureFrame();
                frame->setMimeType("image/jpeg");
                frame->setType(TagLib::ID3v2::AttachedPictureFrame::FrontCover);
                frame->setPicture(TagLib::ByteVector(bytes.constData(), static_cast<unsigned int>(bytes.size())));
                id3->addFrame(frame);
                mp3.save();
            }
        }
    }
}

} // namespace

BatchCoverArtDialog::BatchCoverArtDialog(Database* db,
                                         const QString& artCacheDir,
                                         QWidget* parent)
    : QDialog(parent), m_db(db), m_artCacheDir(artCacheDir), m_nam(new QNetworkAccessManager(this)) {
    setWindowTitle("Batch Download Missing Cover Art");
    resize(860, 580);

    auto* root = new QVBoxLayout(this);

    m_summaryLabel = new QLabel("Scanning albums without artwork...", this);
    m_summaryLabel->setStyleSheet("font-weight: 600;");
    root->addWidget(m_summaryLabel);

    auto* optRow = new QHBoxLayout();
    m_embedFilesCheck = new QCheckBox("Embed artwork into FLAC / MP3 audio files", this);
    m_embedFilesCheck->setChecked(true);
    m_saveFolderJpgCheck = new QCheckBox("Also save cover.jpg in each album folder", this);
    m_saveFolderJpgCheck->setChecked(false);
    optRow->addWidget(m_embedFilesCheck);
    optRow->addWidget(m_saveFolderJpgCheck);
    optRow->addStretch();
    root->addLayout(optRow);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(5);
    m_table->setHorizontalHeaderLabels({"Apply", "Cover", "Album", "Album Artist", "Status"});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setColumnWidth(0, 52);
    m_table->setColumnWidth(1, 66);
    m_table->setColumnWidth(2, 260);
    m_table->setColumnWidth(3, 210);
    m_table->verticalHeader()->setDefaultSectionSize(60);
    m_table->verticalHeader()->setVisible(false);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setIconSize(QSize(52, 52));
    root->addWidget(m_table, 1);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    root->addWidget(m_progress);

    auto* btnRow = new QHBoxLayout();
    m_fetchBtn = new QPushButton("Fetch Missing Covers", this);
    m_fetchBtn->setStyleSheet("font-weight: 700; padding: 6px 14px;");
    m_stopBtn = new QPushButton("Stop", this);
    m_stopBtn->setEnabled(false);
    m_applyBtn = new QPushButton("Apply Checked Covers", this);
    m_applyBtn->setEnabled(false);
    auto* closeBtn = new QPushButton("Close", this);
    btnRow->addWidget(m_fetchBtn);
    btnRow->addWidget(m_stopBtn);
    btnRow->addWidget(m_applyBtn);
    btnRow->addStretch();
    btnRow->addWidget(closeBtn);
    root->addLayout(btnRow);

    connect(m_fetchBtn, &QPushButton::clicked, this, &BatchCoverArtDialog::startFetching);
    connect(m_stopBtn, &QPushButton::clicked, this, &BatchCoverArtDialog::stopFetching);
    connect(m_applyBtn, &QPushButton::clicked, this, &BatchCoverArtDialog::applyCheckedCovers);
    connect(closeBtn, &QPushButton::clicked, this, [this]() {
        stopFetching();
        accept();
    });

    scanMissingAlbums();
}

void BatchCoverArtDialog::scanMissingAlbums() {
    m_items.clear();
    m_table->setRowCount(0);
    if (!m_db) return;

    const QVector<Album> all = m_db->queryAlbums(RuleGroup{}, QString(), SortOrder::AlbumArtistYear);
    for (const Album& a : all) {
        if (a.artHash.isEmpty()) {
            m_items.append({a, QByteArray(), "Pending"});
        }
    }

    m_table->setRowCount(m_items.size());
    for (int i = 0; i < m_items.size(); ++i) {
        auto* chk = new QTableWidgetItem();
        chk->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        chk->setCheckState(Qt::Unchecked);
        m_table->setItem(i, 0, chk);
        m_table->setItem(i, 1, new QTableWidgetItem(""));
        m_table->setItem(i, 2, new QTableWidgetItem(m_items[i].album.album));
        m_table->setItem(i, 3, new QTableWidgetItem(m_items[i].album.albumArtist));
        m_table->setItem(i, 4, new QTableWidgetItem("Pending"));
    }

    m_summaryLabel->setText(
        m_items.isEmpty()
            ? "All albums in your library already have cover artwork!"
            : QString("Found %1 album(s) missing cover art. Click 'Fetch Missing Covers' to search automatically.").arg(m_items.size()));
    m_fetchBtn->setEnabled(!m_items.isEmpty());
}

void BatchCoverArtDialog::startFetching() {
    if (m_fetching || m_items.isEmpty()) return;
    m_fetching = true;
    m_stopRequested = false;
    m_fetchIndex = 0;
    m_fetchBtn->setEnabled(false);
    m_stopBtn->setEnabled(true);
    m_progress->setRange(0, m_items.size());
    m_progress->setValue(0);
    fetchNext();
}

void BatchCoverArtDialog::stopFetching() {
    m_stopRequested = true;
    m_fetching = false;
    m_fetchBtn->setEnabled(!m_items.isEmpty());
    m_stopBtn->setEnabled(false);
}

void BatchCoverArtDialog::fetchNext() {
    if (m_stopRequested || m_fetchIndex >= m_items.size()) {
        m_fetching = false;
        m_fetchBtn->setEnabled(!m_items.isEmpty());
        m_stopBtn->setEnabled(false);
        int found = 0;
        for (const auto& it : m_items) {
            if (!it.fetchedBytes.isEmpty()) ++found;
        }
        m_applyBtn->setEnabled(found > 0);
        m_summaryLabel->setText(QString("Search complete: found covers for %1 of %2 album(s). Review & click 'Apply Checked Covers'.").arg(found).arg(m_items.size()));
        return;
    }

    const int idx = m_fetchIndex;
    const Album& a = m_items[idx].album;
    m_table->item(idx, 4)->setText("Searching...");
    m_table->scrollToItem(m_table->item(idx, 0));

    QString term = a.album;
    if (!a.albumArtist.isEmpty() && a.albumArtist.compare("Various Artists", Qt::CaseInsensitive) != 0) {
        term = a.albumArtist + " " + a.album;
    }

    QUrl url("https://itunes.apple.com/search");
    QUrlQuery uq;
    uq.addQueryItem("term", term);
    uq.addQueryItem("entity", "album");
    uq.addQueryItem("limit", "1");
    url.setQuery(uq);

    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "HoneycombMusicPlayer/2.0");
    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, idx]() {
        reply->deleteLater();
        if (m_stopRequested) {
            fetchNext();
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            m_table->item(idx, 4)->setText("Network error");
            ++m_fetchIndex;
            m_progress->setValue(m_fetchIndex);
            fetchNext();
            return;
        }

        const QJsonArray results = QJsonDocument::fromJson(reply->readAll()).object().value("results").toArray();
        if (results.isEmpty()) {
            m_table->item(idx, 4)->setText("Not found");
            ++m_fetchIndex;
            m_progress->setValue(m_fetchIndex);
            fetchNext();
            return;
        }

        QString artUrl = results.first().toObject().value("artworkUrl100").toString();
        artUrl.replace("100x100bb", "600x600bb");
        if (artUrl.isEmpty()) {
            m_table->item(idx, 4)->setText("No image URL");
            ++m_fetchIndex;
            m_progress->setValue(m_fetchIndex);
            fetchNext();
            return;
        }

        QNetworkRequest imgReq(artUrl);
        imgReq.setRawHeader("User-Agent", "HoneycombMusicPlayer/2.0");
        QNetworkReply* imgReply = m_nam->get(imgReq);
        connect(imgReply, &QNetworkReply::finished, this, [this, imgReply, idx]() {
            imgReply->deleteLater();
            if (!m_stopRequested && imgReply->error() == QNetworkReply::NoError) {
                const QByteArray bytes = imgReply->readAll();
                QImage img;
                if (img.loadFromData(bytes)) {
                    m_items[idx].fetchedBytes = bytes;
                    m_table->item(idx, 1)->setIcon(QIcon(QPixmap::fromImage(img.scaled(52, 52, Qt::KeepAspectRatio, Qt::SmoothTransformation))));
                    m_table->item(idx, 0)->setCheckState(Qt::Checked);
                    m_table->item(idx, 4)->setText(QString("Found (%1×%2)").arg(img.width()).arg(img.height()));
                    m_applyBtn->setEnabled(true);
                } else {
                    m_table->item(idx, 4)->setText("Invalid image");
                }
            } else {
                m_table->item(idx, 4)->setText("Download failed");
            }
            ++m_fetchIndex;
            m_progress->setValue(m_fetchIndex);
            fetchNext();
        });
    });
}

void BatchCoverArtDialog::applyCheckedCovers() {
    if (!m_db) return;
    int appliedAlbums = 0;
    const bool doEmbed = m_embedFilesCheck->isChecked();
    const bool doFolderJpg = m_saveFolderJpgCheck->isChecked();

    for (int i = 0; i < m_items.size(); ++i) {
        if (!m_table->item(i, 0) || m_table->item(i, 0)->checkState() != Qt::Checked) continue;
        if (m_items[i].fetchedBytes.isEmpty()) continue;

        const QString hash = cacheArtBytes(m_items[i].fetchedBytes, m_artCacheDir);
        if (hash.isEmpty()) continue;

        const Album& a = m_items[i].album;
        const QVector<Track> tracks = m_db->queryTracks(RuleGroup{}, QString(), SortOrder::AlbumArtistYear, a.album, a.albumArtist);
        QStringList paths;
        QSet<QString> dirs;
        for (const Track& t : tracks) {
            paths.append(t.path);
            if (doEmbed) embedCoverInFile(t.path, m_items[i].fetchedBytes);
            if (doFolderJpg && !t.path.startsWith("cue://")) {
                dirs.insert(QFileInfo(t.path).absolutePath());
            }
        }
        if (doFolderJpg) {
            for (const QString& d : dirs) {
                QFile cf(QDir(d).filePath("cover.jpg"));
                if (cf.open(QIODevice::WriteOnly)) cf.write(m_items[i].fetchedBytes);
            }
        }
        m_db->setArtHashForPaths(paths, hash);
        m_table->item(i, 4)->setText("Applied ✓");
        m_table->item(i, 0)->setCheckState(Qt::Unchecked);
        ++appliedAlbums;
    }

    m_appliedCount += appliedAlbums;
    QMessageBox::information(this, "Cover Art Applied",
                             QString("Successfully applied artwork to %1 album(s).").arg(appliedAlbums));
}

} // namespace honeycomb
