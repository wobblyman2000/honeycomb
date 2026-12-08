#pragma once

#include "audio/AudioEngine.h"
#include "cast/CastController.h"
#include "cast/CastDiscovery.h"
#include "core/Collection.h"
#include "core/EmbeddedArtHelper.h"
#include "db/Database.h"
#include "linux/MprisService.h"
#include "scanner/LibraryScanner.h"
#include "services/ArtistBioFetcher.h"
#include "services/ArtistImageCache.h"
#include "services/LyricsFetcher.h"
#include "services/ScrobbleService.h"
#include "services/WebRemoteServer.h"
#include "ui/AlbumGridView.h"
#include "ui/AlbumTracksView.h"
#include "ui/ArtCache.h"
#include "ui/ArtistsView.h"
#include "ui/AudiobooksPage.h"
#include "ui/AutoDjDialog.h"
#include "ui/ColumnBrowser.h"
#include "ui/CompactPlayerWindow.h"
#include "ui/DspSleepDialog.h"
#include "ui/FolderTreePage.h"
#include "ui/LyricsReader.h"
#include "ui/MiniPlayerWindow.h"
#include "ui/MusicExplorerPage.h"
#include "ui/NowPlayingPage.h"
#include "ui/QueueStyleDialog.h"
#include "ui/RadioPodcastPages.h"
#include "ui/SpectrumWidget.h"
#include "ui/StarRatingWidget.h"
#include "ui/StatsHistoryPage.h"
#include "ui/TheaterWindow.h"
#include "ui/ThemeManager.h"
#include "ui/ThumbnailBrowser.h"
#include "ui/TrackTableView.h"
#include "ui/VuMeterWidget.h"
#include "ui/WaveformWidget.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMap>
#include <QPushButton>
#include <QShortcut>
#include <QSlider>
#include <QSplitter>
#include <QStackedWidget>
#include <QSystemTrayIcon>
#include <QTabBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QVector>

namespace honeycomb {

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void setupUi();
    void saveSession();
    void restoreSession();
    void toggleWebRemote();
    void cycleAbLoop();
    void notifyTrackChange(const Track& t);
    void setupTrayAndMpris(const QString& artCacheDir);
    void loadCollectionsSidebar();
    void activateCollection(const QString& id);
    void activatePlaylist(const QString& id);
    void refreshCurrentView(bool resetColumnBrowser = true);
    void saveCurrentCollectionViewState();
    RuleGroup effectiveRules(const Collection& active) const;
    QVector<Track> queryTracksForAlbum(const Collection& active, const Album& album) const;
    void groupTracksAsSinglesChart(const QVector<Track>& tracks);
    void combineAlbumsAsMultiDisc(const QVector<Album>& albums);
    void openCommandPalette();
    void openDuplicateFinder();
    QStringList findAlbumExtraFiles(const QString& sampleTrackPath) const;
    void openBookletOrNotes(const QStringList& files);
    void startSmartRadioFromAlbum(const Album& album);
    void saveShiftedLrcOffset(int64_t offsetMs);
    void optimizeDatabase();
    void copyTracksToFolder(const QVector<Track>& tracks);
    void exportEmbeddedArtToFolders();
    void embedFolderArtIntoFiles();
    void openAudioIntegrityDialog(const QVector<Track>& tracks = {});
    void openBatchArtistLinksDialog();
    void openCratePickerDialog();
    void openIncompleteAlbumsDialog();
    void syncRatingsToAudioFiles();
    void openQueueStyleDialog();
    void openArtistInArtistView(const QString& artistName);

    void openAlbumDrawer(const Album& album);
    void closeAlbumDrawer();

    void enterTheaterMode();
    void exitTheaterMode();
    void enterMiniPlayer();
    void exitMiniPlayer();
    void updateSidebarLyrics(int64_t posMs);

