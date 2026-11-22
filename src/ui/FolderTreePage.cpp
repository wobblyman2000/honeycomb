#include "FolderTreePage.h"

#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QPushButton>
#include <QSet>
#include <QSplitter>
#include <QVBoxLayout>
#include <algorithm>

namespace honeycomb {

FolderTreePage::FolderTreePage(Database* db, ArtCache* artCache, QWidget* parent)
    : QWidget(parent), m_db(db), m_artCache(artCache) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(6, 6, 6, 6);
    root->setSpacing(6);

    auto* topRow = new QHBoxLayout();
    m_rootCombo = new QComboBox(this);
    auto* refreshBtn = new QPushButton("Refresh", this);
    m_pathLabel = new QLabel("Select a folder to view its tracks", this);
    m_pathLabel->setStyleSheet("color: #9aa0b0; font-size: 12px;");
    topRow->addWidget(new QLabel("Library Root:", this));
    topRow->addWidget(m_rootCombo);
    topRow->addWidget(refreshBtn);
    topRow->addSpacing(12);
    topRow->addWidget(m_pathLabel, 1);
    root->addLayout(topRow);

    auto* splitter = new QSplitter(Qt::Horizontal, this);

    m_fsModel = new QFileSystemModel(this);
    m_fsModel->setFilter(QDir::Dirs | QDir::NoDotAndDotDot);

    m_tree = new QTreeView(splitter);
    m_tree->setModel(m_fsModel);
    m_tree->setHeaderHidden(true);
    for (int col = 1; col < m_fsModel->columnCount(); ++col) {
        m_tree->hideColumn(col);
    }
    m_tree->setMinimumWidth(240);

    m_rightStack = new QStackedWidget(splitter);
    m_albumGrid = new AlbumGridView(m_artCache, m_rightStack);
    m_albumTracks = new AlbumTracksView(m_artCache, m_rightStack);
    m_trackTable = new TrackTableView(m_rightStack);
    m_rightStack->addWidget(m_albumGrid);
    m_rightStack->addWidget(m_albumTracks);
    m_rightStack->addWidget(m_trackTable);

    splitter->addWidget(m_tree);
    splitter->addWidget(m_rightStack);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 3);
    root->addWidget(splitter, 1);

    connect(m_rootCombo, &QComboBox::currentTextChanged, this, &FolderTreePage::setActiveRoot);
    connect(refreshBtn, &QPushButton::clicked, this, &FolderTreePage::refreshRoots);
    connect(m_tree->selectionModel(), &QItemSelectionModel::currentChanged,
            this, [this](const QModelIndex& cur, const QModelIndex&) {
                if (cur.isValid()) {
                    onFolderSelected(m_fsModel->filePath(cur));
                }
            });
}

void FolderTreePage::setViewMode(ViewMode mode) {
    m_viewMode = mode;
    updateRightView();
}

void FolderTreePage::setArtworkSize(int sizePx) {
    if (m_albumGrid) m_albumGrid->setArtworkSize(sizePx);
}

void FolderTreePage::setGroupByFolder(bool byFolder) {
    if (m_groupByFolder == byFolder) return;
    m_groupByFolder = byFolder;
    updateRightView();
}

void FolderTreePage::refreshRoots() {
    if (!m_db) return;
    const QString prev = m_rootCombo->currentText();
    m_rootCombo->blockSignals(true);
    m_rootCombo->clear();
    const QStringList roots = m_db->libraryFolders();
    for (const QString& r : roots) {
        m_rootCombo->addItem(r);
    }
    if (!prev.isEmpty() && roots.contains(prev)) {
        m_rootCombo->setCurrentText(prev);
    }
    m_rootCombo->blockSignals(false);

    if (!roots.isEmpty()) {
        setActiveRoot(m_rootCombo->currentText());
    } else {
        m_currentTracks.clear();
        updateRightView();
        m_pathLabel->setText("No library folders configured yet.");
    }
}

void FolderTreePage::setActiveRoot(const QString& rootPath) {
    if (rootPath.isEmpty()) return;
    const QModelIndex idx = m_fsModel->setRootPath(rootPath);
    m_tree->setRootIndex(idx);
    onFolderSelected(rootPath);
}

void FolderTreePage::onFolderSelected(const QString& folderPath) {
    if (!m_db || folderPath.isEmpty()) return;
    m_currentFolder = folderPath;
    m_currentTracks = m_db->queryTracksUnderFolder(folderPath);
    updateRightView();
}

