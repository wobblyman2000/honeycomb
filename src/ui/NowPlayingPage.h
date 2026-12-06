#pragma once

#include "core/Track.h"
#include "db/Database.h"
#include "ui/ArtCache.h"
#include "ui/LyricsReader.h"
#include "ui/QueueStyleDialog.h"
#include "ui/StarRatingWidget.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVector>
#include <QWidget>

namespace honeycomb {

class NowPlayingPage : public QWidget {
    Q_OBJECT
public:
    explicit NowPlayingPage(Database* db, ArtCache* artCache, QWidget* parent = nullptr);

    void updateNowPlaying(const Track& track);
    void updateQueue(const QVector<Track>& queue, int currentIndex);
    void setQueueStyle(const QueueDisplayConfig& cfg);
    void setLyrics(const LyricsData& lyrics, const QString& statusText = QString());
    void setActiveLyricLine(int lineIndex);
    void setArtistBio(const QString& bioHtml, const QPixmap& artistPhoto);
    void syncRating(int halfStars);
    void setBookletAvailable(bool available, int count = 0);
    void resetLyricsOffset();

signals:
    void playQueueIndexRequested(int index);
    void removeQueueIndexRequested(int index);
    void moveQueueIndexRequested(int fromIndex, int toIndex);
    void shuffleQueueRequested();
    void clearQueueRequested();
    void saveQueueAsPlaylistRequested();
    void customizeQueueRequested();
    void ratingChangedRequested(int newHalfStarRating);
    void playNextTrackRequested(const Track& track);
    void enqueueTrackRequested(const Track& track);
    void lyricsOffsetChangedRequested(int64_t offsetMs);
    void saveLyricsOffsetRequested(int64_t offsetMs);
    void openBookletRequested();
    void openArtistRequested(const QString& artistName);

private:
    void runQuickSearch(const QString& text);
    void adjustLyricsOffset(int64_t deltaMs);
    void rebuildArtistLinks(const QString& artistName);

    Database* m_db = nullptr;
    ArtCache* m_artCache = nullptr;

    QLabel* m_coverLabel = nullptr;
    QLabel* m_logoLabel = nullptr;
    QLabel* m_titleLabel = nullptr;
    QPushButton* m_artistBtn = nullptr;
    QLabel* m_albumLabel = nullptr;
    QLabel* m_techLabel = nullptr;
    StarRatingWidget* m_ratingWidget = nullptr;
    QPushButton* m_bookletBtn = nullptr;
    QWidget* m_linksWidget = nullptr;
    QHBoxLayout* m_linksLayout = nullptr;
    QLabel* m_queueSummaryLabel = nullptr;

    QLineEdit* m_quickSearchEdit = nullptr;
    QListWidget* m_quickResultsList = nullptr;
    QVector<Track> m_quickResults;

    QListWidget* m_queueList = nullptr;
    QueueDisplayConfig m_queueStyle;
    QueueItemDelegate* m_queueDelegate = nullptr;
    QVector<Track> m_lastQueue;

    QListWidget* m_lyricsList = nullptr;
    QLabel* m_lyricsStatus = nullptr;
    QWidget* m_lyricsOffsetBar = nullptr;
    QLabel* m_lyricsOffsetLabel = nullptr;
    int64_t m_lyricsOffsetMs = 0;
    QLabel* m_bioPhotoLabel = nullptr;
    QLabel* m_bioTextLabel = nullptr;

    int m_currentIndex = -1;
    int m_activeLyricLine = -1;
};

} // namespace honeycomb
