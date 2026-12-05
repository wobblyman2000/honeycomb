#include "LibraryScanner.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QtConcurrent>

#include <taglib/fileref.h>
#include <taglib/tag.h>
#include <taglib/tpropertymap.h>
#include <taglib/audioproperties.h>

namespace honeycomb {

namespace {

bool isAudioExtension(const QString& ext) {
    static const QStringList exts = {
        "flac", "mp3", "ogg", "opus", "m4a", "mp4", "aac", "wav", "wv", "ape", "wma", "aiff"
    };
    return exts.contains(ext.toLower());
}

QString saveArtBytes(const QByteArray& bytes, const QString& artCacheDir) {
    if (bytes.isEmpty()) return {};
    const QString hash = QString::fromLatin1(
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex());
    const QString dest = artCacheDir + "/" + hash + ".img";
    if (!QFileInfo::exists(dest)) {
        QFile f(dest);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(bytes);
        }
    }
    return hash;
}

QString findFolderArt(const QString& dirPath, const QString& artCacheDir, QHash<QString, QString>& dirCache) {
    auto it = dirCache.find(dirPath);
    if (it != dirCache.end()) return it.value();

    QDir dir(dirPath);
    const QStringList candidates = {
        "cover.jpg", "cover.jpeg", "cover.png",
        "folder.jpg", "folder.jpeg", "folder.png",
        "front.jpg", "front.jpeg", "front.png",
        "album.jpg", "album.jpeg", "album.png"
    };

    QString foundPath;
    for (const QString& name : candidates) {
        const QString p = dir.filePath(name);
        if (QFileInfo::exists(p)) {
            foundPath = p;
            break;
        }
    }

    if (foundPath.isEmpty()) {
        const auto files = dir.entryInfoList({"*.jpg", "*.jpeg", "*.png", "*.webp"}, QDir::Files);
        if (!files.isEmpty()) {
            foundPath = files.first().absoluteFilePath();
        }
    }

    QString hash;
    if (!foundPath.isEmpty()) {
        QFile f(foundPath);
        if (f.open(QIODevice::ReadOnly)) {
            hash = saveArtBytes(f.readAll(), artCacheDir);
        }
    }
    dirCache.insert(dirPath, hash);
    return hash;
}

Track scanFile(const QFileInfo& fi, const QString& artCacheDir, QHash<QString, QString>& dirArtCache, Database* db = nullptr) {
    Track t;
    t.path = fi.absoluteFilePath();
    t.format = fi.suffix().toUpper();
    t.title = fi.completeBaseName();

    const QByteArray pathUtf8 = t.path.toUtf8();
    TagLib::FileRef ref(pathUtf8.constData());
    if (ref.isNull() || !ref.file()) return t;

    if (const TagLib::Tag* tag = ref.tag()) {
        if (!tag->title().isEmpty())
            t.title = QString::fromStdWString(tag->title().toWString()).trimmed();
        if (!tag->artist().isEmpty())
            t.artist = QString::fromStdWString(tag->artist().toWString()).trimmed();
        if (!tag->album().isEmpty())
            t.album = QString::fromStdWString(tag->album().toWString()).trimmed();
        if (!tag->genre().isEmpty())
            t.genre = QString::fromStdWString(tag->genre().toWString()).trimmed();
        t.year = static_cast<int>(tag->year());
        t.trackNumber = static_cast<int>(tag->track());
    }

    const TagLib::PropertyMap props = ref.file()->properties();
    if (props.contains("ALBUMARTIST")) {
        const auto& vals = props["ALBUMARTIST"];
        if (!vals.isEmpty())
            t.albumArtist = QString::fromStdWString(vals.front().toWString()).trimmed();
    } else if (props.contains("ALBUM ARTIST")) {
        const auto& vals = props["ALBUM ARTIST"];
        if (!vals.isEmpty())
            t.albumArtist = QString::fromStdWString(vals.front().toWString()).trimmed();
    }

    if (props.contains("COMPILATION")) {
        const QString val = QString::fromStdWString(props["COMPILATION"].front().toWString()).trimmed();
        t.isCompilation = (val == "1" || val.compare("true", Qt::CaseInsensitive) == 0);
    }
    if (!t.isCompilation && t.albumArtist.compare("Various Artists", Qt::CaseInsensitive) == 0) {
        t.isCompilation = true;
    }

    auto normalizeAlbumType = [](const QString& raw) -> QString {
        const QString low = raw.trimmed().toLower();
        if (low == "album" || low == "studio") return "Studio";
        if (low == "live" || low == "live album") return "Live";
        if (low == "ep") return "EP";
        if (low == "single") return "Single";
        if (low == "compilation") return "Compilation";
        if (low == "box set" || low == "boxset") return "Box Set";
        if (low == "bootleg") return "Bootleg";
        if (low == "soundtrack") return "Soundtrack";
        if (low == "greatest hits") return "Greatest Hits";
        if (low == "remix") return "Remix";
        if (low == "mixtape" || low == "mixtape/street") return "Mixtape";
        if (low == "dj-mix" || low == "dj mix") return "DJ-Mix";
        if (low == "demo") return "Demo";
        if (low == "broadcast") return "Broadcast";
        if (low == "spokenword" || low == "spoken word") return "Spoken Word";
        if (low == "audiobook") return "Audiobook";
        return raw.trimmed();
    };

    for (const char* key : {"RELEASETYPE", "ALBUMTYPE", "MUSICBRAINZ_ALBUMTYPE"}) {
        if (props.contains(key) && !props[key].isEmpty()) {
            QStringList types;
            QSet<QString> seenTypes;
            for (const TagLib::String& v : props[key]) {
                QString raw = QString::fromStdWString(v.toWString());
                raw.replace("\\\\", ";");
                for (const QString& part : raw.split(';', Qt::SkipEmptyParts)) {
                    const QString norm = normalizeAlbumType(part);
                    const QString low = norm.toLower();
                    if (!norm.isEmpty() && !seenTypes.contains(low)) {
                        seenTypes.insert(low);
                        types.append(norm);
                    }
                }
            }
            if (!types.isEmpty()) {
                t.albumType = types.join("; ");
                break;
            }
        }
    }

    t.fileMtime = fi.lastModified().toSecsSinceEpoch();
    t.fileSize = fi.size();

    auto readMultiTag = [&](const char* key) -> QString {
        if (!props.contains(key) || props[key].isEmpty()) return {};
        QStringList parts;
        QSet<QString> seen;
        for (const TagLib::String& v : props[key]) {
            QString raw = QString::fromStdWString(v.toWString());
            raw.replace("\\\\", ";");
            for (const QString& part : raw.split(';', Qt::SkipEmptyParts)) {
                const QString clean = part.trimmed();
                const QString low = clean.toLower();
                if (!clean.isEmpty() && !seen.contains(low)) {
                    seen.insert(low);
                    parts.append(clean);
                }
            }
        }
        return parts.join("; ");
    };
    const QString multiArtist = readMultiTag("ARTIST");
    if (!multiArtist.isEmpty()) t.artist = multiArtist;
    const QString multiAlbumArtist = readMultiTag("ALBUMARTIST");
    if (!multiAlbumArtist.isEmpty()) t.albumArtist = multiAlbumArtist;
    const QString multiGenre = readMultiTag("GENRE");
    if (!multiGenre.isEmpty()) t.genre = multiGenre;

    // Auto-import Band Members / Related Artists tags into bidirectional artist_links graph
    if (db) {
        const QString primaryArtist = !t.albumArtist.trimmed().isEmpty()
            ? t.albumArtist.split(';', Qt::SkipEmptyParts).value(0).trimmed()
            : t.artist.split(';', Qt::SkipEmptyParts).value(0).trimmed();
        if (!primaryArtist.isEmpty() && primaryArtist.compare("Various Artists", Qt::CaseInsensitive) != 0) {
            auto importLinks = [&](const char* key, const QString& relation) {
                const QString raw = readMultiTag(key);
                if (raw.isEmpty()) return;
                for (const QString& entry : raw.split(';', Qt::SkipEmptyParts)) {
                    QString clean = entry.trimmed();
                    QString role;
                    // Support "Role: Name" or "Name (Role)" syntax (e.g. INVOLVEDPEOPLE)
                    const int colon = clean.indexOf(':');
                    if (colon > 0 && colon < clean.size() - 1) {
                        role = clean.left(colon).trimmed();
                        clean = clean.mid(colon + 1).trimmed();
                    }
                    if (!clean.isEmpty() && clean.compare(primaryArtist, Qt::CaseInsensitive) != 0) {
                        db->addArtistLink(primaryArtist, clean, relation, role);
                    }
                }
            };
            importLinks("BAND_MEMBERS", "member");
            importLinks("BANDMEMBERS", "member");
            importLinks("INVOLVEDPEOPLE", "member");
            importLinks("RELATED_ARTISTS", "related");
            importLinks("ASSOCIATED_ACTS", "related");
        }
    }

    if (props.contains("DISCNUMBER")) {
        const QString discStr = QString::fromStdWString(props["DISCNUMBER"].front().toWString());
        const int slash = discStr.indexOf('/');
        const int d = (slash > 0 ? discStr.left(slash) : discStr).toInt();
        if (d > 0) t.discNumber = d;
    }
    for (const char* subKey : {"DISCSUBTITLE", "SETSUBTITLE", "TSST", "SUBTITLE", "TIT3"}) {
        if (props.contains(subKey) && !props[subKey].isEmpty()) {
            const QString val = QString::fromStdWString(props[subKey].front().toWString()).trimmed();
            if (!val.isEmpty()) {
                t.discSubtitle = val;
                break;
            }
        }
    }

    if (props.contains("MOOD") && !props["MOOD"].isEmpty()) {
        t.mood = QString::fromStdWString(props["MOOD"].front().toWString()).trimmed();
    }
    const QString multiComposer = readMultiTag("COMPOSER");
    if (!multiComposer.isEmpty()) t.composer = multiComposer;
    for (const char* grpKey : {"GROUPING", "CONTENTGROUP", "TIT1"}) {
        if (props.contains(grpKey) && !props[grpKey].isEmpty()) {
            const QString val = QString::fromStdWString(props[grpKey].front().toWString()).trimmed();
            if (!val.isEmpty()) {
                t.grouping = val;
                break;
            }
        }
    }
    if (ref.tag()) {
        const QString cmt = QString::fromStdWString(ref.tag()->comment().toWString()).trimmed();
        if (!cmt.isEmpty()) t.comment = cmt;
    }
    if (t.comment.isEmpty() && props.contains("COMMENT") && !props["COMMENT"].isEmpty()) {
        t.comment = QString::fromStdWString(props["COMMENT"].front().toWString()).trimmed();
    }
    for (const char* pubKey : {"PUBLISHER", "LABEL", "ORGANIZATION", "TPUB"}) {
        const QString val = readMultiTag(pubKey);
        if (!val.isEmpty()) {
            t.publisher = val;
            break;
        }
    }
    for (const char* bpmKey : {"BPM", "TBPM"}) {
        if (props.contains(bpmKey) && !props[bpmKey].isEmpty()) {
            const int v = static_cast<int>(qRound(QString::fromStdWString(props[bpmKey].front().toWString()).trimmed().toDouble()));
            if (v > 0 && v < 400) {
                t.bpm = v;
                break;
            }
        }
    }
    if (props.contains("FMPS_RATING") && !props["FMPS_RATING"].isEmpty()) {
        const double r = QString::fromStdWString(props["FMPS_RATING"].front().toWString()).trimmed().toDouble();
        if (r > 0.0 && r <= 1.0) t.rating = qBound(0, static_cast<int>(qRound(r * 10.0)), 10);
    } else if (props.contains("RATING") && !props["RATING"].isEmpty()) {
        const double r = QString::fromStdWString(props["RATING"].front().toWString()).trimmed().toDouble();
        if (r > 0.0 && r <= 5.0) t.rating = qBound(0, static_cast<int>(qRound(r * 2.0)), 10);
        else if (r > 5.0 && r <= 10.0) t.rating = qBound(0, static_cast<int>(qRound(r)), 10);
        else if (r > 10.0 && r <= 100.0) t.rating = qBound(0, static_cast<int>(qRound(r / 10.0)), 10);
    }
    for (const char* pcKey : {"PLAY_COUNT", "PLAYCOUNT", "FMPS_PLAYCOUNT"}) {
        if (props.contains(pcKey) && !props[pcKey].isEmpty()) {
            const int pc = QString::fromStdWString(props[pcKey].front().toWString()).trimmed().toInt();
            if (pc > 0) {
                t.playCount = pc;
                break;
            }
        }
    }
    if (props.contains("LOVED") && !props["LOVED"].isEmpty()) {
        const QString lv = QString::fromStdWString(props["LOVED"].front().toWString()).trimmed().toLower();
        if (lv == "1" || lv == "true" || lv == "yes") t.isLoved = true;
    }

    if (const TagLib::AudioProperties* ap = ref.audioProperties()) {
        t.durationMs = static_cast<int64_t>(ap->lengthInMilliseconds());
        t.bitrate = ap->bitrate();
        t.sampleRate = ap->sampleRate();
    }

    // Embedded picture via TagLib 2.x complexProperties
    const auto pics = ref.file()->complexProperties("PICTURE");
    if (!pics.isEmpty()) {
        const auto& pic = pics.front();
        auto dataIt = pic.find("data");
        if (dataIt != pic.end()) {
            const TagLib::ByteVector bv = dataIt->second.toByteVector();
            if (!bv.isEmpty()) {
                t.artHash = saveArtBytes(QByteArray(bv.data(), static_cast<int>(bv.size())), artCacheDir);
            }
        }
    }

    if (t.artHash.isEmpty()) {
        t.artHash = findFolderArt(fi.absolutePath(), artCacheDir, dirArtCache);
    }

    return t;
}

double parseCueTimestamp(const QString& ts) {
    const QStringList parts = ts.trimmed().split(':');
    if (parts.size() != 3) return 0.0;
    const int mins = parts[0].toInt();
    const int secs = parts[1].toInt();
    const int frames = parts[2].toInt(); // 75 frames per second
    return mins * 60.0 + secs + (frames / 75.0);
}

QString extractCueQuoted(const QString& line) {
    const int q1 = line.indexOf('"');
    const int q2 = line.lastIndexOf('"');
    if (q1 >= 0 && q2 > q1) {
        return line.mid(q1 + 1, q2 - q1 - 1).trimmed();
    }
    const int sp = line.indexOf(' ');
    return sp >= 0 ? line.mid(sp + 1).trimmed() : QString();
}

QVector<Track> parseCueSheet(const QFileInfo& cueFi,
                             const QString& artCacheDir,
                             QHash<QString, QString>& dirArtCache,
                             QSet<QString>& referencedAudioFiles) {
    QVector<Track> result;
    QFile f(cueFi.absoluteFilePath());
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return result;

    QString albumTitle;
    QString albumArtist;
    QString albumGenre;
    int albumYear = 0;

    struct CueEntry {
        QString audioFile;
        int trackNum = 0;
        QString title;
        QString artist;
        double startSec = 0.0;
    };
    QVector<CueEntry> entries;
    QString currentFile;
    bool inTrack = false;

    QTextStream in(&f);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty()) continue;