QVector<Album> FolderTreePage::buildAlbumsFromTracks(const QVector<Track>& tracks) const {
    QHash<QString, Album> map;
    QHash<QString, QSet<QString>> artistsPerKey;

    for (const Track& t : tracks) {
        QString key;
        if (m_groupByFolder) {
            const QString dirPath = QDir::cleanPath(QFileInfo(t.path).absolutePath());
            key = dirPath.toLower();
            auto it = map.find(key);
            if (it == map.end()) {
                Album a;
                a.folderPath = dirPath;
                a.album = QFileInfo(dirPath).fileName();
                if (a.album.isEmpty()) a.album = dirPath;
                a.albumArtist = !t.albumArtist.isEmpty() ? t.albumArtist
                              : (!t.artist.isEmpty() ? t.artist : "Various Artists");
                a.year = t.year;
                a.genre = t.genre;
                a.isCompilation = true;
                a.albumType = !t.albumType.isEmpty() ? t.albumType : "Singles Chart";
                a.artHash = t.artHash;
                a.firstTrackPath = t.path;
                a.trackCount = 1;
                a.discCount = qMax(1, t.discNumber);
                a.totalDurationMs = t.durationMs;
                map.insert(key, a);
            } else {
                Album& a = it.value();
                ++a.trackCount;
                a.totalDurationMs += t.durationMs;
                if (t.year > a.year) a.year = t.year;
                if (a.artHash.isEmpty() && !t.artHash.isEmpty()) a.artHash = t.artHash;
            }
            if (!t.artist.isEmpty()) artistsPerKey[key].insert(t.artist.toLower());
        } else {
            const QString alb = t.album.isEmpty() ? "Unknown Album" : t.album;
            const bool isComp = t.isCompilation || t.albumArtist.compare("Various Artists", Qt::CaseInsensitive) == 0;
            const QString aa = isComp ? "Various Artists"
                             : (!t.albumArtist.isEmpty() ? t.albumArtist
                             : (!t.artist.isEmpty() ? t.artist : "Unknown Artist"));
            key = alb.toLower() + "|" + aa.toLower();
            auto it = map.find(key);
            if (it == map.end()) {
                Album a;
                a.album = alb;
                a.albumArtist = aa;
                a.year = t.year;
                a.genre = t.genre;
                a.isCompilation = isComp;
                a.albumType = t.albumType;
                a.artHash = t.artHash;
                a.firstTrackPath = t.path;
                a.trackCount = 1;
                a.discCount = qMax(1, t.discNumber);
                a.totalDurationMs = t.durationMs;
                map.insert(key, a);
            } else {
                Album& a = it.value();
                ++a.trackCount;
                a.totalDurationMs += t.durationMs;
                if (t.discNumber > a.discCount) a.discCount = t.discNumber;
                if (t.year > a.year) a.year = t.year;
                if (a.artHash.isEmpty() && !t.artHash.isEmpty()) a.artHash = t.artHash;
            }
        }
    }

    QVector<Album> result;
    result.reserve(map.size());
    for (auto it = map.begin(); it != map.end(); ++it) {
        Album a = it.value();
        if (m_groupByFolder && artistsPerKey[it.key()].size() > 1) {
            a.albumArtist = "Various Artists";
        }
        result.append(a);
    }

    std::sort(result.begin(), result.end(), [](const Album& a, const Album& b) {
        const int c = a.albumArtist.compare(b.albumArtist, Qt::CaseInsensitive);
        if (c != 0) return c < 0;
        if (a.year != b.year) return a.year < b.year;
        return a.album.compare(b.album, Qt::CaseInsensitive) < 0;
    });
    return result;
}

QVector<Track> FolderTreePage::tracksForAlbum(const Album& album) const {
    QVector<Track> out;
    if (!album.folderPath.isEmpty()) {
        const QString cleanDir = QDir::cleanPath(album.folderPath);
        for (const Track& t : m_currentTracks) {
            if (QDir::cleanPath(QFileInfo(t.path).absolutePath()) == cleanDir) {
                out.append(t);
            }
        }
    } else {
        for (const Track& t : m_currentTracks) {
            const QString tAlb = t.album.isEmpty() ? "Unknown Album" : t.album;
            if (tAlb.compare(album.album, Qt::CaseInsensitive) != 0) continue;
            if (album.isCompilation) {
                if (t.isCompilation || t.albumArtist.compare("Various Artists", Qt::CaseInsensitive) == 0) {
                    out.append(t);
                }
            } else {
                const QString tArt = !t.albumArtist.isEmpty() ? t.albumArtist
                                   : (!t.artist.isEmpty() ? t.artist : "Unknown Artist");
                if (tArt.compare(album.albumArtist, Qt::CaseInsensitive) == 0) {
                    out.append(t);
                }
            }
        }
    }
    std::sort(out.begin(), out.end(), [](const Track& x, const Track& y) {
        if (x.discNumber != y.discNumber) return x.discNumber < y.discNumber;
        if (x.trackNumber != y.trackNumber) return x.trackNumber < y.trackNumber;
        return x.title.compare(y.title, Qt::CaseInsensitive) < 0;
    });
    return out;
}

void FolderTreePage::updateRightView() {
    if (m_viewMode == ViewMode::AlbumCovers) {
        const auto albums = buildAlbumsFromTracks(m_currentTracks);
        if (m_db) m_albumGrid->setAvailableAlbumTypes(m_db->distinctAlbumTypes());
        m_albumGrid->setAlbums(albums);
        m_rightStack->setCurrentWidget(m_albumGrid);
        m_pathLabel->setText(QString("%1  (%2 %3, %4 tracks)")
                                 .arg(m_currentFolder)
                                 .arg(albums.size())
                                 .arg(m_groupByFolder ? "folders" : "albums")
                                 .arg(m_currentTracks.size()));
    } else if (m_viewMode == ViewMode::AlbumAndTracks) {
        const auto albums = buildAlbumsFromTracks(m_currentTracks);
        m_albumTracks->setData(albums, m_currentTracks);
        m_rightStack->setCurrentWidget(m_albumTracks);
        m_pathLabel->setText(QString("%1  (%2 %3, %4 tracks)")
                                 .arg(m_currentFolder)
                                 .arg(albums.size())
                                 .arg(m_groupByFolder ? "folders" : "albums")
                                 .arg(m_currentTracks.size()));
    } else {
        m_trackTable->setTracks(m_currentTracks);
        m_rightStack->setCurrentWidget(m_trackTable);
        m_pathLabel->setText(QString("%1  (%2 tracks)").arg(m_currentFolder).arg(m_currentTracks.size()));
    }
}

} // namespace honeycomb
