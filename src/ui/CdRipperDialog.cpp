#include "ui/CdRipperDialog.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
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
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>

#include <fcntl.h>
#include <linux/cdrom.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <taglib/attachedpictureframe.h>
#include <taglib/fileref.h>
#include <taglib/flacfile.h>
#include <taglib/flacpicture.h>
#include <taglib/id3v2tag.h>
#include <taglib/mpegfile.h>
#include <taglib/tag.h>
#include <taglib/tpropertymap.h>

namespace honeycomb {

namespace {

QString formatDur(int sec) {
    return QString("%1:%2").arg(sec / 60).arg(sec % 60, 2, 10, QChar('0'));
}

QString sanitizeFilename(QString s) {
    static const QString bad = "/\\:*?\"<>|";
    for (QChar c : bad) s.replace(c, '_');
    s = s.trimmed();
    return s.isEmpty() ? QString("Unknown") : s;
}

void writeTagsAndArt(const QString& filePath,
                     const QString& title,
                     const QString& artist,
                     const QString& albumArtist,
                     const QString& album,
                     const QString& genre,
                     int year,
                     int trackNum,
                     int totalTracks,
                     const QByteArray& coverBytes) {
    TagLib::FileRef f(filePath.toUtf8().constData(), false);
    if (!f.isNull() && f.tag()) {
        f.tag()->setTitle(TagLib::String(title.toUtf8().constData(), TagLib::String::UTF8));
        f.tag()->setArtist(TagLib::String(artist.toUtf8().constData(), TagLib::String::UTF8));
        f.tag()->setAlbum(TagLib::String(album.toUtf8().constData(), TagLib::String::UTF8));
        f.tag()->setGenre(TagLib::String(genre.toUtf8().constData(), TagLib::String::UTF8));
        if (year > 0) f.tag()->setYear(static_cast<unsigned int>(year));
        f.tag()->setTrack(static_cast<unsigned int>(trackNum));

        TagLib::PropertyMap props = f.properties();
        if (!albumArtist.isEmpty()) {
            props.replace("ALBUMARTIST", TagLib::String(albumArtist.toUtf8().constData(), TagLib::String::UTF8));
        }
        if (totalTracks > 0) {
            props.replace("TRACKNUMBER", TagLib::String(QString("%1/%2").arg(trackNum).arg(totalTracks).toUtf8().constData(), TagLib::String::UTF8));
        }
        f.setProperties(props);
        f.save();
    }

    if (coverBytes.isEmpty()) return;

    const QString ext = QFileInfo(filePath).suffix().toLower();
    if (ext == "flac") {
        TagLib::FLAC::File flac(filePath.toUtf8().constData());
        if (flac.isValid()) {
            auto* pic = new TagLib::FLAC::Picture();
            pic->setType(TagLib::FLAC::Picture::FrontCover);
            pic->setMimeType("image/jpeg");
            pic->setData(TagLib::ByteVector(coverBytes.constData(), static_cast<unsigned int>(coverBytes.size())));
            flac.addPicture(pic);
            flac.save();
        }
    } else if (ext == "mp3") {
        TagLib::MPEG::File mp3(filePath.toUtf8().constData());
        if (mp3.isValid()) {
            TagLib::ID3v2::Tag* id3 = mp3.ID3v2Tag(true);
            if (id3) {
                auto* frame = new TagLib::ID3v2::AttachedPictureFrame();
                frame->setMimeType("image/jpeg");
                frame->setType(TagLib::ID3v2::AttachedPictureFrame::FrontCover);
                frame->setPicture(TagLib::ByteVector(coverBytes.constData(), static_cast<unsigned int>(coverBytes.size())));
                id3->addFrame(frame);
                mp3.save();
            }
        }
    }
}

} // namespace

CdRipperDialog::CdRipperDialog(const QString& defaultOutputDir,
                               bool defaultToInbox,
                               QWidget* parent)
    : QDialog(parent), m_nam(new QNetworkAccessManager(this)) {
    setWindowTitle("Audio CD Ripper");
    resize(880, 650);

    auto* root = new QVBoxLayout(this);

    // ── Drive & Disc Row ───────────────────────────────────────────────────
    auto* driveRow = new QHBoxLayout();
    driveRow->addWidget(new QLabel("CD Drive:", this));
    m_deviceCombo = new QComboBox(this);
    m_deviceCombo->setMinimumWidth(160);
    auto* rescanBtn = new QPushButton("Read Disc", this);
    auto* mbLookupBtn = new QPushButton("Lookup DiscID (MusicBrainz)", this);
    auto* mbSearchBtn = new QPushButton("Search MusicBrainz...", this);
    auto* ejectBtn = new QPushButton("⏏ Eject", this);
    driveRow->addWidget(m_deviceCombo);
    driveRow->addWidget(rescanBtn);
    driveRow->addWidget(mbLookupBtn);
    driveRow->addWidget(mbSearchBtn);
    driveRow->addStretch();
    driveRow->addWidget(ejectBtn);
    root->addLayout(driveRow);

    m_discStatusLabel = new QLabel("Insert an Audio CD and click 'Read Disc'.", this);
    m_discStatusLabel->setStyleSheet("color: #f5a623; font-weight: 600;");
    root->addWidget(m_discStatusLabel);

    // ── Album Metadata & Cover Preview ─────────────────────────────────────
    auto* metaRow = new QHBoxLayout();
    m_coverPreview = new QLabel("No Cover", this);
    m_coverPreview->setFixedSize(110, 110);
    m_coverPreview->setAlignment(Qt::AlignCenter);
    m_coverPreview->setStyleSheet("background: #1a1c24; border: 1px solid #2e3242; border-radius: 6px; color: #7a8194;");
    metaRow->addWidget(m_coverPreview);

    auto* metaForm = new QFormLayout();
    m_artistEdit = new QLineEdit(this);
    m_artistEdit->setPlaceholderText("Album Artist");
    m_albumEdit = new QLineEdit(this);
    m_albumEdit->setPlaceholderText("Album Title");
    auto* ygRow = new QHBoxLayout();
    m_yearEdit = new QLineEdit(this);
    m_yearEdit->setPlaceholderText("Year (e.g. 1994)");
    m_yearEdit->setMaximumWidth(120);
    m_genreEdit = new QLineEdit(this);
    m_genreEdit->setPlaceholderText("Genre");
    ygRow->addWidget(m_yearEdit);
    ygRow->addWidget(new QLabel("Genre:", this));
    ygRow->addWidget(m_genreEdit, 1);

    metaForm->addRow("Album Artist:", m_artistEdit);
    metaForm->addRow("Album Title:", m_albumEdit);
    metaForm->addRow("Year:", ygRow);
    metaRow->addLayout(metaForm, 1);
    root->addLayout(metaRow);

    // ── Track Table ────────────────────────────────────────────────────────
    m_table = new QTableWidget(this);
    m_table->setColumnCount(4);
    m_table->setHorizontalHeaderLabels({"Rip", "#", "Track Title (Double-click to edit)", "Duration"});
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
    m_table->setColumnWidth(0, 44);
    m_table->setColumnWidth(1, 44);
    m_table->setColumnWidth(3, 80);
    m_table->verticalHeader()->setVisible(false);
    root->addWidget(m_table, 1);

    // ── Output & Format Controls ───────────────────────────────────────────
    auto* outForm = new QFormLayout();
    auto* fmtRow = new QHBoxLayout();
    m_formatCombo = new QComboBox(this);
    m_formatCombo->addItem("FLAC (Lossless)", "flac");
    m_formatCombo->addItem("Opus (192 kbps)", "opus");
    m_formatCombo->addItem("MP3 (V0 High Quality VBR)", "mp3_v0");
    m_formatCombo->addItem("MP3 (320 kbps CBR)", "mp3_320");
    m_formatCombo->addItem("WAV (Uncompressed)", "wav");
    fmtRow->addWidget(m_formatCombo);
    fmtRow->addStretch();
    outForm->addRow("Output Format:", fmtRow);

    auto* dirRow = new QHBoxLayout();
    m_outDirEdit = new QLineEdit(defaultOutputDir.isEmpty()
                                     ? QStandardPaths::writableLocation(QStandardPaths::MusicLocation)
                                     : defaultOutputDir,
                                 this);
    auto* browseDirBtn = new QPushButton("Browse...", this);
    dirRow->addWidget(m_outDirEdit, 1);
    dirRow->addWidget(browseDirBtn);
    outForm->addRow("Destination Folder:", dirRow);
    root->addLayout(outForm);

    auto* optRow = new QHBoxLayout();
    m_toInboxCheck = new QCheckBox("Import ripped tracks into Inbox (Quarantine)", this);
    m_toInboxCheck->setChecked(defaultToInbox);
    m_ejectAfterCheck = new QCheckBox("Eject CD when finished", this);
    m_ejectAfterCheck->setChecked(false);
    optRow->addWidget(m_toInboxCheck);
    optRow->addWidget(m_ejectAfterCheck);
    optRow->addStretch();
    root->addLayout(optRow);

    // ── Progress & Buttons ─────────────────────────────────────────────────
    m_progressBar = new QProgressBar(this);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_ripStatusLabel = new QLabel("Ready.", this);
    root->addWidget(m_progressBar);
    root->addWidget(m_ripStatusLabel);

    auto* bottomRow = new QHBoxLayout();
    m_ripBtn = new QPushButton("Rip Selected Tracks", this);
    m_ripBtn->setStyleSheet("font-weight: 700; padding: 6px 14px;");
    m_cancelBtn = new QPushButton("Cancel Rip", this);
    m_cancelBtn->setEnabled(false);
    auto* closeBtn = new QPushButton("Close", this);
    bottomRow->addWidget(m_ripBtn);
    bottomRow->addWidget(m_cancelBtn);
    bottomRow->addStretch();
    bottomRow->addWidget(closeBtn);
    root->addLayout(bottomRow);

    connect(rescanBtn, &QPushButton::clicked, this, &CdRipperDialog::scanSelectedDisc);
    connect(mbLookupBtn, &QPushButton::clicked, this, &CdRipperDialog::lookupMusicBrainzByDiscId);
    connect(mbSearchBtn, &QPushButton::clicked, this, &CdRipperDialog::searchMusicBrainzManual);
    connect(ejectBtn, &QPushButton::clicked, this, &CdRipperDialog::ejectDisc);
    connect(browseDirBtn, &QPushButton::clicked, this, [this]() {
        const QString dir = QFileDialog::getExistingDirectory(this, "Select Output Folder", m_outDirEdit->text());
        if (!dir.isEmpty()) m_outDirEdit->setText(dir);
    });
    connect(m_ripBtn, &QPushButton::clicked, this, &CdRipperDialog::startRip);
    connect(m_cancelBtn, &QPushButton::clicked, this, &CdRipperDialog::cancelRip);
    connect(closeBtn, &QPushButton::clicked, this, [this]() {
        if (m_ripping) {
            if (QMessageBox::question(this, "Rip in Progress", "Cancel the active CD rip and close?") != QMessageBox::Yes) return;
            cancelRip();
        }
        accept();
    });

    detectCdDevices();
    scanSelectedDisc();
}

CdRipperDialog::~CdRipperDialog() {
    if (m_proc) {
        m_proc->kill();
        m_proc->waitForFinished(1000);
    }
}

void CdRipperDialog::detectCdDevices() {
    m_deviceCombo->clear();
    const QStringList candidates = {"/dev/cdrom", "/dev/sr0", "/dev/sr1", "/dev/sr2"};
    QStringList seen;
    for (const QString& dev : candidates) {
        if (QFileInfo::exists(dev)) {
            const QString canon = QFileInfo(dev).canonicalFilePath();
            if (!seen.contains(canon)) {
                seen.append(canon);
                m_deviceCombo->addItem(dev, dev);
            }
        }
    }
    if (m_deviceCombo->count() == 0) {
        m_deviceCombo->addItem("/dev/cdrom (not detected)", "/dev/cdrom");
    }
}

void CdRipperDialog::scanSelectedDisc() {
    m_tracks.clear();
    m_table->setRowCount(0);
    m_coverBytes.clear();
    m_coverPreview->setPixmap(QPixmap());
    m_coverPreview->setText("No Cover");

    const QString dev = m_deviceCombo->currentData().toString();
    const int fd = ::open(dev.toUtf8().constData(), O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        m_discStatusLabel->setText("No Audio CD detected in " + dev + ". Insert a disc and click 'Read Disc'.");
        m_ripBtn->setEnabled(false);
        return;
    }

    struct cdrom_tochdr hdr{};
    if (::ioctl(fd, CDROMREADTOCHDR, &hdr) != 0) {
        ::close(fd);
        m_discStatusLabel->setText("Could not read Audio CD table of contents on " + dev + ".");
        m_ripBtn->setEnabled(false);
        return;
    }

    m_firstTrack = hdr.cdth_trk0;
    m_lastTrack = hdr.cdth_trk1;

    QVector<int> starts;
    for (int t = m_firstTrack; t <= m_lastTrack; ++t) {
        struct cdrom_tocentry entry{};
        entry.cdte_track = static_cast<__u8>(t);
        entry.cdte_format = CDROM_LBA;
        if (::ioctl(fd, CDROMREADTOCENTRY, &entry) == 0) {
            // Skip data tracks (bit 2 of cdte_ctrl = data)
            if ((entry.cdte_ctrl & CDROM_DATA_TRACK) == 0) {
                CdTrackInfo info;
                info.number = t;
                info.startSector = entry.cdte_addr.lba + 150; // MusicBrainz/CD frame offset (+150)
                m_tracks.append(info);
                starts.append(info.startSector);
            }
        }
    }

    struct cdrom_tocentry leadout{};
    leadout.cdte_track = CDROM_LEADOUT;
    leadout.cdte_format = CDROM_LBA;
    if (::ioctl(fd, CDROMREADTOCENTRY, &leadout) == 0) {
        m_leadoutSector = leadout.cdte_addr.lba + 150;
    }
    ::close(fd);

    for (int i = 0; i < m_tracks.size(); ++i) {
        const int nextStart = (i + 1 < m_tracks.size()) ? m_tracks[i + 1].startSector : m_leadoutSector;
        m_tracks[i].lengthSectors = qMax(0, nextStart - m_tracks[i].startSector);
        m_tracks[i].durationSec = m_tracks[i].lengthSectors / 75;
        m_tracks[i].title = QString("Track %1").arg(m_tracks[i].number, 2, 10, QChar('0'));
    }

    populateTrackTable();
    m_ripBtn->setEnabled(!m_tracks.isEmpty());

    if (m_tracks.isEmpty()) {
        m_discStatusLabel->setText("No audio tracks found on disc.");
    } else {
        m_discStatusLabel->setText(QString("Audio CD ready: %1 track(s) detected on %2. Looking up MusicBrainz...")
                                       .arg(m_tracks.size())
                                       .arg(dev));
        lookupMusicBrainzByDiscId();
    }
}

QString CdRipperDialog::computeMusicBrainzDiscId() const {
    if (m_tracks.isEmpty() || m_leadoutSector <= 0) return {};

    QCryptographicHash sha(QCryptographicHash::Sha1);
    auto hex2 = [](int v) { return QString("%1").arg(v, 2, 16, QChar('0')).toUpper().toLatin1(); };
    auto hex8 = [](int v) { return QString("%1").arg(v, 8, 16, QChar('0')).toUpper().toLatin1(); };

    sha.addData(hex2(m_firstTrack));
    sha.addData(hex2(m_lastTrack));
    sha.addData(hex8(m_leadoutSector));

    for (int i = 0; i < 99; ++i) {
        int offset = 0;
        if (i < m_tracks.size()) offset = m_tracks[i].startSector;
        sha.addData(hex8(offset));
    }

    QByteArray b64 = sha.result().toBase64();
    b64.replace('+', '.');
    b64.replace('/', '_');
    b64.replace('=', '-');
    return QString::fromLatin1(b64);
}

void CdRipperDialog::lookupMusicBrainzByDiscId() {
    const QString discId = computeMusicBrainzDiscId();
    if (discId.isEmpty()) {
        m_discStatusLabel->setText("No disc TOC loaded — insert a CD and click 'Read Disc' first.");
        return;
    }

    const QUrl url(QString("https://musicbrainz.org/ws/2/discid/%1?inc=artists+recordings&fmt=json").arg(discId));
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "HoneycombMusicPlayer/1.4 (https://github.com/wobblyman2000/honeycomb)");

