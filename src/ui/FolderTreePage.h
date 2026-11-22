#pragma once

#include "core/Collection.h"
#include "db/Database.h"
#include "ui/AlbumGridView.h"
#include "ui/AlbumTracksView.h"
#include "ui/ArtCache.h"
#include "ui/TrackTableView.h"

#include <QComboBox>
#include <QFileSystemModel>
#include <QLabel>
#include <QStackedWidget>
#include <QTreeView>
#include <QWidget>

namespace honeycomb {

class FolderTreePage : public QWidget {
    Q_OBJECT
public:
    explicit FolderTreePage(Database* db, ArtCache* artCache, QWidget* parent = nullptr);

    void refreshRoots();
    void setViewMode(ViewMode mode);
    void setArtworkSize(int sizePx);
    void setGroupByFolder(bool byFolder);

    TrackTableView* trackTable() const { return m_trackTable; }
    AlbumGridView* albumGrid() const { return m_albumGrid; }
    AlbumTracksView* albumTracks() const { return m_albumTracks; }

    QVector<Track> tracksForAlbum(const Album& album) const;

private:
    void setActiveRoot(const QString& rootPath);
    void onFolderSelected(const QString& folderPath);
    void updateRightView();
    QVector<Album> buildAlbumsFromTracks(const QVector<Track>& tracks) const;

    Database* m_db = nullptr;
    ArtCache* m_artCache = nullptr;
    QComboBox* m_rootCombo = nullptr;
    QFileSystemModel* m_fsModel = nullptr;
    QTreeView* m_tree = nullptr;
    QLabel* m_pathLabel = nullptr;

    QStackedWidget* m_rightStack = nullptr;
    AlbumGridView* m_albumGrid = nullptr;
    AlbumTracksView* m_albumTracks = nullptr;
    TrackTableView* m_trackTable = nullptr;

    ViewMode m_viewMode = ViewMode::AlbumCovers;
    bool m_groupByFolder = false;
    QString m_currentFolder;
    QVector<Track> m_currentTracks;
};

} // namespace honeycomb
