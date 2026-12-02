#include "ArtistImageCache.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrlQuery>

namespace honeycomb {

ArtistImageCache::ArtistImageCache(const QString& artCacheDir, QObject* parent)
    : QObject(parent),
      m_artistCacheDir(artCacheDir + "/artists") {
    QDir().mkpath(m_artistCacheDir);
    m_nam = new QNetworkAccessManager(this);
}

QString ArtistImageCache::primaryArtistName(const QString& raw) {
    QString s = raw.trimmed();
    if (s.isEmpty()) return {};
    const int semi = s.indexOf(';');
    if (semi > 0) s = s.left(semi).trimmed();
    static const QRegularExpression featRx(
        R"(\s+(?:feat\.?|ft\.?|featuring)\s+.*$)",
        QRegularExpression::CaseInsensitiveOption);
    s.remove(featRx);
    return s.trimmed();
}

namespace {
bool g_squareArtistPics = true;
}

void ArtistImageCache::setSquareArtistPictures(bool square) {
    g_squareArtistPics = square;
}

bool ArtistImageCache::squareArtistPictures() {
    return g_squareArtistPics;
}

QPixmap ArtistImageCache::makeCircularPixmap(const QPixmap& src, int sizePx) {
    if (src.isNull() || sizePx <= 0) return {};
    QPixmap scaled = src.scaled(sizePx, sizePx, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    const int sx = (scaled.width() - sizePx) / 2;
    const int sy = (scaled.height() - sizePx) / 2;
    QPixmap cropped = scaled.copy(sx, sy, sizePx, sizePx);

    QPixmap out(sizePx, sizePx);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    if (g_squareArtistPics) {
        p.drawPixmap(0, 0, cropped);
        p.setPen(QPen(QColor(255, 255, 255, 28), 1));
        p.drawRect(0, 0, sizePx - 1, sizePx - 1);
    } else {
        QPainterPath path;
        path.addEllipse(1, 1, sizePx - 2, sizePx - 2);
        p.setClipPath(path);
        p.drawPixmap(0, 0, cropped);
        p.setClipping(false);
        p.setPen(QPen(QColor("#3a3f54"), 1.5));
        p.drawEllipse(1, 1, sizePx - 2, sizePx - 2);
    }
    return out;
}

QString ArtistImageCache::cacheFilePathForArtist(const QString& artistName) const {
    const QString primary = primaryArtistName(artistName);
    if (primary.isEmpty()) return {};
    const QByteArray hash = QCryptographicHash::hash(primary.toLower().toUtf8(), QCryptographicHash::Sha1).toHex();
    return m_artistCacheDir + "/" + QString::fromLatin1(hash) + ".jpg";
}

bool ArtistImageCache::hasCachedImage(const QString& artistName) const {
    const QString path = cacheFilePathForArtist(artistName);
    return !path.isEmpty() && QFile::exists(path);
}

QPixmap ArtistImageCache::getArtistImage(const QString& artistName, const QString& hintTrackPath) {
    const QString primary = primaryArtistName(artistName);
    if (primary.isEmpty() || primary.compare("Various Artists", Qt::CaseInsensitive) == 0 ||
        primary.compare("Unknown Artist", Qt::CaseInsensitive) == 0) {
        return {};
    }

    const QString key = primary.toLower();
    if (m_memCache.contains(key)) {
        return m_memCache.value(key);
    }

    // 1. Check disk cache
    const QString cachePath = cacheFilePathForArtist(primary);
    if (!cachePath.isEmpty() && QFile::exists(cachePath)) {
        QPixmap px(cachePath);
        if (!px.isNull()) {
            m_memCache.insert(key, px);
            return px;
        }
    }

    // 2. Check local sidecar artist.jpg / artist.png in track folder or parent artist folder
    if (!hintTrackPath.isEmpty()) {
        QDir dir = QFileInfo(hintTrackPath).absoluteDir();
        const QStringList candidates = {
            dir.filePath("artist.jpg"),
            dir.filePath("artist.jpeg"),
            dir.filePath("artist.png"),
            dir.filePath("../artist.jpg"),
            dir.filePath("../artist.jpeg"),
            dir.filePath("../artist.png"),
        };
        for (const QString& cand : candidates) {
            if (QFile::exists(cand)) {
                QPixmap px(cand);
                if (!px.isNull()) {
                    m_memCache.insert(key, px);
                    return px;
                }
            }
        }
    }

    return {};
}

void ArtistImageCache::requestArtistImage(const QString& artistName,
                                          const QString& hintTrackPath,
                                          bool forceRefetch) {
    const QString primary = primaryArtistName(artistName);
    if (primary.isEmpty() || primary.compare("Various Artists", Qt::CaseInsensitive) == 0 ||
        primary.compare("Unknown Artist", Qt::CaseInsensitive) == 0) {
        return;
    }

    const QString key = primary.toLower();
    if (!forceRefetch) {
        QPixmap existing = getArtistImage(primary, hintTrackPath);
        if (!existing.isNull()) {
            emit artistImageReady(primary, existing);
            return;
        }
        if (m_failedSession.contains(key)) return;
    } else {
        m_failedSession.remove(key);
        m_memCache.remove(key);
    }

    if (m_inFlight.contains(key)) return;
    m_inFlight.insert(key);
    m_queue.enqueue(PendingReq{primary, key, false});
    pumpQueue();
}

bool ArtistImageCache::setCustomArtistImage(const QString& artistName, const QString& imageFilePath) {
    const QString primary = primaryArtistName(artistName);
    if (primary.isEmpty() || imageFilePath.isEmpty()) return false;

    QPixmap px(imageFilePath);
    if (px.isNull()) return false;

    if (px.width() > 1000 || px.height() > 1000) {
        px = px.scaled(1000, 1000, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }

    const QString cachePath = cacheFilePathForArtist(primary);
    QDir().mkpath(m_artistCacheDir);
    if (!px.save(cachePath, "JPEG", 90)) return false;

    const QString key = primary.toLower();
    m_failedSession.remove(key);
    m_memCache.insert(key, px);
    emit artistImageReady(primary, px);
    return true;
}

void ArtistImageCache::clearArtistImage(const QString& artistName) {
    const QString primary = primaryArtistName(artistName);
    if (primary.isEmpty()) return;
    const QString key = primary.toLower();
    m_memCache.remove(key);
    m_failedSession.remove(key);
    const QString cachePath = cacheFilePathForArtist(primary);
    if (!cachePath.isEmpty()) QFile::remove(cachePath);
    emit artistImageCleared(primary);
}

void ArtistImageCache::fetchBatch(const QStringList& artists) {
    QSet<QString> seen;
    QStringList missing;
    for (const QString& raw : artists) {
        const QString primary = primaryArtistName(raw);
        if (primary.isEmpty() || primary.compare("Various Artists", Qt::CaseInsensitive) == 0 ||
            primary.compare("Unknown Artist", Qt::CaseInsensitive) == 0) {
            continue;
        }
        const QString key = primary.toLower();
        if (seen.contains(key) || hasCachedImage(primary) || m_inFlight.contains(key)) continue;
        seen.insert(key);
        missing.append(primary);
    }

    if (missing.isEmpty()) {
        emit batchFinished(0, 0);
        return;
    }

    m_batchTotal = missing.size();
    m_batchDone = 0;
    m_batchFetched = 0;
    for (const QString& a : missing) {
        const QString key = a.toLower();
        m_failedSession.remove(key);
        m_inFlight.insert(key);
        m_queue.enqueue(PendingReq{a, key, true});
    }
    pumpQueue();
}

void ArtistImageCache::cancelBatch() {
    QQueue<PendingReq> kept;
    while (!m_queue.isEmpty()) {
        PendingReq r = m_queue.dequeue();
        if (r.isBatch) {
            m_inFlight.remove(r.key);
        } else {
            kept.enqueue(r);
        }
    }
    m_queue = kept;
    if (m_batchTotal > 0) {
        const int fetched = m_batchFetched;
        const int total = m_batchTotal;
        m_batchTotal = 0;
        m_batchDone = 0;
        m_batchFetched = 0;
        emit batchFinished(fetched, total);
    }
}

void ArtistImageCache::pumpQueue() {
    static constexpr int kMaxConcurrent = 2;
    while (m_activeRequests < kMaxConcurrent && !m_queue.isEmpty()) {
        const PendingReq req = m_queue.dequeue();
        ++m_activeRequests;
        fetchFromDeezer(req);
    }
}

void ArtistImageCache::fetchFromDeezer(const PendingReq& req) {
    QUrl url("https://api.deezer.com/search/artist");
    QUrlQuery q;
    q.addQueryItem("q", req.artist);
    q.addQueryItem("limit", "5");
    url.setQuery(q);

    QNetworkRequest netReq(url);
    netReq.setRawHeader("User-Agent", "Honeycomb/2.1.0");
    netReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    netReq.setTransferTimeout(9000);

    QNetworkReply* reply = m_nam->get(netReq);
    connect(reply, &QNetworkReply::finished, this, [this, reply, req]() {
        const QByteArray body = reply->readAll();
        const auto err = reply->error();
        reply->deleteLater();

        if (err == QNetworkReply::NoError) {
            const QJsonArray data = QJsonDocument::fromJson(body).object().value("data").toArray();
            QString bestUrl;
            for (const QJsonValue& v : data) {
                const QJsonObject o = v.toObject();
                const QString name = o.value("name").toString().trimmed();
                QString pic = o.value("picture_big").toString().trimmed();
                if (pic.isEmpty()) pic = o.value("picture_xl").toString().trimmed();
                if (pic.isEmpty()) pic = o.value("picture_medium").toString().trimmed();
                if (pic.isEmpty()) continue;

                if (name.compare(req.artist, Qt::CaseInsensitive) == 0) {
                    bestUrl = pic;
                    break;
                }
                if (bestUrl.isEmpty()) {
                    bestUrl = pic;
                }
            }
            if (!bestUrl.isEmpty()) {
                downloadImageUrl(req, bestUrl, 1);
                return;
            }
        }
        fetchFromAudioDb(req);
    });
}

void ArtistImageCache::fetchFromAudioDb(const PendingReq& req) {
    QUrl url("https://www.theaudiodb.com/api/v1/json/2/search.php");
    QUrlQuery q;
    q.addQueryItem("s", req.artist);
    url.setQuery(q);

    QNetworkRequest netReq(url);
    netReq.setRawHeader("User-Agent", "Honeycomb/2.1.0");
    netReq.setTransferTimeout(9000);

    QNetworkReply* reply = m_nam->get(netReq);
    connect(reply, &QNetworkReply::finished, this, [this, reply, req]() {
        const QByteArray body = reply->readAll();
        const auto err = reply->error();
        reply->deleteLater();

        if (err == QNetworkReply::NoError) {
            const QJsonArray arr = QJsonDocument::fromJson(body).object().value("artists").toArray();
            if (!arr.isEmpty()) {
                const QJsonObject obj = arr.first().toObject();
                QString pic = obj.value("strArtistThumb").toString().trimmed();
                if (pic.isEmpty()) pic = obj.value("strArtistFanart").toString().trimmed();
                if (!pic.isEmpty()) {
                    downloadImageUrl(req, pic, 2);
                    return;
                }
            }
        }
        fetchFromWikipedia(req);
    });
}

void ArtistImageCache::fetchFromWikipedia(const PendingReq& req) {
    QString slug = req.artist;
    slug.replace(' ', '_');
    const QUrl url(QString("https://en.wikipedia.org/api/rest_v1/page/summary/%1")
                       .arg(QString::fromUtf8(QUrl::toPercentEncoding(slug))));

    QNetworkRequest netReq(url);
    netReq.setRawHeader("User-Agent", "Honeycomb/2.1.0 (https://github.com/wobblyman2000/honeycomb)");
    netReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    netReq.setTransferTimeout(9000);

    QNetworkReply* reply = m_nam->get(netReq);
    connect(reply, &QNetworkReply::finished, this, [this, reply, req]() {
        const QByteArray body = reply->readAll();
        const auto err = reply->error();
        reply->deleteLater();

        if (err == QNetworkReply::NoError) {
            const QJsonObject obj = QJsonDocument::fromJson(body).object();
            QString pic = obj.value("thumbnail").toObject().value("source").toString().trimmed();
            if (pic.isEmpty()) pic = obj.value("originalimage").toObject().value("source").toString().trimmed();
            if (!pic.isEmpty()) {
                downloadImageUrl(req, pic, 3);
                return;
            }
        }
        finishRequest(req, QPixmap());
    });
}

void ArtistImageCache::downloadImageUrl(const PendingReq& req, const QString& imageUrl, int fallbackStage) {
    QNetworkRequest netReq{QUrl(imageUrl)};
    netReq.setRawHeader("User-Agent", "Honeycomb/2.1.0");
    netReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    netReq.setTransferTimeout(10000);

    QNetworkReply* reply = m_nam->get(netReq);
    connect(reply, &QNetworkReply::finished, this, [this, reply, req, fallbackStage]() {
        const QByteArray bytes = reply->readAll();
        const auto err = reply->error();
        reply->deleteLater();

        if (err == QNetworkReply::NoError && !bytes.isEmpty()) {
            QPixmap px;
            if (px.loadFromData(bytes) && !px.isNull()) {
                if (px.width() > 800 || px.height() > 800) {
                    px = px.scaled(800, 800, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                }
                const QString cachePath = cacheFilePathForArtist(req.artist);
                QDir().mkpath(m_artistCacheDir);
                px.save(cachePath, "JPEG", 88);
                finishRequest(req, px);
                return;
            }
        }

        if (fallbackStage == 1) {
            fetchFromAudioDb(req);
        } else if (fallbackStage == 2) {
            fetchFromWikipedia(req);
        } else {
            finishRequest(req, QPixmap());
        }
    });
}

void ArtistImageCache::finishRequest(const PendingReq& req, const QPixmap& px) {
    m_inFlight.remove(req.key);
    --m_activeRequests;

    if (!px.isNull()) {
        m_memCache.insert(req.key, px);
        emit artistImageReady(req.artist, px);
        if (req.isBatch) ++m_batchFetched;
    } else {
        m_failedSession.insert(req.key);
    }

    if (req.isBatch && m_batchTotal > 0) {
        ++m_batchDone;
        emit batchProgress(m_batchDone, m_batchTotal, req.artist);
        if (m_batchDone >= m_batchTotal) {
            const int fetched = m_batchFetched;
            const int total = m_batchTotal;
            m_batchTotal = 0;
            m_batchDone = 0;
            m_batchFetched = 0;
            emit batchFinished(fetched, total);
        }
    }

    pumpQueue();
}

void ArtistImageCache::requestArtistLogo(const QString& artistName) {
    const QString primary = primaryArtistName(artistName);
    if (primary.isEmpty() || primary.compare("Various Artists", Qt::CaseInsensitive) == 0 ||
        primary.compare("Unknown Artist", Qt::CaseInsensitive) == 0) {
        return;
    }
    const QString key = primary.toLower();
    if (m_logoFailedSession.contains(key) || m_logoInFlight.contains(key)) return;

    // Check if logo already exists on disk in AppDataLocation/artist_logos
    QString safe = key;
    safe.replace(QRegularExpression("[^a-z0-9]+"), "_");
    safe.remove(QRegularExpression("^_+|_+$"));
    if (safe.isEmpty()) safe = "unknown";
    const QString logoDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/artist_logos";
    const QString existingPath = logoDir + "/" + safe + ".png";
    if (QFileInfo::exists(existingPath)) {
        QPixmap pm(existingPath);
        if (!pm.isNull()) {
            emit artistLogoReady(primary, pm);
            return;
        }
    }

    m_logoInFlight.insert(key);
    m_logoQueue.enqueue(PendingReq{primary, key, false});
    pumpLogoQueue();
}

void ArtistImageCache::fetchLogoBatch(const QStringList& artists) {
    const QString logoDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/artist_logos";
    QDir().mkpath(logoDir);

    QSet<QString> seen;
    QStringList missing;
    for (const QString& raw : artists) {
        const QString primary = primaryArtistName(raw);
        if (primary.isEmpty() || primary.compare("Various Artists", Qt::CaseInsensitive) == 0 ||
            primary.compare("Unknown Artist", Qt::CaseInsensitive) == 0) {
            continue;
        }
        const QString key = primary.toLower();
        if (seen.contains(key) || m_logoInFlight.contains(key)) continue;
        QString safe = key;
        safe.replace(QRegularExpression("[^a-z0-9]+"), "_");
        safe.remove(QRegularExpression("^_+|_+$"));
        if (safe.isEmpty()) safe = "unknown";
        if (QFileInfo::exists(logoDir + "/" + safe + ".png")) continue;
        seen.insert(key);
        missing.append(primary);
    }

    if (missing.isEmpty()) {
        emit logoBatchFinished(0, 0);
        return;
    }

    m_logoBatchTotal = missing.size();
    m_logoBatchDone = 0;
    m_logoBatchFetched = 0;
    for (const QString& a : missing) {
        const QString key = a.toLower();
        m_logoFailedSession.remove(key);
        m_logoInFlight.insert(key);
        m_logoQueue.enqueue(PendingReq{a, key, true});
    }
    pumpLogoQueue();
}

void ArtistImageCache::pumpLogoQueue() {
    static constexpr int kMaxConcurrent = 2;
    while (m_activeLogoRequests < kMaxConcurrent && !m_logoQueue.isEmpty()) {
        const PendingReq req = m_logoQueue.dequeue();
        ++m_activeLogoRequests;
        fetchLogoFromAudioDb(req);
    }
}

void ArtistImageCache::fetchLogoFromAudioDb(const PendingReq& req) {
    auto finishLogo = [this, req](const QPixmap& px) {
        m_logoInFlight.remove(req.key);
        if (m_activeLogoRequests > 0) --m_activeLogoRequests;
        if (!px.isNull()) {
            if (req.isBatch) ++m_logoBatchFetched;
            emit artistLogoReady(req.artist, px);
        } else {
            m_logoFailedSession.insert(req.key);
        }
        if (req.isBatch && m_logoBatchTotal > 0) {
            ++m_logoBatchDone;
            emit logoBatchProgress(m_logoBatchDone, m_logoBatchTotal, req.artist);
            if (m_logoBatchDone >= m_logoBatchTotal) {
                const int fetched = m_logoBatchFetched;
                const int total = m_logoBatchTotal;
                m_logoBatchTotal = 0;
                m_logoBatchDone = 0;
                m_logoBatchFetched = 0;
                emit logoBatchFinished(fetched, total);
            }
        }
        pumpLogoQueue();
    };

    QUrl url("https://www.theaudiodb.com/api/v1/json/2/search.php");
    QUrlQuery q;
    q.addQueryItem("s", req.artist);
    url.setQuery(q);

    QNetworkRequest netReq(url);
    netReq.setRawHeader("User-Agent", "Honeycomb/4.0.0");
    netReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    netReq.setTransferTimeout(9000);

    QNetworkReply* reply = m_nam->get(netReq);
    connect(reply, &QNetworkReply::finished, this, [this, reply, req, finishLogo]() {
        const QByteArray body = reply->readAll();
        const auto err = reply->error();
        reply->deleteLater();

        QString logoUrl;
        if (err == QNetworkReply::NoError) {
            const QJsonArray arr = QJsonDocument::fromJson(body).object().value("artists").toArray();
            if (!arr.isEmpty()) {
                const QJsonObject obj = arr.first().toObject();
                logoUrl = obj.value("strArtistLogo").toString().trimmed();
                if (logoUrl.isEmpty()) logoUrl = obj.value("strArtistClearart").toString().trimmed();
            }
        }
        if (logoUrl.isEmpty()) {
            finishLogo(QPixmap());
            return;
        }

        QNetworkRequest imgReq{QUrl(logoUrl)};
        imgReq.setRawHeader("User-Agent", "Honeycomb/4.0.0");
        imgReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        imgReq.setTransferTimeout(10000);
        QNetworkReply* imgReply = m_nam->get(imgReq);
        connect(imgReply, &QNetworkReply::finished, this, [imgReply, req, finishLogo]() {
            const QByteArray data = imgReply->readAll();
            const auto iErr = imgReply->error();
            imgReply->deleteLater();

            QPixmap pm;
            if (iErr == QNetworkReply::NoError && !data.isEmpty() && pm.loadFromData(data)) {
                QString safe = req.key;
                safe.replace(QRegularExpression("[^a-z0-9]+"), "_");
                safe.remove(QRegularExpression("^_+|_+$"));
                if (safe.isEmpty()) safe = "unknown";
                const QString logoDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/artist_logos";
                QDir().mkpath(logoDir);
                pm.save(logoDir + "/" + safe + ".png", "PNG");
            }
            finishLogo(pm);
        });
    });
}

} // namespace honeycomb
