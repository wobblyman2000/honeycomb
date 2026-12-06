#pragma once

#include "core/Track.h"
#include "ui/ArtCache.h"

#include <QLabel>
#include <QListWidget>
#include <QSlider>
#include <QSplitter>
#include <QTableWidget>
#include <QVector>
#include <QWidget>

namespace honeycomb {

class AlbumTracksView : public QWidget {
    Q_OBJECT
public:
    explicit AlbumTracksView(ArtCache* artCache, QWidget* parent = nullptr);

    void setData(const QVector<Album>& albums, const QVector<Track>& allTracks);

signals:
    void trackActivated(const QVector<honeycomb::Track>& queue, int startIndex);
    void trackPlayNextRequested(const honeycomb::Track& track);
    void trackQueueRequested(const honeycomb::Track& track);
    void findArtistRequested(const QString& artist);
    void findTrackRequested(const QString& title);
    void albumPlayNextRequested(const honeycomb::Album& album);
    void albumQueueRequested(const honeycomb::Album& album);
    void editAlbumTagsRequested(const honeycomb::Album& album);
    void albumTypeChangeRequested(const honeycomb::Album& album, const QString& albumType);
    void pickLocalCoverArtRequested(const honeycomb::Album& album);
    void searchCoverArtRequested(const honeycomb::Album& album);
    void analyzeReplayGainAlbumRequested(const honeycomb::Album& album);
    void analyzeDynamicRangeAlbumRequested(const honeycomb::Album& album);
    void verifyIntegrityAlbumRequested(const honeycomb::Album& album);
    void copyAlbumToFolderRequested(const honeycomb::Album& album);

private:
    void showTracksForAlbum(int albumRow);
    void updateHeaderArtSize(int px);

    ArtCache* m_artCache = nullptr;
    QSplitter* m_splitter = nullptr;
    QListWidget* m_albumList = nullptr;
    QLabel* m_headerArt = nullptr;
    QLabel* m_headerTitle = nullptr;
    QLabel* m_headerSub = nullptr;
    QSlider* m_coverSlider = nullptr;
    int m_headerArtSize = 160;
    QTableWidget* m_trackTable = nullptr;

    QVector<Album> m_albums;
    QVector<Track> m_allTracks;
    QVector<Track> m_currentAlbumTracks;
    QVector<int> m_rowToTrackIndex;
};

} // namespace honeycomb