        if (line.startsWith("REM GENRE ", Qt::CaseInsensitive)) {
            albumGenre = extractCueQuoted(line.mid(4));
        } else if (line.startsWith("REM DATE ", Qt::CaseInsensitive)) {
            albumYear = extractCueQuoted(line.mid(4)).left(4).toInt();
        } else if (line.startsWith("FILE ", Qt::CaseInsensitive)) {
            const QString fname = extractCueQuoted(line);
            const QString candidate = cueFi.dir().filePath(fname);
            if (QFileInfo::exists(candidate)) {
                currentFile = QFileInfo(candidate).absoluteFilePath();
            } else {
                // Fallback: match same stem with .flac / .wav / .ape / .wv
                const QString stem = QFileInfo(fname).completeBaseName();
                currentFile.clear();
                for (const char* ext : {"flac", "wav", "ape", "wv", "mp3", "m4a"}) {
                    const QString alt = cueFi.dir().filePath(stem + "." + ext);
                    if (QFileInfo::exists(alt)) {
                        currentFile = QFileInfo(alt).absoluteFilePath();
                        break;
                    }
                }
            }
        } else if (line.startsWith("TRACK ", Qt::CaseInsensitive)) {
            const QStringList toks = line.split(' ', Qt::SkipEmptyParts);
            if (toks.size() >= 2 && !currentFile.isEmpty()) {
                CueEntry e;
                e.audioFile = currentFile;
                e.trackNum = toks[1].toInt();
                entries.append(e);
                inTrack = true;
            }
        } else if (line.startsWith("TITLE ", Qt::CaseInsensitive)) {
            const QString val = extractCueQuoted(line);
            if (inTrack && !entries.isEmpty()) entries.last().title = val;
            else albumTitle = val;
        } else if (line.startsWith("PERFORMER ", Qt::CaseInsensitive)) {
            const QString val = extractCueQuoted(line);
            if (inTrack && !entries.isEmpty()) entries.last().artist = val;
            else albumArtist = val;
        } else if (line.startsWith("INDEX 01 ", Qt::CaseInsensitive)) {
            if (inTrack && !entries.isEmpty()) {
                entries.last().startSec = parseCueTimestamp(line.mid(9));
            }
        }
    }

    if (entries.isEmpty()) return result;

    // Only split files via CUE when a single audio file actually contains multiple tracks
    // (true single-image CD rips). Multi-file EAC .cue sheets (1 track per .flac/.wav)
    // should be skipped so the individual audio files are scanned directly with their real tags.
    QHash<QString, int> tracksPerFile;
    for (const auto& e : entries) {
        tracksPerFile[e.audioFile]++;
    }
    QVector<CueEntry> multiEntries;
    multiEntries.reserve(entries.size());
    for (const auto& e : entries) {
        if (tracksPerFile.value(e.audioFile) > 1) {
            multiEntries.append(e);
        }
    }
    if (multiEntries.isEmpty()) return result;

    // Cache base audio properties per referenced file
    QHash<QString, Track> baseInfo;
    for (const auto& e : multiEntries) {
        if (!baseInfo.contains(e.audioFile)) {
            referencedAudioFiles.insert(e.audioFile);
            baseInfo.insert(e.audioFile, scanFile(QFileInfo(e.audioFile), artCacheDir, dirArtCache));
        }
    }

    for (int i = 0; i < multiEntries.size(); ++i) {
        const auto& e = multiEntries[i];
        const Track& base = baseInfo[e.audioFile];
        double endSec = 0.0;
        if (i + 1 < multiEntries.size() && multiEntries[i + 1].audioFile == e.audioFile) {
            endSec = multiEntries[i + 1].startSec;
        } else if (base.durationMs > 0) {
            endSec = base.durationMs / 1000.0;
        }

        Track t = base;
        t.path = QString("%1#cue=%2,%3")
                     .arg(e.audioFile)
                     .arg(e.startSec, 0, 'f', 3)
                     .arg(endSec, 0, 'f', 3);
        t.trackNumber = e.trackNum;
        t.title = !e.title.isEmpty() ? e.title : QString("Track %1").arg(e.trackNum);
        t.artist = !e.artist.isEmpty() ? e.artist : albumArtist;
        t.albumArtist = !albumArtist.isEmpty() ? albumArtist : t.artist;
        t.album = !albumTitle.isEmpty() ? albumTitle : cueFi.completeBaseName();
        if (!albumGenre.isEmpty()) t.genre = albumGenre;
        if (albumYear > 0) t.year = albumYear;
        if (endSec > e.startSec) {
            t.durationMs = static_cast<int64_t>((endSec - e.startSec) * 1000.0);
        }
        result.append(t);
    }
    return result;
}

} // namespace