    m_discStatusLabel->setText("Looking up DiscID " + discId + " on MusicBrainz...");
    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            m_discStatusLabel->setText("DiscID not found on MusicBrainz — you can edit tags manually or click 'Search MusicBrainz...'.");
            return;
        }
        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        const QJsonArray releases = root.value("releases").toArray();
        if (releases.isEmpty()) {
            m_discStatusLabel->setText("No matching release found for this DiscID.");
            return;
        }

        const QJsonObject rel = releases.first().toObject();
        const QString relId = rel.value("id").toString();
        const QString title = rel.value("title").toString();
        const QString date = rel.value("date").toString().left(4);
        QString artist;
        const QJsonArray ac = rel.value("artist-credit").toArray();
        if (!ac.isEmpty()) artist = ac.first().toObject().value("name").toString();

        if (!artist.isEmpty()) m_artistEdit->setText(artist);
        if (!title.isEmpty()) m_albumEdit->setText(title);
        if (!date.isEmpty()) m_yearEdit->setText(date);

        const QJsonArray media = rel.value("media").toArray();
        if (!media.isEmpty()) {
            const QJsonArray tracks = media.first().toObject().value("tracks").toArray();
            for (int i = 0; i < tracks.size() && i < m_tracks.size(); ++i) {
                const QJsonObject tr = tracks[i].toObject();
                const QString tTitle = tr.value("title").toString();
                if (!tTitle.isEmpty()) m_tracks[i].title = tTitle;
                const QJsonArray tac = tr.value("artist-credit").toArray();
                if (!tac.isEmpty()) m_tracks[i].artist = tac.first().toObject().value("name").toString();
            }
            populateTrackTable();
        }

        m_discStatusLabel->setText(QString("Matched on MusicBrainz: %1 — %2").arg(artist, title));
        if (!relId.isEmpty()) fetchCoverArtForRelease(relId);
    });
}