    void playQueue(const QVector<Track>& tracks, int startIndex);
    void playNextTrack(const Track& track);
    void playNextTracks(const QVector<Track>& tracks);
    void enqueueTrack(const Track& track);
    void findArtist(const QString& artist);
    void findTrack(const QString& title);
    void openTagEditor(const QVector<Track>& tracks);
    void openAutoTagger(const QVector<Track>& tracks);
    void openAutoTagFromFilename(const QVector<Track>& tracks);
    void openBatchTagTools(const QVector<Track>& tracks);
    void openCustomTagsDialog();
    void assignCustomTagToTracks(const QVector<Track>& tracks);
    void openAutoOrganize(const QVector<Track>& tracks);
    void openConverter(const QVector<Track>& tracks);
    void openEqualizer();
    void openCoverArtSearch(const Album& album);
    void reloadCurrentLyrics();
    void openReplayGainScanner(const QVector<Track>& tracks);
    void openDeviceSyncDialog();
    void backupLibrary();
    void restoreLibrary();
    bool createBackupArchive(const QString& destPath, int* dbCountOut = nullptr,
                             bool* bundledConfOut = nullptr, int* thumbCountOut = nullptr);
    bool restoreBackupFromFile(const QString& archivePath);
    void openBackupManager();
    void runAutoBackupIfDue();
    void openTagCleanupDialog();
    void togglePartyMode();
    bool checkPartyModeAllowed();
    void openShortcutsDialog();
    void setupShortcuts();
    void reloadShortcuts();
    void addBookmarkAtCurrentPos();
    void addBookmarkAtTime(double posSec);
    void refreshWaveformBookmarks();
    void rebuildBookmarksMenu(QMenu* menu);
    void openScrobbleSettings();
    void openLibraryHealthDialog();
    void openCdRipperDialog();
    void openDspSleepDialog();
    void openAppearanceDialog();
    void openPlaylistMixerDialog();
    void openBpmAnalyzer(const QVector<Track>& tracks = QVector<Track>());
    void openBatchCoverArtDialog();
    void openLyricsEditor();
    void onSaveSearchAsSmartPlaylist();
    void openAcoustIdDialog(const QVector<Track>& tracks = QVector<Track>());
    void openHighlightRulesDialog();
    void openAutoRateDialog();
    void autoNumberTracks(const QVector<Track>& tracks);
    void toggleCompactPlayer();
    void embedExtraPictureForCurrentTrack();
    void setupMenuBar();
    void applyUiPreferences(const UiPreferences& prefs);
    void applyThumbBrowserOrientation(bool vertical);
    void applyDrawerArtSide(const QString& side);
    void applyAdaptivePanelTint(QWidget* panel, const QString& objectName, const QPixmap& art, const QString& defaultStyle);
    void playMoreLikeThis(const Track& seed);
    void jumpToPlayingTrack();
    void saveQueueAsPlaylist();
    void applyUiDensity(int rowHeightPx);
    void activateNowPlaying();
    void activateAudiobooks();
    void setScanNewToInbox(bool enabled);
    void applySleepTimerConfig(const SleepTimerConfig& cfg);
    void triggerSleepTimerExpiry();
    void applyLayoutPreset(const QString& presetName);
    void rebuildLayoutPresetsMenu(QMenu* menu);

    struct BrowseTabState {
        QString title = "All Music";
        QString collectionId;
        QString playlistId;
        bool isNowPlaying = false;
        bool isInbox = false;
        bool isAudiobooks = false;
        bool isRadio = false;
        bool isPodcasts = false;
        bool isExplorer = false;
        bool isStats = false;
        bool isFolders = false;
        QString searchText;
    };
    void openNewBrowseTab(const QString& title = "All Music");
    void closeBrowseTab(int index);
    void saveCurrentTabState();
    void restoreBrowseTab(int index);
    void updateCurrentTabTitle(const QString& title);

    void playTrackAtIndex(int index);
    void preloadNextGaplessTrack();
    void onGaplessTrackAdvanced();
    void pushQueueUndoSnapshot();
    void undoQueueChange();
    void exportLibraryReport();
    void playNext();
    bool playNextAlbumInCollection();
    void playPrev();
    void fillAutoDjQueue(bool autoStartIfEmpty = false);
    void openAutoDjSettings();
    void updateNowPlayingPanel(const Track& t);
    void refreshQueueWidget();