LibraryScanner::LibraryScanner(Database* db, const QString& artCacheDir, QObject* parent)
    : QObject(parent), m_db(db), m_artCacheDir(artCacheDir) {
    QDir().mkpath(m_artCacheDir);

    m_watcher = new QFileSystemWatcher(this);
    m_watchDebounceTimer = new QTimer(this);
    m_watchDebounceTimer->setSingleShot(true);
    m_watchDebounceTimer->setInterval(1500);

    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
        if (m_autoWatchEnabled && !m_scanning.load() && !m_watchedFolders.isEmpty()) {
            m_watchDebounceTimer->start();
        }
    });
    connect(m_watchDebounceTimer, &QTimer::timeout, this, [this]() {
        if (m_autoWatchEnabled && !m_scanning.load() && !m_watchedFolders.isEmpty()) {
            startScan(m_watchedFolders);
        }
    });
}

LibraryScanner::~LibraryScanner() {
    cancel();
}

void LibraryScanner::cancel() {
    m_cancel.store(true);
}

void LibraryScanner::setAutoWatchEnabled(bool enabled) {
    m_autoWatchEnabled = enabled;
    refreshWatcher();
}

void LibraryScanner::watchFolders(const QStringList& folders) {
    m_watchedFolders = folders;
    refreshWatcher();
}

