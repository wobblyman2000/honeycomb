#include "Database.h"
#include "core/CustomTagsManager.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>

namespace honeycomb {

namespace {

void bindVariantList(sqlite3_stmt* stmt, const QVariantList& values) {
    for (int i = 0; i < values.size(); ++i) {
        const int idx = i + 1;
        const QVariant& v = values[i];
        if (v.typeId() == QMetaType::LongLong || v.typeId() == QMetaType::Int) {
            sqlite3_bind_int64(stmt, idx, v.toLongLong());
        } else {
            const QByteArray utf8 = v.toString().toUtf8();
            sqlite3_bind_text(stmt, idx, utf8.constData(), utf8.size(), SQLITE_TRANSIENT);
        }
    }
}

QString colText(sqlite3_stmt* stmt, int col) {
    const unsigned char* txt = sqlite3_column_text(stmt, col);
    return txt ? QString::fromUtf8(reinterpret_cast<const char*>(txt)) : QString();
}

QString albumTypeRankExpr(const QString& typeCol, const QString& compCol) {
    const QString primary = QString(
        "TRIM(CASE WHEN INSTR(COALESCE(NULLIF(%1, ''), CASE WHEN %2 = 1 THEN 'compilation' ELSE 'studio' END), ';') > 0 "
        "THEN SUBSTR(COALESCE(NULLIF(%1, ''), CASE WHEN %2 = 1 THEN 'compilation' ELSE 'studio' END), 1, "
        "            INSTR(COALESCE(NULLIF(%1, ''), CASE WHEN %2 = 1 THEN 'compilation' ELSE 'studio' END), ';') - 1) "
        "ELSE COALESCE(NULLIF(%1, ''), CASE WHEN %2 = 1 THEN 'compilation' ELSE 'studio' END) END)"
    ).arg(typeCol, compCol);
    return QString(
        "CASE LOWER(%1) "
        "WHEN 'studio' THEN 1 "
        "WHEN 'album' THEN 1 "
        "WHEN 'live' THEN 2 "
        "WHEN 'live album' THEN 2 "
        "WHEN 'ep' THEN 3 "
        "WHEN 'single' THEN 4 "
        "WHEN 'compilation' THEN 5 "
        "WHEN 'box set' THEN 6 "
        "WHEN 'greatest hits' THEN 7 "
        "WHEN 'singles chart' THEN 8 "
        "WHEN 'soundtrack' THEN 9 "
        "WHEN 'remix' THEN 10 "
        "WHEN 'mixtape' THEN 11 "
        "WHEN 'dj-mix' THEN 12 "
        "WHEN 'bootleg' THEN 13 "
        "WHEN 'demo' THEN 14 "
        "WHEN 'broadcast' THEN 15 "
        "WHEN 'spoken word' THEN 16 "
        "WHEN 'audiobook' THEN 17 "
        "ELSE 18 END"
    ).arg(primary);
}

bool g_ignoreLeadingArticles = true;

QString sortKeyExpr(const QString& colExpr) {
    if (!g_ignoreLeadingArticles) {
        return QString("LOWER(%1)").arg(colExpr);
    }
    return QString(
        "CASE "
        "WHEN LOWER(%1) LIKE 'the %%' THEN SUBSTR(LOWER(%1), 5) "
        "WHEN LOWER(%1) LIKE 'an %%' THEN SUBSTR(LOWER(%1), 4) "
        "WHEN LOWER(%1) LIKE 'a %%' THEN SUBSTR(LOWER(%1), 3) "
        "ELSE LOWER(%1) END"
    ).arg(colExpr);
}

QString orderByForAlbums(SortOrder order) {
    const QString artExpr = sortKeyExpr("COALESCE(NULLIF(album_artist, ''), artist)");
    const QString albExpr = sortKeyExpr("album");
    switch (order) {
    case SortOrder::AlbumArtistYear:
        return QString("ORDER BY %1, year ASC, %2").arg(artExpr, albExpr);
    case SortOrder::AlbumTitle:
        return QString("ORDER BY %1, %2").arg(albExpr, artExpr);
    case SortOrder::YearDesc:
        return QString("ORDER BY year DESC, %1").arg(albExpr);
    case SortOrder::RecentlyAdded:
        return QString("ORDER BY MAX(date_added) DESC, %1").arg(albExpr);
    case SortOrder::TrackTitle:
        return QString("ORDER BY %1").arg(albExpr);
    case SortOrder::AlbumArtistTypeYear:
        return QString("ORDER BY %1, %2, LOWER(MAX(album_type)), year ASC, %3")
            .arg(artExpr, albumTypeRankExpr("MAX(album_type)", "MAX(is_compilation)"), albExpr);
    case SortOrder::AlbumTypeYear:
        return QString("ORDER BY %1, LOWER(MAX(album_type)), %2, year ASC, %3")
            .arg(albumTypeRankExpr("MAX(album_type)", "MAX(is_compilation)"), artExpr, albExpr);
    case SortOrder::RecentlyPlayed:
        return QString("ORDER BY MAX(last_played) DESC, %1").arg(albExpr);
    }
    return QString("ORDER BY %1").arg(albExpr);
}

QString orderByForTracks(SortOrder order) {
    const QString artExpr = sortKeyExpr("COALESCE(NULLIF(album_artist, ''), artist)");
    const QString albExpr = sortKeyExpr("album");
    const QString titleExpr = sortKeyExpr("title");
    switch (order) {
    case SortOrder::AlbumArtistYear:
        return QString("ORDER BY %1, year ASC, %2, disc_number ASC, track_number ASC, %3").arg(artExpr, albExpr, titleExpr);
    case SortOrder::AlbumTitle:
        return QString("ORDER BY %1, disc_number ASC, track_number ASC, %2").arg(albExpr, titleExpr);
    case SortOrder::YearDesc:
        return QString("ORDER BY year DESC, %1, disc_number ASC, track_number ASC").arg(albExpr);
    case SortOrder::RecentlyAdded:
        return QString("ORDER BY date_added DESC, %1, disc_number ASC, track_number ASC").arg(albExpr);
    case SortOrder::TrackTitle:
        return QString("ORDER BY %1").arg(titleExpr);
    case SortOrder::AlbumArtistTypeYear:
        return QString("ORDER BY %1, %2, LOWER(album_type), year ASC, %3, disc_number ASC, track_number ASC, %4")
            .arg(artExpr, albumTypeRankExpr("album_type", "is_compilation"), albExpr, titleExpr);
    case SortOrder::AlbumTypeYear:
        return QString("ORDER BY %1, LOWER(album_type), %2, year ASC, %3, disc_number ASC, track_number ASC, %4")
            .arg(albumTypeRankExpr("album_type", "is_compilation"), artExpr, albExpr, titleExpr);
    case SortOrder::RecentlyPlayed:
        return QString("ORDER BY last_played DESC, %1, disc_number ASC, track_number ASC").arg(albExpr);
    }
    return QString("ORDER BY %1, disc_number ASC, track_number ASC").arg(albExpr);
}

} // namespace

void Database::setIgnoreLeadingArticles(bool ignore) {
    g_ignoreLeadingArticles = ignore;
}

bool Database::ignoreLeadingArticles() {
    return g_ignoreLeadingArticles;
}

Database::~Database() {
    close();
}

bool Database::open(const QString& dbPath) {
    QMutexLocker lock(&m_mutex);
    if (m_db) sqlite3_close(m_db);

    if (m_db) {
        sqlite3_close(m_db);
        m_db = nullptr;
    }
    const QByteArray pathUtf8 = dbPath.toUtf8();
    if (sqlite3_open(pathUtf8.constData(), &m_db) != SQLITE_OK) {
        qWarning() << "Failed to open SQLite DB:" << sqlite3_errmsg(m_db);
        return false;
    }

    sqlite3_exec(m_db, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
    sqlite3_exec(m_db, "PRAGMA synchronous=NORMAL;", nullptr, nullptr, nullptr);

    if (!initSchema()) return false;
    seedDefaultCollections();
    return true;
}

void Database::close() {
    QMutexLocker lock(&m_mutex);
    if (m_db) {
        sqlite3_close(m_db);
        m_db = nullptr;
    }
}

bool Database::initSchema() {
    const char* sql = R"SQL(
        CREATE TABLE IF NOT EXISTS tracks (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            path TEXT UNIQUE NOT NULL,
            title TEXT NOT NULL DEFAULT '',
            artist TEXT NOT NULL DEFAULT '',
            album_artist TEXT NOT NULL DEFAULT '',
            album TEXT NOT NULL DEFAULT '',
            genre TEXT NOT NULL DEFAULT '',
            year INTEGER NOT NULL DEFAULT 0,
            track_number INTEGER NOT NULL DEFAULT 0,
            disc_number INTEGER NOT NULL DEFAULT 1,
            duration_ms INTEGER NOT NULL DEFAULT 0,
            bitrate INTEGER NOT NULL DEFAULT 0,
            sample_rate INTEGER NOT NULL DEFAULT 0,
            format TEXT NOT NULL DEFAULT '',
            rating INTEGER NOT NULL DEFAULT 0,
            play_count INTEGER NOT NULL DEFAULT 0,
            date_added INTEGER NOT NULL DEFAULT 0,
            last_played INTEGER NOT NULL DEFAULT 0,
            is_compilation INTEGER NOT NULL DEFAULT 0,
            album_type TEXT NOT NULL DEFAULT '',
            art_hash TEXT NOT NULL DEFAULT ''
        );

        CREATE INDEX IF NOT EXISTS idx_tracks_album ON tracks(album, album_artist);
        CREATE INDEX IF NOT EXISTS idx_tracks_genre ON tracks(genre);
        CREATE INDEX IF NOT EXISTS idx_tracks_year ON tracks(year);

        CREATE TABLE IF NOT EXISTS folders (
            path TEXT UNIQUE NOT NULL
        );

        CREATE TABLE IF NOT EXISTS collections (
            id TEXT PRIMARY KEY,
            sort_index INTEGER NOT NULL DEFAULT 0,
            json_data TEXT NOT NULL
        );

        CREATE TABLE IF NOT EXISTS playlists (
            id TEXT PRIMARY KEY,
            name TEXT NOT NULL,
            sort_index INTEGER NOT NULL DEFAULT 0
        );

        CREATE TABLE IF NOT EXISTS playlist_tracks (
            playlist_id TEXT NOT NULL,
            position INTEGER NOT NULL,
            track_path TEXT NOT NULL,
            PRIMARY KEY (playlist_id, position)
        );

        CREATE TABLE IF NOT EXISTS radio_stations (
            id TEXT PRIMARY KEY,
            name TEXT NOT NULL,
            url TEXT NOT NULL,
            genre TEXT
        );

        CREATE TABLE IF NOT EXISTS podcast_feeds (
            id TEXT PRIMARY KEY,
            title TEXT NOT NULL,
            url TEXT NOT NULL
        );

        CREATE TABLE IF NOT EXISTS bookmarks (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            track_path TEXT NOT NULL,
            position_sec REAL NOT NULL,
            label TEXT NOT NULL
        );

        CREATE TABLE IF NOT EXISTS resume_positions (
            track_path TEXT PRIMARY KEY,
            position_sec REAL NOT NULL
        );

        CREATE TABLE IF NOT EXISTS play_history (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            track_path TEXT NOT NULL,
            played_at INTEGER NOT NULL,
            duration_ms INTEGER NOT NULL DEFAULT 0
        );
        CREATE INDEX IF NOT EXISTS idx_play_history_time ON play_history(played_at);

        CREATE TABLE IF NOT EXISTS artist_links (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            artist_a TEXT NOT NULL,
            artist_b TEXT NOT NULL,
            relation TEXT NOT NULL DEFAULT 'member',
            role TEXT NOT NULL DEFAULT '',
            UNIQUE(artist_a, artist_b, relation)
        );
        CREATE INDEX IF NOT EXISTS idx_artist_links_a ON artist_links(LOWER(artist_a));
        CREATE INDEX IF NOT EXISTS idx_artist_links_b ON artist_links(LOWER(artist_b));
    )SQL";

    char* err = nullptr;
    if (sqlite3_exec(m_db, sql, nullptr, nullptr, &err) != SQLITE_OK) {
        qWarning() << "Schema init error:" << (err ? err : "unknown");
        sqlite3_free(err);
        return false;
    }

    // Migrate existing databases that lack album_type, is_inbox, mood, custom_tags, or bpm
    bool hasAlbumType = false;
    bool hasIsInbox = false;
    bool hasMood = false;
    bool hasCustomTags = false;
    bool hasBpm = false;
    bool hasFileMtime = false;
    bool hasFileSize = false;
    bool hasSkipCount = false;
    bool hasIsLoved = false;
    bool hasDiscSubtitle = false;
    bool hasComposer = false;
    bool hasGrouping = false;
    bool hasComment = false;
    bool hasPublisher = false;
    bool hasStartTimeSec = false;
    bool hasStopTimeSec = false;
    sqlite3_stmt* pragmaStmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "PRAGMA table_info(tracks)", -1, &pragmaStmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(pragmaStmt) == SQLITE_ROW) {
            const QString col = colText(pragmaStmt, 1);
            if (col == "album_type") hasAlbumType = true;
            else if (col == "is_inbox") hasIsInbox = true;
            else if (col == "mood") hasMood = true;
            else if (col == "custom_tags") hasCustomTags = true;
            else if (col == "bpm") hasBpm = true;
            else if (col == "file_mtime") hasFileMtime = true;
            else if (col == "file_size") hasFileSize = true;
            else if (col == "skip_count") hasSkipCount = true;
            else if (col == "is_loved") hasIsLoved = true;
            else if (col == "disc_subtitle") hasDiscSubtitle = true;
            else if (col == "composer") hasComposer = true;
            else if (col == "grouping") hasGrouping = true;
            else if (col == "comment") hasComment = true;
            else if (col == "publisher") hasPublisher = true;
            else if (col == "start_time_sec") hasStartTimeSec = true;
            else if (col == "stop_time_sec") hasStopTimeSec = true;
        }
        sqlite3_finalize(pragmaStmt);
    }
    if (!hasAlbumType) {
        sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN album_type TEXT NOT NULL DEFAULT '';", nullptr, nullptr, nullptr);
    }
    if (!hasIsInbox) {
        sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN is_inbox INTEGER NOT NULL DEFAULT 0;", nullptr, nullptr, nullptr);
    }
    if (!hasMood) {
        sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN mood TEXT NOT NULL DEFAULT '';", nullptr, nullptr, nullptr);
    }
    if (!hasCustomTags) {
        sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN custom_tags TEXT NOT NULL DEFAULT '';", nullptr, nullptr, nullptr);
    }
    if (!hasBpm) {
        sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN bpm INTEGER NOT NULL DEFAULT 0;", nullptr, nullptr, nullptr);
    }
    if (!hasFileMtime) {
        sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN file_mtime INTEGER NOT NULL DEFAULT 0;", nullptr, nullptr, nullptr);
    }
    if (!hasFileSize) {
        sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN file_size INTEGER NOT NULL DEFAULT 0;", nullptr, nullptr, nullptr);
    }
    if (!hasSkipCount) {
        sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN skip_count INTEGER NOT NULL DEFAULT 0;", nullptr, nullptr, nullptr);
    }
    if (!hasIsLoved) {
        sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN is_loved INTEGER NOT NULL DEFAULT 0;", nullptr, nullptr, nullptr);
    }
    if (!hasDiscSubtitle) {
        sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN disc_subtitle TEXT NOT NULL DEFAULT '';", nullptr, nullptr, nullptr);
    }
    if (!hasComposer) {
        sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN composer TEXT NOT NULL DEFAULT '';", nullptr, nullptr, nullptr);
    }
    if (!hasGrouping) {
        sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN grouping TEXT NOT NULL DEFAULT '';", nullptr, nullptr, nullptr);
    }
    if (!hasComment) {
        sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN comment TEXT NOT NULL DEFAULT '';", nullptr, nullptr, nullptr);
    }
    if (!hasPublisher) {
        sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN publisher TEXT NOT NULL DEFAULT '';", nullptr, nullptr, nullptr);
    }
    if (!hasStartTimeSec) {
        sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN start_time_sec REAL NOT NULL DEFAULT 0;", nullptr, nullptr, nullptr);
    }
    if (!hasStopTimeSec) {
        sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN stop_time_sec REAL NOT NULL DEFAULT 0;", nullptr, nullptr, nullptr);
    }

    // One-time upgrade of 0..5 star ratings to 0..10 half-star units
    int userVer = 0;
    sqlite3_stmt* verStmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "PRAGMA user_version;", -1, &verStmt, nullptr) == SQLITE_OK) {
        if (sqlite3_step(verStmt) == SQLITE_ROW) userVer = sqlite3_column_int(verStmt, 0);
        sqlite3_finalize(verStmt);
    }
    if (userVer < 2) {
        sqlite3_exec(m_db, "UPDATE tracks SET rating = rating * 2 WHERE rating BETWEEN 1 AND 5;", nullptr, nullptr, nullptr);
        sqlite3_exec(m_db, "PRAGMA user_version = 2;", nullptr, nullptr, nullptr);
    }

    sqlite3_exec(m_db, "CREATE INDEX IF NOT EXISTS idx_tracks_album_type ON tracks(album_type);", nullptr, nullptr, nullptr);
    sqlite3_exec(m_db, "CREATE INDEX IF NOT EXISTS idx_tracks_is_inbox ON tracks(is_inbox);", nullptr, nullptr, nullptr);

    return true;
}

