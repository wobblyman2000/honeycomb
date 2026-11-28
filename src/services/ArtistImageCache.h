#pragma once

#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPixmap>
#include <QQueue>
#include <QSet>
#include <QString>
#include <QStringList>

namespace honeycomb {

class ArtistImageCache : public QObject {
    Q_OBJECT
public:
    explicit ArtistImageCache(const QString& artCacheDir, QObject* parent = nullptr);

    // Extracts primary artist from multi-value or feat. strings ("A; B" -> "A")
    static QString primaryArtistName(const QString& raw);

    // Renders a crisp portrait pixmap (square or circular depending on user preference)
    static QPixmap makeCircularPixmap(const QPixmap& src, int sizePx);
    static void setSquareArtistPictures(bool square);
    static bool squareArtistPictures();

    // Returns cached/local artist picture immediately if available, else null QPixmap
    QPixmap getArtistImage(const QString& artistName, const QString& hintTrackPath = QString());

    // Returns true if an image is already cached on disk for this artist
    bool hasCachedImage(const QString& artistName) const;

    // Requests an async online fetch (Deezer -> TheAudioDB -> Wikipedia) if not cached
    void requestArtistImage(const QString& artistName,
                            const QString& hintTrackPath = QString(),
                            bool forceRefetch = false);

    // Manually set a custom artist picture from a local image file
    bool setCustomArtistImage(const QString& artistName, const QString& imageFilePath);

    // Remove cached artist picture
    void clearArtistImage(const QString& artistName);

    // Queue a batch download for all missing artists in the list
    void fetchBatch(const QStringList& artists);
    void cancelBatch();
    bool isBatchRunning() const { return m_batchTotal > 0 && m_batchDone < m_batchTotal; }

    QString cacheFilePathForArtist(const QString& artistName) const;

signals:
    void artistImageReady(const QString& artistName, const QPixmap& pixmap);
    void artistImageCleared(const QString& artistName);
    void batchProgress(int done, int total, const QString& currentArtist);
    void batchFinished(int fetched, int total);

private:
    struct PendingReq {
        QString artist;
        QString key;
        bool isBatch = false;
    };

    void pumpQueue();
    void fetchFromDeezer(const PendingReq& req);
    void fetchFromAudioDb(const PendingReq& req);
    void fetchFromWikipedia(const PendingReq& req);
    void downloadImageUrl(const PendingReq& req, const QString& imageUrl, int fallbackStage);
    void finishRequest(const PendingReq& req, const QPixmap& px);

    QString m_artistCacheDir;
    QNetworkAccessManager* m_nam = nullptr;
    QHash<QString, QPixmap> m_memCache;
    QSet<QString> m_inFlight;
    QSet<QString> m_failedSession;
    QQueue<PendingReq> m_queue;
    int m_activeRequests = 0;

    int m_batchTotal = 0;
    int m_batchDone = 0;
    int m_batchFetched = 0;
};

} // namespace honeycomb