void CdRipperDialog::searchMusicBrainzManual() {
    const QString artist = m_artistEdit->text().trimmed();
    const QString album = m_albumEdit->text().trimmed();
    if (artist.isEmpty() && album.isEmpty()) {
        QMessageBox::information(this, "Search MusicBrainz", "Enter an Artist or Album Title first, then click 'Search MusicBrainz...'.");
        return;
    }

    QString q;
    if (!artist.isEmpty()) q += QString("artist:\"%1\"").arg(artist);
    if (!album.isEmpty()) {
        if (!q.isEmpty()) q += " AND ";
        q += QString("release:\"%1\"").arg(album);
    }

    QUrl url("https://musicbrainz.org/ws/2/release/");
    QUrlQuery uq;
    uq.addQueryItem("query", q);
    uq.addQueryItem("limit", "1");
    uq.addQueryItem("fmt", "json");
    url.setQuery(uq);

    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "HoneycombMusicPlayer/1.4 (https://github.com/wobblyman2000/honeycomb)");
    m_discStatusLabel->setText("Searching MusicBrainz...");

    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            m_discStatusLabel->setText("MusicBrainz search failed: " + reply->errorString());
            return;
        }
        const QJsonArray releases = QJsonDocument::fromJson(reply->readAll()).object().value("releases").toArray();
        if (releases.isEmpty()) {
            m_discStatusLabel->setText("No matching album found on MusicBrainz.");
            return;
        }
        const QString relId = releases.first().toObject().value("id").toString();
        if (relId.isEmpty()) return;

        // Fetch full tracklist for the matched release
        QNetworkRequest trReq(QUrl(QString("https://musicbrainz.org/ws/2/release/%1?inc=artists+recordings&fmt=json").arg(relId)));
        trReq.setRawHeader("User-Agent", "HoneycombMusicPlayer/1.4 (https://github.com/wobblyman2000/honeycomb)");
        QNetworkReply* trReply = m_nam->get(trReq);
        connect(trReply, &QNetworkReply::finished, this, [this, trReply, relId]() {
            trReply->deleteLater();
            if (trReply->error() != QNetworkReply::NoError) return;
            const QJsonObject rel = QJsonDocument::fromJson(trReply->readAll()).object();
            const QString title = rel.value("title").toString();
            const QString date = rel.value("date").toString().left(4);
            const QJsonArray ac = rel.value("artist-credit").toArray();
            const QString artist = !ac.isEmpty() ? ac.first().toObject().value("name").toString() : QString();
            if (!artist.isEmpty()) m_artistEdit->setText(artist);
            if (!title.isEmpty()) m_albumEdit->setText(title);
            if (!date.isEmpty()) m_yearEdit->setText(date);

            const QJsonArray media = rel.value("media").toArray();
            if (!media.isEmpty()) {
                const QJsonArray tracks = media.first().toObject().value("tracks").toArray();
                for (int i = 0; i < tracks.size() && i < m_tracks.size(); ++i) {
                    const QString tTitle = tracks[i].toObject().value("title").toString();
                    if (!tTitle.isEmpty()) m_tracks[i].title = tTitle;
                }
                populateTrackTable();
            }
            m_discStatusLabel->setText(QString("Loaded tracklist: %1 — %2").arg(artist, title));
            fetchCoverArtForRelease(relId);
        });
    });
}