void Database::seedDefaultCollections() {
    auto insertCol = [&](int idx, const Collection& col) {
        const QByteArray json = QJsonDocument(col.toJson()).toJson(QJsonDocument::Compact);
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, "INSERT OR IGNORE INTO collections (id, sort_index, json_data) VALUES (?, ?, ?)", -1, &stmt, nullptr) == SQLITE_OK) {
            const QByteArray idUtf8 = col.id.toUtf8();
            sqlite3_bind_text(stmt, 1, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
            sqlite3_bind_int(stmt, 2, idx);
            sqlite3_bind_text(stmt, 3, json.constData(), json.size(), SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
    };

    sqlite3_stmt* checkStmt = nullptr;
    int count = 0;
    if (sqlite3_prepare_v2(m_db, "SELECT COUNT(*) FROM collections", -1, &checkStmt, nullptr) == SQLITE_OK) {
        if (sqlite3_step(checkStmt) == SQLITE_ROW) {
            count = sqlite3_column_int(checkStmt, 0);
        }
        sqlite3_finalize(checkStmt);
    }

    if (count == 0) {
        Collection allMusic;
        allMusic.id = "sys_all_music";
        allMusic.name = "All Music";
        allMusic.isSystem = true;
        allMusic.viewMode = ViewMode::AlbumCovers;
        allMusic.artworkSize = 200;
        insertCol(0, allMusic);

        Collection variousArtists;
        variousArtists.id = "sys_various_artists";
        variousArtists.name = "Various Artists";
        variousArtists.isSystem = true;
        variousArtists.viewMode = ViewMode::AlbumCovers;
        variousArtists.rules.conditions.append({FilterField::IsCompilation, FilterOp::IsTrue, ""});
        insertCol(1, variousArtists);

        Collection recent;
        recent.id = "sys_recent";
        recent.name = "Recently Added";
        recent.isSystem = true;
        recent.viewMode = ViewMode::AlbumCovers;
        recent.sortOrder = SortOrder::RecentlyAdded;
        recent.rules.conditions.append({FilterField::DateAddedDaysAgo, FilterOp::LessOrEqual, "30"});
        insertCol(2, recent);
    }

    Collection recentlyPlayed;
    recentlyPlayed.id = "sys_recently_played";
    recentlyPlayed.name = "Recently Played";
    recentlyPlayed.isSystem = true;
    recentlyPlayed.viewMode = ViewMode::TracksTable;
    recentlyPlayed.sortOrder = SortOrder::RecentlyPlayed;
    recentlyPlayed.rules.conditions.append({FilterField::PlayCount, FilterOp::GreaterThan, "0"});
    insertCol(3, recentlyPlayed);
}

QStringList Database::libraryFolders() const {
    QMutexLocker lock(&m_mutex);
    QStringList out;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT path FROM folders ORDER BY path", -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            out.append(colText(stmt, 0));
        }
        sqlite3_finalize(stmt);
    }
    return out;
}

bool Database::addLibraryFolder(const QString& path) {
    QMutexLocker lock(&m_mutex);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "INSERT OR IGNORE INTO folders (path) VALUES (?)", -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    const QByteArray p = path.toUtf8();
    sqlite3_bind_text(stmt, 1, p.constData(), p.size(), SQLITE_TRANSIENT);
    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool Database::removeLibraryFolder(const QString& path) {
    QMutexLocker lock(&m_mutex);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "DELETE FROM folders WHERE path = ?", -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    const QByteArray p = path.toUtf8();
    sqlite3_bind_text(stmt, 1, p.constData(), p.size(), SQLITE_TRANSIENT);
    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool Database::upsertTracks(const QVector<Track>& tracks, bool newTracksToInbox) {
    if (tracks.isEmpty()) return true;
    QMutexLocker lock(&m_mutex);

    sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);
    const char* sql = R"SQL(
        INSERT INTO tracks (
            path, title, artist, album_artist, album, genre, year,
            track_number, disc_number, duration_ms, bitrate, sample_rate,
            format, date_added, is_compilation, album_type, art_hash, is_inbox, bpm,
            file_mtime, file_size, disc_subtitle, composer, grouping, comment, publisher
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(path) DO UPDATE SET
            title = excluded.title,
            artist = excluded.artist,
            album_artist = excluded.album_artist,
            album = excluded.album,
            genre = excluded.genre,
            year = excluded.year,
            track_number = excluded.track_number,
            disc_number = excluded.disc_number,
            duration_ms = excluded.duration_ms,
            bitrate = excluded.bitrate,
            sample_rate = excluded.sample_rate,
            format = excluded.format,
            is_compilation = excluded.is_compilation,
            album_type = CASE WHEN excluded.album_type != '' THEN excluded.album_type ELSE tracks.album_type END,
            art_hash = CASE WHEN excluded.art_hash != '' THEN excluded.art_hash ELSE tracks.art_hash END,
            bpm = CASE WHEN excluded.bpm > 0 THEN excluded.bpm ELSE tracks.bpm END,
            file_mtime = CASE WHEN excluded.file_mtime > 0 THEN excluded.file_mtime ELSE tracks.file_mtime END,
            file_size = CASE WHEN excluded.file_size > 0 THEN excluded.file_size ELSE tracks.file_size END,
            disc_subtitle = CASE WHEN excluded.disc_subtitle != '' THEN excluded.disc_subtitle ELSE tracks.disc_subtitle END,
            composer = CASE WHEN excluded.composer != '' THEN excluded.composer ELSE tracks.composer END,
            grouping = CASE WHEN excluded.grouping != '' THEN excluded.grouping ELSE tracks.grouping END,
            comment = CASE WHEN excluded.comment != '' THEN excluded.comment ELSE tracks.comment END,
            publisher = CASE WHEN excluded.publisher != '' THEN excluded.publisher ELSE tracks.publisher END;
    )SQL";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        sqlite3_exec(m_db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return false;
    }

    const int64_t now = QDateTime::currentSecsSinceEpoch();
    const int inboxFlag = newTracksToInbox ? 1 : 0;
    for (const auto& t : tracks) {
        sqlite3_reset(stmt);
        sqlite3_clear_bindings(stmt);

        auto bindStr = [&](int idx, const QString& s) {
            const QByteArray utf8 = s.toUtf8();
            sqlite3_bind_text(stmt, idx, utf8.constData(), utf8.size(), SQLITE_TRANSIENT);
        };

        bindStr(1, t.path);
        bindStr(2, t.title);
        bindStr(3, t.artist);
        bindStr(4, t.albumArtist);
        bindStr(5, t.album);
        bindStr(6, t.genre);
        sqlite3_bind_int(stmt, 7, t.year);
        sqlite3_bind_int(stmt, 8, t.trackNumber);
        sqlite3_bind_int(stmt, 9, t.discNumber);
        sqlite3_bind_int64(stmt, 10, t.durationMs);
        sqlite3_bind_int(stmt, 11, t.bitrate);
        sqlite3_bind_int(stmt, 12, t.sampleRate);
        bindStr(13, t.format);
        sqlite3_bind_int64(stmt, 14, t.dateAdded > 0 ? t.dateAdded : now);
        sqlite3_bind_int(stmt, 15, t.isCompilation ? 1 : 0);
        bindStr(16, t.albumType);
        bindStr(17, t.artHash);
        sqlite3_bind_int(stmt, 18, inboxFlag);
        sqlite3_bind_int(stmt, 19, t.bpm);
        sqlite3_bind_int64(stmt, 20, t.fileMtime);
        sqlite3_bind_int64(stmt, 21, t.fileSize);
        bindStr(22, t.discSubtitle);
        bindStr(23, t.composer);
        bindStr(24, t.grouping);
        bindStr(25, t.comment);
        bindStr(26, t.publisher);

        sqlite3_step(stmt);
    }

    sqlite3_finalize(stmt);
    sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
    return true;
}

QHash<QString, QPair<int64_t, int64_t>> Database::loadFileStamps() const {
    QMutexLocker lock(&m_mutex);
    QHash<QString, QPair<int64_t, int64_t>> stamps;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT path, file_mtime, file_size FROM tracks WHERE file_mtime > 0", -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            stamps.insert(colText(stmt, 0), {sqlite3_column_int64(stmt, 1), sqlite3_column_int64(stmt, 2)});
        }
        sqlite3_finalize(stmt);
    }
    return stamps;
}

bool Database::updateTracksTags(const QVector<Track>& tracks) {
    if (tracks.isEmpty()) return true;
    QMutexLocker lock(&m_mutex);

    sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);
    const char* sql = R"SQL(
        UPDATE tracks SET
            title = ?,
            artist = ?,
            album_artist = ?,
            album = ?,
            genre = ?,
            year = ?,
            track_number = ?,
            disc_number = ?,
            disc_subtitle = ?,
            is_compilation = ?,
            album_type = ?,
            art_hash = ?,
            mood = ?,
            bpm = ?,
            composer = ?,
            grouping = ?,
            comment = ?,
            publisher = ?,
            start_time_sec = ?,
            stop_time_sec = ?
        WHERE id = ?;
    )SQL";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        sqlite3_exec(m_db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return false;
    }

    for (const auto& t : tracks) {
        sqlite3_reset(stmt);
        sqlite3_clear_bindings(stmt);

        auto bindStr = [&](int idx, const QString& s) {
            const QByteArray utf8 = s.toUtf8();
            sqlite3_bind_text(stmt, idx, utf8.constData(), utf8.size(), SQLITE_TRANSIENT);
        };

        bindStr(1, t.title);
        bindStr(2, t.artist);
        bindStr(3, t.albumArtist);
        bindStr(4, t.album);
        bindStr(5, t.genre);
        sqlite3_bind_int(stmt, 6, t.year);
        sqlite3_bind_int(stmt, 7, t.trackNumber);
        sqlite3_bind_int(stmt, 8, t.discNumber);
        bindStr(9, t.discSubtitle);
        sqlite3_bind_int(stmt, 10, t.isCompilation ? 1 : 0);
        bindStr(11, t.albumType);
        bindStr(12, t.artHash);
        bindStr(13, t.mood);
        sqlite3_bind_int(stmt, 14, t.bpm);
        bindStr(15, t.composer);
        bindStr(16, t.grouping);
        bindStr(17, t.comment);
        bindStr(18, t.publisher);
        sqlite3_bind_double(stmt, 19, t.startTimeSec);
        sqlite3_bind_double(stmt, 20, t.stopTimeSec);
        sqlite3_bind_int64(stmt, 21, t.id);

        sqlite3_step(stmt);
    }

    sqlite3_finalize(stmt);
    sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
    return true;
}

int Database::pruneMissingTracks(const QSet<QString>& seenPaths,
                                 const QStringList& configuredFolders,
                                 const QStringList& scannedRoots) {
    QMutexLocker lock(&m_mutex);

    QSet<QString> scannedClean;
    for (const QString& root : scannedRoots) {
        scannedClean.insert(QDir::cleanPath(root));
    }

    QStringList unmountedFolders;
    for (const QString& folder : configuredFolders) {
        const QString clean = QDir::cleanPath(folder);
        if (!scannedClean.contains(clean)) {
            unmountedFolders.append(clean);
        }
    }

    auto isUnderUnmounted = [&](const QString& trackPath) -> bool {
        for (const QString& folder : unmountedFolders) {
            if (folder == "/" || trackPath == folder || trackPath.startsWith(folder + '/')) {
                return true;
            }
        }
        return false;
    };

    auto diskPathForTrack = [](QString p) -> QString {
        if (p.startsWith("cue://")) p = p.mid(6);
        const int hashIdx = p.indexOf('#');
        if (hashIdx > 0) p = p.left(hashIdx);
        return p;
    };

    QVector<int64_t> toDelete;
    sqlite3_stmt* selectStmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT id, path, is_inbox FROM tracks", -1, &selectStmt, nullptr) != SQLITE_OK) {
        return 0;
    }
    while (sqlite3_step(selectStmt) == SQLITE_ROW) {
        const int64_t id = sqlite3_column_int64(selectStmt, 0);
        const QString path = colText(selectStmt, 1);
        const bool isInbox = (sqlite3_column_int(selectStmt, 2) != 0);
        const QString diskPath = diskPathForTrack(path);

        if (isUnderUnmounted(diskPath)) continue;

        if (isInbox) {
            // Preserve valid Inbox tracks (even in external download folders),
            // but prune any Inbox track whose file was deleted from disk.
            if (!diskPath.isEmpty() && !QFileInfo::exists(diskPath)) {
                toDelete.append(id);
            }
        } else {
            if (!seenPaths.contains(path)) {
                toDelete.append(id);
            }
        }
    }
    sqlite3_finalize(selectStmt);

    if (toDelete.isEmpty()) return 0;

    sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);
    sqlite3_stmt* delStmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "DELETE FROM tracks WHERE id = ?", -1, &delStmt, nullptr) != SQLITE_OK) {
        sqlite3_exec(m_db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return 0;
    }

    int deletedCount = 0;
    for (int64_t id : toDelete) {
        sqlite3_reset(delStmt);
        sqlite3_bind_int64(delStmt, 1, id);
        if (sqlite3_step(delStmt) == SQLITE_DONE) {
            ++deletedCount;
        }
    }

    sqlite3_finalize(delStmt);
    sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
    return deletedCount;
}

