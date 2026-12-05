#pragma once

#include "core/Track.h"
#include "ui/ArtCache.h"

#include <QAbstractListModel>
#include <QListView>
#include <QStyledItemDelegate>
#include <QVector>

namespace honeycomb {

class AlbumGridModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles {
        AlbumTitleRole = Qt::UserRole + 1,
        AlbumArtistRole,
        YearRole,
        TrackCountRole,
        DiscCountRole,
        ArtHashRole,
        IsCompilationRole,
        AlbumTypeRole,
        IsHeaderRole,
        HeaderTextRole
    };

    explicit AlbumGridModel(ArtCache* artCache, QObject* parent = nullptr);

    void setAlbums(const QVector<Album>& albums, bool showHeaders = false, const QString& groupMode = QString());
    const Album* albumAt(int row) const;
    bool isHeaderAt(int row) const;
    void setArtworkSize(int sizePx);
    int artworkSize() const { return m_artSize; }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QModelIndexList& indexes) const override;

private:
    struct GridItem {
        bool isHeader = false;
        QString headerText;
        Album album;
    };

    ArtCache* m_artCache = nullptr;
    QVector<GridItem> m_items;
    int m_artSize = 200;
};

class AlbumGridDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit AlbumGridDelegate(ArtCache* artCache, int* artSizePtr, QListView* view, QObject* parent = nullptr);

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

private:
    ArtCache* m_artCache = nullptr;
    int* m_artSizePtr = nullptr;
    QListView* m_view = nullptr;
};

class AlbumGridView : public QListView {
    Q_OBJECT
public:
    explicit AlbumGridView(ArtCache* artCache, QWidget* parent = nullptr);

    void setAlbums(const QVector<Album>& albums, bool showHeaders = false, const QString& groupMode = QString());
    void setArtworkSize(int sizePx);
    int artworkSize() const { return m_artSize; }
    static void setSquareCovers(bool square);
    static bool squareCovers();
    static void setShowBadges(bool show);
    static bool showBadges();
    void setAvailableAlbumTypes(const QStringList& types) { m_customAlbumTypes = types; }
    void setAvailablePlaylists(const QVector<QPair<QString, QString>>& playlists) { m_playlists = playlists; }
    void setInboxMode(bool inbox) { m_inboxMode = inbox; }
    QVector<Album> selectedAlbums() const;

signals:
    void albumClicked(const honeycomb::Album& album);
    void albumActivated(const honeycomb::Album& album);
    void albumPlayNextRequested(const honeycomb::Album& album);
    void albumQueueRequested(const honeycomb::Album& album);
    void albumsActivated(const QVector<honeycomb::Album>& albums);
    void albumsPlayNextRequested(const QVector<honeycomb::Album>& albums);
    void albumsQueueRequested(const QVector<honeycomb::Album>& albums);
    void editAlbumsTagsRequested(const QVector<honeycomb::Album>& albums);
    void combineAlbumsRequested(const QVector<honeycomb::Album>& albums);
    void promoteAlbumsFromInboxRequested(const QVector<honeycomb::Album>& albums);
    void startRadioFromAlbumRequested(const honeycomb::Album& album);
    void albumsAddToPlaylistRequested(const QVector<honeycomb::Album>& albums, const QString& playlistId);
    void albumsAddToNewPlaylistRequested(const QVector<honeycomb::Album>& albums);
    void findArtistRequested(const QString& artist);
    void albumTypeChangeRequested(const honeycomb::Album& album, const QString& albumType);
    void editAlbumTagsRequested(const honeycomb::Album& album);
    void autoTagAlbumRequested(const honeycomb::Album& album);
    void autoTagFromFilenameAlbumRequested(const honeycomb::Album& album);
    void batchTagToolsAlbumRequested(const honeycomb::Album& album);
    void batchTagToolsAlbumsRequested(const QVector<honeycomb::Album>& albums);
    void setCustomTagAlbumRequested(const honeycomb::Album& album);
    void setCustomTagAlbumsRequested(const QVector<honeycomb::Album>& albums);
    void organizeAlbumRequested(const honeycomb::Album& album);
    void organizeAlbumsRequested(const QVector<honeycomb::Album>& albums);
    void convertAlbumRequested(const honeycomb::Album& album);
    void convertAlbumsRequested(const QVector<honeycomb::Album>& albums);
    void pickLocalCoverArtRequested(const honeycomb::Album& album);
    void searchCoverArtRequested(const honeycomb::Album& album);
    void analyzeReplayGainAlbumRequested(const honeycomb::Album& album);
    void analyzeReplayGainAlbumsRequested(const QVector<honeycomb::Album>& albums);
    void analyzeDynamicRangeAlbumRequested(const honeycomb::Album& album);
    void verifyIntegrityAlbumsRequested(const QVector<honeycomb::Album>& albums);
    void copyAlbumsToFolderRequested(const QVector<honeycomb::Album>& albums);
    void albumAddToPlaylistRequested(const honeycomb::Album& album, const QString& playlistId);
    void albumAddToNewPlaylistRequested(const honeycomb::Album& album);
    void artworkSizeChanged(int newSizePx);

protected:
    void wheelEvent(QWheelEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    ArtCache* m_artCache = nullptr;
    AlbumGridModel* m_model = nullptr;
    int m_artSize = 200;
    bool m_showHeaders = false;
    bool m_inboxMode = false;
    QStringList m_customAlbumTypes;
    QVector<QPair<QString, QString>> m_playlists;
};

} // namespace honeycomb