    void onAddMusicFolder();
    void openLibraryFoldersDialog();
    void onNewCollection();
    void onNewCollectionInFolder(const QString& folderName);
    void onNewCollectionFolder();
    void moveCollectionToFolder(const QString& colId, const QString& folderName);
    void setCollectionThumbnail(const QString& colId);
    void clearCollectionThumbnail(const QString& colId);
    QStringList collectionFolders() const;
    void saveCollectionFolders(const QStringList& folders);
    bool isCollectionFolderCollapsed(const QString& folder) const;
    void toggleCollectionFolderCollapsed(const QString& folder);
    QIcon buildCollectionThumbnailIcon(const QString& iconPath) const;
    QString cacheCollectionThumbnail(const QString& colId, const QString& srcImagePath);
    void onNewPlaylist(const QStringList& initialPaths = QStringList());
    void onImportM3U();
    void onExportM3U(const QString& playlistId);
    void onExportPlaylistWithFiles(const QString& playlistId);
    void onEditCurrentCollection();
    void onDeleteCurrentCollection();

    struct LibraryProfile {
        QString id;
        QString name;
        QString dbPath;
    };
    void loadLibraryProfiles();
    void saveLibraryProfiles() const;
    void rebuildLibraryMenu();
    void switchLibrary(const QString& id);
    void onNewLibrary();
    void onRenameLibrary();
    void onDeleteLibrary();
    void activateInbox();
    void onScanFolderToInbox();

    void rebuildCastMenu();
    void startCastToDevice(const CastDevice& dev);
    void stopCasting(bool resumeLocal);
    QString artFileForHash(const QString& artHash) const;
    void activeTogglePause();
    void activeSetPaused(bool paused);
    void activeStop();
    void activeSeekSeconds(double pos);
    void activeSetVolume(int vol);
    AudioEngine::State activePlaybackState() const;

    struct NavState {
        QString collectionId;
        QString playlistId;
        QString searchText;
        int viewMode = 0;
        int sortOrder = 0;
    };
    void pushNavHistory();
    void navigateBack();
    void navigateForward();
    void applyNavState(const NavState& st);
    void updateStatusSelection(const QString& text);

    Database m_db;
    QString m_dataDir;
    QString m_artCacheDir;
    QVector<LibraryProfile> m_libraries;
    QString m_activeLibraryId;
    bool m_viewingInbox = false;
    ArtCache* m_artCache = nullptr;
    LibraryScanner* m_scanner = nullptr;
    AudioEngine* m_audio = nullptr;
    CastDiscovery* m_castDiscovery = nullptr;
    CastController* m_cast = nullptr;
    QVector<CastDevice> m_castDevices;
    bool m_castingActive = false;
    ScrobbleService* m_scrobble = nullptr;
    qint64 m_trackStartedEpoch = 0;
    bool m_scrobbledCurrent = false;
    QTimer* m_sleepTimer = nullptr;
    QTimer* m_sleepFadeTimer = nullptr;
    SleepTimerConfig m_sleepConfig;
    int m_sleepTracksRemaining = 0;
    int m_sleepFadeSavedVol = 80;
    int m_sleepFadeStepsLeft = 0;
    bool m_sleepAfterTrack = false;
    bool m_minimizeToTray = false;
    bool m_forceQuit = false;
    MprisService* m_mpris = nullptr;
    QSystemTrayIcon* m_trayIcon = nullptr;
    QAction* m_trayNowPlayingAct = nullptr;
    TheaterWindow* m_theater = nullptr;
    MiniPlayerWindow* m_miniPlayer = nullptr;
    CompactPlayerWindow* m_compactPlayer = nullptr;

    QVector<Collection> m_collections;
    QString m_activeCollectionId;
    QVector<Database::Playlist> m_playlists;
    QString m_activePlaylistId;

    // Navigation history
    QVector<NavState> m_navHistory;
    int m_navIndex = -1;
    bool m_navigating = false;

    // Left Sidebar
    QWidget* m_leftPane = nullptr;
    QPushButton* m_libraryBtn = nullptr;
    QMenu* m_libraryMenu = nullptr;
    QListWidget* m_sidebarList = nullptr;
    QPoint m_sidebarDragStartPos;
    QString m_sidebarDragColId;
    QLabel* m_scanStatusLabel = nullptr;
    QWidget* m_inboxBar = nullptr;
    QCheckBox* m_inboxQuarantineCheck = nullptr;
    QCheckBox* m_inboxAutoOrganizeCheck = nullptr;
    bool m_scanNewToInbox = false;