int Database::trackCount() const {
    QMutexLocker lock(&m_mutex);
    sqlite3_stmt* stmt = nullptr;
    int count = 0;
    if (sqlite3_prepare_v2(m_db, "SELECT COUNT(*) FROM tracks WHERE is_inbox = 0", -1, &stmt, nullptr) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) count = sqlite3_column_int(stmt, 0);
        sqlite3_finalize(stmt);
    }
    return count;
}

void Database::incrementPlayCount(const QString& path) {
    QMutexLocker lock(&m_mutex);
    const int64_t now = QDateTime::currentSecsSinceEpoch();
    const QByteArray p = path.toUtf8();

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "UPDATE tracks SET play_count = play_count + 1, last_played = ? WHERE path = ?", -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_int64(stmt, 1, now);
        sqlite3_bind_text(stmt, 2, p.constData(), p.size(), SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }

    int64_t durMs = 0;
    if (sqlite3_prepare_v2(m_db, "SELECT duration_ms FROM tracks WHERE path = ?", -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, p.constData(), p.size(), SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            durMs = sqlite3_column_int64(stmt, 0);
        }
        sqlite3_finalize(stmt);
    }

    if (sqlite3_prepare_v2(m_db, "INSERT INTO play_history (track_path, played_at, duration_ms) VALUES (?, ?, ?)", -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, p.constData(), p.size(), SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 2, now);
        sqlite3_bind_int64(stmt, 3, durMs);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}

void Database::incrementSkipCount(const QString& path) {
    QMutexLocker lock(&m_mutex);
    const QByteArray p = path.toUtf8();
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "UPDATE tracks SET skip_count = skip_count + 1 WHERE path = ?", -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, p.constData(), p.size(), SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}

void Database::setTrackRating(int64_t trackId, int rating) {
    QMutexLocker lock(&m_mutex);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "UPDATE tracks SET rating = ? WHERE id = ?", -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, qBound(0, rating, 10));
        sqlite3_bind_int64(stmt, 2, trackId);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}

void Database::setTrackLoved(int64_t trackId, bool loved) {
    QMutexLocker lock(&m_mutex);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "UPDATE tracks SET is_loved = ? WHERE id = ?", -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, loved ? 1 : 0);
        sqlite3_bind_int64(stmt, 2, trackId);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}

bool Database::setTrackBpm(const QString& path, int bpm) {
    QMutexLocker lock(&m_mutex);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "UPDATE tracks SET bpm = ? WHERE path = ?", -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_int(stmt, 1, qBound(0, bpm, 400));
    const QByteArray p = path.toUtf8();
    sqlite3_bind_text(stmt, 2, p.constData(), p.size(), SQLITE_TRANSIENT);
    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool Database::setAlbumType(const QString& album,
                            const QString& albumArtist,
                            bool isCompilation,
                            const QString& albumType) {
    QMutexLocker lock(&m_mutex);
    QString sql = "UPDATE tracks SET album_type = ? WHERE LOWER(COALESCE(NULLIF(album, ''), 'Unknown Album')) = LOWER(?)";
    if (isCompilation || albumArtist.compare("Various Artists", Qt::CaseInsensitive) == 0) {
        sql += " AND (is_compilation = 1 OR LOWER(album_artist) = 'various artists')";
    } else {
        sql += " AND LOWER(COALESCE(NULLIF(album_artist, ''), NULLIF(artist, ''), 'Unknown Artist')) = LOWER(?)";
    }

    sqlite3_stmt* stmt = nullptr;
    const QByteArray sqlUtf8 = sql.toUtf8();
    if (sqlite3_prepare_v2(m_db, sqlUtf8.constData(), sqlUtf8.size(), &stmt, nullptr) != SQLITE_OK) {
        return false;
    }

    const QByteArray typeUtf8 = albumType.trimmed().toUtf8();
    const QByteArray albUtf8 = album.toUtf8();
    sqlite3_bind_text(stmt, 1, typeUtf8.constData(), typeUtf8.size(), SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, albUtf8.constData(), albUtf8.size(), SQLITE_TRANSIENT);
    if (!isCompilation && albumArtist.compare("Various Artists", Qt::CaseInsensitive) != 0) {
        const QByteArray artUtf8 = albumArtist.toUtf8();
        sqlite3_bind_text(stmt, 3, artUtf8.constData(), artUtf8.size(), SQLITE_TRANSIENT);
    }

    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

QStringList Database::distinctAlbumTypes() const {
    QMutexLocker lock(&m_mutex);
    QStringList out;
    QSet<QString> seenLower;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT DISTINCT album_type FROM tracks WHERE album_type != ''", -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const QString raw = colText(stmt, 0);
            for (const QString& part : raw.split(';', Qt::SkipEmptyParts)) {
                const QString clean = part.trimmed();
                const QString low = clean.toLower();
                if (!clean.isEmpty() && !seenLower.contains(low)) {
                    seenLower.insert(low);
                    out.append(clean);
                }
            }
        }
        sqlite3_finalize(stmt);
    }
    std::sort(out.begin(), out.end(), [](const QString& a, const QString& b) {
        return a.compare(b, Qt::CaseInsensitive) < 0;
    });
    return out;
}

QStringList Database::distinctValuesForField(FilterField field) const {
    QMutexLocker lock(&m_mutex);
    QStringList out;

    if (field == FilterField::Path) {
        QSet<QString> folders;
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, "SELECT path FROM tracks WHERE is_inbox = 0", -1, &stmt, nullptr) == SQLITE_OK) {
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                const QString p = colText(stmt, 0);
                if (!p.isEmpty()) {
                    const QFileInfo fi(p);
                    folders.insert(fi.absolutePath());
                    const QString dirName = fi.dir().dirName();
                    if (!dirName.isEmpty()) folders.insert(dirName);
                }
            }
            sqlite3_finalize(stmt);
        }
        out = folders.values();
        std::sort(out.begin(), out.end(), [](const QString& a, const QString& b) {
            return a.compare(b, Qt::CaseInsensitive) < 0;
        });
        return out;
    }

    if (field == FilterField::AnyField) {
        QSet<QString> vals;
        const char* sql =
            "SELECT DISTINCT genre FROM tracks WHERE is_inbox = 0 AND genre != '' "
            "UNION SELECT DISTINCT artist FROM tracks WHERE is_inbox = 0 AND artist != '' "
            "UNION SELECT DISTINCT album_artist FROM tracks WHERE is_inbox = 0 AND album_artist != '' "
            "UNION SELECT DISTINCT album FROM tracks WHERE is_inbox = 0 AND album != '' "
            "UNION SELECT DISTINCT album_type FROM tracks WHERE is_inbox = 0 AND album_type != '' "
            "UNION SELECT DISTINCT format FROM tracks WHERE is_inbox = 0 AND format != ''";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) == SQLITE_OK) {
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                const QString v = colText(stmt, 0).trimmed();
                if (!v.isEmpty()) vals.insert(v);
            }
            sqlite3_finalize(stmt);
        }
        out = vals.values();
        std::sort(out.begin(), out.end(), [](const QString& a, const QString& b) {
            return a.compare(b, Qt::CaseInsensitive) < 0;
        });
        return out;
    }

    if (field == FilterField::Genre || field == FilterField::Artist ||
        field == FilterField::AlbumArtist || field == FilterField::AlbumType ||
        field == FilterField::Composer || field == FilterField::Publisher) {
        const char* colSql = (field == FilterField::Genre)
                                 ? "SELECT DISTINCT genre FROM tracks WHERE is_inbox = 0 AND genre != ''"
                                 : (field == FilterField::Artist)
                                       ? "SELECT DISTINCT artist FROM tracks WHERE is_inbox = 0 AND artist != ''"
                                       : (field == FilterField::AlbumArtist)
                                             ? "SELECT DISTINCT COALESCE(NULLIF(album_artist, ''), artist) FROM tracks WHERE is_inbox = 0 AND COALESCE(NULLIF(album_artist, ''), artist) != ''"
                                             : (field == FilterField::Composer)
                                                   ? "SELECT DISTINCT composer FROM tracks WHERE is_inbox = 0 AND composer != ''"
                                                   : (field == FilterField::Publisher)
                                                         ? "SELECT DISTINCT publisher FROM tracks WHERE is_inbox = 0 AND publisher != ''"
                                                         : "SELECT DISTINCT album_type FROM tracks WHERE is_inbox = 0 AND album_type != ''";
        QSet<QString> seenLower;
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, colSql, -1, &stmt, nullptr) == SQLITE_OK) {
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                const QString raw = colText(stmt, 0);
                for (const QString& part : raw.split(';', Qt::SkipEmptyParts)) {
                    const QString clean = part.trimmed();
                    const QString low = clean.toLower();
                    if (!clean.isEmpty() && !seenLower.contains(low)) {
                        seenLower.insert(low);
                        out.append(clean);
                    }
                }
            }
            sqlite3_finalize(stmt);
        }
        std::sort(out.begin(), out.end(), [](const QString& a, const QString& b) {
            const QString ka = Database::ignoreLeadingArticles() ? stripLeadingArticle(a) : a;
            const QString kb = Database::ignoreLeadingArticles() ? stripLeadingArticle(b) : b;
            return ka.compare(kb, Qt::CaseInsensitive) < 0;
        });
        return out;
    }

    QString sql;
    switch (field) {
    case FilterField::Genre:
        sql = "SELECT DISTINCT genre FROM tracks WHERE is_inbox = 0 AND genre != '' ORDER BY LOWER(genre)";
        break;
    case FilterField::Artist:
        sql = "SELECT DISTINCT artist FROM tracks WHERE is_inbox = 0 AND artist != '' ORDER BY LOWER(artist)";
        break;
    case FilterField::AlbumArtist:
        sql = "SELECT DISTINCT album_artist FROM tracks WHERE is_inbox = 0 AND album_artist != '' ORDER BY LOWER(album_artist)";
        break;
    case FilterField::Album:
        sql = "SELECT DISTINCT album FROM tracks WHERE is_inbox = 0 AND album != '' ORDER BY LOWER(album)";
        break;
    case FilterField::AlbumType:
        sql = "SELECT DISTINCT album_type FROM tracks WHERE is_inbox = 0 AND album_type != '' ORDER BY LOWER(album_type)";
        break;
    case FilterField::Title:
        sql = "SELECT DISTINCT title FROM tracks WHERE is_inbox = 0 AND title != '' ORDER BY LOWER(title) LIMIT 5000";
        break;
    case FilterField::Format:
        sql = "SELECT DISTINCT format FROM tracks WHERE is_inbox = 0 AND format != '' ORDER BY LOWER(format)";
        break;
    case FilterField::Year:
        sql = "SELECT DISTINCT CAST(year AS TEXT) FROM tracks WHERE is_inbox = 0 AND year > 0 ORDER BY year DESC";
        break;
    case FilterField::Bitrate:
        sql = "SELECT DISTINCT CAST(bitrate AS TEXT) FROM tracks WHERE is_inbox = 0 AND bitrate > 0 ORDER BY bitrate DESC";
        break;
    case FilterField::Rating:
        return {"0.5", "1", "1.5", "2", "2.5", "3", "3.5", "4", "4.5", "5"};
    case FilterField::PlayCount:
        sql = "SELECT DISTINCT CAST(play_count AS TEXT) FROM tracks WHERE is_inbox = 0 ORDER BY play_count DESC";
        break;
    case FilterField::Bpm:
        return {"70", "80", "90", "100", "110", "120", "130", "140", "160", "180"};
    case FilterField::DateAddedDaysAgo:
        return {"7", "14", "30", "90", "365"};
    case FilterField::IsCompilation:
    default:
        return {};
    }

    sqlite3_stmt* stmt = nullptr;
    const QByteArray sqlUtf8 = sql.toUtf8();
    if (sqlite3_prepare_v2(m_db, sqlUtf8.constData(), sqlUtf8.size(), &stmt, nullptr) == SQLITE_OK) {
        if (field == FilterField::Genre) {
            QSet<QString> seenLower;
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                const QString raw = colText(stmt, 0).trimmed();
                for (const QString& part : raw.split(';', Qt::SkipEmptyParts)) {
                    const QString g = part.trimmed();
                    if (!g.isEmpty() && !seenLower.contains(g.toLower())) {
                        seenLower.insert(g.toLower());
                        out.append(g);
                    }
                }
            }
            std::sort(out.begin(), out.end(), [](const QString& a, const QString& b) {
                return a.compare(b, Qt::CaseInsensitive) < 0;
            });
        } else {
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                const QString v = colText(stmt, 0).trimmed();
                if (!v.isEmpty()) out.append(v);
            }
        }
        sqlite3_finalize(stmt);
    }
    return out;
}

bool Database::updateTrackPath(const QString& oldPath, const QString& newPath) {
    QMutexLocker lock(&m_mutex);
    const QByteArray oldUtf8 = oldPath.toUtf8();
    const QByteArray newUtf8 = newPath.toUtf8();
    sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);

    auto runUpdate = [&](const char* sql) {
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, newUtf8.constData(), newUtf8.size(), SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, oldUtf8.constData(), oldUtf8.size(), SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
    };
    runUpdate("UPDATE tracks SET path = ? WHERE path = ?");
    runUpdate("UPDATE playlist_tracks SET track_path = ? WHERE track_path = ?");
    runUpdate("UPDATE play_history SET track_path = ? WHERE track_path = ?");
    runUpdate("UPDATE bookmarks SET track_path = ? WHERE track_path = ?");
    runUpdate("UPDATE resume_positions SET track_path = ? WHERE track_path = ?");

    sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
    return true;
}

