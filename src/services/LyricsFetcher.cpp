#include "LyricsFetcher.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>

namespace honeycomb {

LyricsFetcher::LyricsFetcher(QObject* parent) : QObject(parent) {
    m_nam = new QNetworkAccessManager(this);
}

void LyricsFetcher::fetchForTrack(const Track& track) {
    if (track.path.isEmpty() || track.path.startsWith("http", Qt::CaseInsensitive)) {
        emit lyricsNotFound(track.path, "Cannot save lyrics for stream tracks.");
        return;
    }
    if (track.title.trimmed().isEmpty() || track.artist.trimmed().isEmpty()) {
        emit lyricsNotFound(track.path, "Track needs Artist and Title tags to search lyrics.");
        return;
    }

    QUrl url("https://lrclib.net/api/get");
    QUrlQuery q;
    q.addQueryItem("artist_name", track.artist.trimmed());
    q.addQueryItem("track_name", track.title.trimmed());
    if (!track.album.trimmed().isEmpty()) {
        q.addQueryItem("album_name", track.album.trimmed());
    }
    if (track.durationMs > 0) {
        q.addQueryItem("duration", QString::number(track.durationMs / 1000));
    }
    url.setQuery(q);

    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "Honeycomb/1.0.0 (https://github.com/wobblyman2000/honeycomb)");
    req.setTransferTimeout(10000);

    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, track]() {
        const QByteArray body = reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto err = reply->error();
        reply->deleteLater();

        if (err == QNetworkReply::NoError && status == 200) {
            const QJsonObject obj = QJsonDocument::fromJson(body).object();
            const QString synced = obj.value("syncedLyrics").toString().trimmed();
            const QString plain = obj.value("plainLyrics").toString().trimmed();
            if (!synced.isEmpty() || !plain.isEmpty()) {
                saveAndNotify(track, synced, plain);
                return;
            }
        }
        fallbackSearch(track);
    });
}

void LyricsFetcher::fallbackSearch(const Track& track) {
    QUrl url("https://lrclib.net/api/search");
    QUrlQuery q;
    q.addQueryItem("artist_name", track.artist.trimmed());
    q.addQueryItem("track_name", track.title.trimmed());
    url.setQuery(q);

    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "Honeycomb/1.0.0 (https://github.com/wobblyman2000/honeycomb)");
    req.setTransferTimeout(10000);

    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, track]() {
        const QByteArray body = reply->readAll();
        const auto err = reply->error();
        reply->deleteLater();

        if (err != QNetworkReply::NoError) {
            emit lyricsNotFound(track.path, "Network error contacting LRCLIB.");
            return;
        }

        const QJsonArray arr = QJsonDocument::fromJson(body).array();
        QString bestSynced;
        QString bestPlain;
        for (const QJsonValue& v : arr) {
            const QJsonObject obj = v.toObject();
            const QString s = obj.value("syncedLyrics").toString().trimmed();
            const QString p = obj.value("plainLyrics").toString().trimmed();
            if (!s.isEmpty() && bestSynced.isEmpty()) {
                bestSynced = s;
                break;
            }
            if (!p.isEmpty() && bestPlain.isEmpty()) {
                bestPlain = p;
            }
        }

        if (!bestSynced.isEmpty() || !bestPlain.isEmpty()) {
            saveAndNotify(track, bestSynced, bestPlain);
        } else {
            emit lyricsNotFound(track.path, "No lyrics found on LRCLIB.");
        }
    });
}

void LyricsFetcher::saveAndNotify(const Track& track, const QString& syncedLyrics, const QString& plainLyrics) {
    const QFileInfo fi(track.path);
    const QString basePath = fi.absolutePath() + "/" + fi.completeBaseName();
    const bool isSynced = !syncedLyrics.isEmpty();
    const QString outPath = basePath + (isSynced ? ".lrc" : ".txt");
    const QString& content = isSynced ? syncedLyrics : plainLyrics;

    QFile f(outPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        emit lyricsNotFound(track.path, QString("Found lyrics, but could not write %1").arg(outPath));
        return;
    }
    f.write(content.toUtf8());
    f.close();
    emit lyricsFetched(track.path, isSynced, outPath);
}

} // namespace honeycomb
