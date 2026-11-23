#pragma once

#include "core/CustomTagsManager.h"
#include "core/Track.h"
#include "ui/ArtCache.h"

#include <QComboBox>
#include <QListWidget>
#include <QPushButton>
#include <QVector>
#include <QWidget>

namespace honeycomb {

class ThumbnailBrowser : public QWidget {
    Q_OBJECT
public:
    explicit ThumbnailBrowser(ArtCache* artCache, QWidget* parent = nullptr);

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

    ArtCache* m_artCache = nullptr;
    QComboBox* m_categoryCombo = nullptr;
    QComboBox* m_sizeCombo = nullptr;
    QPushButton* m_clearBtn = nullptr;
    QListWidget* m_tileList = nullptr;

    QVector<Track> m_tracks;
    QVector<VirtualTagDef> m_virtualDefs;
    QString m_selectedCategory = "decade";
    QString m_selectedValue;
    int m_thumbPx = 76;
};

} // namespace honeycomb
