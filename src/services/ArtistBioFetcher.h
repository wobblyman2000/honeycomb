#pragma once

#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPixmap>
#include <QString>

namespace honeycomb {

struct ArtistBioInfo {
    QString artist;
    QString summary;
    QString origin;
    QString style;
    QPixmap photo;
    QPixmap fanart;
};

class ArtistBioFetcher : public QObject {
    Q_OBJECT
public:
    explicit ArtistBioFetcher(QObject* parent = nullptr);

    void fetchArtist(const QString& artistName);

signals:
    void bioReady(const honeycomb::ArtistBioInfo& info);
    void bioFailed(const QString& artistName, const QString& reason);

private:
    void fetchWikipediaFallback(const QString& artistName);
    void downloadImages(ArtistBioInfo info, const QString& thumbUrl, const QString& fanartUrl);

    QNetworkAccessManager* m_nam = nullptr;
    QHash<QString, ArtistBioInfo> m_cache;
};

} // namespace honeycomb
