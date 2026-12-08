#pragma once

#include "core/Collection.h"
#include "core/Track.h"

#include <QHash>
#include <QMap>
#include <QMutex>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>
#include <sqlite3.h>

namespace honeycomb {

class Database {
public:
    Database() = default;
    ~Database();

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    bool open(const QString& dbPath);
    void close();

    struct OptimizeResult {
        bool ok = false;
        QString integrity;
        qint64 bytesBefore = 0;
        qint64 bytesAfter = 0;
    };
    OptimizeResult optimizeAndCompact();

    // Library Folders
    QStringList libraryFolders() const;
    bool addLibraryFolder(const QString& path);
    bool removeLibraryFolder(const QString& path);

    // Tracks
    bool upsertTracks(const QVector<Track>& tracks, bool newTracksToInbox = false);
    bool upsertTracksToInbox(const QVector<Track>& tracks);
    bool updateTracksTags(const QVector<Track>& tracks);
    int pruneMissingTracks(const QSet<QString>& seenPaths,
                           const QStringList& configuredFolders,
                           const QStringList& scannedRoots);
    int removeTracksUnderFolder(const QString& folderPath);
    bool removeTracksByPath(const QStringList& paths);
    int trackCount() const;
    int inboxCount() const;
    bool promoteInboxTracks(const QStringList& paths);
    QVector<Track> queryInboxTracks(const QString& searchText = QString()) const;
    void incrementPlayCount(const QString& path);
    void incrementSkipCount(const QString& path);
    void setTrackRating(int64_t trackId, int rating);
    void setTrackLoved(int64_t trackId, bool loved);
    bool setTrackBpm(const QString& path, int bpm);
    bool setAlbumType(const QString& album, const QString& albumArtist, bool isCompilation, const QString& albumType);
    QStringList distinctAlbumTypes() const;
    QStringList distinctValuesForField(FilterField field) const;
    bool updateTrackPath(const QString& oldPath, const QString& newPath);
    bool setCustomTagForPaths(const QStringList& paths, const QString& tagName, const QString& value);
    QHash<QString, QPair<int64_t, int64_t>> loadFileStamps() const;

    // Sorting & Power Search
    static void setIgnoreLeadingArticles(bool ignore);
    static bool ignoreLeadingArticles();
    static RuleGroup parseSearchToRuleGroup(const QString& searchText);

    // Queries
    QVector<Album> queryAlbums(const RuleGroup& rules,
                               const QString& searchText,
                               SortOrder sortOrder) const;

    QVector<Album> queryFoldersAsAlbums(const RuleGroup& rules,
                                        const QString& searchText,
                                        SortOrder sortOrder) const;

    QVector<Track> queryTracksInFolder(const RuleGroup& rules,
                                       const QString& searchText,
                                       const QString& folderPath) const;
    QVector<Track> queryTracksUnderFolder(const QString& folderPath) const;
    QVector<Track> queryTracksByPaths(const QStringList& paths) const;

    QVector<Track> queryTracks(const RuleGroup& rules,
                               const QString& searchText,
                               SortOrder sortOrder,
                               const QString& albumFilter = QString(),
                               const QString& albumArtistFilter = QString(),
                               int limitCount = 0,
                               LimitOrder limitOrder = LimitOrder::Default) const;

    // Collections & Smart Playlists
    QVector<Collection> loadCollections() const;
    bool saveCollection(const Collection& col);
    bool deleteCollection(const QString& id);
    bool updateCollectionOrder(const QStringList& orderedIds);

    // Static Playlists
    struct Playlist {
        QString id;
        QString name;
        int trackCount = 0;
    };
    QVector<Playlist> loadPlaylists() const;
    bool createPlaylist(const QString& id, const QString& name);
    bool renamePlaylist(const QString& id, const QString& newName);
    bool deletePlaylist(const QString& id);
    bool addTracksToPlaylist(const QString& playlistId, const QStringList& trackPaths);
    bool removeTrackFromPlaylist(const QString& playlistId, int position);
    bool movePlaylistTrack(const QString& playlistId, int fromPos, int toPos);
    int deduplicatePlaylist(const QString& playlistId);
    QVector<Track> queryPlaylistTracks(const QString& playlistId, const QString& searchText = QString()) const;