RuleGroup Database::parseSearchToRuleGroup(const QString& searchText) {
    RuleGroup group;
    group.logic = RuleGroup::Logic::All;
    const QString trimmed = searchText.trimmed();
    if (trimmed.isEmpty()) return group;

    // Tokenize respecting double-quoted phrases (e.g. artist:"pink floyd")
    QStringList tokens;
    QString cur;
    bool inQuotes = false;
    for (int i = 0; i < trimmed.size(); ++i) {
        const QChar ch = trimmed[i];
        if (ch == '"') {
            inQuotes = !inQuotes;
            continue;
        }
        if (ch.isSpace() && !inQuotes) {
            if (!cur.isEmpty()) {
                tokens.append(cur);
                cur.clear();
            }
        } else {
            cur.append(ch);
        }
    }
    if (!cur.isEmpty()) tokens.append(cur);

    for (QString tok : tokens) {
        bool negated = false;
        if (tok.startsWith('-') && tok.size() > 1) {
            negated = true;
            tok = tok.mid(1);
        }

        // Check comparison operators: >=, <=, >, <, :
        QString key, opStr, val;
        int opIdx = -1;
        for (const char* opCStr : {">=", "<=", ">", "<", ":"}) {
            const QString op = QString::fromLatin1(opCStr);
            const int idx = tok.indexOf(op);
            if (idx > 0) {
                opIdx = idx;
                key = tok.left(idx).toLower();
                opStr = op;
                val = tok.mid(idx + op.size()).trimmed();
                break;
            }
        }

        auto addNumeric = [&](FilterField f) {
            if (val.isEmpty()) return;
            // Support range syntax e.g. year:1980-1989 or bpm:110-130
            if (opStr == ":" && val.contains('-')) {
                const QStringList parts = val.split('-', Qt::SkipEmptyParts);
                if (parts.size() == 2) {
                    group.conditions.append({f, FilterOp::GreaterOrEqual, parts[0].trimmed()});
                    group.conditions.append({f, FilterOp::LessOrEqual, parts[1].trimmed()});
                    return;
                }
            }
            FilterOp op = FilterOp::Is;
            if (opStr == ">=") op = negated ? FilterOp::LessThan : FilterOp::GreaterOrEqual;
            else if (opStr == "<=") op = negated ? FilterOp::GreaterThan : FilterOp::LessOrEqual;
            else if (opStr == ">") op = negated ? FilterOp::LessOrEqual : FilterOp::GreaterThan;
            else if (opStr == "<") op = negated ? FilterOp::GreaterOrEqual : FilterOp::LessThan;
            else op = negated ? FilterOp::IsNot : FilterOp::Is;
            group.conditions.append({f, op, val});
        };

        bool handled = false;
        if (opIdx > 0 && !val.isEmpty()) {
            if (key == "genre" || key == "g") {
                group.conditions.append({FilterField::Genre, negated ? FilterOp::DoesNotContain : FilterOp::Contains, val});
                handled = true;
            } else if (key == "artist" || key == "a") {
                group.conditions.append({FilterField::Artist, negated ? FilterOp::DoesNotContain : FilterOp::Contains, val});
                handled = true;
            } else if (key == "albumartist" || key == "aa") {
                group.conditions.append({FilterField::AlbumArtist, negated ? FilterOp::DoesNotContain : FilterOp::Contains, val});
                handled = true;
            } else if (key == "album" || key == "alb") {
                group.conditions.append({FilterField::Album, negated ? FilterOp::DoesNotContain : FilterOp::Contains, val});
                handled = true;
            } else if (key == "title" || key == "t") {
                group.conditions.append({FilterField::Title, negated ? FilterOp::DoesNotContain : FilterOp::Contains, val});
                handled = true;
            } else if (key == "format" || key == "fmt" || key == "ext") {
                group.conditions.append({FilterField::Format, negated ? FilterOp::IsNot : FilterOp::Is, val});
                handled = true;
            } else if (key == "type" || key == "albumtype") {
                group.conditions.append({FilterField::AlbumType, negated ? FilterOp::DoesNotContain : FilterOp::Contains, val});
                handled = true;
            } else if (key == "path" || key == "folder") {
                group.conditions.append({FilterField::Path, negated ? FilterOp::DoesNotContain : FilterOp::Contains, val});
                handled = true;
            } else if (key == "year" || key == "y") {
                addNumeric(FilterField::Year);
                handled = true;
            } else if (key == "rating" || key == "r") {
                addNumeric(FilterField::Rating);
                handled = true;
            } else if (key == "bpm") {
                addNumeric(FilterField::Bpm);
                handled = true;
            } else if (key == "plays" || key == "playcount") {
                addNumeric(FilterField::PlayCount);
                handled = true;
            } else if (key == "bitrate" || key == "kbps") {
                addNumeric(FilterField::Bitrate);
                handled = true;
            }
        }

        if (!handled) {
            group.conditions.append({FilterField::AnyField,
                                     negated ? FilterOp::DoesNotContain : FilterOp::Contains,
                                     tok});
        }
    }

    return group;
}

QString Database::buildSearchSql(const QString& searchText, QVariantList& bindValues) const {
    const RuleGroup rg = parseSearchToRuleGroup(searchText);
    return rg.isEmpty() ? QStringLiteral("1=1") : rg.toSql(bindValues);
}

QVector<Album> Database::queryAlbums(const RuleGroup& rules,
                                     const QString& searchText,
                                     SortOrder sortOrder) const {
    QMutexLocker lock(&m_mutex);
    QVector<Album> albums;
    QVariantList bindValues;

    const QString ruleSql = rules.toSql(bindValues);
    const QString searchSql = buildSearchSql(searchText, bindValues);

    const QString sql = QString(
        "SELECT "
        "  COALESCE(NULLIF(album, ''), 'Unknown Album') AS alb, "
        "  CASE WHEN (is_compilation = 1 OR LOWER(album_artist) = 'various artists') THEN 'Various Artists' "
        "       ELSE COALESCE(NULLIF(album_artist, ''), NULLIF(artist, ''), 'Unknown Artist') END AS alb_artist, "
        "  MAX(year) AS yr, "
        "  MAX(genre) AS gnr, "
        "  MAX(is_compilation) AS comp, "
        "  MAX(album_type) AS alb_type, "
        "  COUNT(*) AS cnt, "
        "  SUM(duration_ms) AS dur, "
        "  MAX(art_hash) AS art, "
        "  MIN(path) AS first_path, "
        "  MAX(disc_number) AS discs "
        "FROM tracks "
        "WHERE is_inbox = 0 AND (%1) AND (%2) "
        "GROUP BY LOWER(alb), LOWER(alb_artist) "
        "%3"
    ).arg(ruleSql, searchSql, orderByForAlbums(sortOrder));

    sqlite3_stmt* stmt = nullptr;
    const QByteArray sqlUtf8 = sql.toUtf8();
    if (sqlite3_prepare_v2(m_db, sqlUtf8.constData(), sqlUtf8.size(), &stmt, nullptr) == SQLITE_OK) {
        bindVariantList(stmt, bindValues);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            Album a;
            a.album = colText(stmt, 0);
            a.albumArtist = colText(stmt, 1);
            a.year = sqlite3_column_int(stmt, 2);
            a.genre = colText(stmt, 3);
            a.isCompilation = sqlite3_column_int(stmt, 4) != 0;
            a.albumType = colText(stmt, 5);
            if (a.albumType.isEmpty() && a.isCompilation) {
                a.albumType = "Compilation";
            }
            a.trackCount = sqlite3_column_int(stmt, 6);
            a.totalDurationMs = sqlite3_column_int64(stmt, 7);
            a.artHash = colText(stmt, 8);
            a.firstTrackPath = colText(stmt, 9);
            a.discCount = qMax(1, sqlite3_column_int(stmt, 10));
            albums.append(a);
        }
        sqlite3_finalize(stmt);
    } else {
        qWarning() << "queryAlbums SQL error:" << sqlite3_errmsg(m_db);
    }

    return albums;
}

QVector<Track> Database::queryTracks(const RuleGroup& rules,
                                     const QString& searchText,
                                     SortOrder sortOrder,
                                     const QString& albumFilter,
                                     const QString& albumArtistFilter,
                                     int limitCount,
                                     LimitOrder limitOrder) const {
    QMutexLocker lock(&m_mutex);
    QVector<Track> tracks;
    QVariantList bindValues;

    const QString ruleSql = rules.toSql(bindValues);
    const QString searchSql = buildSearchSql(searchText, bindValues);

    QString extraSql = "1=1";
    if (!albumFilter.isEmpty()) {
        extraSql = "LOWER(COALESCE(NULLIF(album, ''), 'Unknown Album')) = LOWER(?)";
        bindValues.append(albumFilter);
        if (!albumArtistFilter.isEmpty() && albumArtistFilter != "Various Artists") {
            extraSql += " AND LOWER(COALESCE(NULLIF(album_artist, ''), NULLIF(artist, ''), 'Unknown Artist')) = LOWER(?)";
            bindValues.append(albumArtistFilter);
        } else if (albumArtistFilter == "Various Artists") {
            extraSql += " AND (is_compilation = 1 OR LOWER(album_artist) = 'various artists')";
        }
    }

    QString orderSql = orderByForTracks(sortOrder);
    if (limitCount > 0) {
        switch (limitOrder) {
        case LimitOrder::Random: orderSql = "ORDER BY RANDOM()"; break;
        case LimitOrder::HighestRated: orderSql = "ORDER BY rating DESC, play_count DESC"; break;
        case LimitOrder::MostPlayed: orderSql = "ORDER BY play_count DESC"; break;
        case LimitOrder::LeastPlayed: orderSql = "ORDER BY play_count ASC, RANDOM()"; break;
        case LimitOrder::RecentlyAdded: orderSql = "ORDER BY date_added DESC"; break;
        case LimitOrder::Default: break;
        }
        orderSql += QString(" LIMIT %1").arg(limitCount);
    }

    const QString sql = QString(
        "SELECT id, path, title, artist, album_artist, album, genre, year, "
        "       track_number, disc_number, duration_ms, bitrate, sample_rate, "
        "       format, rating, play_count, date_added, last_played, is_compilation, album_type, art_hash, mood, custom_tags, bpm, skip_count, is_loved, disc_subtitle, "
        "       composer, grouping, comment, publisher, start_time_sec, stop_time_sec "
        "FROM tracks "
        "WHERE is_inbox = 0 AND (%1) AND (%2) AND (%3) "
        "%4"
    ).arg(ruleSql, searchSql, extraSql, orderSql);

    sqlite3_stmt* stmt = nullptr;
    const QByteArray sqlUtf8 = sql.toUtf8();
    if (sqlite3_prepare_v2(m_db, sqlUtf8.constData(), sqlUtf8.size(), &stmt, nullptr) == SQLITE_OK) {
        bindVariantList(stmt, bindValues);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            Track t;
            t.id = sqlite3_column_int64(stmt, 0);
            t.path = colText(stmt, 1);
            t.title = colText(stmt, 2);
            t.artist = colText(stmt, 3);
            t.albumArtist = colText(stmt, 4);
            t.album = colText(stmt, 5);
            t.genre = colText(stmt, 6);
            t.year = sqlite3_column_int(stmt, 7);
            t.trackNumber = sqlite3_column_int(stmt, 8);
            t.discNumber = sqlite3_column_int(stmt, 9);
            t.durationMs = sqlite3_column_int64(stmt, 10);
            t.bitrate = sqlite3_column_int(stmt, 11);
            t.sampleRate = sqlite3_column_int(stmt, 12);
            t.format = colText(stmt, 13);
            t.rating = sqlite3_column_int(stmt, 14);
            t.playCount = sqlite3_column_int(stmt, 15);
            t.dateAdded = sqlite3_column_int64(stmt, 16);
            t.lastPlayed = sqlite3_column_int64(stmt, 17);
            t.isCompilation = sqlite3_column_int(stmt, 18) != 0;
            t.albumType = colText(stmt, 19);
            t.artHash = colText(stmt, 20);
            t.mood = colText(stmt, 21);
            t.customTags = CustomTagsManager::deserializeCustomTags(colText(stmt, 22));
            t.bpm = sqlite3_column_int(stmt, 23);
            t.skipCount = sqlite3_column_int(stmt, 24);
            t.isLoved = sqlite3_column_int(stmt, 25) != 0;
            t.discSubtitle = colText(stmt, 26);
            t.composer = colText(stmt, 27);
            t.grouping = colText(stmt, 28);
            t.comment = colText(stmt, 29);
            t.publisher = colText(stmt, 30);
            t.startTimeSec = sqlite3_column_double(stmt, 31);
            t.stopTimeSec = sqlite3_column_double(stmt, 32);
            tracks.append(t);
        }
        sqlite3_finalize(stmt);
    } else {
        qWarning() << "queryTracks SQL error:" << sqlite3_errmsg(m_db);
    }

    return tracks;
}

QVector<Collection> Database::loadCollections() const {
    QMutexLocker lock(&m_mutex);
    QVector<Collection> out;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT json_data FROM collections ORDER BY sort_index ASC, id ASC", -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const QByteArray raw = colText(stmt, 0).toUtf8();
            const auto doc = QJsonDocument::fromJson(raw);
            if (doc.isObject()) {
                out.append(Collection::fromJson(doc.object()));
            }
        }
        sqlite3_finalize(stmt);
    }
    return out;
}