    // Center Top Bar, Column Browser & Views
    QPushButton* m_backBtn = nullptr;
    QPushButton* m_fwdBtn = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QPushButton* m_colBrowserBtn = nullptr;
    QPushButton* m_thumbBrowserBtn = nullptr;
    QPushButton* m_groupByFolderBtn = nullptr;
    QComboBox* m_viewModeCombo = nullptr;
    QComboBox* m_sortCombo = nullptr;
    QSlider* m_artZoomSlider = nullptr;
    QPushButton* m_editColBtn = nullptr;
    QPushButton* m_panelsBtn = nullptr;
    QAction* m_actLeftSidebar = nullptr;
    QAction* m_actRightSidebar = nullptr;
    QAction* m_actColBrowser = nullptr;
    QAction* m_actThumbBrowser = nullptr;
    QAction* m_actNpArt = nullptr;
    QAction* m_actWaveform = nullptr;
    QAction* m_actSpectrum = nullptr;
    QAction* m_actQueueLyrics = nullptr;
    QAction* m_actStatusBar = nullptr;
    QAction* m_actAlphaBar = nullptr;
    QAction* m_actNotify = nullptr;
    QAction* m_actShowMenuBar = nullptr;
    bool m_notifyTrackChange = true;
    QTimer* m_artRotateTimer = nullptr;
    QVector<EmbeddedArtImage> m_embeddedArts;
    int m_embeddedArtIdx = 0;
    bool m_rotateEmbeddedArt = true;
    bool m_showQueueArtwork = true;
    bool m_autoTheaterMode = false;
    int m_autoTheaterSeconds = 30;
    bool m_autoTheaterDismissedForTrack = false;
    QTimer* m_autoTheaterTimer = nullptr;
    bool m_adaptivePanelTint = true;

    QWidget* m_alphaBar = nullptr;
    QString m_alphaFilter; // "", "#", or "A".."Z"
    QVector<QPushButton*> m_alphaButtons;

    QSplitter* m_mainSplitter = nullptr;
    QVBoxLayout* m_thumbTopSlot = nullptr;
    QSplitter* m_thumbCenterSplitter = nullptr;
    ThumbnailBrowser* m_thumbBrowser = nullptr;
    ColumnBrowser* m_colBrowser = nullptr;
    QStackedWidget* m_viewStack = nullptr;
    AlbumGridView* m_albumGrid = nullptr;
    AlbumTracksView* m_albumTracks = nullptr;
    TrackTableView* m_trackTable = nullptr;
    ArtistsView* m_artistsView = nullptr;
    RadioPage* m_radioPage = nullptr;
    PodcastPage* m_podcastPage = nullptr;
    AudiobooksPage* m_audiobooksPage = nullptr;
    NowPlayingPage* m_nowPlayingPage = nullptr;
    MusicExplorerPage* m_explorerPage = nullptr;
    StatsHistoryPage* m_statsPage = nullptr;
    FolderTreePage* m_folderPage = nullptr;
    LyricsFetcher* m_lyricsFetcher = nullptr;
    WebRemoteServer* m_webRemote = nullptr;
    QAction* m_actWebRemote = nullptr;

    // Album Grid Inline Track Drawer
    QWidget* m_albumDrawer = nullptr;
    QHBoxLayout* m_drawerOuterLayout = nullptr;
    QWidget* m_drawerContentPane = nullptr;
    QLabel* m_drawerArt = nullptr;
    QLabel* m_drawerTitle = nullptr;
    QLabel* m_drawerSub = nullptr;
    QPushButton* m_drawerBookletBtn = nullptr;
    QStringList m_drawerBookletFiles;
    QStringList m_currentTrackBookletFiles;
    QTableWidget* m_drawerTable = nullptr;
    QTableWidget* m_drawerTable2 = nullptr;
    Album m_drawerAlbum;
    QVector<Track> m_drawerTracks;
    QVector<int> m_drawerRowToTrack;
    QVector<int> m_drawerRowToTrack2;