void CdRipperDialog::fetchCoverArtForRelease(const QString& releaseMbid) {
    QNetworkRequest req(QUrl(QString("https://coverartarchive.org/release/%1/front-500").arg(releaseMbid)));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setRawHeader("User-Agent", "HoneycombMusicPlayer/1.4");
    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) return;
        const QByteArray bytes = reply->readAll();
        QImage img;
        if (img.loadFromData(bytes)) {
            m_coverBytes = bytes;
            m_coverPreview->setPixmap(QPixmap::fromImage(img.scaled(106, 106, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        }
    });
}

void CdRipperDialog::populateTrackTable() {
    m_table->setRowCount(m_tracks.size());
    for (int i = 0; i < m_tracks.size(); ++i) {
        const auto& tr = m_tracks[i];
        auto* chk = new QTableWidgetItem();
        chk->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        chk->setCheckState(Qt::Checked);
        m_table->setItem(i, 0, chk);

        auto* numItem = new QTableWidgetItem(QString("%1").arg(tr.number, 2, 10, QChar('0')));
        numItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        m_table->setItem(i, 1, numItem);

        auto* titleItem = new QTableWidgetItem(tr.title);
        m_table->setItem(i, 2, titleItem);

        auto* durItem = new QTableWidgetItem(formatDur(tr.durationSec));
        durItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        m_table->setItem(i, 3, durItem);
    }
}