    // Internet Radio & Podcasts
    struct RadioStation {
        QString id;
        QString name;
        QString url;
        QString genre;
    };
    struct PodcastFeed {
        QString id;
        QString title;
        QString url;
    };
    QVector<RadioStation> loadRadioStations() const;
    bool saveRadioStation(const RadioStation& st);
    bool deleteRadioStation(const QString& id);

    QVector<PodcastFeed> loadPodcastFeeds() const;
    bool savePodcastFeed(const PodcastFeed& feed);
    bool deletePodcastFeed(const QString& id);

    // Bookmarks & Resume Positions
    struct Bookmark {
        int64_t id = 0;
        QString trackPath;
        double positionSec = 0.0;
        QString label;
    };
    bool addBookmark(const QString& trackPath, double positionSec, const QString& label);
    QVector<Bookmark> loadBookmarks(const QString& trackPath) const;
    QVector<Bookmark> loadAllBookmarks() const;
    bool deleteBookmark(int64_t bookmarkId);

    void saveResumePosition(const QString& trackPath, double positionSec);
    double loadResumePosition(const QString& trackPath) const;
    QMap<QString, double> loadAllResumePositions() const;

    // Cover Art
    bool setArtHashForPaths(const QStringList& paths, const QString& artHash);

    // Listening History & Statistics
    struct HistoryEntry {
        int64_t playedAt = 0;
        Track track;
    };
    struct StatItem {
        QString name;
        QString sub;
        int playCount = 0;
        int64_t totalMs = 0;
    };
    struct LibraryStats {
        int totalTracks = 0;
        int totalAlbums = 0;
        int totalArtists = 0;
        int64_t totalDurationMs = 0;
        int totalPlays = 0;
        int64_t totalListenMs = 0;
    };
    LibraryStats queryLibraryStats(int64_t sinceEpoch = 0, int64_t untilEpoch = 0) const;
    QVector<HistoryEntry> queryPlayHistory(int limit = 250) const;
    QVector<int> queryPlayHistoryYears() const;
    QVector<StatItem> queryTopArtists(int64_t sinceEpoch = 0, int limit = 25, int64_t untilEpoch = 0) const;
    QVector<StatItem> queryTopAlbums(int64_t sinceEpoch = 0, int limit = 25, int64_t untilEpoch = 0) const;
    QVector<StatItem> queryTopTracks(int64_t sinceEpoch = 0, int limit = 30, int64_t untilEpoch = 0) const;
    QVector<StatItem> queryTopGenres(int64_t sinceEpoch = 0, int limit = 20, int64_t untilEpoch = 0) const;

    // Genre / Artist / Album Artist cleanup & merge
    QVector<QPair<QString, int>> queryDistinctFieldCounts(const QString& columnName) const;
    int mergeFieldValues(const QString& columnName, const QStringList& fromValues,
                         const QString& toValue, QStringList* affectedPathsOut = nullptr);

    // Band Members & Related Artists (bidirectional graph)
    struct ArtistLink {
        QString otherArtist;
        QString relation; // "member" (otherArtist is member of this band), "member_of" (this artist is member of band otherArtist), "related"
        QString role;
    };
    bool addArtistLink(const QString& artistA, const QString& artistB,
                       const QString& relation = QStringLiteral("member"),
                       const QString& role = QString());
    bool removeArtistLink(const QString& artistA, const QString& artistB);
    QVector<ArtistLink> artistLinksFor(const QString& artistName) const;

private:
    bool initSchema();
    void seedDefaultCollections();
    QString buildSearchSql(const QString& searchText, QVariantList& bindValues) const;

    mutable QMutex m_mutex;
    sqlite3* m_db = nullptr;
};

} // namespace honeycomb