    // Right Sidebar (Now Playing + Queue / Lyrics / Details)
    QWidget* m_rightPane = nullptr;
    QTabWidget* m_rightTabs = nullptr;
    QLabel* m_npArtLabel = nullptr;
    QLabel* m_npLogoLabel = nullptr;
    QLabel* m_npTitleLabel = nullptr;
    QLabel* m_npArtistLabel = nullptr;
    QLabel* m_npAlbumLabel = nullptr;
    QLabel* m_npFormatLabel = nullptr;
    StarRatingWidget* m_npRating = nullptr;
    QPushButton* m_npLoveBtn = nullptr;
    WaveformWidget* m_waveform = nullptr;
    SpectrumWidget* m_spectrum = nullptr;
    QPushButton* m_autoDjBtn = nullptr;
    QLineEdit* m_queueFilterEdit = nullptr;
    QListWidget* m_queueList = nullptr;
    QueueDisplayConfig m_queueStyle;
    QueueItemDelegate* m_queueDelegate = nullptr;
    QPushButton* m_fetchLyricsBtn = nullptr;
    QPushButton* m_autoLyricsBtn = nullptr;
    QLabel* m_lyricsStatusLabel = nullptr;
    QListWidget* m_sidebarLyricsList = nullptr;
    QLabel* m_detailsLabel = nullptr;
    ArtistBioFetcher* m_bioFetcher = nullptr;
    ArtistImageCache* m_artistImageCache = nullptr;
    QLabel* m_bioPhotoLabel = nullptr;
    QLabel* m_bioTextLabel = nullptr;
    QString m_lastBioArtist;
    QPixmap m_currentFanart;
    LyricsData m_currentLyrics;
    int64_t m_lyricsOffsetMs = 0;
    int m_sidebarActiveLyric = -1;

    // Selection & Queue Status Bar
    QWidget* m_statusBar = nullptr;
    QLabel* m_statusLeftLabel = nullptr;
    QLabel* m_statusRightLabel = nullptr;

    // Bottom Transport Bar
    QPushButton* m_playPauseBtn = nullptr;
    QPushButton* m_shuffleBtn = nullptr;
    QPushButton* m_repeatBtn = nullptr;
    QPushButton* m_stopAfterBtn = nullptr;
    QAction* m_actStopAfterCurrent = nullptr;
    QPushButton* m_queueUndoBtn = nullptr;
    QPushButton* m_abLoopBtn = nullptr;
    double m_loopA = -1.0;
    double m_loopB = -1.0;
    QLabel* m_transportTrackLabel = nullptr;
    StarRatingWidget* m_transportRating = nullptr;
    QSlider* m_seekSlider = nullptr;
    QLabel* m_timeLabel = nullptr;
    QSlider* m_volumeSlider = nullptr;
    VuMeterWidget* m_vuMeter = nullptr;
    QPushButton* m_castBtn = nullptr;
    QMenu* m_castMenu = nullptr;

    // Playback Queue State
    QVector<Track> m_queue;
    QVector<QPair<QVector<Track>, int>> m_queueUndoStack;
    int m_queueIndex = -1;
    double m_currentPosSec = 0.0;
    double m_currentDurationSec = 0.0;
    bool m_userSeeking = false;
    bool m_shuffle = false;
    bool m_repeat = false;
    bool m_stopAfterCurrent = false;
    bool m_showAlbumGroupHeaders = false;
    bool m_autoDj = false;
    bool m_continueNextAlbum = false;
    bool m_shuffleAlbums = false;
    AutoDjConfig m_autoDjConfig;

    // Party Mode (Kiosk Lock)
    bool m_partyMode = false;
    QString m_partyPin;
    QAction* m_actPartyMode = nullptr;
    QPushButton* m_newColBtn = nullptr;
    QPushButton* m_addFolderBtn = nullptr;
    QPushButton* m_rescanBtn = nullptr;

    // Multi-Tab Browsing & Shortcuts & Resume
    QTabBar* m_browseTabs = nullptr;
    QVector<BrowseTabState> m_tabStates;
    bool m_switchingTab = false;
    QMap<QString, QShortcut*> m_shortcuts;
    double m_lastResumeSavedSec = 0.0;
};

} // namespace honeycomb