void CdRipperDialog::startRip() {
    if (m_ripping || m_tracks.isEmpty()) return;

    if (QStandardPaths::findExecutable("cdparanoia").isEmpty()) {
        QMessageBox::warning(this, "Missing cdparanoia", "Please install 'cdparanoia' to rip Audio CDs.");
        return;
    }

    m_ripQueue.clear();
    for (int i = 0; i < m_table->rowCount() && i < m_tracks.size(); ++i) {
        if (m_table->item(i, 0) && m_table->item(i, 0)->checkState() == Qt::Checked) {
            if (m_table->item(i, 2)) m_tracks[i].title = m_table->item(i, 2)->text().trimmed();
            m_ripQueue.append(i);
        }
    }
    if (m_ripQueue.isEmpty()) {
        QMessageBox::information(this, "No Tracks Selected", "Check at least one track to rip.");
        return;
    }

    const QString artist = sanitizeFilename(m_artistEdit->text().isEmpty() ? "Unknown Artist" : m_artistEdit->text());
    const QString album = sanitizeFilename(m_albumEdit->text().isEmpty() ? "Unknown Album" : m_albumEdit->text());
    const QString year = m_yearEdit->text().trimmed();
    const QString albumFolder = year.isEmpty() ? album : QString("%1 - %2").arg(year, album);

    m_rippedDir = QDir(m_outDirEdit->text().trimmed()).filePath(artist + "/" + albumFolder);
    QDir().mkpath(m_rippedDir);

    if (!m_coverBytes.isEmpty()) {
        QFile cf(QDir(m_rippedDir).filePath("cover.jpg"));
        if (cf.open(QIODevice::WriteOnly)) cf.write(m_coverBytes);
    }

    m_ripping = true;
    m_cancelRequested = false;
    m_ripPos = 0;
    m_ripBtn->setEnabled(false);
    m_cancelBtn->setEnabled(true);
    m_progressBar->setRange(0, m_ripQueue.size() * 2);
    m_progressBar->setValue(0);

    ripNextTrack();
}