bool Database::saveCollection(const Collection& col) {
    QMutexLocker lock(&m_mutex);
    const QByteArray json = QJsonDocument(col.toJson()).toJson(QJsonDocument::Compact);
    sqlite3_stmt* stmt = nullptr;
    const char* sql = R"SQL(
        INSERT INTO collections (id, sort_index, json_data)
        VALUES (?, (SELECT COALESCE(MAX(sort_index), 0) + 1 FROM collections), ?)
        ON CONFLICT(id) DO UPDATE SET json_data = excluded.json_data;
    )SQL";
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
    const QByteArray idUtf8 = col.id.toUtf8();
    sqlite3_bind_text(stmt, 1, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, json.constData(), json.size(), SQLITE_TRANSIENT);
    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool Database::deleteCollection(const QString& id) {
    QMutexLocker lock(&m_mutex);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "DELETE FROM collections WHERE id = ?", -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    const QByteArray idUtf8 = id.toUtf8();
    sqlite3_bind_text(stmt, 1, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool Database::updateCollectionOrder(const QStringList& orderedIds) {
    if (orderedIds.isEmpty()) return true;
    QMutexLocker lock(&m_mutex);
    if (!m_db) return false;

    sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "UPDATE collections SET sort_index = ? WHERE id = ?", -1, &stmt, nullptr) != SQLITE_OK) {
        sqlite3_exec(m_db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return false;
    }
    int idx = 1;
    for (const QString& id : orderedIds) {
        sqlite3_reset(stmt);
        sqlite3_bind_int(stmt, 1, idx++);
        const QByteArray idUtf8 = id.toUtf8();
        sqlite3_bind_text(stmt, 2, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
        sqlite3_step(stmt);
    }
    sqlite3_finalize(stmt);
    sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
    return true;
}

QVector<Database::Playlist> Database::loadPlaylists() const {
    QMutexLocker lock(&m_mutex);
    QVector<Playlist> out;
    const char* sql = R"SQL(
        SELECT p.id, p.name, COUNT(pt.track_path)
        FROM playlists p
        LEFT JOIN playlist_tracks pt ON pt.playlist_id = p.id
        GROUP BY p.id, p.name
        ORDER BY p.sort_index ASC, LOWER(p.name) ASC;
    )SQL";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            Playlist pl;
            pl.id = colText(stmt, 0);
            pl.name = colText(stmt, 1);
            pl.trackCount = sqlite3_column_int(stmt, 2);
            out.append(pl);
        }
        sqlite3_finalize(stmt);
    }
    return out;
}

bool Database::createPlaylist(const QString& id, const QString& name) {
    QMutexLocker lock(&m_mutex);
    const char* sql = R"SQL(
        INSERT INTO playlists (id, name, sort_index)
        VALUES (?, ?, (SELECT COALESCE(MAX(sort_index), 0) + 1 FROM playlists));
    )SQL";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
    const QByteArray idUtf8 = id.toUtf8();
    const QByteArray nameUtf8 = name.trimmed().toUtf8();
    sqlite3_bind_text(stmt, 1, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, nameUtf8.constData(), nameUtf8.size(), SQLITE_TRANSIENT);
    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool Database::renamePlaylist(const QString& id, const QString& newName) {
    QMutexLocker lock(&m_mutex);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "UPDATE playlists SET name = ? WHERE id = ?", -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    const QByteArray nameUtf8 = newName.trimmed().toUtf8();
    const QByteArray idUtf8 = id.toUtf8();
    sqlite3_bind_text(stmt, 1, nameUtf8.constData(), nameUtf8.size(), SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool Database::deletePlaylist(const QString& id) {
    QMutexLocker lock(&m_mutex);
    sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);
    const QByteArray idUtf8 = id.toUtf8();

    sqlite3_stmt* s1 = nullptr;
    if (sqlite3_prepare_v2(m_db, "DELETE FROM playlist_tracks WHERE playlist_id = ?", -1, &s1, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(s1, 1, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
        sqlite3_step(s1);
        sqlite3_finalize(s1);
    }

    bool ok = false;
    sqlite3_stmt* s2 = nullptr;
    if (sqlite3_prepare_v2(m_db, "DELETE FROM playlists WHERE id = ?", -1, &s2, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(s2, 1, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
        ok = (sqlite3_step(s2) == SQLITE_DONE);
        sqlite3_finalize(s2);
    }

    sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
    return ok;
}

bool Database::addTracksToPlaylist(const QString& playlistId, const QStringList& trackPaths) {
    if (trackPaths.isEmpty()) return true;
    QMutexLocker lock(&m_mutex);
    const QByteArray idUtf8 = playlistId.toUtf8();

    int nextPos = 0;
    sqlite3_stmt* posStmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT COALESCE(MAX(position), -1) + 1 FROM playlist_tracks WHERE playlist_id = ?", -1, &posStmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(posStmt, 1, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
        if (sqlite3_step(posStmt) == SQLITE_ROW) {
            nextPos = sqlite3_column_int(posStmt, 0);
        }
        sqlite3_finalize(posStmt);
    }

    sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);
    sqlite3_stmt* insStmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "INSERT INTO playlist_tracks (playlist_id, position, track_path) VALUES (?, ?, ?)", -1, &insStmt, nullptr) != SQLITE_OK) {
        sqlite3_exec(m_db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return false;
    }

    for (const QString& path : trackPaths) {
        sqlite3_reset(insStmt);
        sqlite3_clear_bindings(insStmt);
        const QByteArray pUtf8 = path.toUtf8();
        sqlite3_bind_text(insStmt, 1, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
        sqlite3_bind_int(insStmt, 2, nextPos++);
        sqlite3_bind_text(insStmt, 3, pUtf8.constData(), pUtf8.size(), SQLITE_TRANSIENT);
        sqlite3_step(insStmt);
    }

    sqlite3_finalize(insStmt);
    sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
    return true;
}

bool Database::removeTrackFromPlaylist(const QString& playlistId, int position) {
    QMutexLocker lock(&m_mutex);
    const QByteArray idUtf8 = playlistId.toUtf8();

    QStringList paths;
    sqlite3_stmt* sel = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT track_path FROM playlist_tracks WHERE playlist_id = ? ORDER BY position ASC", -1, &sel, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(sel, 1, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
        while (sqlite3_step(sel) == SQLITE_ROW) {
            paths.append(colText(sel, 0));
        }
        sqlite3_finalize(sel);
    }

    if (position < 0 || position >= paths.size()) return false;
    paths.removeAt(position);

    sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);
    sqlite3_stmt* del = nullptr;
    if (sqlite3_prepare_v2(m_db, "DELETE FROM playlist_tracks WHERE playlist_id = ?", -1, &del, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(del, 1, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
        sqlite3_step(del);
        sqlite3_finalize(del);
    }

    sqlite3_stmt* ins = nullptr;
    if (sqlite3_prepare_v2(m_db, "INSERT INTO playlist_tracks (playlist_id, position, track_path) VALUES (?, ?, ?)", -1, &ins, nullptr) == SQLITE_OK) {
        for (int i = 0; i < paths.size(); ++i) {
            sqlite3_reset(ins);
            sqlite3_clear_bindings(ins);
            const QByteArray pUtf8 = paths[i].toUtf8();
            sqlite3_bind_text(ins, 1, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
            sqlite3_bind_int(ins, 2, i);
            sqlite3_bind_text(ins, 3, pUtf8.constData(), pUtf8.size(), SQLITE_TRANSIENT);
            sqlite3_step(ins);
        }
        sqlite3_finalize(ins);
    }

    sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
    return true;
}

bool Database::movePlaylistTrack(const QString& playlistId, int fromPos, int toPos) {
    QMutexLocker lock(&m_mutex);
    const QByteArray idUtf8 = playlistId.toUtf8();

    QStringList paths;
    sqlite3_stmt* sel = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT track_path FROM playlist_tracks WHERE playlist_id = ? ORDER BY position ASC", -1, &sel, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(sel, 1, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
        while (sqlite3_step(sel) == SQLITE_ROW) {
            paths.append(colText(sel, 0));
        }
        sqlite3_finalize(sel);
    }

    if (fromPos < 0 || fromPos >= paths.size() || toPos < 0 || toPos >= paths.size() || fromPos == toPos) {
        return false;
    }
    paths.move(fromPos, toPos);

    sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);
    sqlite3_stmt* del = nullptr;
    if (sqlite3_prepare_v2(m_db, "DELETE FROM playlist_tracks WHERE playlist_id = ?", -1, &del, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(del, 1, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
        sqlite3_step(del);
        sqlite3_finalize(del);
    }

    sqlite3_stmt* ins = nullptr;
    if (sqlite3_prepare_v2(m_db, "INSERT INTO playlist_tracks (playlist_id, position, track_path) VALUES (?, ?, ?)", -1, &ins, nullptr) == SQLITE_OK) {
        for (int i = 0; i < paths.size(); ++i) {
            sqlite3_reset(ins);
            sqlite3_clear_bindings(ins);
            const QByteArray pUtf8 = paths[i].toUtf8();
            sqlite3_bind_text(ins, 1, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
            sqlite3_bind_int(ins, 2, i);
            sqlite3_bind_text(ins, 3, pUtf8.constData(), pUtf8.size(), SQLITE_TRANSIENT);
            sqlite3_step(ins);
        }
        sqlite3_finalize(ins);
    }

    sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
    return true;
}

int Database::deduplicatePlaylist(const QString& playlistId) {
    QMutexLocker lock(&m_mutex);
    const QByteArray idUtf8 = playlistId.toUtf8();

    QStringList uniquePaths;
    QSet<QString> seen;
    int removed = 0;
    sqlite3_stmt* sel = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT track_path FROM playlist_tracks WHERE playlist_id = ? ORDER BY position ASC", -1, &sel, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(sel, 1, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
        while (sqlite3_step(sel) == SQLITE_ROW) {
            const QString p = colText(sel, 0);
            if (seen.contains(p)) {
                ++removed;
            } else {
                seen.insert(p);
                uniquePaths.append(p);
            }
        }
        sqlite3_finalize(sel);
    }

    if (removed == 0) return 0;

    sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);
    sqlite3_stmt* del = nullptr;
    if (sqlite3_prepare_v2(m_db, "DELETE FROM playlist_tracks WHERE playlist_id = ?", -1, &del, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(del, 1, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
        sqlite3_step(del);
        sqlite3_finalize(del);
    }

    sqlite3_stmt* ins = nullptr;
    if (sqlite3_prepare_v2(m_db, "INSERT INTO playlist_tracks (playlist_id, position, track_path) VALUES (?, ?, ?)", -1, &ins, nullptr) == SQLITE_OK) {
        for (int i = 0; i < uniquePaths.size(); ++i) {
            sqlite3_reset(ins);
            sqlite3_clear_bindings(ins);
            const QByteArray pUtf8 = uniquePaths[i].toUtf8();
            sqlite3_bind_text(ins, 1, idUtf8.constData(), idUtf8.size(), SQLITE_TRANSIENT);
            sqlite3_bind_int(ins, 2, i);
            sqlite3_bind_text(ins, 3, pUtf8.constData(), pUtf8.size(), SQLITE_TRANSIENT);
            sqlite3_step(ins);
        }
        sqlite3_finalize(ins);
    }

    sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
    return removed;
}

QVector<Track> Database::queryPlaylistTracks(const QString& playlistId, const QString& searchText) const {
    QMutexLocker lock(&m_mutex);
    QVector<Track> tracks;
    QVariantList bindValues;
    bindValues.append(playlistId);
    const QString searchSql = buildSearchSql(searchText, bindValues);

    const QString sql = QString(
        "SELECT t.id, pt.track_path, t.title, t.artist, t.album_artist, t.album, t.genre, t.year, "
        "       t.track_number, t.disc_number, t.duration_ms, t.bitrate, t.sample_rate, "
        "       t.format, t.rating, t.play_count, t.date_added, t.last_played, t.is_compilation, t.album_type, t.art_hash "
        "FROM playlist_tracks pt "
        "LEFT JOIN tracks t ON t.path = pt.track_path "
        "WHERE pt.playlist_id = ? AND (%1) "
        "ORDER BY pt.position ASC"
    ).arg(searchText.trimmed().isEmpty() ? "1=1" : searchSql);

    sqlite3_stmt* stmt = nullptr;
    const QByteArray sqlUtf8 = sql.toUtf8();
    if (sqlite3_prepare_v2(m_db, sqlUtf8.constData(), sqlUtf8.size(), &stmt, nullptr) == SQLITE_OK) {
        bindVariantList(stmt, bindValues);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            Track t;
            t.id = sqlite3_column_int64(stmt, 0);
            t.path = colText(stmt, 1);
            t.title = colText(stmt, 2);
            if (t.title.isEmpty()) {
                t.title = QFileInfo(t.path).completeBaseName();
            }
            t.artist = colText(stmt, 3);
            t.albumArtist = colText(stmt, 4);
            t.album = colText(stmt, 5);
            t.genre = colText(stmt, 6);
            t.year = sqlite3_column_int(stmt, 7);
            t.trackNumber = sqlite3_column_int(stmt, 8);
            t.discNumber = sqlite3_column_int(stmt, 9);
            t.durationMs = sqlite3_column_int64(stmt, 10);
            t.bitrate = sqlite3_column_int(stmt, 11);
            t.sampleRate = sqlite3_column_int(stmt, 12);
            t.format = colText(stmt, 13);
            t.rating = sqlite3_column_int(stmt, 14);
            t.playCount = sqlite3_column_int(stmt, 15);
            t.dateAdded = sqlite3_column_int64(stmt, 16);
            t.lastPlayed = sqlite3_column_int64(stmt, 17);
            t.isCompilation = sqlite3_column_int(stmt, 18) != 0;
            t.albumType = colText(stmt, 19);
            t.artHash = colText(stmt, 20);
            tracks.append(t);
        }
        sqlite3_finalize(stmt);
    }
    return tracks;
}

QVector<Database::RadioStation> Database::loadRadioStations() const {
    QMutexLocker lock(&m_mutex);
    QVector<RadioStation> list;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT id, name, url, genre FROM radio_stations ORDER BY name COLLATE NOCASE",
                           -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            RadioStation s;
            s.id = colText(stmt, 0);
            s.name = colText(stmt, 1);
            s.url = colText(stmt, 2);
            s.genre = colText(stmt, 3);
            list.append(s);
        }
        sqlite3_finalize(stmt);
    }
    return list;
}

bool Database::saveRadioStation(const RadioStation& st) {
    QMutexLocker lock(&m_mutex);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "INSERT INTO radio_stations (id, name, url, genre) VALUES (?, ?, ?, ?) "
                           "ON CONFLICT(id) DO UPDATE SET name=excluded.name, url=excluded.url, genre=excluded.genre",
                           -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_text(stmt, 1, st.id.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, st.name.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, st.url.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, st.genre.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    const bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    return ok;
}

bool Database::deleteRadioStation(const QString& id) {
    QMutexLocker lock(&m_mutex);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "DELETE FROM radio_stations WHERE id = ?", -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_text(stmt, 1, id.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    const bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    return ok;
}

QVector<Database::PodcastFeed> Database::loadPodcastFeeds() const {
    QMutexLocker lock(&m_mutex);
    QVector<PodcastFeed> list;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT id, title, url FROM podcast_feeds ORDER BY title COLLATE NOCASE",
                           -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            PodcastFeed f;
            f.id = colText(stmt, 0);
            f.title = colText(stmt, 1);
            f.url = colText(stmt, 2);
            list.append(f);
        }
        sqlite3_finalize(stmt);
    }
    return list;
}

bool Database::savePodcastFeed(const PodcastFeed& feed) {
    QMutexLocker lock(&m_mutex);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "INSERT INTO podcast_feeds (id, title, url) VALUES (?, ?, ?) "
                           "ON CONFLICT(id) DO UPDATE SET title=excluded.title, url=excluded.url",
                           -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_text(stmt, 1, feed.id.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, feed.title.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, feed.url.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    const bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    return ok;
}

bool Database::deletePodcastFeed(const QString& id) {
    QMutexLocker lock(&m_mutex);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "DELETE FROM podcast_feeds WHERE id = ?", -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_text(stmt, 1, id.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    const bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    return ok;
}

bool Database::upsertTracksToInbox(const QVector<Track>& tracks) {
    if (!upsertTracks(tracks)) return false;
    QMutexLocker lock(&m_mutex);
    sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "UPDATE tracks SET is_inbox = 1 WHERE path = ?", -1, &stmt, nullptr) == SQLITE_OK) {
        for (const Track& t : tracks) {
            sqlite3_reset(stmt);
            sqlite3_bind_text(stmt, 1, t.path.toUtf8().constData(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
        }
        sqlite3_finalize(stmt);
    }
    sqlite3_stmt* delCueStmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "DELETE FROM tracks WHERE path LIKE ?", -1, &delCueStmt, nullptr) == SQLITE_OK) {
        for (const Track& t : tracks) {
            if (t.path.contains("#cue=")) continue;
            const QByteArray pat = (t.path + "#cue=%").toUtf8();
            sqlite3_reset(delCueStmt);
            sqlite3_bind_text(delCueStmt, 1, pat.constData(), pat.size(), SQLITE_TRANSIENT);
            sqlite3_step(delCueStmt);
        }
        sqlite3_finalize(delCueStmt);
    }
    sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
    return true;
}

int Database::inboxCount() const {
    QMutexLocker lock(&m_mutex);
    sqlite3_stmt* stmt = nullptr;
    int count = 0;
    if (sqlite3_prepare_v2(m_db, "SELECT COUNT(*) FROM tracks WHERE is_inbox = 1", -1, &stmt, nullptr) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) count = sqlite3_column_int(stmt, 0);
        sqlite3_finalize(stmt);
    }
    return count;
}

bool Database::promoteInboxTracks(const QStringList& paths) {
    if (paths.isEmpty()) return true;
    QMutexLocker lock(&m_mutex);
    sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "UPDATE tracks SET is_inbox = 0 WHERE path = ?", -1, &stmt, nullptr) == SQLITE_OK) {
        for (const QString& p : paths) {
            sqlite3_reset(stmt);
            sqlite3_bind_text(stmt, 1, p.toUtf8().constData(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
        }
        sqlite3_finalize(stmt);
    }
    sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
    return true;
}

bool Database::removeTracksByPath(const QStringList& paths) {
    if (paths.isEmpty()) return true;
    QMutexLocker lock(&m_mutex);
    sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "DELETE FROM tracks WHERE path = ?", -1, &stmt, nullptr) == SQLITE_OK) {
        for (const QString& p : paths) {
            sqlite3_reset(stmt);
            sqlite3_bind_text(stmt, 1, p.toUtf8().constData(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
        }
        sqlite3_finalize(stmt);
    }
    sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
    return true;
}

int Database::removeTracksUnderFolder(const QString& folderPath) {
    QMutexLocker lock(&m_mutex);
    QString prefix = QDir::cleanPath(folderPath);
    if (!prefix.endsWith('/')) prefix += '/';
    sqlite3_stmt* stmt = nullptr;
    int removed = 0;
    if (sqlite3_prepare_v2(m_db, "DELETE FROM tracks WHERE path LIKE ?", -1, &stmt, nullptr) == SQLITE_OK) {
        const QString pattern = prefix + "%";
        sqlite3_bind_text(stmt, 1, pattern.toUtf8().constData(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_DONE) {
            removed = sqlite3_changes(m_db);
        }
        sqlite3_finalize(stmt);
    }
    return removed;
}

QVector<Track> Database::queryInboxTracks(const QString& searchText) const {
    QMutexLocker lock(&m_mutex);
    QVector<Track> tracks;
    QVariantList bindValues;
    const QString searchSql = buildSearchSql(searchText, bindValues);
    const QString sql = QString(
        "SELECT id, path, title, artist, album_artist, album, genre, year, "
        "       track_number, disc_number, duration_ms, bitrate, sample_rate, "
        "       format, rating, play_count, date_added, last_played, is_compilation, album_type, art_hash "
        "FROM tracks "
        "WHERE is_inbox = 1 AND (%1) "
        "ORDER BY date_added DESC, LOWER(album), disc_number ASC, track_number ASC, LOWER(title)"
    ).arg(searchSql);

    sqlite3_stmt* stmt = nullptr;
    const QByteArray sqlUtf8 = sql.toUtf8();
    if (sqlite3_prepare_v2(m_db, sqlUtf8.constData(), sqlUtf8.size(), &stmt, nullptr) == SQLITE_OK) {
        bindVariantList(stmt, bindValues);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            Track t;
            t.id = sqlite3_column_int64(stmt, 0);
            t.path = colText(stmt, 1);
            t.title = colText(stmt, 2);
            t.artist = colText(stmt, 3);
            t.albumArtist = colText(stmt, 4);
            t.album = colText(stmt, 5);
            t.genre = colText(stmt, 6);
            t.year = sqlite3_column_int(stmt, 7);
            t.trackNumber = sqlite3_column_int(stmt, 8);
            t.discNumber = sqlite3_column_int(stmt, 9);
            t.durationMs = sqlite3_column_int64(stmt, 10);
            t.bitrate = sqlite3_column_int(stmt, 11);
            t.sampleRate = sqlite3_column_int(stmt, 12);
            t.format = colText(stmt, 13);
            t.rating = sqlite3_column_int(stmt, 14);
            t.playCount = sqlite3_column_int(stmt, 15);
            t.dateAdded = sqlite3_column_int64(stmt, 16);
            t.lastPlayed = sqlite3_column_int64(stmt, 17);
            t.isCompilation = sqlite3_column_int(stmt, 18) != 0;
            t.albumType = colText(stmt, 19);
            t.artHash = colText(stmt, 20);
            tracks.append(t);
        }
        sqlite3_finalize(stmt);
    }
    return tracks;
}

bool Database::addBookmark(const QString& trackPath, double positionSec, const QString& label) {
    QMutexLocker lock(&m_mutex);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "INSERT INTO bookmarks (track_path, position_sec, label) VALUES (?, ?, ?)",
                           -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_text(stmt, 1, trackPath.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 2, positionSec);
    sqlite3_bind_text(stmt, 3, label.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    const bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    return ok;
}

QVector<Database::Bookmark> Database::loadBookmarks(const QString& trackPath) const {
    QMutexLocker lock(&m_mutex);
    QVector<Bookmark> list;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT id, track_path, position_sec, label FROM bookmarks WHERE track_path = ? ORDER BY position_sec ASC",
                           -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, trackPath.toUtf8().constData(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            Bookmark b;
            b.id = sqlite3_column_int64(stmt, 0);
            b.trackPath = colText(stmt, 1);
            b.positionSec = sqlite3_column_double(stmt, 2);
            b.label = colText(stmt, 3);
            list.append(b);
        }
        sqlite3_finalize(stmt);
    }
    return list;
}

QVector<Database::Bookmark> Database::loadAllBookmarks() const {
    QMutexLocker lock(&m_mutex);
    QVector<Bookmark> list;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT id, track_path, position_sec, label FROM bookmarks ORDER BY id DESC",
                           -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            Bookmark b;
            b.id = sqlite3_column_int64(stmt, 0);
            b.trackPath = colText(stmt, 1);
            b.positionSec = sqlite3_column_double(stmt, 2);
            b.label = colText(stmt, 3);
            list.append(b);
        }
        sqlite3_finalize(stmt);
    }
    return list;
}

