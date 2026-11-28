#pragma once

#include "core/CustomTagsManager.h"
#include "core/Track.h"
#include "services/ArtistImageCache.h"
#include "ui/ArtCache.h"

#include <QComboBox>
#include <QListWidget>
#include <QPushButton>
#include <QTimer>
#include <QVector>
#include <QWidget>

namespace honeycomb {

class ThumbnailBrowser : public QWidget {
    Q_OBJECT
public:
    explicit ThumbnailBrowser(ArtCache* artCache, QWidget* parent = nullptr);

    void setArtistImageCache(ArtistImageCache* cache);
    void setVerticalMode(bool vertical);
    bool isVerticalMode() const { return m_verticalMode; }
    void refreshIcons();
    void setTracks(const QVector<Track>& tracks);
    void reloadCategories();
    void clearSelection();

    bool hasActiveFilter() const { return !m_selectedValue.isEmpty(); }
    QString activeFilterSummary() const;
    bool matchesTrack(const Track& t) const;

signals:
    void filterChanged();
    void manageTagsRequested();

private:
    QStringList valuesForTrack(const Track& t, const QString& categoryKey) const;
    void rebuildTiles();
    void applyTileSize();
    void hydrateNextBatch();
    void onArtworkLoaded(const QString& artHash, int sizePx);
    void updateArtistTile(const QString& artistName, const QPixmap& px);
    void showTileContextMenu(const QPoint& pos);

    ArtCache* m_artCache = nullptr;
    ArtistImageCache* m_artistImageCache = nullptr;
    QComboBox* m_categoryCombo = nullptr;
    QComboBox* m_sizeCombo = nullptr;
    QPushButton* m_clearBtn = nullptr;
    QListWidget* m_tileList = nullptr;
    QTimer* m_hydrateTimer = nullptr;
    int m_hydrateIndex = 1;
    int m_autoFetchQueued = 0;

    QVector<Track> m_tracks;
    QVector<VirtualTagDef> m_virtualDefs;
    QString m_selectedCategory = "albumArtist";
    QString m_selectedValue;
    int m_thumbPx = 64;
    bool m_verticalMode = true;
};

} // namespace honeycomb