void CdRipperDialog::cancelRip() {
    m_cancelRequested = true;
    if (m_proc && m_proc->state() != QProcess::NotRunning) {
        m_proc->kill();
    }
    finishRip(true);
}

void CdRipperDialog::ripNextTrack() {
    if (m_cancelRequested) {
        finishRip(true);
        return;
    }
    if (m_ripPos >= m_ripQueue.size()) {
        finishRip(false);
        return;
    }

    const CdTrackInfo& tr = m_tracks[m_ripQueue[m_ripPos]];
    const QString dev = m_deviceCombo->currentData().toString();
    const QString fmt = m_formatCombo->currentData().toString();
    const QString ext = (fmt == "flac") ? "flac" : (fmt == "opus") ? "opus" : (fmt.startsWith("mp3")) ? "mp3" : "wav";
    const QString baseName = QString("%1 - %2").arg(tr.number, 2, 10, QChar('0')).arg(sanitizeFilename(tr.title));

    m_currentOutPath = QDir(m_rippedDir).filePath(baseName + "." + ext);
    m_currentWavPath = (ext == "wav") ? m_currentOutPath : QDir(m_rippedDir).filePath(QString(".tmp_track_%1.wav").arg(tr.number));

    m_ripStatusLabel->setText(QString("Ripping track %1 of %2: %3 (cdparanoia)...")
                                  .arg(m_ripPos + 1)
                                  .arg(m_ripQueue.size())
                                  .arg(tr.title));

    if (m_proc) {
        m_proc->deleteLater();
        m_proc = nullptr;
    }
    m_proc = new QProcess(this);
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus status) {
                if (m_cancelRequested) return;
                if (status != QProcess::NormalExit || exitCode != 0) {
                    QFile::remove(m_currentWavPath);
                    m_ripStatusLabel->setText("Error ripping track — skipping.");
                    ++m_ripPos;
                    ripNextTrack();
                    return;
                }
                m_progressBar->setValue(m_ripPos * 2 + 1);
                encodeCurrentWav();
            });

    m_proc->start("cdparanoia", {"-d", dev, QString::number(tr.number), m_currentWavPath});
}

