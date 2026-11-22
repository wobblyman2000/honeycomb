#include "CoverArtDialog.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPixmap>
#include <QUrlQuery>
#include <QVBoxLayout>

namespace honeycomb {

CoverArtDialog::CoverArtDialog(const QString& artist,
                               const QString& album,
                               const QString& albumFolder,
                               const QString& artCacheDir,
                               QWidget* parent)
    : QDialog(parent), m_albumFolder(albumFolder), m_artCacheDir(artCacheDir) {
    setWindowTitle("Search Cover Art Online");
    resize(760, 560);

    m_nam = new QNetworkAccessManager(this);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto* searchRow = new QHBoxLayout();
    m_artistEdit = new QLineEdit(artist == "Various Artists" ? "" : artist, this);
    m_artistEdit->setPlaceholderText("Artist (optional)");
    m_albumEdit = new QLineEdit(album, this);
    m_albumEdit->setPlaceholderText("Album or Chart Name");
    m_searchBtn = new QPushButton("Search", this);
    m_searchBtn->setDefault(true);

    searchRow->addWidget(new QLabel("Artist:", this));
    searchRow->addWidget(m_artistEdit, 1);
    searchRow->addWidget(new QLabel("Album:", this));
    searchRow->addWidget(m_albumEdit, 2);
    searchRow->addWidget(m_searchBtn);
    root->addLayout(searchRow);

    m_resultsList = new QListWidget(this);
    m_resultsList->setViewMode(QListWidget::IconMode);
    m_resultsList->setIconSize(QSize(150, 150));
    m_resultsList->setGridSize(QSize(176, 205));
    m_resultsList->setResizeMode(QListWidget::Adjust);
    m_resultsList->setMovement(QListWidget::Static);
    m_resultsList->setWordWrap(true);
    m_resultsList->setSpacing(6);
    root->addWidget(m_resultsList, 1);

    m_embedCheck = new QCheckBox("Also embed artwork directly into audio files (FLAC / MP3 / M4A)", this);
    m_embedCheck->setChecked(true);
    root->addWidget(m_embedCheck);

    auto* bottomRow = new QHBoxLayout();
    m_statusLabel = new QLabel("Searching iTunes & MusicBrainz...", this);
    m_statusLabel->setStyleSheet("color: #9aa0b0;");
    m_applyBtn = new QPushButton("Apply Selected Artwork", this);
    m_applyBtn->setEnabled(false);
    auto* cancelBtn = new QPushButton("Cancel", this);

    bottomRow->addWidget(m_statusLabel, 1);
    bottomRow->addWidget(m_applyBtn);
    bottomRow->addWidget(cancelBtn);
    root->addLayout(bottomRow);

    connect(m_searchBtn, &QPushButton::clicked, this, &CoverArtDialog::startSearch);
    connect(m_artistEdit, &QLineEdit::returnPressed, this, &CoverArtDialog::startSearch);
    connect(m_albumEdit, &QLineEdit::returnPressed, this, &CoverArtDialog::startSearch);
    connect(m_resultsList, &QListWidget::currentRowChanged, this, [this](int row) {
        m_applyBtn->setEnabled(row >= 0 && row < m_results.size());
    });
    connect(m_resultsList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem*) {
        applySelectedArtwork();
    });
    connect(m_applyBtn, &QPushButton::clicked, this, &CoverArtDialog::applySelectedArtwork);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    startSearch();
}

void CoverArtDialog::startSearch() {
    m_resultsList->clear();
    m_results.clear();
    m_applyBtn->setEnabled(false);

    const QString artist = m_artistEdit->text().trimmed();
    const QString album = m_albumEdit->text().trimmed();
    const QString term = (artist + " " + album).trimmed();
    if (term.isEmpty()) {
        m_statusLabel->setText("Enter an artist or album name to search.");
        return;
    }

    m_statusLabel->setText("Searching iTunes & MusicBrainz Cover Art Archive...");
    searchItunes(term);
    searchMusicBrainz(artist, album);
}

void CoverArtDialog::searchItunes(const QString& term) {
    QUrl url("https://itunes.apple.com/search");
    QUrlQuery q;
    q.addQueryItem("term", term);
    q.addQueryItem("entity", "album");
    q.addQueryItem("limit", "16");
    url.setQuery(q);

    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "Honeycomb/1.0.0");
    req.setTransferTimeout(10000);

    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QByteArray data = reply->readAll();
        const auto err = reply->error();
        reply->deleteLater();
        if (err != QNetworkReply::NoError) return;

        const QJsonArray arr = QJsonDocument::fromJson(data).object().value("results").toArray();
        for (const QJsonValue& v : arr) {
            const QJsonObject obj = v.toObject();
            const QString art100 = obj.value("artworkUrl100").toString();
            if (art100.isEmpty()) continue;

            ArtResult r;
            r.title = obj.value("collectionName").toString();
            const QString artName = obj.value("artistName").toString();
            if (!artName.isEmpty()) r.title += "\n" + artName;
            r.source = "iTunes";
            r.thumbUrl = QString(art100).replace("100x100bb", "300x300bb");
            r.fullUrl = QString(art100).replace("100x100bb", "1200x1200bb");
            r.resolution = "1200×1200";
            addResultCard(r);
        }
        m_statusLabel->setText(QString("Found %1 cover art result(s). Double-click or click Apply.").arg(m_results.size()));
    });
}