void LibraryScanner::refreshWatcher() {
    const QStringList existing = m_watcher->directories();
    if (!existing.isEmpty()) {
        m_watcher->removePaths(existing);
    }
    if (!m_autoWatchEnabled || m_watchedFolders.isEmpty()) return;

    QStringList dirsToWatch;
    const int maxDirs = 2000;
    for (const QString& root : m_watchedFolders) {
        if (!QDir(root).exists()) continue;
        dirsToWatch.append(root);
        QDirIterator it(root, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext() && dirsToWatch.size() < maxDirs) {
            dirsToWatch.append(it.next());
        }
        if (dirsToWatch.size() >= maxDirs) break;
    }
    if (!dirsToWatch.isEmpty()) {
        m_watcher->addPaths(dirsToWatch);
    }
}

void LibraryScanner::startScan(const QStringList& folders, bool toInbox, bool forceFull) {
    if (m_scanning.exchange(true)) return;
    m_cancel.store(false);
    emit scanStarted();

    (void)QtConcurrent::run([this, folders, toInbox, forceFull]() {
        QVector<Track> batch;
        batch.reserve(100);
        int totalCount = 0;
        QHash<QString, QString> dirArtCache;
        QSet<QString> seenPaths;
        QStringList scannedRoots;

        const QHash<QString, QPair<int64_t, int64_t>> existingStamps =
            (!forceFull && !toInbox) ? m_db->loadFileStamps() : QHash<QString, QPair<int64_t, int64_t>>{};

        QSet<QString> cueReferencedAudio;
        QVector<QFileInfo> cueFiles;
        QVector<QFileInfo> audioFiles;

        for (const QString& root : folders) {
            if (m_cancel.load()) break;
            if (!QDir(root).exists()) continue;
            scannedRoots.append(root);

            QDirIterator it(root, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext() && !m_cancel.load()) {
                it.next();
                const QFileInfo fi = it.fileInfo();
                const QString ext = fi.suffix().toLower();
                if (ext == "cue") {
                    cueFiles.append(fi);
                } else if (isAudioExtension(ext)) {
                    audioFiles.append(fi);
                }
            }
        }

        const bool sendNewToInbox = m_newFilesToInbox.load();
        auto flushBatch = [&](const QString& label) {
            if (batch.size() >= 100) {
                if (toInbox) m_db->upsertTracksToInbox(batch);
                else m_db->upsertTracks(batch, sendNewToInbox);
                batch.clear();
                QMetaObject::invokeMethod(this, [this, totalCount, label]() {
                    emit scanProgress(totalCount, label);
                }, Qt::QueuedConnection);
            }
        };

        for (const QFileInfo& cueFi : cueFiles) {
            if (m_cancel.load()) break;
            const auto cueTracks = parseCueSheet(cueFi, m_artCacheDir, dirArtCache, cueReferencedAudio);
            for (const Track& ct : cueTracks) {
                seenPaths.insert(ct.path);
                batch.append(ct);
                ++totalCount;
                flushBatch(cueFi.fileName());
            }
        }

        for (const QFileInfo& fi : audioFiles) {
            if (m_cancel.load()) break;
            const QString absPath = fi.absoluteFilePath();
            if (cueReferencedAudio.contains(absPath)) continue;

            seenPaths.insert(absPath);

            // Incremental fast-path: skip TagLib + art re-read if mtime & file size are unchanged
            if (!existingStamps.isEmpty()) {
                auto it = existingStamps.constFind(absPath);
                if (it != existingStamps.constEnd()) {
                    const int64_t mtime = fi.lastModified().toSecsSinceEpoch();
                    const int64_t fsize = fi.size();
                    if (it->first > 0 && it->first == mtime && it->second == fsize) {
                        continue;
                    }
                }
            }

            batch.append(scanFile(fi, m_artCacheDir, dirArtCache, m_db));
            ++totalCount;
            flushBatch(fi.fileName());
        }

        if (!batch.isEmpty()) {
            if (toInbox) m_db->upsertTracksToInbox(batch);
            else m_db->upsertTracks(batch, sendNewToInbox);
        }

        if (!toInbox && !m_cancel.load()) {
            m_db->pruneMissingTracks(seenPaths, folders, scannedRoots);
        }

        m_scanning.store(false);
        QMetaObject::invokeMethod(this, [this, totalCount, folders, toInbox]() {
            if (!toInbox) watchFolders(folders);
            emit scanFinished(totalCount);
        }, Qt::QueuedConnection);
    });
}

} // namespace honeycomb
