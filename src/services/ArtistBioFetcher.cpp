#include "ArtistBioFetcher.h"
#include "ArtistImageCache.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>

namespace honeycomb {

ArtistBioFetcher::ArtistBioFetcher(QObject* parent) : QObject(parent) {
    m_nam = new QNetworkAccessManager(this);
}

void ArtistBioFetcher::fetchArtist(const QString& artistName) {
    const QString clean = ArtistImageCache::primaryArtistName(artistName);
    if (clean.isEmpty() || clean.compare("Various Artists", Qt::CaseInsensitive) == 0) {
        emit bioFailed(artistName, "No artist biography available.");
        return;
    }

    const QString key = clean.toLower();
    if (m_cache.contains(key)) {
        emit bioReady(m_cache.value(key));
        return;
    }

    // Try TheAudioDB first (gives bio + artist photo + HD fanart backdrop)
    QUrl url("https://www.theaudiodb.com/api/v1/json/2/search.php");
    QUrlQuery q;
    q.addQueryItem("s", clean);
    url.setQuery(q);

    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "Honeycomb/1.1.0");
    req.setTransferTimeout(10000);

    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, clean]() {
        const QByteArray body = reply->readAll();
        const auto err = reply->error();
        reply->deleteLater();

        if (err == QNetworkReply::NoError) {
            const QJsonArray arr = QJsonDocument::fromJson(body).object().value("artists").toArray();
            if (!arr.isEmpty()) {
                const QJsonObject obj = arr.first().toObject();
                ArtistBioInfo info;
                info.artist = obj.value("strArtist").toString(clean);
                info.summary = obj.value("strBiographyEN").toString().trimmed();
                info.origin = obj.value("strCountry").toString().trimmed();
                info.style = obj.value("strStyle").toString().trimmed();
                const QString thumb = obj.value("strArtistThumb").toString().trimmed();
                const QString fanart = obj.value("strArtistFanart").toString().trimmed();
                if (!info.summary.isEmpty() || !thumb.isEmpty() || !fanart.isEmpty()) {
                    downloadImages(info, thumb, fanart);
                    return;
                }
            }
        }
        fetchWikipediaFallback(clean);
    });
}

void ArtistBioFetcher::fetchWikipediaFallback(const QString& artistName) {
    QString slug = artistName;
    slug.replace(' ', '_');
    const QUrl url(QString("https://en.wikipedia.org/api/rest_v1/page/summary/%1")
                       .arg(QString::fromUtf8(QUrl::toPercentEncoding(slug))));

    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "Honeycomb/1.1.0 (https://github.com/wobblyman2000/honeycomb)");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(10000);

    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, artistName]() {
        const QByteArray body = reply->readAll();
        const auto err = reply->error();
        reply->deleteLater();

        if (err != QNetworkReply::NoError) {
            emit bioFailed(artistName, "Could not fetch artist biography.");
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(body).object();
        const QString extract = obj.value("extract").toString().trimmed();
        if (extract.isEmpty()) {
            emit bioFailed(artistName, "No biography found for this artist.");
            return;
        }

        ArtistBioInfo info;
        info.artist = obj.value("title").toString(artistName);
        info.summary = extract;
        const QString thumb = obj.value("thumbnail").toObject().value("source").toString();
        const QString origImg = obj.value("originalimage").toObject().value("source").toString();
        downloadImages(info, thumb, origImg);
    });
}

void ArtistBioFetcher::downloadImages(ArtistBioInfo info, const QString& thumbUrl, const QString& fanartUrl) {
    const QString key = info.artist.toLower();
    if (thumbUrl.isEmpty() && fanartUrl.isEmpty()) {
        m_cache.insert(key, info);
        emit bioReady(info);
        return;
    }

    const QString primaryUrl = !fanartUrl.isEmpty() ? fanartUrl : thumbUrl;
    QNetworkRequest req{QUrl(primaryUrl)};
    req.setRawHeader("User-Agent", "Honeycomb/1.1.0");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(10000);

    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, info, key]() mutable {
        const QByteArray bytes = reply->readAll();
        const auto err = reply->error();
        reply->deleteLater();
        if (err == QNetworkReply::NoError && !bytes.isEmpty()) {
            QPixmap px;
            if (px.loadFromData(bytes)) {
                info.fanart = px;
                info.photo = px;
            }
        }
        m_cache.insert(key, info);
        emit bioReady(info);
    });
}

} // namespace honeycomb