void CoverArtDialog::searchMusicBrainz(const QString& artist, const QString& album) {
    QString queryStr;
    if (!album.isEmpty()) queryStr += QString("release:\"%1\"").arg(album);
    if (!artist.isEmpty()) {
        if (!queryStr.isEmpty()) queryStr += " AND ";
        queryStr += QString("artist:\"%1\"").arg(artist);
    }
    if (queryStr.isEmpty()) return;

    QUrl url("https://musicbrainz.org/ws/2/release/");
    QUrlQuery q;
    q.addQueryItem("query", queryStr);
    q.addQueryItem("fmt", "json");
    q.addQueryItem("limit", "6");
    url.setQuery(q);

    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "Honeycomb/1.0.0 (https://github.com/wobblyman2000/honeycomb)");
    req.setTransferTimeout(10000);

    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QByteArray data = reply->readAll();
        const auto err = reply->error();
        reply->deleteLater();
        if (err != QNetworkReply::NoError) return;

        const QJsonArray releases = QJsonDocument::fromJson(data).object().value("releases").toArray();
        for (const QJsonValue& v : releases) {
            const QJsonObject obj = v.toObject();
            const QString mbid = obj.value("id").toString();
            if (mbid.isEmpty()) continue;

            ArtResult r;
            r.title = obj.value("title").toString();
            r.source = "MusicBrainz";
            r.thumbUrl = QString("https://coverartarchive.org/release/%1/front-250").arg(mbid);
            r.fullUrl = QString("https://coverartarchive.org/release/%1/front-1200").arg(mbid);
            r.resolution = "CAA";
            addResultCard(r);
        }
    });
}

void CoverArtDialog::addResultCard(const ArtResult& res) {
    QNetworkRequest req(QUrl(res.thumbUrl));
    req.setRawHeader("User-Agent", "Honeycomb/1.0.0");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(10000);

    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, res]() {
        const QByteArray imgData = reply->readAll();
        const auto err = reply->error();
        reply->deleteLater();
        if (err != QNetworkReply::NoError || imgData.isEmpty()) return;

        QPixmap px;
        if (!px.loadFromData(imgData)) return;

        const int idx = m_results.size();
        m_results.append(res);

        auto* item = new QListWidgetItem(
            QIcon(px.scaled(150, 150, Qt::KeepAspectRatio, Qt::SmoothTransformation)),
            QString("%1\n[%2 • %3]").arg(res.title, res.source, res.resolution));
        item->setData(Qt::UserRole, idx);
        m_resultsList->addItem(item);
        m_statusLabel->setText(QString("Found %1 cover art result(s). Double-click or click Apply.").arg(m_results.size()));
    });
}

void CoverArtDialog::applySelectedArtwork() {
    auto* cur = m_resultsList->currentItem();
    if (!cur) return;
    const int idx = cur->data(Qt::UserRole).toInt();
    if (idx < 0 || idx >= m_results.size()) return;

    const ArtResult& res = m_results[idx];
    m_applyBtn->setEnabled(false);
    m_statusLabel->setText("Downloading full-resolution cover art...");

    QNetworkRequest req(QUrl(res.fullUrl));
    req.setRawHeader("User-Agent", "Honeycomb/1.0.0");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(15000);

    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QByteArray data = reply->readAll();
        const auto err = reply->error();
        reply->deleteLater();

        QImage img;
        if (err != QNetworkReply::NoError || data.isEmpty() || !img.loadFromData(data)) {
            m_statusLabel->setText("Failed to download full-resolution artwork. Try another result.");
            m_applyBtn->setEnabled(true);
            return;
        }

        // Compute SHA-1 art hash and save to art cache
        const QString hash = QString::fromLatin1(
            QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex());
        QDir().mkpath(m_artCacheDir);
        const QString cacheFile = m_artCacheDir + "/" + hash + ".jpg";
        img.save(cacheFile, "JPEG", 92);

        // Also save cover.jpg next to the album tracks if folder is writable
        if (!m_albumFolder.isEmpty() && QDir(m_albumFolder).exists()) {
            img.save(m_albumFolder + "/cover.jpg", "JPEG", 92);
        }

        QFile cf(cacheFile);
        if (cf.open(QIODevice::ReadOnly)) {
            m_appliedBytes = cf.readAll();
        } else {
            m_appliedBytes = data;
        }
        m_appliedArtHash = hash;
        accept();
    });
}

} // namespace honeycomb
