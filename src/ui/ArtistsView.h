#pragma once

#include "core/Track.h"
#include "services/ArtistImageCache.h"
#include "ui/ArtCache.h"

#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTimer>
#include <QTreeWidget>
#include <QVector>
#include <QWidget>

namespace honeycomb {

class ArtistsView : public QWidget {
    Q_OBJECT
public:
    explicit ArtistsView(ArtCache* artCache,
                         ArtistImageCache* artistImages,
                         QWidget* parent = nullptr);

    void setTracks(const QVector<Track>& tracks);

signals:
    void playTracksRequested(const QVector<Track>& tracks, int startIndex);
    void queueTracksRequested(const QVector<Track>& tracks, bool playNext);

private:
    struct ArtistGroup {
        QString name;
        QString artHash;
        QString samplePath;
        QVector<Track> tracks;
        int albumCount = 0;
    };

    void rebuildArtistList();
    void hydrateNextBatch();
    void selectArtist(const QString& artistKey);
    void onArtistImageReady(const QString& artistName, const QPixmap& px);
    void showArtistContextMenu(const QPoint& pos);

    ArtCache* m_artCache = nullptr;
    ArtistImageCache* m_artistImages = nullptr;

    QLineEdit* m_filterEdit = nullptr;
    QListWidget* m_artistList = nullptr;
    QLabel* m_bannerPic = nullptr;
    QLabel* m_bannerLogo = nullptr;
    QLabel* m_bannerTitle = nullptr;
    QLabel* m_bannerMeta = nullptr;
    QPushButton* m_playAllBtn = nullptr;
    QPushButton* m_shuffleBtn = nullptr;
    QPushButton* m_setPicBtn = nullptr;
    QPushButton* m_setLogoBtn = nullptr;
    QTreeWidget* m_discogTree = nullptr;

    QTimer* m_hydrateTimer = nullptr;
    int m_hydrateIndex = 0;
    int m_autoFetchQueued = 0;

    QVector<Track> m_allTracks;
    QHash<QString, ArtistGroup> m_groups;
    QStringList m_sortedKeys;
    QString m_selectedKey;
    QString m_typeFilter; // empty = All
    QVector<QPushButton*> m_typePillButtons;
    QVector<Track> m_currentArtistTracks;
};

} // namespace honeycomb