void CdRipperDialog::encodeCurrentWav() {
    const CdTrackInfo& tr = m_tracks[m_ripQueue[m_ripPos]];
    const QString fmt = m_formatCombo->currentData().toString();
    const QString albumArtist = m_artistEdit->text().trimmed();
    const QString trackArtist = tr.artist.isEmpty() ? albumArtist : tr.artist;
    const QString album = m_albumEdit->text().trimmed();
    const QString genre = m_genreEdit->text().trimmed();
    const int year = m_yearEdit->text().trimmed().toInt();

    if (fmt == "wav") {
        writeTagsAndArt(m_currentOutPath, tr.title, trackArtist, albumArtist, album, genre, year, tr.number, m_tracks.size(), m_coverBytes);
        m_progressBar->setValue(m_ripPos * 2 + 2);
        ++m_ripPos;
        ripNextTrack();
        return;
    }

    m_ripStatusLabel->setText(QString("Encoding track %1 of %2: %3...")
                                  .arg(m_ripPos + 1)
                                  .arg(m_ripQueue.size())
                                  .arg(tr.title));

    QStringList args = {"-y", "-i", m_currentWavPath};
    if (fmt == "flac") {
        args << "-c:a" << "flac" << "-compression_level" << "5";
    } else if (fmt == "opus") {
        args << "-c:a" << "libopus" << "-b:a" << "192k";
    } else if (fmt == "mp3_v0") {
        args << "-c:a" << "libmp3lame" << "-q:a" << "0";
    } else if (fmt == "mp3_320") {
        args << "-c:a" << "libmp3lame" << "-b:a" << "320k";
    }
    args << m_currentOutPath;

    if (m_proc) {
        m_proc->deleteLater();
        m_proc = nullptr;
    }
    m_proc = new QProcess(this);
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, tr, trackArtist, albumArtist, album, genre, year](int exitCode, QProcess::ExitStatus status) {
                QFile::remove(m_currentWavPath);
                if (m_cancelRequested) return;
                if (status == QProcess::NormalExit && exitCode == 0) {
                    writeTagsAndArt(m_currentOutPath, tr.title, trackArtist, albumArtist, album, genre, year, tr.number, m_tracks.size(), m_coverBytes);
                }
                m_progressBar->setValue(m_ripPos * 2 + 2);
                ++m_ripPos;
                ripNextTrack();
            });

    m_proc->start("ffmpeg", args);
}

