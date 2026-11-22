#pragma once

#include "core/Track.h"

#include <QNetworkAccessManager>
#include <QObject>
#include <QString>

namespace honeycomb {

class LyricsFetcher : public QObject {
    Q_OBJECT
public:
    explicit LyricsFetcher(QObject* parent = nullptr);

    void fetchForTrack(const Track& track);

signals:
    void lyricsFetched(const QString& trackPath, bool synced, const QString& savedPath);
    void lyricsNotFound(const QString& trackPath, const QString& message);

private:
    void fallbackSearch(const Track& track);
    void saveAndNotify(const Track& track, const QString& syncedLyrics, const QString& plainLyrics);

    QNetworkAccessManager* m_nam = nullptr;
};

} // namespace honeycomb