bool Database::deleteBookmark(int64_t bookmarkId) {
    QMutexLocker lock(&m_mutex);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "DELETE FROM bookmarks WHERE id = ?", -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_int64(stmt, 1, bookmarkId);
    const bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    return ok;
}

void Database::saveResumePosition(const QString& trackPath, double positionSec) {
    QMutexLocker lock(&m_mutex);
    sqlite3_stmt* stmt = nullptr;
    if (positionSec <= 2.0) {
        if (sqlite3_prepare_v2(m_db, "DELETE FROM resume_positions WHERE track_path = ?", -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, trackPath.toUtf8().constData(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
        return;
    }
    if (sqlite3_prepare_v2(m_db,
                           "INSERT INTO resume_positions (track_path, position_sec) VALUES (?, ?) "
                           "ON CONFLICT(track_path) DO UPDATE SET position_sec = excluded.position_sec",
                           -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, trackPath.toUtf8().constData(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_double(stmt, 2, positionSec);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}

double Database::loadResumePosition(const QString& trackPath) const {
    QMutexLocker lock(&m_mutex);
    sqlite3_stmt* stmt = nullptr;
    double pos = 0.0;
    if (sqlite3_prepare_v2(m_db, "SELECT position_sec FROM resume_positions WHERE track_path = ?",
                           -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, trackPath.toUtf8().constData(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            pos = sqlite3_column_double(stmt, 0);
        }
        sqlite3_finalize(stmt);
    }
    return pos;
}

QMap<QString, double> Database::loadAllResumePositions() const {
    QMutexLocker lock(&m_mutex);
    QMap<QString, double> out;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT track_path, position_sec FROM resume_positions WHERE position_sec > 2.0",
                           -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            out.insert(colText(stmt, 0), sqlite3_column_double(stmt, 1));
        }
        sqlite3_finalize(stmt);
    }
    return out;
}

QVector<Album> Database::queryFoldersAsAlbums(const RuleGroup& rules,
                                              const QString& searchText,
                                              SortOrder sortOrder) const {
    const QVector<Track> tracks = queryTracks(rules, searchText, SortOrder::AlbumArtistYear);
    QHash<QString, Album> byDir;
    QHash<QString, QSet<QString>> artistsPerDir;

    for (const Track& t : tracks) {
        const QFileInfo fi(t.path);
        const QString dirPath = fi.absolutePath();
        auto it = byDir.find(dirPath);
        if (it == byDir.end()) {
            Album a;
            a.folderPath = dirPath;
            a.album = QFileInfo(dirPath).fileName();
            if (a.album.isEmpty()) a.album = dirPath;
            a.albumArtist = !t.albumArtist.isEmpty() ? t.albumArtist : t.artist;
            a.year = t.year;
            a.genre = t.genre;
            a.isCompilation = true;
            a.albumType = t.albumType.isEmpty() ? QString("Singles Chart") : t.albumType;
            a.trackCount = 1;
            a.discCount = 1;
            a.totalDurationMs = t.durationMs;
            a.artHash = t.artHash;
            a.firstTrackPath = t.path;
            byDir.insert(dirPath, a);
        } else {
            Album& a = it.value();
            a.trackCount += 1;
            a.totalDurationMs += t.durationMs;
            if (t.year > a.year) a.year = t.year;
            if (a.artHash.isEmpty() && !t.artHash.isEmpty()) a.artHash = t.artHash;
            if (a.albumType == "Singles Chart" && !t.albumType.isEmpty()) a.albumType = t.albumType;
        }
        if (!t.artist.isEmpty()) {
            artistsPerDir[dirPath].insert(t.artist.toLower());
        }
    }

    QVector<Album> result;
    result.reserve(byDir.size());
    for (auto it = byDir.begin(); it != byDir.end(); ++it) {
        Album a = it.value();
        if (artistsPerDir[it.key()].size() > 1) {
            a.albumArtist = "Various Artists";
        }
        result.append(a);
    }

    std::sort(result.begin(), result.end(), [sortOrder](const Album& a, const Album& b) {
        if (sortOrder == SortOrder::YearDesc) {
            if (a.year != b.year) return a.year > b.year;
        }
        return a.album.compare(b.album, Qt::CaseInsensitive) < 0;
    });
    return result;
}

QVector<Track> Database::queryTracksInFolder(const RuleGroup& rules,
                                             const QString& searchText,
                                             const QString& folderPath) const {
    const QVector<Track> all = queryTracks(rules, searchText, SortOrder::AlbumArtistYear);
    const QString cleanDir = QDir::cleanPath(folderPath);
    QVector<Track> out;
    for (const Track& t : all) {
        if (QDir::cleanPath(QFileInfo(t.path).absolutePath()) == cleanDir) {
            out.append(t);
        }
    }
    std::sort(out.begin(), out.end(), [](const Track& x, const Track& y) {
        if (x.discNumber != y.discNumber) return x.discNumber < y.discNumber;
        if (x.trackNumber != y.trackNumber) return x.trackNumber < y.trackNumber;
        return QFileInfo(x.path).fileName().compare(QFileInfo(y.path).fileName(), Qt::CaseInsensitive) < 0;
    });
    return out;
}

QVector<Track> Database::queryTracksUnderFolder(const QString& folderPath) const {
    const QString cleanDir = QDir::cleanPath(folderPath);
    if (cleanDir.isEmpty()) return {};
    const QVector<Track> all = queryTracks(RuleGroup{}, QString(), SortOrder::AlbumArtistYear);
    QVector<Track> out;
    const QString prefix = cleanDir.endsWith('/') ? cleanDir : (cleanDir + '/');
    for (const Track& t : all) {
        if (t.path.startsWith(prefix) || QDir::cleanPath(QFileInfo(t.path).absolutePath()) == cleanDir) {
            out.append(t);
        }
    }
    return out;
}

QVector<Track> Database::queryTracksByPaths(const QStringList& paths) const {
    if (paths.isEmpty()) return {};
    const QVector<Track> all = queryTracks(RuleGroup{}, QString(), SortOrder::AlbumArtistYear);
    QHash<QString, Track> byPath;
    byPath.reserve(all.size());
    for (const Track& t : all) {
        byPath.insert(t.path, t);
    }
    QVector<Track> out;
    out.reserve(paths.size());
    for (const QString& p : paths) {
        auto it = byPath.find(p);
        if (it != byPath.end()) out.append(it.value());
    }
    return out;
}

bool Database::setArtHashForPaths(const QStringList& paths, const QString& artHash) {
    if (paths.isEmpty()) return false;
    QMutexLocker lock(&m_mutex);
    sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "UPDATE tracks SET art_hash = ? WHERE path = ?", -1, &stmt, nullptr) != SQLITE_OK) {
        sqlite3_exec(m_db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return false;
    }
    const QByteArray hashUtf8 = artHash.toUtf8();
    for (const QString& p : paths) {
        sqlite3_reset(stmt);
        sqlite3_clear_bindings(stmt);
        const QByteArray pathUtf8 = p.toUtf8();
        sqlite3_bind_text(stmt, 1, hashUtf8.constData(), hashUtf8.size(), SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, pathUtf8.constData(), pathUtf8.size(), SQLITE_TRANSIENT);
        sqlite3_step(stmt);
    }
    sqlite3_finalize(stmt);
    sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
    return true;
}

bool Database::setCustomTagForPaths(const QStringList& paths, const QString& tagName, const QString& value) {
    if (paths.isEmpty() || tagName.trimmed().isEmpty()) return false;
    QMutexLocker lock(&m_mutex);
    sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);

    sqlite3_stmt* selStmt = nullptr;
    sqlite3_stmt* updStmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT custom_tags FROM tracks WHERE path = ?", -1, &selStmt, nullptr) != SQLITE_OK ||
        sqlite3_prepare_v2(m_db, "UPDATE tracks SET custom_tags = ? WHERE path = ?", -1, &updStmt, nullptr) != SQLITE_OK) {
        if (selStmt) sqlite3_finalize(selStmt);
        if (updStmt) sqlite3_finalize(updStmt);
        sqlite3_exec(m_db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return false;
    }

    const QString key = tagName.trimmed();
    const QString val = value.trimmed();
    for (const QString& p : paths) {
        const QByteArray pUtf8 = p.toUtf8();
        sqlite3_reset(selStmt);
        sqlite3_clear_bindings(selStmt);
        sqlite3_bind_text(selStmt, 1, pUtf8.constData(), pUtf8.size(), SQLITE_TRANSIENT);

        QMap<QString, QString> map;
        if (sqlite3_step(selStmt) == SQLITE_ROW) {
            map = CustomTagsManager::deserializeCustomTags(colText(selStmt, 0));
        }
        if (val.isEmpty()) map.remove(key);
        else map.insert(key, val);

        const QByteArray jsonUtf8 = CustomTagsManager::serializeCustomTags(map).toUtf8();
        sqlite3_reset(updStmt);
        sqlite3_clear_bindings(updStmt);
        sqlite3_bind_text(updStmt, 1, jsonUtf8.constData(), jsonUtf8.size(), SQLITE_TRANSIENT);
        sqlite3_bind_text(updStmt, 2, pUtf8.constData(), pUtf8.size(), SQLITE_TRANSIENT);
        sqlite3_step(updStmt);
    }

    sqlite3_finalize(selStmt);
    sqlite3_finalize(updStmt);
    sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
    return true;
}

Database::LibraryStats Database::queryLibraryStats(int64_t sinceEpoch, int64_t untilEpoch) const {
    QMutexLocker lock(&m_mutex);
    LibraryStats st;
    sqlite3_stmt* stmt = nullptr;

    if (sqlite3_prepare_v2(
            m_db,
            "SELECT COUNT(*), "
            "       COUNT(DISTINCT LOWER(COALESCE(NULLIF(album,''),'Unknown Album')) || '|' || LOWER(COALESCE(NULLIF(album_artist,''), NULLIF(artist,''), 'Unknown'))), "
            "       COUNT(DISTINCT LOWER(COALESCE(NULLIF(album_artist,''), NULLIF(artist,''), 'Unknown'))), "
            "       COALESCE(SUM(duration_ms), 0) "
            "FROM tracks WHERE is_inbox = 0",
            -1, &stmt, nullptr) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            st.totalTracks = sqlite3_column_int(stmt, 0);
            st.totalAlbums = sqlite3_column_int(stmt, 1);
            st.totalArtists = sqlite3_column_int(stmt, 2);
            st.totalDurationMs = sqlite3_column_int64(stmt, 3);
        }
        sqlite3_finalize(stmt);
    }

    bool usedHistory = false;
    if (sinceEpoch > 0 && untilEpoch > 0) {
        if (sqlite3_prepare_v2(m_db, "SELECT COUNT(*), COALESCE(SUM(duration_ms), 0) FROM play_history WHERE played_at >= ? AND played_at < ?", -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_int64(stmt, 1, sinceEpoch);
            sqlite3_bind_int64(stmt, 2, untilEpoch);
            if (sqlite3_step(stmt) == SQLITE_ROW) {
                st.totalPlays = sqlite3_column_int(stmt, 0);
                st.totalListenMs = sqlite3_column_int64(stmt, 1);
                usedHistory = true;
            }
            sqlite3_finalize(stmt);
        }
    } else if (sinceEpoch > 0) {
        if (sqlite3_prepare_v2(m_db, "SELECT COUNT(*), COALESCE(SUM(duration_ms), 0) FROM play_history WHERE played_at >= ?", -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_int64(stmt, 1, sinceEpoch);
            if (sqlite3_step(stmt) == SQLITE_ROW) {
                st.totalPlays = sqlite3_column_int(stmt, 0);
                st.totalListenMs = sqlite3_column_int64(stmt, 1);
                usedHistory = true;
            }
            sqlite3_finalize(stmt);
        }
    } else {
        if (sqlite3_prepare_v2(m_db, "SELECT COUNT(*), COALESCE(SUM(duration_ms), 0) FROM play_history", -1, &stmt, nullptr) == SQLITE_OK) {
            if (sqlite3_step(stmt) == SQLITE_ROW && sqlite3_column_int(stmt, 0) > 0) {
                st.totalPlays = sqlite3_column_int(stmt, 0);
                st.totalListenMs = sqlite3_column_int64(stmt, 1);
                usedHistory = true;
            }
            sqlite3_finalize(stmt);
        }
        if (!usedHistory) {
            if (sqlite3_prepare_v2(m_db, "SELECT COALESCE(SUM(play_count), 0), COALESCE(SUM(play_count * duration_ms), 0) FROM tracks WHERE is_inbox = 0", -1, &stmt, nullptr) == SQLITE_OK) {
                if (sqlite3_step(stmt) == SQLITE_ROW) {
                    st.totalPlays = sqlite3_column_int(stmt, 0);
                    st.totalListenMs = sqlite3_column_int64(stmt, 1);
                }
                sqlite3_finalize(stmt);
            }
        }
    }
    return st;
}

QVector<int> Database::queryPlayHistoryYears() const {
    QMutexLocker lock(&m_mutex);
    QVector<int> years;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(
            m_db,
            "SELECT DISTINCT CAST(strftime('%Y', played_at, 'unixepoch', 'localtime') AS INTEGER) AS y "
            "FROM play_history WHERE played_at > 0 ORDER BY y DESC",
            -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const int y = sqlite3_column_int(stmt, 0);
            if (y >= 1970 && y <= 2100) years.append(y);
        }
        sqlite3_finalize(stmt);
    }
    return years;
}

QVector<Database::HistoryEntry> Database::queryPlayHistory(int limit) const {
    QMutexLocker lock(&m_mutex);
    QVector<HistoryEntry> out;
    const char* sql =
        "SELECT h.played_at, t.id, t.path, t.title, t.artist, t.album_artist, t.album, t.genre, t.year, "
        "       t.track_number, t.disc_number, t.duration_ms, t.bitrate, t.sample_rate, "
        "       t.format, t.rating, t.play_count, t.date_added, t.last_played, t.is_compilation, t.album_type, t.art_hash "
        "FROM play_history h "
        "JOIN tracks t ON t.path = h.track_path "
        "ORDER BY h.played_at DESC LIMIT ?";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, limit);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            HistoryEntry e;
            e.playedAt = sqlite3_column_int64(stmt, 0);
            Track& t = e.track;
            t.id = sqlite3_column_int64(stmt, 1);
            t.path = colText(stmt, 2);
            t.title = colText(stmt, 3);
            t.artist = colText(stmt, 4);
            t.albumArtist = colText(stmt, 5);
            t.album = colText(stmt, 6);
            t.genre = colText(stmt, 7);
            t.year = sqlite3_column_int(stmt, 8);
            t.trackNumber = sqlite3_column_int(stmt, 9);
            t.discNumber = sqlite3_column_int(stmt, 10);
            t.durationMs = sqlite3_column_int64(stmt, 11);
            t.bitrate = sqlite3_column_int(stmt, 12);
            t.sampleRate = sqlite3_column_int(stmt, 13);
            t.format = colText(stmt, 14);
            t.rating = sqlite3_column_int(stmt, 15);
            t.playCount = sqlite3_column_int(stmt, 16);
            t.dateAdded = sqlite3_column_int64(stmt, 17);
            t.lastPlayed = sqlite3_column_int64(stmt, 18);
            t.isCompilation = sqlite3_column_int(stmt, 19) != 0;
            t.albumType = colText(stmt, 20);
            t.artHash = colText(stmt, 21);
            out.append(e);
        }
        sqlite3_finalize(stmt);
    }

    if (out.isEmpty()) {
        // Fallback to tracks.last_played for plays recorded prior to play_history
        const char* fbSql =
            "SELECT last_played, id, path, title, artist, album_artist, album, genre, year, "
            "       track_number, disc_number, duration_ms, bitrate, sample_rate, "
            "       format, rating, play_count, date_added, last_played, is_compilation, album_type, art_hash "
            "FROM tracks WHERE is_inbox = 0 AND last_played > 0 "
            "ORDER BY last_played DESC LIMIT ?";
        if (sqlite3_prepare_v2(m_db, fbSql, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_int(stmt, 1, limit);
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                HistoryEntry e;
                e.playedAt = sqlite3_column_int64(stmt, 0);
                Track& t = e.track;
                t.id = sqlite3_column_int64(stmt, 1);
                t.path = colText(stmt, 2);
                t.title = colText(stmt, 3);
                t.artist = colText(stmt, 4);
                t.albumArtist = colText(stmt, 5);
                t.album = colText(stmt, 6);
                t.genre = colText(stmt, 7);
                t.year = sqlite3_column_int(stmt, 8);
                t.trackNumber = sqlite3_column_int(stmt, 9);
                t.discNumber = sqlite3_column_int(stmt, 10);
                t.durationMs = sqlite3_column_int64(stmt, 11);
                t.bitrate = sqlite3_column_int(stmt, 12);
                t.sampleRate = sqlite3_column_int(stmt, 13);
                t.format = colText(stmt, 14);
                t.rating = sqlite3_column_int(stmt, 15);
                t.playCount = sqlite3_column_int(stmt, 16);
                t.dateAdded = sqlite3_column_int64(stmt, 17);
                t.lastPlayed = sqlite3_column_int64(stmt, 18);
                t.isCompilation = sqlite3_column_int(stmt, 19) != 0;
                t.albumType = colText(stmt, 20);
                t.artHash = colText(stmt, 21);
                out.append(e);
            }
            sqlite3_finalize(stmt);
        }
    }
    return out;
}