void CdRipperDialog::finishRip(bool cancelled) {
    m_ripping = false;
    m_ripBtn->setEnabled(!m_tracks.isEmpty());
    m_cancelBtn->setEnabled(false);

    if (cancelled) {
        if (!m_currentWavPath.isEmpty() && m_currentWavPath != m_currentOutPath) {
            QFile::remove(m_currentWavPath);
        }
        m_ripStatusLabel->setText("CD rip cancelled.");
        return;
    }

    m_ripCompleted = true;
    m_ripStatusLabel->setText(QString("Finished ripping %1 track(s) to %2").arg(m_ripQueue.size()).arg(m_rippedDir));
    if (m_ejectAfterCheck && m_ejectAfterCheck->isChecked()) {
        ejectDisc();
    }
    QMessageBox::information(this, "CD Rip Complete",
                             QString("Ripped %1 track(s) to:\n%2\n\nTracks will now be imported into %3.")
                                 .arg(m_ripQueue.size())
                                 .arg(m_rippedDir)
                                 .arg(importToInbox() ? "Inbox (Quarantine)" : "Main Library"));
}

void CdRipperDialog::ejectDisc() {
    const QString dev = m_deviceCombo->currentData().toString();
    QProcess::startDetached("eject", {dev});
}

} // namespace honeycomb
