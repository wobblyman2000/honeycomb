#pragma once

#include "core/Track.h"
#include "services/ArtistImageCache.h"
#include "ui/AlbumGridView.h"
#include "ui/ArtCache.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QNetworkAccessManager>
#include <QPushButton>
#include <QSlider>
#include <QStackedWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QVector>
#include <QWidget>

namespace honeycomb {

class Database;

class ArtistsView : public QWidget {
    Q_OBJECT
public:
    explicit ArtistsView(ArtCache* artCache,
                         ArtistImageCache* artistImages,
                         QWidget* parent = nullptr);

    void setDatabase(Database* db) { m_db = db; }
    void setTracks(const QVector<Track>& tracks);
    void jumpToArtist(const QString& artistName);
    AlbumGridView* albumGrid() const { return m_albumGrid; }

signals:
    void playTracksRequested(const QVector<Track>& tracks, int startIndex);
    void queueTracksRequested(const QVector<Track>& tracks, bool playNext);

private:
    struct ArtistGroup {
        QString name;
        QString artHash;
        QString samplePath;
        QVector<Track> tracks;
        QVector<Track> appearsOnTracks;
        int albumCount = 0;
        int64_t totalDurationMs = 0;
    };

    void rebuildArtistList();
    void hydrateNextBatch();
    void selectArtist(const QString& artistKey);
    void rebuildTypePills(const QMap<QString, int>& typeCounts, int totalAlbums, int appearsOnAlbums = 0);
    void rebuildLinksBar(const QString& artistName);
    void openAddLinkDialog();
    void fetchMembersFromMusicBrainz();
    void setDisplayMode(bool coversMode);
    void onArtistImageReady(const QString& artistName, const QPixmap& px);
    void onArtistLogoReady(const QString& artistName, const QPixmap& px);
    void showArtistContextMenu(const QPoint& pos);

    ArtCache* m_artCache = nullptr;
    ArtistImageCache* m_artistImages = nullptr;
    Database* m_db = nullptr;
    QNetworkAccessManager* m_nam = nullptr;

    // Left artist browser
    QLineEdit* m_filterEdit = nullptr;
    QComboBox* m_artistSortCombo = nullptr;
    QListWidget* m_artistList = nullptr;
    QLabel* m_artistCountLabel = nullptr;

    // Right artist hero banner
    QLabel* m_bannerPic = nullptr;
    QLabel* m_bannerLogo = nullptr;
    QLabel* m_bannerTitle = nullptr;
    QLabel* m_bannerMeta = nullptr;
    QLabel* m_bannerGenres = nullptr;
    QPushButton* m_playAllBtn = nullptr;
    QPushButton* m_shuffleBtn = nullptr;
    QPushButton* m_queueAllBtn = nullptr;
    QPushButton* m_setPicBtn = nullptr;
    QPushButton* m_setLogoBtn = nullptr;
    QPushButton* m_addLinkBtn = nullptr;
    QPushButton* m_fetchMembersBtn = nullptr;

    // Band members / Member of / Related Artists strip
    QWidget* m_linksBar = nullptr;
    QHBoxLayout* m_linksLayout = nullptr;
    QLabel* m_linksStatusLabel = nullptr;

    // Controls bar: type pills + covers/tracks toggle + sort + cover zoom slider
    QWidget* m_pillContainer = nullptr;
    QHBoxLayout* m_pillLayout = nullptr;
    QPushButton* m_coversModeBtn = nullptr;
    QPushButton* m_tracksModeBtn = nullptr;
    QComboBox* m_albumSortCombo = nullptr;
    QLabel* m_zoomLabel = nullptr;
    QSlider* m_coverSizeSlider = nullptr;

    // Discography content stack: 0 = Large Album Covers Grid, 1 = Albums & Tracks Tree
    QStackedWidget* m_contentStack = nullptr;
    AlbumGridView* m_albumGrid = nullptr;
    QTreeWidget* m_discogTree = nullptr;

    QTimer* m_hydrateTimer = nullptr;
    int m_hydrateIndex = 0;
    int m_autoFetchQueued = 0;

    QVector<Track> m_allTracks;
    QHash<QString, ArtistGroup> m_groups;
    QStringList m_sortedKeys;
    QString m_selectedKey;
    QString m_typeFilter; // empty = All
    bool m_coversMode = true;
    QVector<QPushButton*> m_typePillButtons;
    QVector<Track> m_currentArtistTracks;
};

} // namespace honeycomb