QVector<Database::StatItem> Database::queryTopArtists(int64_t sinceEpoch, int limit, int64_t untilEpoch) const {
    QMutexLocker lock(&m_mutex);
    QVector<StatItem> out;
    sqlite3_stmt* stmt = nullptr;

    const char* histSql = (untilEpoch > 0)
        ? "SELECT COALESCE(NULLIF(t.artist,''), NULLIF(t.album_artist,''), 'Unknown Artist') AS a, "
          "       COUNT(*) AS plays, COALESCE(SUM(h.duration_ms), 0) "
          "FROM play_history h JOIN tracks t ON t.path = h.track_path "
          "WHERE h.played_at >= ? AND h.played_at < ? "
          "GROUP BY LOWER(a) ORDER BY plays DESC LIMIT ?"
        : "SELECT COALESCE(NULLIF(t.artist,''), NULLIF(t.album_artist,''), 'Unknown Artist') AS a, "
          "       COUNT(*) AS plays, COALESCE(SUM(h.duration_ms), 0) "
          "FROM play_history h JOIN tracks t ON t.path = h.track_path "
          "WHERE h.played_at >= ? "
          "GROUP BY LOWER(a) ORDER BY plays DESC LIMIT ?";
    if (sqlite3_prepare_v2(m_db, histSql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_int64(stmt, 1, sinceEpoch);
        if (untilEpoch > 0) {
            sqlite3_bind_int64(stmt, 2, untilEpoch);
            sqlite3_bind_int(stmt, 3, limit);
        } else {
            sqlite3_bind_int(stmt, 2, limit);
        }
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            out.append({colText(stmt, 0), QString(), sqlite3_column_int(stmt, 1), sqlite3_column_int64(stmt, 2)});
        }
        sqlite3_finalize(stmt);
    }

    if (out.isEmpty() && sinceEpoch == 0 && untilEpoch == 0) {
        const char* fbSql =
            "SELECT COALESCE(NULLIF(artist,''), NULLIF(album_artist,''), 'Unknown Artist') AS a, "
            "       SUM(play_count) AS plays, COALESCE(SUM(play_count * duration_ms), 0) "
            "FROM tracks WHERE is_inbox = 0 AND play_count > 0 "
            "GROUP BY LOWER(a) ORDER BY plays DESC LIMIT ?";
        if (sqlite3_prepare_v2(m_db, fbSql, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_int(stmt, 1, limit);
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                out.append({colText(stmt, 0), QString(), sqlite3_column_int(stmt, 1), sqlite3_column_int64(stmt, 2)});
            }
            sqlite3_finalize(stmt);
        }
    }
    return out;
}

QVector<Database::StatItem> Database::queryTopAlbums(int64_t sinceEpoch, int limit, int64_t untilEpoch) const {
    QMutexLocker lock(&m_mutex);
    QVector<StatItem> out;
    sqlite3_stmt* stmt = nullptr;

    const char* histSql = (untilEpoch > 0)
        ? "SELECT COALESCE(NULLIF(t.album,''), 'Unknown Album') AS alb, "
          "       COALESCE(NULLIF(t.album_artist,''), NULLIF(t.artist,''), 'Unknown') AS art, "
          "       COUNT(*) AS plays, COALESCE(SUM(h.duration_ms), 0) "
          "FROM play_history h JOIN tracks t ON t.path = h.track_path "
          "WHERE h.played_at >= ? AND h.played_at < ? "
          "GROUP BY LOWER(alb), LOWER(art) ORDER BY plays DESC LIMIT ?"
        : "SELECT COALESCE(NULLIF(t.album,''), 'Unknown Album') AS alb, "
          "       COALESCE(NULLIF(t.album_artist,''), NULLIF(t.artist,''), 'Unknown') AS art, "
          "       COUNT(*) AS plays, COALESCE(SUM(h.duration_ms), 0) "
          "FROM play_history h JOIN tracks t ON t.path = h.track_path "
          "WHERE h.played_at >= ? "
          "GROUP BY LOWER(alb), LOWER(art) ORDER BY plays DESC LIMIT ?";
    if (sqlite3_prepare_v2(m_db, histSql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_int64(stmt, 1, sinceEpoch);
        if (untilEpoch > 0) {
            sqlite3_bind_int64(stmt, 2, untilEpoch);
            sqlite3_bind_int(stmt, 3, limit);
        } else {
            sqlite3_bind_int(stmt, 2, limit);
        }
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            out.append({colText(stmt, 0), colText(stmt, 1), sqlite3_column_int(stmt, 2), sqlite3_column_int64(stmt, 3)});
        }
        sqlite3_finalize(stmt);
    }

    if (out.isEmpty() && sinceEpoch == 0 && untilEpoch == 0) {
        const char* fbSql =
            "SELECT COALESCE(NULLIF(album,''), 'Unknown Album') AS alb, "
            "       COALESCE(NULLIF(album_artist,''), NULLIF(artist,''), 'Unknown') AS art, "
            "       SUM(play_count) AS plays, COALESCE(SUM(play_count * duration_ms), 0) "
            "FROM tracks WHERE is_inbox = 0 AND play_count > 0 "
            "GROUP BY LOWER(alb), LOWER(art) ORDER BY plays DESC LIMIT ?";
        if (sqlite3_prepare_v2(m_db, fbSql, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_int(stmt, 1, limit);
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                out.append({colText(stmt, 0), colText(stmt, 1), sqlite3_column_int(stmt, 2), sqlite3_column_int64(stmt, 3)});
            }
            sqlite3_finalize(stmt);
        }
    }
    return out;
}

QVector<Database::StatItem> Database::queryTopTracks(int64_t sinceEpoch, int limit, int64_t untilEpoch) const {
    QMutexLocker lock(&m_mutex);
    QVector<StatItem> out;
    sqlite3_stmt* stmt = nullptr;

    const char* histSql = (untilEpoch > 0)
        ? "SELECT COALESCE(NULLIF(t.title,''), 'Unknown') AS ttl, "
          "       COALESCE(NULLIF(t.artist,''), 'Unknown') AS art, "
          "       COUNT(*) AS plays, COALESCE(SUM(h.duration_ms), 0) "
          "FROM play_history h JOIN tracks t ON t.path = h.track_path "
          "WHERE h.played_at >= ? AND h.played_at < ? "
          "GROUP BY t.path ORDER BY plays DESC LIMIT ?"
        : "SELECT COALESCE(NULLIF(t.title,''), 'Unknown') AS ttl, "
          "       COALESCE(NULLIF(t.artist,''), 'Unknown') AS art, "
          "       COUNT(*) AS plays, COALESCE(SUM(h.duration_ms), 0) "
          "FROM play_history h JOIN tracks t ON t.path = h.track_path "
          "WHERE h.played_at >= ? "
          "GROUP BY t.path ORDER BY plays DESC LIMIT ?";
    if (sqlite3_prepare_v2(m_db, histSql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_int64(stmt, 1, sinceEpoch);
        if (untilEpoch > 0) {
            sqlite3_bind_int64(stmt, 2, untilEpoch);
            sqlite3_bind_int(stmt, 3, limit);
        } else {
            sqlite3_bind_int(stmt, 2, limit);
        }
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            out.append({colText(stmt, 0), colText(stmt, 1), sqlite3_column_int(stmt, 2), sqlite3_column_int64(stmt, 3)});
        }
        sqlite3_finalize(stmt);
    }

    if (out.isEmpty() && sinceEpoch == 0 && untilEpoch == 0) {
        const char* fbSql =
            "SELECT COALESCE(NULLIF(title,''), 'Unknown'), COALESCE(NULLIF(artist,''), 'Unknown'), "
            "       play_count, play_count * duration_ms "
            "FROM tracks WHERE is_inbox = 0 AND play_count > 0 "
            "ORDER BY play_count DESC LIMIT ?";
        if (sqlite3_prepare_v2(m_db, fbSql, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_int(stmt, 1, limit);
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                out.append({colText(stmt, 0), colText(stmt, 1), sqlite3_column_int(stmt, 2), sqlite3_column_int64(stmt, 3)});
            }
            sqlite3_finalize(stmt);
        }
    }
    return out;
}

QVector<Database::StatItem> Database::queryTopGenres(int64_t sinceEpoch, int limit, int64_t untilEpoch) const {
    QMutexLocker lock(&m_mutex);
    QVector<StatItem> out;
    sqlite3_stmt* stmt = nullptr;

    const char* histSql = (untilEpoch > 0)
        ? "SELECT COALESCE(NULLIF(t.genre,''), 'Unknown Genre') AS g, "
          "       COUNT(*) AS plays, COALESCE(SUM(h.duration_ms), 0) "
          "FROM play_history h JOIN tracks t ON t.path = h.track_path "
          "WHERE h.played_at >= ? AND h.played_at < ? "
          "GROUP BY LOWER(g) ORDER BY plays DESC LIMIT ?"
        : "SELECT COALESCE(NULLIF(t.genre,''), 'Unknown Genre') AS g, "
          "       COUNT(*) AS plays, COALESCE(SUM(h.duration_ms), 0) "
          "FROM play_history h JOIN tracks t ON t.path = h.track_path "
          "WHERE h.played_at >= ? "
          "GROUP BY LOWER(g) ORDER BY plays DESC LIMIT ?";
    if (sqlite3_prepare_v2(m_db, histSql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_int64(stmt, 1, sinceEpoch);
        if (untilEpoch > 0) {
            sqlite3_bind_int64(stmt, 2, untilEpoch);
            sqlite3_bind_int(stmt, 3, limit);
        } else {
            sqlite3_bind_int(stmt, 2, limit);
        }
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            out.append({colText(stmt, 0), QString(), sqlite3_column_int(stmt, 1), sqlite3_column_int64(stmt, 2)});
        }
        sqlite3_finalize(stmt);
    }

    if (out.isEmpty() && sinceEpoch == 0 && untilEpoch == 0) {
        const char* fbSql =
            "SELECT COALESCE(NULLIF(genre,''), 'Unknown Genre') AS g, "
            "       COUNT(*) AS cnt, COALESCE(SUM(duration_ms), 0) "
            "FROM tracks WHERE is_inbox = 0 "
            "GROUP BY LOWER(g) ORDER BY cnt DESC LIMIT ?";
        if (sqlite3_prepare_v2(m_db, fbSql, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_int(stmt, 1, limit);
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                out.append({colText(stmt, 0), "tracks in library", sqlite3_column_int(stmt, 1), sqlite3_column_int64(stmt, 2)});
            }
            sqlite3_finalize(stmt);
        }
    }
    return out;
}

QVector<QPair<QString, int>> Database::queryDistinctFieldCounts(const QString& columnName) const {
    QMutexLocker lock(&m_mutex);
    QVector<QPair<QString, int>> out;
    if (columnName != "genre" && columnName != "artist" && columnName != "album_artist") {
        return out;
    }
    const QString sql = QString(
        "SELECT %1, COUNT(*) AS cnt FROM tracks "
        "WHERE COALESCE(%1, '') != '' "
        "GROUP BY %1 ORDER BY cnt DESC, %1 COLLATE NOCASE ASC").arg(columnName);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, sql.toUtf8().constData(), -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            out.append({colText(stmt, 0), sqlite3_column_int(stmt, 1)});
        }
        sqlite3_finalize(stmt);
    }
    return out;
}

int Database::mergeFieldValues(const QString& columnName, const QStringList& fromValues,
                               const QString& toValue, QStringList* affectedPathsOut) {
    QMutexLocker lock(&m_mutex);
    if (!m_db || fromValues.isEmpty()) return 0;
    if (columnName != "genre" && columnName != "artist" && columnName != "album_artist") {
        return 0;
    }
    int totalUpdated = 0;
    sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);

    if (affectedPathsOut) {
        const QString selSql = QString("SELECT path FROM tracks WHERE %1 = ?").arg(columnName);
        sqlite3_stmt* sel = nullptr;
        if (sqlite3_prepare_v2(m_db, selSql.toUtf8().constData(), -1, &sel, nullptr) == SQLITE_OK) {
            for (const QString& v : fromValues) {
                if (v == toValue) continue;
                sqlite3_reset(sel);
                const QByteArray vb = v.toUtf8();
                sqlite3_bind_text(sel, 1, vb.constData(), -1, SQLITE_TRANSIENT);
                while (sqlite3_step(sel) == SQLITE_ROW) {
                    affectedPathsOut->append(colText(sel, 0));
                }
            }
            sqlite3_finalize(sel);
        }
    }

    const QString updSql = QString("UPDATE tracks SET %1 = ? WHERE %1 = ?").arg(columnName);
    sqlite3_stmt* upd = nullptr;
    if (sqlite3_prepare_v2(m_db, updSql.toUtf8().constData(), -1, &upd, nullptr) == SQLITE_OK) {
        const QByteArray tb = toValue.toUtf8();
        for (const QString& v : fromValues) {
            if (v == toValue) continue;
            sqlite3_reset(upd);
            const QByteArray vb = v.toUtf8();
            sqlite3_bind_text(upd, 1, tb.constData(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(upd, 2, vb.constData(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(upd) == SQLITE_DONE) {
                totalUpdated += sqlite3_changes(m_db);
            }
        }
        sqlite3_finalize(upd);
    }

    sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
    return totalUpdated;
}

Database::OptimizeResult Database::optimizeAndCompact() {
    OptimizeResult res;
    QMutexLocker lock(&m_mutex);
    if (!m_db) return res;

    const char* rawPath = sqlite3_db_filename(m_db, "main");
    const QString dbPath = rawPath ? QString::fromUtf8(rawPath) : QString();
    if (!dbPath.isEmpty()) {
        res.bytesBefore = QFileInfo(dbPath).size();
    }

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "PRAGMA integrity_check;", -1, &stmt, nullptr) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            res.integrity = colText(stmt, 0);
        }
        sqlite3_finalize(stmt);
    }

    sqlite3_exec(m_db, "PRAGMA wal_checkpoint(TRUNCATE);", nullptr, nullptr, nullptr);
    const int vacRc = sqlite3_exec(m_db, "VACUUM;", nullptr, nullptr, nullptr);
    sqlite3_exec(m_db, "ANALYZE;", nullptr, nullptr, nullptr);

    if (!dbPath.isEmpty()) {
        res.bytesAfter = QFileInfo(dbPath).size();
    }
    res.ok = (vacRc == SQLITE_OK && res.integrity.compare("ok", Qt::CaseInsensitive) == 0);
    return res;
}

bool Database::addArtistLink(const QString& artistA, const QString& artistB,
                             const QString& relation, const QString& role) {
    const QString a = artistA.trimmed();
    const QString b = artistB.trimmed();
    const QString rel = relation.trimmed().isEmpty() ? QStringLiteral("member") : relation.trimmed();
    if (a.isEmpty() || b.isEmpty() || a.compare(b, Qt::CaseInsensitive) == 0) return false;

    QMutexLocker lock(&m_mutex);
    if (!m_db) return false;

    // Prevent case-insensitive duplicates
    const char* checkSql =
        "SELECT id FROM artist_links WHERE LOWER(artist_a) = LOWER(?) AND LOWER(artist_b) = LOWER(?) AND relation = ? LIMIT 1;";
    sqlite3_stmt* chk = nullptr;
    if (sqlite3_prepare_v2(m_db, checkSql, -1, &chk, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(chk, 1, a.toUtf8().constData(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(chk, 2, b.toUtf8().constData(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(chk, 3, rel.toUtf8().constData(), -1, SQLITE_TRANSIENT);
        const bool exists = (sqlite3_step(chk) == SQLITE_ROW);
        sqlite3_finalize(chk);
        if (exists) {
            if (!role.trimmed().isEmpty()) {
                sqlite3_stmt* upd = nullptr;
                if (sqlite3_prepare_v2(m_db,
                        "UPDATE artist_links SET role = ? WHERE LOWER(artist_a) = LOWER(?) AND LOWER(artist_b) = LOWER(?) AND relation = ?;",
                        -1, &upd, nullptr) == SQLITE_OK) {
                    sqlite3_bind_text(upd, 1, role.trimmed().toUtf8().constData(), -1, SQLITE_TRANSIENT);
                    sqlite3_bind_text(upd, 2, a.toUtf8().constData(), -1, SQLITE_TRANSIENT);
                    sqlite3_bind_text(upd, 3, b.toUtf8().constData(), -1, SQLITE_TRANSIENT);
                    sqlite3_bind_text(upd, 4, rel.toUtf8().constData(), -1, SQLITE_TRANSIENT);
                    sqlite3_step(upd);
                    sqlite3_finalize(upd);
                }
            }
            return true;
        }
    }

    const char* sql =
        "INSERT OR IGNORE INTO artist_links (artist_a, artist_b, relation, role) VALUES (?, ?, ?, ?);";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_text(stmt, 1, a.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, b.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, rel.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, role.trimmed().toUtf8().constData(), -1, SQLITE_TRANSIENT);
    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool Database::removeArtistLink(const QString& artistA, const QString& artistB) {
    const QString a = artistA.trimmed();
    const QString b = artistB.trimmed();
    if (a.isEmpty() || b.isEmpty()) return false;

    QMutexLocker lock(&m_mutex);
    if (!m_db) return false;

    const char* sql =
        "DELETE FROM artist_links WHERE "
        "(LOWER(artist_a) = LOWER(?) AND LOWER(artist_b) = LOWER(?)) OR "
        "(LOWER(artist_a) = LOWER(?) AND LOWER(artist_b) = LOWER(?));";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_text(stmt, 1, a.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, b.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, b.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, a.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

QVector<Database::ArtistLink> Database::artistLinksFor(const QString& artistName) const {
    QVector<ArtistLink> out;
    const QString name = artistName.trimmed();
    if (name.isEmpty()) return out;

    QMutexLocker lock(&m_mutex);
    if (!m_db) return out;

    const char* sql =
        "SELECT artist_a, artist_b, relation, role FROM artist_links "
        "WHERE LOWER(artist_a) = LOWER(?) OR LOWER(artist_b) = LOWER(?) "
        "ORDER BY relation, LOWER(artist_a), LOWER(artist_b);";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return out;
    sqlite3_bind_text(stmt, 1, name.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, name.toUtf8().constData(), -1, SQLITE_TRANSIENT);

    QSet<QString> seen;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const QString a = colText(stmt, 0);
        const QString b = colText(stmt, 1);
        const QString rel = colText(stmt, 2);
        const QString role = colText(stmt, 3);

        ArtistLink link;
        link.role = role;
        if (a.compare(name, Qt::CaseInsensitive) == 0) {
            link.otherArtist = b;
            link.relation = (rel == "related") ? QStringLiteral("related") : QStringLiteral("member");
        } else {
            link.otherArtist = a;
            link.relation = (rel == "related") ? QStringLiteral("related") : QStringLiteral("member_of");
        }
        const QString dedupKey = link.relation + "|" + link.otherArtist.toLower();
        if (!seen.contains(dedupKey)) {
            seen.insert(dedupKey);
            out.append(link);
        }
    }
    sqlite3_finalize(stmt);
    return out;
}

} // namespace honeycomb
