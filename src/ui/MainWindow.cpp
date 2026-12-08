#include "MainWindow.h"
#include "AcoustIdDialog.h"
#include "AlbumExtrasDialog.h"
#include "AppIcon.h"
#include "AppearanceDialog.h"
#include "AudioIntegrityDialog.h"
#include "AutoOrganizeDialog.h"
#include "AutoRateDialog.h"
#include "AutoTagDialog.h"
#include "AutoTagFilenameDialog.h"
#include "BatchArtistLinksDialog.h"
#include "BatchCoverArtDialog.h"
#include "BatchTagToolsDialog.h"
#include "BpmAnalyzerDialog.h"
#include "CdRipperDialog.h"
#include "CommandPaletteDialog.h"
#include "ConvertDialog.h"
#include "CoverArtDialog.h"
#include "CratePickerDialog.h"
#include "CustomTagsDialog.h"
#include "DeviceSyncDialog.h"
#include "DuplicateFinderDialog.h"
#include "DynamicRangeDialog.h"
#include "EqualizerDialog.h"
#include "HelpDialog.h"
#include "HighlightRulesDialog.h"
#include "IncompleteAlbumsDialog.h"
#include <taglib/fileref.h>
#include <taglib/tpropertymap.h>
#include "LibraryHealthDialog.h"
#include "LyricsEditorDialog.h"
#include "PlaylistMixerDialog.h"
#include "ReplayGainDialog.h"
#include "RuleBuilderDialog.h"
#include "ShortcutsDialog.h"
#include "TagCleanupDialog.h"
#include "TagEditorDialog.h"
#include "ThemeManager.h"

#include <QActionGroup>
#include <QProcess>
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QColorDialog>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QDateTime>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QDrag>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QUrl>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressDialog>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>

namespace honeycomb {

namespace {

QString formatSec(double secs) {
    if (secs < 0) secs = 0;
    const int s = static_cast<int>(secs);
    return QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
}

QString formatMs(int64_t ms) {
    const int64_t secs = ms / 1000;
    return QString("%1:%2").arg(secs / 60).arg(secs % 60, 2, 10, QChar('0'));
}

} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle("Honeycomb");
    resize(1420, 880);

    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/art";
    m_dataDir = dataDir;
    m_artCacheDir = cacheDir;
    QDir().mkpath(dataDir);
    QDir().mkpath(cacheDir);

    loadLibraryProfiles();
    QString activeDb = dataDir + "/honeycomb.db";
    for (const auto& lib : m_libraries) {
        if (lib.id == m_activeLibraryId) {
            activeDb = lib.dbPath;
            break;
        }
    }
    m_db.open(activeDb);
    Database::setIgnoreLeadingArticles(
        QSettings("Honeycomb", "Honeycomb").value("ui/ignoreLeadingArticles", true).toBool());
    m_autoDjConfig = AutoDjConfig::load();
    m_artCache = new ArtCache(cacheDir, this);
    m_artistImageCache = new ArtistImageCache(cacheDir, this);
    connect(m_artistImageCache, &ArtistImageCache::batchProgress, this,
            [this](int done, int total, const QString& artist) {
                if (m_scanStatusLabel) {
                    m_scanStatusLabel->setText(
                        QString("Fetching artist pictures: %1 / %2 (%3)").arg(done).arg(total).arg(artist));
                }
            });
    connect(m_artistImageCache, &ArtistImageCache::batchFinished, this,
            [this](int fetched, int total) {
                if (m_scanStatusLabel) {
                    m_scanStatusLabel->setText(
                        total == 0
                            ? QString("All artist pictures are already cached.")
                            : QString("Artist pictures done: %1 of %2 fetched.").arg(fetched).arg(total));
                }
            });
    m_scanner = new LibraryScanner(&m_db, cacheDir, this);
    m_scanNewToInbox = QSettings("Honeycomb", "Honeycomb").value("library/scanNewToInbox", false).toBool();
    m_scanner->setNewFilesToInbox(m_scanNewToInbox);
    m_audio = new AudioEngine(this);
    m_castDiscovery = new CastDiscovery(this);
    m_cast = new CastController(this);
    m_scrobble = new ScrobbleService(this);
    m_sleepTimer = new QTimer(this);
    m_sleepTimer->setSingleShot(true);
    connect(m_sleepTimer, &QTimer::timeout, this, &MainWindow::triggerSleepTimerExpiry);

    m_sleepFadeTimer = new QTimer(this);
    m_sleepFadeTimer->setInterval(200);
    connect(m_sleepFadeTimer, &QTimer::timeout, this, [this]() {
        --m_sleepFadeStepsLeft;
        if (m_sleepFadeStepsLeft > 0) {
            const int v = qMax(0, (m_sleepFadeSavedVol * m_sleepFadeStepsLeft) / 50);
            activeSetVolume(v);
            return;
        }
        m_sleepFadeTimer->stop();
        if (m_sleepConfig.postAction == 0) {
            activeSetPaused(true);
        } else {
            activeStop();
        }
        activeSetVolume(m_sleepFadeSavedVol);
        if (m_volumeSlider) {
            m_volumeSlider->blockSignals(true);
            m_volumeSlider->setValue(m_sleepFadeSavedVol);
            m_volumeSlider->blockSignals(false);
        }
        m_sleepConfig.enabled = false;
        m_scanStatusLabel->setText("Sleep timer finished.");
        if (m_sleepConfig.postAction == 2) {
            m_forceQuit = true;
            qApp->quit();
        }
    });

    setupUi();
    setupMenuBar();
    applyUiPreferences(ThemeManager::loadPreferences());
    setupShortcuts();
    setupTrayAndMpris(cacheDir);
    loadCollectionsSidebar();

    if (!m_collections.isEmpty()) {
        activateCollection(m_collections.first().id);
    }

    // Scanner signals
    connect(m_scanner, &LibraryScanner::scanStarted, this, [this]() {
        m_scanStatusLabel->setText("Scanning library...");
    });
    connect(m_scanner, &LibraryScanner::scanProgress, this, [this](int count, const QString& file) {
        m_scanStatusLabel->setText(QString("Scanned %1: %2").arg(count).arg(file));
    });
    connect(m_scanner, &LibraryScanner::scanFinished, this, [this](int total) {
        m_scanStatusLabel->setText(QString("%1 tracks in library").arg(m_db.trackCount()));
        Q_UNUSED(total);
        loadCollectionsSidebar();
        refreshCurrentView(true);
    });

    auto onPosition = [this](double pos) {
        m_currentPosSec = pos;
        if (!m_userSeeking && m_currentDurationSec > 0.0) {
            m_seekSlider->blockSignals(true);
            m_seekSlider->setValue(static_cast<int>((pos / m_currentDurationSec) * 1000.0));
            m_seekSlider->blockSignals(false);
        }
        m_timeLabel->setText(QString("%1 / %2").arg(formatSec(pos), formatSec(m_currentDurationSec)));
        if (m_mpris) m_mpris->setPositionSeconds(pos);
        if (m_theater) m_theater->setPositionSeconds(pos, m_currentDurationSec);
        if (m_miniPlayer) m_miniPlayer->setPositionSeconds(pos, m_currentDurationSec);
        if (m_compactPlayer) m_compactPlayer->setPosition(pos, m_currentDurationSec);
        if (m_waveform) m_waveform->setPositionSeconds(pos);
        updateSidebarLyrics(static_cast<int64_t>(pos * 1000.0));

        if (!m_scrobbledCurrent && m_queueIndex >= 0 && m_queueIndex < m_queue.size() &&
            m_currentDurationSec > 30.0 && (pos >= m_currentDurationSec * 0.5 || pos >= 240.0)) {
            m_scrobbledCurrent = true;
            m_scrobble->sendScrobble(m_queue[m_queueIndex], m_trackStartedEpoch);
        }

        // A/B Loop
        if (m_loopA >= 0.0 && m_loopB > m_loopA && pos >= m_loopB) {
            activeSeekSeconds(m_loopA);
        }
        if (m_spectrum) m_spectrum->setPositionSeconds(pos);

        // Auto-save resume position for long files (>= 10 min) or podcasts
        if (m_queueIndex >= 0 && m_queueIndex < m_queue.size() &&
            (m_currentDurationSec >= 600.0 || m_queue[m_queueIndex].format == "PODCAST") &&
            qAbs(pos - m_lastResumeSavedSec) >= 10.0) {
            m_lastResumeSavedSec = pos;
            m_db.saveResumePosition(m_queue[m_queueIndex].path, pos);
        }
    };
    auto onDuration = [this](double dur) {
        m_currentDurationSec = dur;
        if (m_waveform) m_waveform->setDurationSeconds(dur);
    };
    auto onState = [this](AudioEngine::State st) {
        m_playPauseBtn->setText(st == AudioEngine::State::Playing ? "⏸" : "▶");
        if (m_mpris) m_mpris->setPlaybackState(st);
        if (m_theater) m_theater->setPlaybackState(st);
        if (m_miniPlayer) m_miniPlayer->setPlaybackState(st);
        if (m_compactPlayer) m_compactPlayer->setPlaying(st == AudioEngine::State::Playing);
        if (m_spectrum) m_spectrum->setPlaying(st == AudioEngine::State::Playing);
        if (m_vuMeter) m_vuMeter->setPlaying(st == AudioEngine::State::Playing);
        if (m_autoTheaterTimer) {
            if (st == AudioEngine::State::Playing && m_autoTheaterMode && !m_autoTheaterDismissedForTrack) {
                if (!(m_theater && m_theater->isVisible())) {
                    m_autoTheaterTimer->start(qMax(5, m_autoTheaterSeconds) * 1000);
                }
            } else {
                m_autoTheaterTimer->stop();
            }
        }
    };

    m_autoTheaterTimer = new QTimer(this);
    m_autoTheaterTimer->setSingleShot(true);
    connect(m_autoTheaterTimer, &QTimer::timeout, this, [this]() {
        if (!m_autoTheaterMode || m_autoTheaterDismissedForTrack) return;
        if (activePlaybackState() != AudioEngine::State::Playing) return;
        if ((m_theater && m_theater->isVisible()) ||
            (m_miniPlayer && m_miniPlayer->isVisible()) ||
            (m_compactPlayer && m_compactPlayer->isVisible())) {
            return;
        }
        enterTheaterMode();
    });

    m_rotateEmbeddedArt = QSettings("Honeycomb", "Honeycomb").value("ui/rotateEmbeddedArt", true).toBool();
    m_artRotateTimer = new QTimer(this);
    m_artRotateTimer->setInterval(12000);
    connect(m_artRotateTimer, &QTimer::timeout, this, [this]() {
        if (!m_rotateEmbeddedArt || m_embeddedArts.size() < 2 || !m_npArtLabel) return;
        m_embeddedArtIdx = (m_embeddedArtIdx + 1) % m_embeddedArts.size();
        const auto& img = m_embeddedArts[m_embeddedArtIdx];
        m_npArtLabel->setPixmap(img.pixmap.scaled(220, 220, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        m_npArtLabel->setToolTip(QString("Embedded Artwork (%1 / %2): %3")
                                     .arg(m_embeddedArtIdx + 1)
                                     .arg(m_embeddedArts.size())
                                     .arg(img.typeName));
    });

    auto onTrackDone = [this]() {
        if (m_queueIndex >= 0 && m_queueIndex < m_queue.size()) {
            m_db.saveResumePosition(m_queue[m_queueIndex].path, 0.0);
        }
        if (m_sleepAfterTrack) {
            --m_sleepTracksRemaining;
            if (m_sleepTracksRemaining <= 0) {
                m_sleepAfterTrack = false;
                triggerSleepTimerExpiry();
                return;
            }
            m_scanStatusLabel->setText(QString("Sleep timer: %1 track(s) remaining").arg(m_sleepTracksRemaining));
        }
        playNext();
    };

    // Local Audio signals
    connect(m_audio, &AudioEngine::positionChanged, this, [this, onPosition](double pos) {
        if (!m_castingActive) onPosition(pos);
    });
    connect(m_audio, &AudioEngine::durationChanged, this, [this, onDuration](double dur) {
        if (!m_castingActive) onDuration(dur);
    });
    connect(m_audio, &AudioEngine::stateChanged, this, [this, onState](AudioEngine::State st) {
        if (!m_castingActive) onState(st);
    });
    connect(m_audio, &AudioEngine::trackFinished, this, [this, onTrackDone]() {
        if (m_castingActive) return;
        if (m_stopAfterCurrent) {
            m_stopAfterCurrent = false;
            if (m_stopAfterBtn) {
                m_stopAfterBtn->blockSignals(true);
                m_stopAfterBtn->setChecked(false);
                m_stopAfterBtn->blockSignals(false);
            }
            if (m_actStopAfterCurrent) {
                m_actStopAfterCurrent->blockSignals(true);
                m_actStopAfterCurrent->setChecked(false);
                m_actStopAfterCurrent->blockSignals(false);
            }
            activeStop();
            if (m_scanStatusLabel) m_scanStatusLabel->setText("Stopped after current track");
            return;
        }
        onTrackDone();
    });
    connect(m_audio, &AudioEngine::gaplessTrackAdvanced, this, [this]() {
        if (!m_castingActive) onGaplessTrackAdvanced();
    });
    if (m_artistImageCache) {
        connect(m_artistImageCache, &ArtistImageCache::logoBatchProgress, this, [this](int done, int total, const QString& artist) {
            if (m_scanStatusLabel) {
                m_scanStatusLabel->setText(QString("Downloading artist logos: %1/%2 (%3)...").arg(done).arg(total).arg(artist));
            }
        });
        connect(m_artistImageCache, &ArtistImageCache::logoBatchFinished, this, [this](int fetched, int total) {
            if (m_scanStatusLabel) {
                m_scanStatusLabel->setText(
                    total == 0 ? "All artists already have logos cached"
                               : QString("Artist logos: downloaded %1 of %2 missing").arg(fetched).arg(total));
            }
        });
    }

    // Google Cast signals
    connect(m_castDiscovery, &CastDiscovery::devicesUpdated, this, [this](const QVector<CastDevice>& devs) {
        m_castDevices = devs;
        rebuildCastMenu();
    });
    connect(m_cast, &CastController::connectedChanged, this, [this](bool connected, const QString& devName) {
        if (connected && m_castingActive) {
            m_castBtn->setText(QString("Cast: %1 ▾").arg(devName));
            m_castBtn->setStyleSheet("background: #2b4c7e; color: #fff; font-weight: bold;");
        } else if (!connected) {
            m_castingActive = false;
            m_castBtn->setText("Cast ▾");
            m_castBtn->setStyleSheet("");
        }
        rebuildCastMenu();
    });
    connect(m_cast, &CastController::positionChanged, this, [this, onPosition](double pos) {
        if (m_castingActive) onPosition(pos);
    });
    connect(m_cast, &CastController::durationChanged, this, [this, onDuration](double dur) {
        if (m_castingActive) onDuration(dur);
    });
    connect(m_cast, &CastController::stateChanged, this, [this, onState](AudioEngine::State st) {
        if (m_castingActive) onState(st);
    });
    connect(m_cast, &CastController::trackFinished, this, [this]() {
        if (m_castingActive) playNext();
    });
    connect(m_cast, &CastController::errorOccurred, this, [this](const QString& err) {
        m_scanStatusLabel->setText(QString("Cast error: %1").arg(err));
        if (m_castingActive) {
            stopCasting(false);
        }
    });

    m_castDiscovery->refresh();

    // Phone / LAN Web Remote Control
    m_webRemote = new WebRemoteServer(this);
    m_webRemote->setStatusProvider([this]() {
        WebRemoteServer::StatusSnapshot snap;
        snap.playing = (activePlaybackState() == AudioEngine::State::Playing);
        snap.positionSec = m_currentPosSec;
        snap.durationSec = m_currentDurationSec;
        snap.volume = m_volumeSlider ? m_volumeSlider->value() : 80;
        snap.queueIndex = m_queueIndex;
        snap.queue = m_queue;
        if (m_queueIndex >= 0 && m_queueIndex < m_queue.size()) {
            const Track& cur = m_queue[m_queueIndex];
            snap.title = cur.title;
            snap.artist = cur.artist;
            snap.album = cur.album;
            snap.artFilePath = artFileForHash(cur.artHash);
        }
        return snap;
    });
    m_webRemote->setSearchProvider([this](const QString& q) {
        return m_db.queryTracks(RuleGroup{}, q, SortOrder::AlbumArtistYear, QString(), QString(), 40);
    });
    m_webRemote->setAlbumsProvider([this](const QString& q) {
        return m_db.queryAlbums(RuleGroup{}, q, SortOrder::AlbumArtistYear);
    });
    m_webRemote->setArtHashPathProvider([this](const QString& h) {
        return artFileForHash(h);
    });
    m_webRemote->setLyricsProvider([this]() {
        QStringList out;
        for (const auto& ln : m_currentLyrics.lines) out.append(ln.text);
        return out.join('\n');
    });
    connect(m_webRemote, &WebRemoteServer::playPauseRequested, this, &MainWindow::activeTogglePause);
    connect(m_webRemote, &WebRemoteServer::nextRequested, this, &MainWindow::playNext);
    connect(m_webRemote, &WebRemoteServer::prevRequested, this, &MainWindow::playPrev);
    connect(m_webRemote, &WebRemoteServer::volumeChangeRequested, this, [this](int v) {
        if (m_volumeSlider) m_volumeSlider->setValue(v);
    });
    connect(m_webRemote, &WebRemoteServer::seekSecondsRequested, this, &MainWindow::activeSeekSeconds);
    connect(m_webRemote, &WebRemoteServer::playQueueIndexRequested, this, &MainWindow::playTrackAtIndex);
    connect(m_webRemote, &WebRemoteServer::moveQueueIndexRequested, this, [this](int fromIdx, int toIdx) {
        if (fromIdx < 0 || fromIdx >= m_queue.size() || toIdx < 0 || toIdx >= m_queue.size() || fromIdx == toIdx) return;
        const Track moved = m_queue.takeAt(fromIdx);
        m_queue.insert(toIdx, moved);
        if (m_queueIndex == fromIdx) m_queueIndex = toIdx;
        else if (fromIdx < m_queueIndex && toIdx >= m_queueIndex) --m_queueIndex;
        else if (fromIdx > m_queueIndex && toIdx <= m_queueIndex) ++m_queueIndex;
        refreshQueueWidget();
    });
    connect(m_webRemote, &WebRemoteServer::playTrackPathRequested, this, [this](const QString& path) {
        const auto tracks = m_db.queryTracksByPaths({path});
        if (!tracks.isEmpty()) playQueue(tracks, 0);
    });
    connect(m_webRemote, &WebRemoteServer::enqueueTrackPathRequested, this, [this](const QString& path) {
        const auto tracks = m_db.queryTracksByPaths({path});
        for (const Track& t : tracks) enqueueTrack(t);
    });
    connect(m_webRemote, &WebRemoteServer::playAlbumRequested, this, [this](const QString& album, const QString& artist) {
        const auto tracks = m_db.queryTracks(RuleGroup{}, QString(), SortOrder::AlbumArtistYear, album, artist);
        if (!tracks.isEmpty()) playQueue(tracks, 0);
    });

    setAcceptDrops(true);
    restoreSession();

    m_scanStatusLabel->setText(QString("%1 tracks in library").arg(m_db.trackCount()));
}

MainWindow::~MainWindow() = default;

void MainWindow::setupUi() {
    auto* central = new QWidget(this);
    setCentralWidget(central);
    auto* rootLayout = new QVBoxLayout(central);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    auto* mainSplitter = new QSplitter(Qt::Horizontal, central);
    m_mainSplitter = mainSplitter;
    rootLayout->addWidget(mainSplitter, 1);

    // --- LEFT SIDEBAR ---
    m_leftPane = new QWidget(mainSplitter);
    m_leftPane->setMinimumWidth(250);
    m_leftPane->setMaximumWidth(460);
    auto* leftLayout = new QVBoxLayout(m_leftPane);
    leftLayout->setContentsMargins(10, 10, 8, 10);
    leftLayout->setSpacing(6);

    auto* brandLabel = new QLabel("HONEYCOMB", m_leftPane);
    brandLabel->setStyleSheet("font-size: 15px; font-weight: 800; letter-spacing: 2px; color: #f5a623;");
    leftLayout->addWidget(brandLabel);

    m_libraryBtn = new QPushButton("Main Library ▾", m_leftPane);
    m_libraryBtn->setToolTip("Switch between separate music libraries or manage library folders");
    m_libraryMenu = new QMenu(m_libraryBtn);
    m_libraryBtn->setMenu(m_libraryMenu);
    rebuildLibraryMenu();
    leftLayout->addWidget(m_libraryBtn);

    m_sidebarList = new QListWidget(m_leftPane);
    m_sidebarList->setObjectName("honeycombSidebar");
    m_sidebarList->setIconSize(QSize(24, 24));
    m_sidebarList->setContextMenuPolicy(Qt::CustomContextMenu);
    m_sidebarList->setAcceptDrops(true);
    m_sidebarList->viewport()->setAcceptDrops(true);
    m_sidebarList->viewport()->installEventFilter(this);
    leftLayout->addWidget(m_sidebarList, 1);

    // Initialize auto-watch from Preferences (Edit -> Preferences)
    {
        QSettings s("Honeycomb", "Honeycomb");
        const bool watchOn = s.value("library/autoWatch", true).toBool();
        m_scanner->setAutoWatchEnabled(watchOn);
        if (watchOn) m_scanner->watchFolders(m_db.libraryFolders());
    }

    m_scanStatusLabel = new QLabel("0 tracks", m_leftPane);
    m_scanStatusLabel->setStyleSheet("color: #8c92a4; font-size: 11px;");
    m_scanStatusLabel->setWordWrap(true);
    leftLayout->addWidget(m_scanStatusLabel);

    mainSplitter->addWidget(m_leftPane);

    // --- CENTER MAIN PANEL ---
    auto* centerPane = new QWidget(mainSplitter);
    auto* centerLayout = new QVBoxLayout(centerPane);
    centerLayout->setContentsMargins(8, 6, 8, 8);
    centerLayout->setSpacing(6);

    // Multi-Tab Browsing Bar
    auto* tabBarRow = new QHBoxLayout();
    tabBarRow->setContentsMargins(0, 0, 0, 0);
    tabBarRow->setSpacing(4);
    m_browseTabs = new QTabBar(centerPane);
    m_browseTabs->setTabsClosable(true);
    m_browseTabs->setMovable(true);
    m_browseTabs->setExpanding(false);
    m_browseTabs->setElideMode(Qt::ElideRight);
    auto* newTabBtn = new QPushButton("+", centerPane);
    newTabBtn->setFixedSize(26, 24);
    newTabBtn->setToolTip("Open New Tab (Ctrl+T)");
    tabBarRow->addWidget(m_browseTabs, 1);
    tabBarRow->addWidget(newTabBtn);
    centerLayout->addLayout(tabBarRow);

    m_tabStates.clear();
    m_tabStates.append(BrowseTabState{});
    m_browseTabs->addTab("All Music");
    connect(newTabBtn, &QPushButton::clicked, this, [this]() { openNewBrowseTab(); });
    connect(m_browseTabs, &QTabBar::tabCloseRequested, this, &MainWindow::closeBrowseTab);
    connect(m_browseTabs, &QTabBar::tabMoved, this, [this](int from, int to) {
        if (from >= 0 && from < m_tabStates.size() && to >= 0 && to < m_tabStates.size() && from != to) {
            const BrowseTabState moved = m_tabStates.takeAt(from);
            m_tabStates.insert(to, moved);
        }
    });
    connect(m_browseTabs, &QTabBar::currentChanged, this, [this](int idx) {
        if (!m_switchingTab && idx >= 0 && idx < m_tabStates.size()) {
            restoreBrowseTab(idx);
        }
    });

    auto* topBar = new QHBoxLayout();
    m_backBtn = new QPushButton("◀", centerPane);
    m_backBtn->setFixedWidth(28);
    m_backBtn->setEnabled(false);
    m_backBtn->setToolTip("Back");
    m_fwdBtn = new QPushButton("▶", centerPane);
    m_fwdBtn->setFixedWidth(28);
    m_fwdBtn->setEnabled(false);
    m_fwdBtn->setToolTip("Forward");

    m_searchEdit = new QLineEdit(centerPane);
    m_searchEdit->setPlaceholderText("Search... (e.g. genre:rock year:1980-1989 rating>=4 bpm>=120)");
    m_searchEdit->setToolTip(
        "Power Search operators:\n"
        "  genre:rock  artist:\"pink floyd\"  album:wall  title:time\n"
        "  year:1980-1989  year>=2000  rating>=3.5  bpm>=120  format:flac\n"
        "  Prefix with - to exclude (e.g. -genre:live -album:remix)");
    m_searchEdit->setClearButtonEnabled(true);

    auto* saveSearchBtn = new QPushButton("★ Save", centerPane);
    saveSearchBtn->setEnabled(false);
    saveSearchBtn->setToolTip("Save current Power Search query as a Smart Playlist");
    connect(m_searchEdit, &QLineEdit::textChanged, saveSearchBtn, [saveSearchBtn](const QString& txt) {
        saveSearchBtn->setEnabled(!txt.trimmed().isEmpty());
    });
    connect(saveSearchBtn, &QPushButton::clicked, this, &MainWindow::onSaveSearchAsSmartPlaylist);

    m_colBrowserBtn = new QPushButton("Browser", centerPane);
    m_colBrowserBtn->setCheckable(true);
    m_colBrowserBtn->setToolTip("Toggle Column Browser (Genre → Album Artist → Album)");

    m_thumbBrowserBtn = new QPushButton("Thumbs", centerPane);
    m_thumbBrowserBtn->setCheckable(true);
    m_thumbBrowserBtn->setToolTip("Toggle Thumbnail Browser (Filter visually by Decade, Genre, Artist, Custom/Virtual Tags)");

    m_groupByFolderBtn = new QPushButton("By Folder", centerPane);
    m_groupByFolderBtn->setCheckable(true);
    m_groupByFolderBtn->setToolTip("Group albums by parent folder name (ideal for Top 40 / Singles Chart folders)");

    m_viewModeCombo = new QComboBox(centerPane);
    m_viewModeCombo->addItem("Album Covers", static_cast<int>(ViewMode::AlbumCovers));
    m_viewModeCombo->addItem("Album & Tracks", static_cast<int>(ViewMode::AlbumAndTracks));
    m_viewModeCombo->addItem("Tracks Table", static_cast<int>(ViewMode::TracksTable));
    m_viewModeCombo->addItem("Artists", static_cast<int>(ViewMode::Artists));

    m_sortCombo = new QComboBox(centerPane);
    m_sortCombo->addItem("Sort: Artist / Year", static_cast<int>(SortOrder::AlbumArtistYear));
    m_sortCombo->addItem("Sort: Artist / Type / Year", static_cast<int>(SortOrder::AlbumArtistTypeYear));
    m_sortCombo->addItem("Sort: Album Type / Year", static_cast<int>(SortOrder::AlbumTypeYear));
    m_sortCombo->addItem("Sort: Album", static_cast<int>(SortOrder::AlbumTitle));
    m_sortCombo->addItem("Sort: Year (Newest)", static_cast<int>(SortOrder::YearDesc));
    m_sortCombo->addItem("Sort: Recently Added", static_cast<int>(SortOrder::RecentlyAdded));
    m_sortCombo->addItem("Sort: Recently Played", static_cast<int>(SortOrder::RecentlyPlayed));
    m_sortCombo->addItem("Sort: Track Title", static_cast<int>(SortOrder::TrackTitle));

    m_artZoomSlider = new QSlider(Qt::Horizontal, centerPane);
    m_artZoomSlider->setRange(120, 340);
    m_artZoomSlider->setValue(200);
    m_artZoomSlider->setFixedWidth(100);
    m_artZoomSlider->setToolTip("Artwork Size (or Ctrl+Wheel)");

    m_editColBtn = new QPushButton("Edit Rules", centerPane);

    m_panelsBtn = new QPushButton("Panels ▾", centerPane);
    m_panelsBtn->setToolTip("Show or hide UI panels");

    topBar->addWidget(m_backBtn);
    topBar->addWidget(m_fwdBtn);
    topBar->addWidget(m_searchEdit, 1);
    topBar->addWidget(saveSearchBtn);
    topBar->addWidget(m_colBrowserBtn);
    topBar->addWidget(m_thumbBrowserBtn);
    topBar->addWidget(m_groupByFolderBtn);
    topBar->addWidget(m_viewModeCombo);
    topBar->addWidget(m_sortCombo);
    topBar->addWidget(m_artZoomSlider);
    topBar->addWidget(m_editColBtn);
    topBar->addWidget(m_panelsBtn);
    centerLayout->addLayout(topBar);

    // A-Z Quick Filter Toolbar
    m_alphaBar = new QWidget(centerPane);
    auto* alphaLayout = new QHBoxLayout(m_alphaBar);
    alphaLayout->setContentsMargins(0, 0, 0, 0);
    alphaLayout->setSpacing(2);
    m_alphaButtons.clear();

    QStringList alphaKeys = {"All", "#"};
    for (char ch = 'A'; ch <= 'Z'; ++ch) {
        alphaKeys.append(QString(QChar(ch)));
    }
    for (const QString& key : alphaKeys) {
        auto* btn = new QPushButton(key, m_alphaBar);
        btn->setCheckable(true);
        btn->setChecked(key == "All");
        btn->setFixedHeight(22);
        btn->setMinimumWidth(key == "All" ? 32 : 22);
        btn->setStyleSheet("QPushButton { padding: 1px 4px; font-size: 11px; border-radius: 3px; }");
        connect(btn, &QPushButton::clicked, this, [this, key]() {
            const QString nextFilter = (key == "All" || m_alphaFilter == key) ? QString() : key;
            m_alphaFilter = nextFilter;
            for (QPushButton* b : m_alphaButtons) {
                const bool active = m_alphaFilter.isEmpty() ? (b->text() == "All") : (b->text() == m_alphaFilter);
                b->setChecked(active);
            }
            refreshCurrentView(false);
        });
        m_alphaButtons.append(btn);
        alphaLayout->addWidget(btn);
    }
    alphaLayout->addStretch();
    centerLayout->addWidget(m_alphaBar);

    // Inbox Action Bar (shown only when viewing Inbox)
    m_inboxBar = new QWidget(centerPane);
    m_inboxBar->setObjectName("inboxBar");
    m_inboxBar->setVisible(false);
    m_inboxBar->setMinimumWidth(0);
    m_inboxBar->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Maximum);
    m_inboxBar->setStyleSheet("#inboxBar { background: #1b1e28; border: 1px solid #2b2f3f; border-radius: 4px; }");
    auto* inboxOuter = new QVBoxLayout(m_inboxBar);
    inboxOuter->setContentsMargins(10, 6, 10, 6);
    inboxOuter->setSpacing(6);

    auto* inboxInfo = new QLabel("Inbox (Quarantine) — Tag & clean new tracks before moving them into your Main Library", m_inboxBar);
    inboxInfo->setWordWrap(true);
    inboxInfo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    inboxInfo->setStyleSheet("color: #f5a623; font-size: 12px; font-weight: 600; background: transparent; border: none;");
    inboxOuter->addWidget(inboxInfo);

    auto* inboxControls = new QHBoxLayout();
    inboxControls->setContentsMargins(0, 0, 0, 0);
    inboxControls->setSpacing(8);

    auto* inboxAddBtn = new QPushButton("+ Scan Folder...", m_inboxBar);
    inboxAddBtn->setToolTip("Scan a folder directly into the Inbox (Quarantine)");
    auto* inboxPromoteSelBtn = new QPushButton("Move Selected", m_inboxBar);
    inboxPromoteSelBtn->setToolTip("Move selected Inbox tracks into your Main Library");
    auto* inboxPromoteAllBtn = new QPushButton("Move All", m_inboxBar);
    inboxPromoteAllBtn->setToolTip("Move all Inbox tracks into your Main Library");

    m_inboxQuarantineCheck = new QCheckBox("Quarantine new scans", m_inboxBar);
    m_inboxQuarantineCheck->setChecked(m_scanNewToInbox);
    m_inboxQuarantineCheck->setToolTip("When checked, newly discovered files during library rescans or folder additions go to Inbox first instead of directly into the Main Library");
    m_inboxAutoOrganizeCheck = new QCheckBox("Auto-organize on Move", m_inboxBar);
    m_inboxAutoOrganizeCheck->setChecked(QSettings("Honeycomb", "Honeycomb").value("library/inboxAutoOrganize", false).toBool());
    m_inboxAutoOrganizeCheck->setToolTip("Open Auto-Organize to move & rename files into your Main Library folder structure when promoting tracks from Inbox");
    connect(m_inboxAutoOrganizeCheck, &QCheckBox::toggled, this, [](bool on) {
        QSettings("Honeycomb", "Honeycomb").setValue("library/inboxAutoOrganize", on);
    });

    inboxControls->addWidget(inboxAddBtn);
    inboxControls->addWidget(inboxPromoteSelBtn);
    inboxControls->addWidget(inboxPromoteAllBtn);
    inboxControls->addStretch(1);
    inboxControls->addWidget(m_inboxQuarantineCheck);
    inboxControls->addWidget(m_inboxAutoOrganizeCheck);
    inboxOuter->addLayout(inboxControls);
    centerLayout->addWidget(m_inboxBar);

    auto promotePathsWithOptionalOrganize = [this](const QStringList& paths) {
        if (paths.isEmpty()) return;
        QStringList finalPaths = paths;
        if (m_inboxAutoOrganizeCheck && m_inboxAutoOrganizeCheck->isChecked()) {
            const auto allInbox = m_db.queryInboxTracks();
            QSet<QString> pathSet(paths.begin(), paths.end());
            QVector<Track> selectedTracks;
            for (const Track& t : allInbox) {
                if (pathSet.contains(t.path)) selectedTracks.append(t);
            }
            if (!selectedTracks.isEmpty()) {
                openAutoOrganize(selectedTracks);
                // Re-query remaining inbox tracks matching same IDs in case paths changed after Auto-Organize
                QSet<int64_t> ids;
                for (const Track& t : selectedTracks) ids.insert(t.id);
                finalPaths.clear();
                for (const Track& t : m_db.queryInboxTracks()) {
                    if (ids.contains(t.id)) finalPaths.append(t.path);
                }
            }
        }
        m_db.promoteInboxTracks(finalPaths);
        loadCollectionsSidebar();
        refreshCurrentView(false);
        m_scanStatusLabel->setText(QString("%1 tracks in library").arg(m_db.trackCount()));
    };

    connect(m_inboxQuarantineCheck, &QCheckBox::toggled, this, &MainWindow::setScanNewToInbox);
    connect(inboxAddBtn, &QPushButton::clicked, this, &MainWindow::onScanFolderToInbox);
    connect(inboxPromoteSelBtn, &QPushButton::clicked, this, [this, promotePathsWithOptionalOrganize]() {
        if (m_viewStack && m_viewStack->currentWidget() == m_albumGrid && m_albumGrid) {
            const auto selAlbums = m_albumGrid->selectedAlbums();
            QStringList paths;
            Collection dummy;
            for (const Album& alb : selAlbums) {
                for (const Track& t : queryTracksForAlbum(dummy, alb)) {
                    paths.append(t.path);
                }
            }
            promotePathsWithOptionalOrganize(paths);
        } else {
            promotePathsWithOptionalOrganize(m_trackTable->selectedTrackPaths());
        }
    });
    connect(inboxPromoteAllBtn, &QPushButton::clicked, this, [this, promotePathsWithOptionalOrganize]() {
        const auto tracks = m_db.queryInboxTracks();
        QStringList paths;
        for (const Track& t : tracks) paths.append(t.path);
        promotePathsWithOptionalOrganize(paths);
    });

    // Thumbnail Browser (visual tile filter — Vertical left panel or Horizontal top strip)
    m_thumbTopSlot = new QVBoxLayout();
    m_thumbTopSlot->setContentsMargins(0, 0, 0, 0);
    m_thumbTopSlot->setSpacing(0);
    centerLayout->addLayout(m_thumbTopSlot);

    m_thumbBrowser = new ThumbnailBrowser(m_artCache, centerPane);
    m_thumbBrowser->setArtistImageCache(m_artistImageCache);
    m_thumbBrowser->setVisible(false);

    // Column Browser (collapsible per collection)
    m_colBrowser = new ColumnBrowser(centerPane);
    m_colBrowser->setVisible(false);
    centerLayout->addWidget(m_colBrowser);

    // Horizontal splitter so Vertical Thumbnail Browser sits on the left of the Main View (MusicBee style)
    m_thumbCenterSplitter = new QSplitter(Qt::Horizontal, centerPane);
    centerLayout->addWidget(m_thumbCenterSplitter, 1);

    // Center splitter for Main View + Inline Album Track Drawer
    auto* centerSplitter = new QSplitter(Qt::Vertical, m_thumbCenterSplitter);
    m_thumbCenterSplitter->addWidget(centerSplitter);
    m_thumbCenterSplitter->setStretchFactor(0, 1);

    m_viewStack = new QStackedWidget(centerSplitter);
    m_albumGrid = new AlbumGridView(m_artCache, m_viewStack);
    m_albumTracks = new AlbumTracksView(m_artCache, m_viewStack);
    m_trackTable = new TrackTableView(m_viewStack);
    m_artistsView = new ArtistsView(m_artCache, m_artistImageCache, m_viewStack);
    m_artistsView->setDatabase(&m_db);
    m_viewStack->addWidget(m_albumGrid);
    m_viewStack->addWidget(m_albumTracks);
    m_viewStack->addWidget(m_trackTable);
    m_viewStack->addWidget(m_artistsView);
    connect(m_artistsView, &ArtistsView::playTracksRequested, this, &MainWindow::playQueue);
    connect(m_artistsView, &ArtistsView::queueTracksRequested, this, [this](const QVector<Track>& tracks, bool playNext) {
        if (tracks.isEmpty()) return;
        if (playNext && m_queueIndex >= 0 && m_queueIndex < m_queue.size()) {
            for (int i = tracks.size() - 1; i >= 0; --i) {
                m_queue.insert(m_queueIndex + 1, tracks[i]);
            }
        } else {
            for (const Track& t : tracks) m_queue.append(t);
        }
        refreshQueueWidget();
    });
    m_radioPage = new RadioPage(&m_db, m_viewStack);
    m_podcastPage = new PodcastPage(&m_db, m_viewStack);
    m_audiobooksPage = new AudiobooksPage(&m_db, m_viewStack);
    m_nowPlayingPage = new NowPlayingPage(&m_db, m_artCache, m_viewStack);
    m_explorerPage = new MusicExplorerPage(&m_db, m_artCache, m_viewStack);
    m_statsPage = new StatsHistoryPage(&m_db, m_viewStack);
    m_folderPage = new FolderTreePage(&m_db, m_artCache, m_viewStack);
    m_viewStack->addWidget(m_radioPage);
    m_viewStack->addWidget(m_podcastPage);
    m_viewStack->addWidget(m_audiobooksPage);
    m_viewStack->addWidget(m_nowPlayingPage);
    m_viewStack->addWidget(m_explorerPage);
    m_viewStack->addWidget(m_statsPage);
    m_viewStack->addWidget(m_folderPage);
    connect(m_radioPage, &RadioPage::streamPlayRequested, this, [this](const Track& t) {
        playQueue({t}, 0);
    });
    connect(m_podcastPage, &PodcastPage::streamPlayRequested, this, [this](const Track& t) {
        playQueue({t}, 0);
    });
    connect(m_audiobooksPage, &AudiobooksPage::playTrackAtPosition, this, [this](const Track& track, double posSec) {
        playQueue({track}, 0);
        if (posSec > 1.0) {
            QTimer::singleShot(350, this, [this, posSec]() {
                activeSeekSeconds(posSec);
            });
        }
    });
    connect(m_nowPlayingPage, &NowPlayingPage::playQueueIndexRequested, this, &MainWindow::playTrackAtIndex);
    connect(m_nowPlayingPage, &NowPlayingPage::removeQueueIndexRequested, this, [this](int idx) {
        if (idx < 0 || idx >= m_queue.size()) return;
        m_queue.removeAt(idx);
        if (idx < m_queueIndex) --m_queueIndex;
        else if (idx == m_queueIndex) {
            if (m_queue.isEmpty()) { m_queueIndex = -1; activeStop(); }
            else playTrackAtIndex(qMin(idx, static_cast<int>(m_queue.size()) - 1));
        }
        refreshQueueWidget();
    });
    connect(m_nowPlayingPage, &NowPlayingPage::moveQueueIndexRequested, this, [this](int fromIdx, int toIdx) {
        if (fromIdx < 0 || fromIdx >= m_queue.size() || toIdx < 0 || toIdx >= m_queue.size() || fromIdx == toIdx) return;
        m_queue.move(fromIdx, toIdx);
        if (m_queueIndex == fromIdx) m_queueIndex = toIdx;
        else if (fromIdx < m_queueIndex && toIdx >= m_queueIndex) --m_queueIndex;
        else if (fromIdx > m_queueIndex && toIdx <= m_queueIndex) ++m_queueIndex;
        refreshQueueWidget();
    });
    connect(m_nowPlayingPage, &NowPlayingPage::shuffleQueueRequested, this, [this]() {
        if (m_queue.size() <= 1) return;
        Track current;
        const bool hasCur = (m_queueIndex >= 0 && m_queueIndex < m_queue.size());
        if (hasCur) {
            current = m_queue.takeAt(m_queueIndex);
        }
        std::shuffle(m_queue.begin(), m_queue.end(), *QRandomGenerator::global());
        if (hasCur) {
            m_queue.prepend(current);
            m_queueIndex = 0;
        }
        refreshQueueWidget();
    });
    connect(m_nowPlayingPage, &NowPlayingPage::clearQueueRequested, this, [this]() {
        m_queue.clear();
        m_queueIndex = -1;
        activeStop();
        refreshQueueWidget();
    });
    connect(m_nowPlayingPage, &NowPlayingPage::saveQueueAsPlaylistRequested, this, [this]() {
        if (m_queue.isEmpty()) return;
        QStringList paths;
        for (const Track& t : m_queue) paths.append(t.path);
        onNewPlaylist(paths);
    });
    connect(m_nowPlayingPage, &NowPlayingPage::customizeQueueRequested, this, &MainWindow::openQueueStyleDialog);
    connect(m_nowPlayingPage, &NowPlayingPage::openArtistRequested, this, &MainWindow::openArtistInArtistView);
    connect(m_nowPlayingPage, &NowPlayingPage::ratingChangedRequested, this, [this](int rating) {
        if (m_queueIndex >= 0 && m_queueIndex < m_queue.size()) {
            Track& cur = m_queue[m_queueIndex];
            cur.rating = rating;
            m_db.setTrackRating(cur.id, rating);
            if (m_npRating) m_npRating->setRating(rating);
            if (m_transportRating) m_transportRating->setRating(rating);
            if (m_trackTable) m_trackTable->updateTrackRating(cur.id, rating);
        }
    });
    connect(m_nowPlayingPage, &NowPlayingPage::playNextTrackRequested, this, &MainWindow::playNextTrack);
    connect(m_nowPlayingPage, &NowPlayingPage::enqueueTrackRequested, this, &MainWindow::enqueueTrack);
    connect(m_nowPlayingPage, &NowPlayingPage::openBookletRequested, this, [this]() {
        openBookletOrNotes(m_currentTrackBookletFiles);
    });
    connect(m_nowPlayingPage, &NowPlayingPage::lyricsOffsetChangedRequested, this, [this](int64_t offsetMs) {
        m_lyricsOffsetMs = offsetMs;
        if (m_theater) m_theater->setLyricsOffsetMs(offsetMs);
        updateSidebarLyrics(static_cast<int64_t>(m_currentPosSec * 1000.0));
    });
    connect(m_nowPlayingPage, &NowPlayingPage::saveLyricsOffsetRequested, this, &MainWindow::saveShiftedLrcOffset);
    connect(m_explorerPage, &MusicExplorerPage::playTracksRequested, this, &MainWindow::playQueue);
    connect(m_explorerPage, &MusicExplorerPage::findArtistInLibraryRequested, this, &MainWindow::findArtist);
    connect(m_statsPage, &StatsHistoryPage::playTracksRequested, this, &MainWindow::playQueue);
    connect(m_statsPage, &StatsHistoryPage::findArtistRequested, this, &MainWindow::findArtist);
    connect(m_statsPage, &StatsHistoryPage::findAlbumRequested, this, &MainWindow::findTrack);
    {
        auto* ft = m_folderPage->trackTable();
        connect(ft, &TrackTableView::trackActivated, this, &MainWindow::playQueue);
        connect(ft, &TrackTableView::trackPlayNextRequested, this, &MainWindow::playNextTrack);
        connect(ft, &TrackTableView::trackQueueRequested, this, &MainWindow::enqueueTrack);
        connect(ft, &TrackTableView::editTagsRequested, this, &MainWindow::openTagEditor);
        connect(ft, &TrackTableView::autoTagTracksRequested, this, &MainWindow::openAutoTagger);
        connect(ft, &TrackTableView::autoTagFromFilenameRequested, this, &MainWindow::openAutoTagFromFilename);
        connect(ft, &TrackTableView::batchTagToolsRequested, this, &MainWindow::openBatchTagTools);
        connect(ft, &TrackTableView::organizeTracksRequested, this, &MainWindow::openAutoOrganize);
        connect(ft, &TrackTableView::convertTracksRequested, this, &MainWindow::openConverter);
        connect(ft, &TrackTableView::analyzeReplayGainTracksRequested, this, &MainWindow::openReplayGainScanner);
        connect(ft, &TrackTableView::groupAsSinglesChartRequested, this, &MainWindow::groupTracksAsSinglesChart);

        auto* fg = m_folderPage->albumGrid();
        connect(fg, &AlbumGridView::albumClicked, this, &MainWindow::openAlbumDrawer);
        connect(fg, &AlbumGridView::albumActivated, this, [this](const Album& alb) {
            playQueue(m_folderPage->tracksForAlbum(alb), 0);
        });
        connect(fg, &AlbumGridView::albumPlayNextRequested, this, [this](const Album& alb) {
            playNextTracks(m_folderPage->tracksForAlbum(alb));
        });
        connect(fg, &AlbumGridView::albumQueueRequested, this, [this](const Album& alb) {
            for (const auto& t : m_folderPage->tracksForAlbum(alb)) enqueueTrack(t);
        });
        connect(fg, &AlbumGridView::editAlbumTagsRequested, this, [this](const Album& alb) {
            openTagEditor(m_folderPage->tracksForAlbum(alb));
        });
        connect(fg, &AlbumGridView::autoTagAlbumRequested, this, [this](const Album& alb) {
            openAutoTagger(m_folderPage->tracksForAlbum(alb));
        });
        connect(fg, &AlbumGridView::autoTagFromFilenameAlbumRequested, this, [this](const Album& alb) {
            openAutoTagFromFilename(m_folderPage->tracksForAlbum(alb));
        });
        connect(fg, &AlbumGridView::batchTagToolsAlbumRequested, this, [this](const Album& alb) {
            openBatchTagTools(m_folderPage->tracksForAlbum(alb));
        });
        connect(fg, &AlbumGridView::organizeAlbumRequested, this, [this](const Album& alb) {
            openAutoOrganize(m_folderPage->tracksForAlbum(alb));
        });
        connect(fg, &AlbumGridView::convertAlbumRequested, this, [this](const Album& alb) {
            openConverter(m_folderPage->tracksForAlbum(alb));
        });
        connect(fg, &AlbumGridView::searchCoverArtRequested, this, &MainWindow::openCoverArtSearch);
        connect(fg, &AlbumGridView::analyzeReplayGainAlbumRequested, this, [this](const Album& alb) {
            openReplayGainScanner(m_folderPage->tracksForAlbum(alb));
        });
        connect(fg, &AlbumGridView::findArtistRequested, this, &MainWindow::findArtist);
        connect(fg, &AlbumGridView::artworkSizeChanged, this, [this](int val) {
            m_artZoomSlider->blockSignals(true);
            m_artZoomSlider->setValue(val);
            m_artZoomSlider->blockSignals(false);
        });

        auto* fat = m_folderPage->albumTracks();
        connect(fat, &AlbumTracksView::trackActivated, this, &MainWindow::playQueue);
        connect(fat, &AlbumTracksView::trackPlayNextRequested, this, &MainWindow::playNextTrack);
        connect(fat, &AlbumTracksView::trackQueueRequested, this, &MainWindow::enqueueTrack);
        connect(fat, &AlbumTracksView::findArtistRequested, this, &MainWindow::findArtist);
        connect(fat, &AlbumTracksView::findTrackRequested, this, &MainWindow::findTrack);
    }
    centerSplitter->addWidget(m_viewStack);

    // Inline Album Track Drawer (shown when clicking an album in AlbumCovers)
    m_albumDrawer = new QWidget(centerSplitter);
    m_albumDrawer->setVisible(false);
    m_albumDrawer->setMinimumHeight(220);
    m_albumDrawer->setMinimumWidth(0);
    m_albumDrawer->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_albumDrawer->setStyleSheet("QWidget#albumDrawer { background: #181a22; border-top: 2px solid #f5a623; }");
    m_albumDrawer->setObjectName("albumDrawer");
    m_drawerOuterLayout = new QHBoxLayout(m_albumDrawer);
    m_drawerOuterLayout->setContentsMargins(12, 8, 12, 8);
    m_drawerOuterLayout->setSpacing(12);

    m_drawerContentPane = new QWidget(m_albumDrawer);
    m_drawerContentPane->setMinimumWidth(0);
    m_drawerContentPane->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto* drawerLeft = new QVBoxLayout(m_drawerContentPane);
    drawerLeft->setContentsMargins(0, 0, 0, 0);
    drawerLeft->setSpacing(6);

    auto* dHdr = new QHBoxLayout();
    auto* dCloseBtn = new QPushButton("×", m_drawerContentPane);
    dCloseBtn->setFixedWidth(26);
    dCloseBtn->setToolTip("Close album drawer");

    auto* dText = new QVBoxLayout();
    m_drawerTitle = new QLabel("", m_drawerContentPane);
    m_drawerTitle->setMinimumWidth(0);
    m_drawerTitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_drawerTitle->setStyleSheet("font-size: 15px; font-weight: 700;");
    m_drawerSub = new QLabel("", m_drawerContentPane);
    m_drawerSub->setMinimumWidth(0);
    m_drawerSub->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_drawerSub->setStyleSheet("color: #9aa0b0; font-size: 12px;");
    dText->addWidget(m_drawerTitle);
    dText->addWidget(m_drawerSub);

    m_drawerBookletBtn = new QPushButton("📖 Booklet / Notes", m_drawerContentPane);
    m_drawerBookletBtn->setVisible(false);
    connect(m_drawerBookletBtn, &QPushButton::clicked, this, [this]() {
        openBookletOrNotes(m_drawerBookletFiles);
    });
    auto* dPlayBtn = new QPushButton("▶ Play Album", m_drawerContentPane);
    auto* dQueueBtn = new QPushButton("+ Queue", m_drawerContentPane);

    dHdr->addWidget(dCloseBtn);
    dHdr->addSpacing(4);
    dHdr->addLayout(dText, 1);
    dHdr->addWidget(m_drawerBookletBtn);
    dHdr->addWidget(dPlayBtn);
    dHdr->addWidget(dQueueBtn);
    drawerLeft->addLayout(dHdr);

    m_drawerTable = new QTableWidget(0, 6, m_drawerContentPane);
    m_drawerTable->setHorizontalHeaderLabels({"#", "Title", "Artist", "Format", "★", "Time"});
    m_drawerTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_drawerTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_drawerTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_drawerTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_drawerTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_drawerTable->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    m_drawerTable->verticalHeader()->setVisible(false);
    m_drawerTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_drawerTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_drawerTable->setShowGrid(false);
    m_drawerTable->setAlternatingRowColors(true);
    m_drawerTable->setContextMenuPolicy(Qt::CustomContextMenu);
    m_drawerTable2 = new QTableWidget(0, 4, m_drawerContentPane);
    m_drawerTable2->setVisible(false);
    drawerLeft->addWidget(m_drawerTable, 1);

    m_drawerArt = new QLabel(m_albumDrawer);
    m_drawerArt->setFixedSize(180, 180);
    m_drawerArt->setScaledContents(true);
    m_drawerArt->setStyleSheet("background: #1b1c22; border: 1px solid #2b2f3f;");

    m_drawerOuterLayout->addWidget(m_drawerArt, 0, Qt::AlignTop);
    m_drawerOuterLayout->addWidget(m_drawerContentPane, 1);

    centerSplitter->addWidget(m_albumDrawer);
    centerSplitter->setStretchFactor(0, 3);
    centerSplitter->setStretchFactor(1, 2);

    mainSplitter->addWidget(centerPane);

    // --- RIGHT SIDEBAR (NOW PLAYING + QUEUE) ---
    m_rightPane = new QWidget(mainSplitter);
    m_rightPane->setObjectName("rightPane");
    m_rightPane->setMinimumWidth(260);
    m_rightPane->setMaximumWidth(360);
    auto* rightLayout = new QVBoxLayout(m_rightPane);
    rightLayout->setContentsMargins(8, 10, 10, 10);
    rightLayout->setSpacing(6);

    auto* npHeader = new QLabel("NOW PLAYING", m_rightPane);
    npHeader->setStyleSheet("font-size: 11px; font-weight: 700; letter-spacing: 1.5px; color: #8c92a4;");
    rightLayout->addWidget(npHeader);

    m_npArtLabel = new QLabel(m_rightPane);
    m_npArtLabel->setFixedSize(260, 260);
    m_npArtLabel->setAlignment(Qt::AlignCenter);
    m_npArtLabel->setStyleSheet("background: #1b1c22; border-radius: 8px;");
    m_npArtLabel->setPixmap(m_artCache->getFullArtwork("", 260));
    rightLayout->addWidget(m_npArtLabel, 0, Qt::AlignHCenter);

    m_npLogoLabel = new QLabel(m_rightPane);
    m_npLogoLabel->setAlignment(Qt::AlignCenter);
    m_npLogoLabel->setMaximumHeight(36);
    m_npLogoLabel->setVisible(false);
    rightLayout->addWidget(m_npLogoLabel, 0, Qt::AlignHCenter);

    m_npTitleLabel = new QLabel("Not Playing", m_rightPane);
    m_npTitleLabel->setStyleSheet("font-size: 15px; font-weight: 700;");
    m_npTitleLabel->setWordWrap(true);
    m_npArtistLabel = new QLabel("", m_rightPane);
    m_npArtistLabel->setTextFormat(Qt::RichText);
    m_npArtistLabel->setTextInteractionFlags(Qt::LinksAccessibleByMouse);
    m_npArtistLabel->setToolTip("Click artist name to open in Artist View");
    m_npArtistLabel->setStyleSheet("color: #f5a623;");
    connect(m_npArtistLabel, &QLabel::linkActivated, this, [this](const QString& artistName) {
        if (!artistName.isEmpty()) openArtistInArtistView(artistName);
    });
    m_npAlbumLabel = new QLabel("", m_rightPane);
    m_npAlbumLabel->setStyleSheet("color: #8c92a4; font-size: 12px;");
    m_npAlbumLabel->setWordWrap(true);
    m_npFormatLabel = new QLabel("", m_rightPane);
    m_npFormatLabel->setStyleSheet("color: #f5a623; font-size: 11px; font-weight: 600;");
    m_npRating = new StarRatingWidget(m_rightPane);
    m_npLoveBtn = new QPushButton("♡", m_rightPane);
    m_npLoveBtn->setCheckable(true);
    m_npLoveBtn->setFixedSize(28, 26);
    m_npLoveBtn->setToolTip("Love / Favorite current track");
    m_npLoveBtn->setStyleSheet(
        "QPushButton { background: transparent; border: none; font-size: 16px; color: #8c92a4; }"
        "QPushButton:hover { color: #ff6b81; }"
        "QPushButton:checked { color: #ff4757; }");
    connect(m_npLoveBtn, &QPushButton::toggled, this, [this](bool on) {
        m_npLoveBtn->setText(on ? "❤️" : "♡");
        if (m_queueIndex >= 0 && m_queueIndex < m_queue.size()) {
            m_queue[m_queueIndex].isLoved = on;
            m_db.setTrackLoved(m_queue[m_queueIndex].id, on);
            if (m_trackTable) m_trackTable->updateTrackLoved(m_queue[m_queueIndex].id, on);
        }
    });

    auto* ratingLoveRow = new QHBoxLayout();
    ratingLoveRow->setContentsMargins(0, 0, 0, 0);
    ratingLoveRow->setSpacing(6);
    ratingLoveRow->addWidget(m_npRating);
    ratingLoveRow->addWidget(m_npLoveBtn);
    ratingLoveRow->addStretch();

    rightLayout->addWidget(m_npTitleLabel);
    rightLayout->addWidget(m_npArtistLabel);
    rightLayout->addWidget(m_npAlbumLabel);
    rightLayout->addWidget(m_npFormatLabel);
    rightLayout->addLayout(ratingLoveRow);

    m_waveform = new WaveformWidget(m_rightPane);
    connect(m_waveform, &WaveformWidget::seekRequested, this, &MainWindow::activeSeekSeconds);
    connect(m_waveform, &WaveformWidget::addBookmarkAtRequested, this, &MainWindow::addBookmarkAtTime);
    connect(m_waveform, &WaveformWidget::deleteBookmarkRequested, this, [this](int64_t id) {
        m_db.deleteBookmark(id);
        refreshWaveformBookmarks();
    });
    connect(m_waveform, &WaveformWidget::setLoopARequested, this, [this](double sec) {
        m_loopA = sec;
        if (m_loopB > 0.0 && m_loopB <= m_loopA + 0.5) m_loopB = -1.0;
        if (m_waveform) m_waveform->setLoopRange(m_loopA, m_loopB);
        if (m_abLoopBtn) {
            if (m_loopB > m_loopA) {
                m_abLoopBtn->setText("A↔B");
                m_abLoopBtn->setStyleSheet("background: #f5a623; color: #101116; font-weight: bold;");
            } else {
                m_abLoopBtn->setText("A-");
                m_abLoopBtn->setStyleSheet("background: #3a2d14; color: #f5a623; font-weight: bold;");
            }
        }
        updateStatusSelection(QString("Loop A set at %1").arg(formatSec(m_loopA)));
    });
    connect(m_waveform, &WaveformWidget::setLoopBRequested, this, [this](double sec) {
        if (m_loopA < 0.0) m_loopA = 0.0;
        if (sec > m_loopA + 0.5) {
            m_loopB = sec;
            if (m_waveform) m_waveform->setLoopRange(m_loopA, m_loopB);
            if (m_abLoopBtn) {
                m_abLoopBtn->setText("A↔B");
                m_abLoopBtn->setStyleSheet("background: #f5a623; color: #101116; font-weight: bold;");
            }
            updateStatusSelection(QString("Looping %1 ↔ %2").arg(formatSec(m_loopA), formatSec(m_loopB)));
            activeSeekSeconds(m_loopA);
        }
    });
    connect(m_waveform, &WaveformWidget::clearLoopRequested, this, [this]() {
        m_loopA = -1.0;
        m_loopB = -1.0;
        if (m_waveform) m_waveform->setLoopRange(-1.0, -1.0);
        if (m_abLoopBtn) {
            m_abLoopBtn->setText("A-B");
            m_abLoopBtn->setStyleSheet("");
        }
        updateStatusSelection("A–B Loop cleared");
    });
    rightLayout->addWidget(m_waveform);

    m_spectrum = new SpectrumWidget(m_rightPane);
    rightLayout->addWidget(m_spectrum);

    m_rightTabs = new QTabWidget(m_rightPane);
    auto* queueTab = new QWidget(m_rightTabs);
    auto* queueTabLayout = new QVBoxLayout(queueTab);
    queueTabLayout->setContentsMargins(0, 6, 0, 0);
    queueTabLayout->setSpacing(4);

    auto* qHeaderRow = new QHBoxLayout();
    m_autoDjBtn = new QPushButton("Auto-DJ", queueTab);
    m_autoDjBtn->setCheckable(true);
    m_autoDjBtn->setContextMenuPolicy(Qt::CustomContextMenu);
    m_autoDjBtn->setToolTip("Toggle Auto-DJ (right-click or click ⚙ to configure rules)");
    auto* autoDjSettingsBtn = new QPushButton("Filter...", queueTab);
    autoDjSettingsBtn->setToolTip("Configure Auto-DJ Filter Rules (Genre, Decade/Year, Rating, BPM) & fill queue immediately");
    connect(autoDjSettingsBtn, &QPushButton::clicked, this, &MainWindow::openAutoDjSettings);
    connect(m_autoDjBtn, &QPushButton::customContextMenuRequested, this, [this](const QPoint&) {
        openAutoDjSettings();
    });
    auto* shuffleQBtn = new QPushButton("🔀", queueTab);
    shuffleQBtn->setFixedWidth(26);
    shuffleQBtn->setToolTip("Shuffle upcoming tracks in Queue");
    connect(shuffleQBtn, &QPushButton::clicked, this, [this]() {
        const int start = (m_queueIndex >= 0 && m_queueIndex < m_queue.size()) ? (m_queueIndex + 1) : 0;
        if (m_queue.size() - start > 1) {
            pushQueueUndoSnapshot();
            std::shuffle(m_queue.begin() + start, m_queue.end(), *QRandomGenerator::global());
            refreshQueueWidget();
            preloadNextGaplessTrack();
        }
    });

    auto* saveQBtn = new QPushButton("💾", queueTab);
    saveQBtn->setFixedWidth(26);
    saveQBtn->setToolTip("Save current Queue as a Playlist...");
    connect(saveQBtn, &QPushButton::clicked, this, &MainWindow::saveQueueAsPlaylist);

    auto* trimQBtn = new QPushButton("🧹", queueTab);
    trimQBtn->setFixedWidth(26);
    trimQBtn->setToolTip("Remove already-played tracks above current track");
    connect(trimQBtn, &QPushButton::clicked, this, [this]() {
        if (m_queueIndex > 0 && m_queueIndex < m_queue.size()) {
            pushQueueUndoSnapshot();
            m_queue.remove(0, m_queueIndex);
            m_queueIndex = 0;
            refreshQueueWidget();
        }
    });

    m_queueUndoBtn = new QPushButton("↩", queueTab);
    m_queueUndoBtn->setFixedWidth(26);
    m_queueUndoBtn->setEnabled(false);
    m_queueUndoBtn->setToolTip("Undo last Queue change (Ctrl+Shift+Z)");
    connect(m_queueUndoBtn, &QPushButton::clicked, this, &MainWindow::undoQueueChange);

    auto* styleQBtn = new QPushButton("🎨", queueTab);
    styleQBtn->setFixedWidth(28);
    styleQBtn->setToolTip("Customize Play Queue appearance (lines, tags, colors & artwork)");
    connect(styleQBtn, &QPushButton::clicked, this, &MainWindow::openQueueStyleDialog);

    auto* clearQBtn = new QPushButton("Clear", queueTab);
    clearQBtn->setFlat(true);
    qHeaderRow->addWidget(m_autoDjBtn);
    qHeaderRow->addWidget(autoDjSettingsBtn);
    qHeaderRow->addStretch();
    qHeaderRow->addWidget(m_queueUndoBtn);
    qHeaderRow->addWidget(shuffleQBtn);
    qHeaderRow->addWidget(saveQBtn);
    qHeaderRow->addWidget(trimQBtn);
    qHeaderRow->addWidget(styleQBtn);
    qHeaderRow->addWidget(clearQBtn);
    queueTabLayout->addLayout(qHeaderRow);

    m_queueFilterEdit = new QLineEdit(queueTab);
    m_queueFilterEdit->setPlaceholderText("Filter queue...");
    m_queueFilterEdit->setClearButtonEnabled(true);
    m_queueFilterEdit->setStyleSheet("font-size: 12px; padding: 3px 6px;");
    queueTabLayout->addWidget(m_queueFilterEdit);

    m_queueStyle = QueueDisplayConfig::load();
    m_queueList = new QListWidget(queueTab);
    m_queueList->setMouseTracking(true);
    m_queueDelegate = new QueueItemDelegate(&m_queueStyle, m_queueList);
    m_queueList->setItemDelegate(m_queueDelegate);
    connect(m_queueFilterEdit, &QLineEdit::textChanged, this, [this](const QString& q) {
        const QString needle = q.trimmed();
        for (int i = 0; i < m_queueList->count(); ++i) {
            if (auto* item = m_queueList->item(i)) {
                item->setHidden(!needle.isEmpty() && !item->text().contains(needle, Qt::CaseInsensitive));
            }
        }
    });
    m_queueList->setContextMenuPolicy(Qt::CustomContextMenu);
    m_queueList->setAcceptDrops(true);
    m_queueList->viewport()->setAcceptDrops(true);
    m_queueList->viewport()->installEventFilter(this);
    m_queueList->setDragDropMode(QAbstractItemView::InternalMove);
    m_queueList->setDefaultDropAction(Qt::MoveAction);
    connect(m_queueList->model(), &QAbstractItemModel::rowsMoved, this,
            [this](const QModelIndex&, int start, int, const QModelIndex&, int dest) {
                if (start < 0 || start >= m_queue.size()) return;
                int target = (dest > start) ? (dest - 1) : dest;
                target = qBound(0, target, m_queue.size() - 1);
                if (start == target) return;
                const Track moved = m_queue.takeAt(start);
                m_queue.insert(target, moved);
                if (m_queueIndex == start) m_queueIndex = target;
                else if (start < m_queueIndex && target >= m_queueIndex) --m_queueIndex;
                else if (start > m_queueIndex && target <= m_queueIndex) ++m_queueIndex;
                refreshQueueWidget();
            });
    queueTabLayout->addWidget(m_queueList, 1);

    auto* lyricsTab = new QWidget(m_rightTabs);
    auto* lyricsTabLayout = new QVBoxLayout(lyricsTab);
    lyricsTabLayout->setContentsMargins(0, 6, 0, 0);
    lyricsTabLayout->setSpacing(4);

    auto* lyrHdrRow = new QHBoxLayout();
    m_lyricsStatusLabel = new QLabel("", lyricsTab);
    m_lyricsStatusLabel->setStyleSheet("color: #8c92a4; font-size: 11px;");
    m_fetchLyricsBtn = new QPushButton("⬇ Fetch", lyricsTab);
    m_fetchLyricsBtn->setToolTip("Download synced/plain lyrics from LRCLIB and save next to track");
    m_autoLyricsBtn = new QPushButton("Auto", lyricsTab);
    m_autoLyricsBtn->setCheckable(true);
    m_autoLyricsBtn->setChecked(QSettings("Honeycomb", "Honeycomb").value("lyrics/autoFetch", false).toBool());
    m_autoLyricsBtn->setToolTip("Automatically fetch missing lyrics from LRCLIB when a track starts");
    auto* editLyricsBtn = new QPushButton("Edit / Sync", lyricsTab);
    editLyricsBtn->setToolTip("Open Synced Lyrics Editor (shift .lrc timing offset, F8 tap-to-sync, save .lrc or embed)");
    connect(editLyricsBtn, &QPushButton::clicked, this, &MainWindow::openLyricsEditor);
    lyrHdrRow->addWidget(m_lyricsStatusLabel, 1);
    lyrHdrRow->addWidget(editLyricsBtn);
    lyrHdrRow->addWidget(m_fetchLyricsBtn);
    lyrHdrRow->addWidget(m_autoLyricsBtn);
    lyricsTabLayout->addLayout(lyrHdrRow);

    m_sidebarLyricsList = new QListWidget(lyricsTab);
    m_sidebarLyricsList->setWordWrap(true);
    m_sidebarLyricsList->setSelectionMode(QAbstractItemView::NoSelection);
    m_sidebarLyricsList->setFocusPolicy(Qt::NoFocus);
    lyricsTabLayout->addWidget(m_sidebarLyricsList, 1);

    m_lyricsFetcher = new LyricsFetcher(this);
    connect(m_autoLyricsBtn, &QPushButton::toggled, this, [](bool on) {
        QSettings("Honeycomb", "Honeycomb").setValue("lyrics/autoFetch", on);
    });
    connect(m_fetchLyricsBtn, &QPushButton::clicked, this, [this]() {
        if (m_queueIndex >= 0 && m_queueIndex < m_queue.size()) {
            m_lyricsStatusLabel->setText("Searching LRCLIB...");
            m_lyricsFetcher->fetchForTrack(m_queue[m_queueIndex]);
        }
    });
    connect(m_lyricsFetcher, &LyricsFetcher::lyricsFetched, this, [this](const QString& trackPath, bool synced, const QString&) {
        if (m_queueIndex >= 0 && m_queueIndex < m_queue.size() && m_queue[m_queueIndex].path == trackPath) {
            reloadCurrentLyrics();
            m_lyricsStatusLabel->setText(synced ? "Synced (.lrc) saved" : "Plain (.txt) saved");
        }
    });
    connect(m_lyricsFetcher, &LyricsFetcher::lyricsNotFound, this, [this](const QString& trackPath, const QString& msg) {
        if (m_queueIndex >= 0 && m_queueIndex < m_queue.size() && m_queue[m_queueIndex].path == trackPath) {
            m_lyricsStatusLabel->setText(msg);
        }
    });

    auto* detailsScroll = new QScrollArea(m_rightTabs);
    detailsScroll->setWidgetResizable(true);
    detailsScroll->setFrameShape(QFrame::NoFrame);
    m_detailsLabel = new QLabel("No track playing.", detailsScroll);
    m_detailsLabel->setWordWrap(true);
    m_detailsLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_detailsLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_detailsLabel->setStyleSheet("color: #c4c8d4; font-size: 12px; padding: 8px;");
    detailsScroll->setWidget(m_detailsLabel);

    auto* bioScroll = new QScrollArea(m_rightTabs);
    bioScroll->setWidgetResizable(true);
    bioScroll->setFrameShape(QFrame::NoFrame);
    auto* bioContainer = new QWidget(bioScroll);
    auto* bioLay = new QVBoxLayout(bioContainer);
    bioLay->setContentsMargins(8, 8, 8, 8);
    bioLay->setSpacing(8);
    auto* bioBtnRow = new QHBoxLayout();
    bioBtnRow->setContentsMargins(0, 0, 0, 0);
    bioBtnRow->setSpacing(6);
    auto* setArtistPicBtn = new QPushButton("Set Picture...", bioContainer);
    setArtistPicBtn->setToolTip("Choose a local image file for the current artist");
    auto* refetchArtistPicBtn = new QPushButton("Re-fetch", bioContainer);
    refetchArtistPicBtn->setToolTip("Re-fetch artist picture online (Deezer / TheAudioDB / Wikipedia)");
    bioBtnRow->addStretch(1);
    bioBtnRow->addWidget(setArtistPicBtn);
    bioBtnRow->addWidget(refetchArtistPicBtn);
    bioLay->addLayout(bioBtnRow);

    connect(setArtistPicBtn, &QPushButton::clicked, this, [this]() {
        const QString artist = ArtistImageCache::primaryArtistName(m_lastBioArtist);
        if (artist.isEmpty()) return;
        const QString file = QFileDialog::getOpenFileName(
            this, QString("Choose Artist Picture for %1").arg(artist),
            QString(), "Images (*.png *.jpg *.jpeg *.webp *.bmp)");
        if (!file.isEmpty() && m_artistImageCache) {
            m_artistImageCache->setCustomArtistImage(artist, file);
        }
    });
    connect(refetchArtistPicBtn, &QPushButton::clicked, this, [this]() {
        const QString artist = ArtistImageCache::primaryArtistName(m_lastBioArtist);
        if (!artist.isEmpty() && m_artistImageCache) {
            m_artistImageCache->requestArtistImage(artist, QString(), true);
        }
    });

    m_bioPhotoLabel = new QLabel(bioContainer);
    m_bioPhotoLabel->setAlignment(Qt::AlignCenter);
    m_bioPhotoLabel->setVisible(false);
    m_bioTextLabel = new QLabel("Play a track to load artist biography & picture.", bioContainer);
    m_bioTextLabel->setWordWrap(true);
    m_bioTextLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_bioTextLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_bioTextLabel->setStyleSheet("color: #c4c8d4; font-size: 12px;");
    bioLay->addWidget(m_bioPhotoLabel);
    bioLay->addWidget(m_bioTextLabel, 1);
    bioScroll->setWidget(bioContainer);

    connect(m_artistImageCache, &ArtistImageCache::artistImageReady, this,
            [this](const QString& artist, const QPixmap& px) {
                if (px.isNull()) return;
                const QString curPrimary = ArtistImageCache::primaryArtistName(m_lastBioArtist);
                if (curPrimary.isEmpty() || artist.compare(curPrimary, Qt::CaseInsensitive) != 0) return;

                const QPixmap portrait = ArtistImageCache::makeCircularPixmap(px, 168);
                if (m_bioPhotoLabel) {
                    m_bioPhotoLabel->setPixmap(portrait);
                    m_bioPhotoLabel->setVisible(true);
                }
                if (m_nowPlayingPage && m_bioTextLabel) {
                    m_nowPlayingPage->setArtistBio(m_bioTextLabel->text(), portrait);
                }
                if (m_currentFanart.isNull()) {
                    m_currentFanart = px;
                    if (m_theater) m_theater->setFanartBackdrop(m_currentFanart);
                }
            });

    m_bioFetcher = new ArtistBioFetcher(this);
    connect(m_bioFetcher, &ArtistBioFetcher::bioReady, this, [this](const ArtistBioInfo& info) {
        QPixmap displayPhoto;
        if (m_artistImageCache) {
            QPixmap cached = m_artistImageCache->getArtistImage(info.artist);
            if (!cached.isNull()) {
                displayPhoto = ArtistImageCache::makeCircularPixmap(cached, 168);
            }
        }
        if (displayPhoto.isNull() && !info.photo.isNull()) {
            displayPhoto = ArtistImageCache::makeCircularPixmap(info.photo, 168);
        }
        if (m_bioPhotoLabel) {
            if (!displayPhoto.isNull()) {
                m_bioPhotoLabel->setPixmap(displayPhoto);
                m_bioPhotoLabel->setVisible(true);
            }
        }
        if (m_bioTextLabel) {
            QString meta;
            if (!info.origin.isEmpty()) meta += "<b>Origin:</b> " + info.origin.toHtmlEscaped() + "<br>";
            if (!info.style.isEmpty()) meta += "<b>Style:</b> " + info.style.toHtmlEscaped() + "<br>";
            if (!meta.isEmpty()) meta += "<br>";
            m_bioTextLabel->setText(QString("<b>%1</b><br>%2%3")
                                        .arg(info.artist.toHtmlEscaped(), meta,
                                             info.summary.toHtmlEscaped().replace("\n", "<br>")));
            if (m_nowPlayingPage) {
                m_nowPlayingPage->setArtistBio(m_bioTextLabel->text(), displayPhoto);
            }
        }
        if (!info.fanart.isNull()) {
            m_currentFanart = info.fanart;
            if (m_theater) m_theater->setFanartBackdrop(m_currentFanart);
        }
    });
    connect(m_bioFetcher, &ArtistBioFetcher::bioFailed, this, [this](const QString&, const QString& reason) {
        if (m_bioTextLabel) m_bioTextLabel->setText(reason);
        if (m_nowPlayingPage && m_bioPhotoLabel) {
            QPixmap pm = m_bioPhotoLabel->isVisible() ? m_bioPhotoLabel->pixmap() : QPixmap();
            m_nowPlayingPage->setArtistBio(reason, pm);
        }
    });

    m_rightTabs->addTab(queueTab, "Queue");
    m_rightTabs->addTab(lyricsTab, "Lyrics");
    m_rightTabs->addTab(bioScroll, "Bio");
    m_rightTabs->addTab(detailsScroll, "Details");
    rightLayout->addWidget(m_rightTabs, 1);

    mainSplitter->addWidget(m_rightPane);
    mainSplitter->setStretchFactor(0, 0);
    mainSplitter->setStretchFactor(1, 1);
    mainSplitter->setStretchFactor(2, 0);

    // --- SELECTION & QUEUE STATUS BAR ---
    m_statusBar = new QWidget(central);
    m_statusBar->setFixedHeight(22);
    m_statusBar->setStyleSheet("background: #14161e; border-top: 1px solid #222530;");
    auto* stLayout = new QHBoxLayout(m_statusBar);
    stLayout->setContentsMargins(12, 0, 12, 0);
    m_statusLeftLabel = new QLabel("", m_statusBar);
    m_statusLeftLabel->setStyleSheet("color: #8c92a4; font-size: 11px;");
    m_statusRightLabel = new QLabel("queued: 0:00", m_statusBar);
    m_statusRightLabel->setStyleSheet("color: #8c92a4; font-size: 11px;");
    stLayout->addWidget(m_statusLeftLabel);
    stLayout->addStretch();
    stLayout->addWidget(m_statusRightLabel);
    rootLayout->addWidget(m_statusBar);

    // Panels / Layout Settings Menu
    {
        QSettings uiSettings("Honeycomb", "Honeycomb");
        const bool showLeft = uiSettings.value("ui/panels/leftSidebar", true).toBool();
        const bool showRight = uiSettings.value("ui/panels/rightSidebar", true).toBool();
        const bool showNpArt = uiSettings.value("ui/panels/npArt", true).toBool();
        const bool showWaveform = uiSettings.value("ui/panels/waveform", true).toBool();
        const bool showSpectrum = uiSettings.value("ui/panels/spectrum", true).toBool();
        const bool showQueueLyrics = uiSettings.value("ui/panels/queueLyrics", true).toBool();
        const bool showStatusBar = uiSettings.value("ui/panels/statusBar", true).toBool();
        const bool showAlphaBar = uiSettings.value("ui/panels/alphaBar", true).toBool();
        m_notifyTrackChange = uiSettings.value("ui/notifyTrackChange", true).toBool();

        m_leftPane->setVisible(showLeft);
        m_rightPane->setVisible(showRight);
        m_npArtLabel->setVisible(showNpArt);
        m_waveform->setVisible(showWaveform);
        m_spectrum->setVisible(showSpectrum);
        m_rightTabs->setVisible(showQueueLyrics);
        m_statusBar->setVisible(showStatusBar);
        m_alphaBar->setVisible(showAlphaBar);

        auto* panelsMenu = new QMenu(m_panelsBtn);
        m_actLeftSidebar = panelsMenu->addAction("Left Sidebar (Collections & Playlists)");
        m_actLeftSidebar->setCheckable(true);
        m_actLeftSidebar->setChecked(showLeft);
        connect(m_actLeftSidebar, &QAction::toggled, this, [this](bool on) {
            m_leftPane->setVisible(on);
            QSettings("Honeycomb", "Honeycomb").setValue("ui/panels/leftSidebar", on);
        });

        m_actRightSidebar = panelsMenu->addAction("Right Sidebar (Now Playing & Queue)");
        m_actRightSidebar->setCheckable(true);
        m_actRightSidebar->setChecked(showRight);
        connect(m_actRightSidebar, &QAction::toggled, this, [this](bool on) {
            m_rightPane->setVisible(on);
            QSettings("Honeycomb", "Honeycomb").setValue("ui/panels/rightSidebar", on);
        });

        m_actColBrowser = panelsMenu->addAction("Column Browser");
        m_actColBrowser->setCheckable(true);
        connect(m_actColBrowser, &QAction::toggled, this, [this](bool on) {
            m_colBrowserBtn->setChecked(on);
        });

        m_actThumbBrowser = panelsMenu->addAction("Thumbnail Browser");
        m_actThumbBrowser->setCheckable(true);
        connect(m_actThumbBrowser, &QAction::toggled, this, [this](bool on) {
            m_thumbBrowserBtn->setChecked(on);
        });

        QAction* customTagsAct = panelsMenu->addAction("Custom & Virtual Tags...");
        connect(customTagsAct, &QAction::triggered, this, &MainWindow::openCustomTagsDialog);

        m_actAlphaBar = panelsMenu->addAction("A–Z Quick Filter Bar");
        m_actAlphaBar->setCheckable(true);
        m_actAlphaBar->setChecked(showAlphaBar);
        connect(m_actAlphaBar, &QAction::toggled, this, [this](bool on) {
            m_alphaBar->setVisible(on);
            QSettings("Honeycomb", "Honeycomb").setValue("ui/panels/alphaBar", on);
        });

        m_actStatusBar = panelsMenu->addAction("Status Bar (Selection & Queue)");
        m_actStatusBar->setCheckable(true);
        m_actStatusBar->setChecked(showStatusBar);
        connect(m_actStatusBar, &QAction::toggled, this, [this](bool on) {
            m_statusBar->setVisible(on);
            QSettings("Honeycomb", "Honeycomb").setValue("ui/panels/statusBar", on);
        });

        panelsMenu->addSeparator();

        m_actNpArt = panelsMenu->addAction("Now Playing Cover Art");
        m_actNpArt->setCheckable(true);
        m_actNpArt->setChecked(showNpArt);
        connect(m_actNpArt, &QAction::toggled, this, [this](bool on) {
            m_npArtLabel->setVisible(on);
            QSettings("Honeycomb", "Honeycomb").setValue("ui/panels/npArt", on);
        });

        m_actWaveform = panelsMenu->addAction("Waveform Seekbar");
        m_actWaveform->setCheckable(true);
        m_actWaveform->setChecked(showWaveform);
        connect(m_actWaveform, &QAction::toggled, this, [this](bool on) {
            m_waveform->setVisible(on);
            QSettings("Honeycomb", "Honeycomb").setValue("ui/panels/waveform", on);
        });

        m_actSpectrum = panelsMenu->addAction("Spectrum Visualizer");
        m_actSpectrum->setCheckable(true);
        m_actSpectrum->setChecked(showSpectrum);
        connect(m_actSpectrum, &QAction::toggled, this, [this](bool on) {
            m_spectrum->setVisible(on);
            QSettings("Honeycomb", "Honeycomb").setValue("ui/panels/spectrum", on);
        });

        QAction* vuAct = panelsMenu->addAction("Stereo Peak VU Meter (Transport Bar)");
        vuAct->setCheckable(true);
        const bool showVu = QSettings("Honeycomb", "Honeycomb").value("ui/showVuMeter", true).toBool();
        vuAct->setChecked(showVu);
        connect(vuAct, &QAction::toggled, this, [this](bool on) {
            if (m_vuMeter) m_vuMeter->setVisible(on);
            QSettings("Honeycomb", "Honeycomb").setValue("ui/showVuMeter", on);
        });

        QAction* badgesAct = panelsMenu->addAction("Album Cover Badges (CDs / Type / Format)");
        badgesAct->setCheckable(true);
        const bool showBadges = QSettings("Honeycomb", "Honeycomb").value("ui/albumCoverBadges", true).toBool();
        AlbumGridView::setShowBadges(showBadges);
        badgesAct->setChecked(showBadges);
        connect(badgesAct, &QAction::toggled, this, [this](bool on) {
            AlbumGridView::setShowBadges(on);
            QSettings("Honeycomb", "Honeycomb").setValue("ui/albumCoverBadges", on);
            if (m_albumGrid) m_albumGrid->viewport()->update();
        });

        m_actQueueLyrics = panelsMenu->addAction("Queue / Lyrics / Details Tabs");
        m_actQueueLyrics->setCheckable(true);
        m_actQueueLyrics->setChecked(showQueueLyrics);
        connect(m_actQueueLyrics, &QAction::toggled, this, [this](bool on) {
            m_rightTabs->setVisible(on);
            QSettings("Honeycomb", "Honeycomb").setValue("ui/panels/queueLyrics", on);
        });

        m_actNotify = panelsMenu->addAction("Track-Change Desktop Notifications");
        m_actNotify->setCheckable(true);
        m_actNotify->setChecked(m_notifyTrackChange);
        connect(m_actNotify, &QAction::toggled, this, [this](bool on) {
            m_notifyTrackChange = on;
            QSettings("Honeycomb", "Honeycomb").setValue("ui/notifyTrackChange", on);
        });

        panelsMenu->addSeparator();

        m_actShowMenuBar = panelsMenu->addAction("Show Top Menu Bar");
        m_actShowMenuBar->setCheckable(true);
        m_actShowMenuBar->setChecked(QSettings("Honeycomb", "Honeycomb").value("ui/showMenuBar", true).toBool());
        connect(m_actShowMenuBar, &QAction::toggled, this, [this](bool on) {
            if (menuBar()) menuBar()->setVisible(on);
            QSettings("Honeycomb", "Honeycomb").setValue("ui/showMenuBar", on);
        });

        QAction* appearAct = panelsMenu->addAction("UI & Font Preferences...");
        connect(appearAct, &QAction::triggered, this, &MainWindow::openAppearanceDialog);
        applyUiDensity(ThemeManager::loadPreferences().tableRowHeightPx);

        QAction* shortcutsAct = panelsMenu->addAction("Keyboard Shortcuts...");
        connect(shortcutsAct, &QAction::triggered, this, &MainWindow::openShortcutsDialog);

        m_actPartyMode = panelsMenu->addAction("Party Mode (Lock UI)...");
        connect(m_actPartyMode, &QAction::triggered, this, &MainWindow::togglePartyMode);

        connect(panelsMenu->addAction("Compact Player Mode (Always-on-Top Bar)"),
                &QAction::triggered, this, &MainWindow::toggleCompactPlayer);

        QAction* rotArtAct = panelsMenu->addAction("Rotate Multiple Embedded Artworks (12s)");
        rotArtAct->setCheckable(true);
        rotArtAct->setChecked(m_rotateEmbeddedArt);
        connect(rotArtAct, &QAction::toggled, this, [this](bool on) {
            m_rotateEmbeddedArt = on;
            QSettings("Honeycomb", "Honeycomb").setValue("ui/rotateEmbeddedArt", on);
            if (m_artRotateTimer) {
                if (on && m_embeddedArts.size() >= 2) m_artRotateTimer->start();
                else m_artRotateTimer->stop();
            }
        });
        connect(panelsMenu->addAction("Embed Extra Picture (Back / Booklet / Disc)..."),
                &QAction::triggered, this, &MainWindow::embedExtraPictureForCurrentTrack);

        m_minimizeToTray = QSettings("Honeycomb", "Honeycomb").value("ui/minimizeToTray", false).toBool();
        QAction* minTrayAct = panelsMenu->addAction("Minimize to System Tray on Close");
        minTrayAct->setCheckable(true);
        minTrayAct->setChecked(m_minimizeToTray);
        connect(minTrayAct, &QAction::toggled, this, [this](bool on) {
            m_minimizeToTray = on;
            QSettings("Honeycomb", "Honeycomb").setValue("ui/minimizeToTray", on);
        });

        panelsMenu->addSeparator();

        QMenu* presetsMenu = panelsMenu->addMenu("Workspace Presets");
        connect(presetsMenu, &QMenu::aboutToShow, this, [this, presetsMenu]() {
            rebuildLayoutPresetsMenu(presetsMenu);
        });

        QAction* resetLayoutAct = panelsMenu->addAction("Reset Default Layout");
        connect(resetLayoutAct, &QAction::triggered, this, [this]() {
            applyLayoutPreset("Default");
        });

        connect(panelsMenu, &QMenu::aboutToShow, this, [this]() {
            m_actColBrowser->blockSignals(true);
            m_actColBrowser->setChecked(m_colBrowser->isVisible());
            m_actColBrowser->blockSignals(false);
            if (m_actThumbBrowser && m_thumbBrowser) {
                m_actThumbBrowser->blockSignals(true);
                m_actThumbBrowser->setChecked(m_thumbBrowser->isVisible());
                m_actThumbBrowser->blockSignals(false);
            }
        });

        m_panelsBtn->setMenu(panelsMenu);
    }

    // --- BOTTOM TRANSPORT BAR ---
    auto* transportBar = new QWidget(central);
    transportBar->setFixedHeight(64);
    transportBar->setStyleSheet("background: #101116; border-top: 1px solid #262833;");
    auto* tLayout = new QHBoxLayout(transportBar);
    tLayout->setContentsMargins(14, 6, 14, 6);
    tLayout->setSpacing(10);

    auto* prevBtn = new QPushButton("⏮", transportBar);
    m_playPauseBtn = new QPushButton("▶", transportBar);
    m_playPauseBtn->setFlat(true);
    m_playPauseBtn->setFixedSize(36, 36);
    m_playPauseBtn->setStyleSheet("QPushButton { background: transparent; border: none; color: #f5a623; font-size: 20px; font-weight: bold; } QPushButton:hover { color: #ffd27d; }");
    auto* nextBtn = new QPushButton("⏭", transportBar);
    m_shuffleBtn = new QPushButton("🔀", transportBar);
    m_shuffleBtn->setCheckable(true);
    m_repeatBtn = new QPushButton("🔁", transportBar);
    m_repeatBtn->setCheckable(true);

    m_seekSlider = new QSlider(Qt::Horizontal, transportBar);
    m_seekSlider->setRange(0, 1000);
    m_timeLabel = new QLabel("0:00 / 0:00", transportBar);
    m_timeLabel->setMinimumWidth(90);

    m_volumeSlider = new QSlider(Qt::Horizontal, transportBar);
    m_volumeSlider->setRange(0, 100);
    m_volumeSlider->setValue(80);
    m_volumeSlider->setFixedWidth(100);
    m_audio->setVolume(80);

    auto* audioBtn = new QPushButton("Audio ▾", transportBar);
    audioBtn->setToolTip("Playback DSP, Equalizer, Sleep Timer & Output settings");
    auto* audioMenu = new QMenu(audioBtn);

    // Restore all persisted DSP & audio settings on startup
    QSettings audioSettings("Honeycomb", "Honeycomb");
    m_audio->setReplayGain(static_cast<AudioEngine::ReplayGainMode>(
        audioSettings.value("audio/replayGain", static_cast<int>(AudioEngine::ReplayGainMode::Album)).toInt()));
    m_audio->setCrossfadeSeconds(audioSettings.value("audio/crossfadeSec", 0).toInt());
    m_audio->setSpeed(audioSettings.value("audio/speed", 1.0).toDouble());
    m_audio->setPitchCorrection(audioSettings.value("audio/pitchCorrection", true).toBool());
    m_audio->setSkipSilence(audioSettings.value("audio/skipSilence", false).toBool());
    m_audio->setStereoBalance(audioSettings.value("audio/stereoBalance", 0.0).toDouble());
    m_audio->setMonoDownmix(audioSettings.value("audio/monoDownmix", false).toBool());
    m_audio->setAudioDevice(audioSettings.value("audio/outputDevice", "auto").toString());
    EqualizerDialog::applySavedEqualizer(m_audio);

    QAction* dspSleepAct = audioMenu->addAction("Playback DSP & Sleep Timer...");
    connect(dspSleepAct, &QAction::triggered, this, &MainWindow::openDspSleepDialog);
    QAction* eqAct = audioMenu->addAction("10-Band Equalizer...");
    connect(eqAct, &QAction::triggered, this, &MainWindow::openEqualizer);

    QMenu* rgMenu = audioMenu->addMenu("ReplayGain Mode");
    connect(rgMenu, &QMenu::aboutToShow, this, [this, rgMenu]() {
        rgMenu->clear();
        auto* grp = new QActionGroup(rgMenu);
        const int cur = static_cast<int>(m_audio->replayGain());
        const QVector<QPair<QString, int>> modes = {
            {"Off", 0},
            {"Track Gain", 1},
            {"Album Gain", 2},
            {"Smart Gain (Auto Album / Track)", 3}
        };
        for (const auto& m : modes) {
            QAction* act = rgMenu->addAction(m.first);
            act->setCheckable(true);
            act->setChecked(cur == m.second);
            grp->addAction(act);
            connect(act, &QAction::triggered, this, [this, val = m.second]() {
                m_audio->setReplayGain(static_cast<AudioEngine::ReplayGainMode>(val));
                QSettings("Honeycomb", "Honeycomb").setValue("audio/replayGain", val);
            });
        }
    });

    audioMenu->addSeparator();
    QMenu* outDevMenu = audioMenu->addMenu("Output Device");
    connect(outDevMenu, &QMenu::aboutToShow, this, [this, outDevMenu]() {
        outDevMenu->clear();
        auto* grp = new QActionGroup(outDevMenu);
        const QString cur = m_audio->currentAudioDevice();
        const auto devices = m_audio->availableAudioDevices();
        for (const auto& dev : devices) {
            QAction* act = outDevMenu->addAction(dev.description);
            act->setCheckable(true);
            act->setChecked(dev.name == cur);
            grp->addAction(act);
            connect(act, &QAction::triggered, this, [this, name = dev.name]() {
                m_audio->setAudioDevice(name);
                QSettings("Honeycomb", "Honeycomb").setValue("audio/outputDevice", name);
            });
        }
    });

    QMenu* bookmarksMenu = audioMenu->addMenu("Bookmarks");
    connect(bookmarksMenu, &QMenu::aboutToShow, this, [this, bookmarksMenu]() {
        rebuildBookmarksMenu(bookmarksMenu);
    });

    QAction* scrobbleAct = audioMenu->addAction("Scrobbling (ListenBrainz / Last.fm)...");
    connect(scrobbleAct, &QAction::triggered, this, &MainWindow::openScrobbleSettings);

    audioMenu->addSeparator();
    m_continueNextAlbum = audioSettings.value("playback/continueNextAlbum", false).toBool();
    QAction* nextAlbumAct = audioMenu->addAction("Continue to Next Album in Collection");
    nextAlbumAct->setCheckable(true);
    nextAlbumAct->setChecked(m_continueNextAlbum);
    connect(nextAlbumAct, &QAction::toggled, this, [this](bool on) {
        m_continueNextAlbum = on;
        QSettings("Honeycomb", "Honeycomb").setValue("playback/continueNextAlbum", on);
    });

    m_shuffleAlbums = audioSettings.value("playback/shuffleAlbums", false).toBool();
    QAction* shuffleAlbAct = audioMenu->addAction("Shuffle Albums in Collection");
    shuffleAlbAct->setCheckable(true);
    shuffleAlbAct->setChecked(m_shuffleAlbums);
    connect(audioMenu, &QMenu::aboutToShow, this, [this, shuffleAlbAct]() {
        shuffleAlbAct->blockSignals(true);
        shuffleAlbAct->setChecked(m_shuffleAlbums);
        shuffleAlbAct->blockSignals(false);
    });
    connect(shuffleAlbAct, &QAction::toggled, this, [this](bool on) {
        m_shuffleAlbums = on;
        QSettings("Honeycomb", "Honeycomb").setValue("playback/shuffleAlbums", on);
    });

    audioMenu->addSeparator();
    m_actWebRemote = audioMenu->addAction("Phone / LAN Web Remote (Port 8765)...");
    connect(m_actWebRemote, &QAction::triggered, this, &MainWindow::toggleWebRemote);

    audioBtn->setMenu(audioMenu);

    m_vuMeter = new VuMeterWidget(transportBar);
    m_vuMeter->setVisible(audioSettings.value("ui/showVuMeter", true).toBool());
    m_vuMeter->setVolume(m_volumeSlider->value());

    m_castBtn = new QPushButton("Cast ▾", transportBar);
    m_castBtn->setToolTip("Cast audio to Google / Chromecast speakers");
    m_castMenu = new QMenu(m_castBtn);
    m_castBtn->setMenu(m_castMenu);
    connect(m_castMenu, &QMenu::aboutToShow, this, [this]() {
        m_castDiscovery->refresh();
        rebuildCastMenu();
    });
    rebuildCastMenu();

    m_abLoopBtn = new QPushButton("A-B", transportBar);
    m_abLoopBtn->setFixedWidth(38);
    m_abLoopBtn->setToolTip("A/B Loop: click to set A, click again to set B, click a 3rd time to clear");
    connect(m_abLoopBtn, &QPushButton::clicked, this, &MainWindow::cycleAbLoop);

    m_transportTrackLabel = new QLabel("Not Playing", transportBar);
    m_transportTrackLabel->setStyleSheet("color: #e0e3ec; font-size: 12px; font-weight: 600;");
    m_transportTrackLabel->setMaximumWidth(220);
    m_transportRating = new StarRatingWidget(transportBar);

    auto* theaterBtn = new QPushButton("Theater", transportBar);
    theaterBtn->setToolTip("Full-Screen Theater Mode with Lyrics (Esc to exit)");
    auto* miniBtn = new QPushButton("Mini", transportBar);
    miniBtn->setToolTip("Compact Floating Mini Player");

    m_stopAfterBtn = new QPushButton("⏹1", transportBar);
    m_stopAfterBtn->setCheckable(true);
    m_stopAfterBtn->setFixedWidth(32);
    m_stopAfterBtn->setToolTip("Stop After Current Track (Ctrl+Shift+S)");
    connect(m_stopAfterBtn, &QPushButton::toggled, this, [this](bool on) {
        m_stopAfterCurrent = on;
        if (m_actStopAfterCurrent) {
            m_actStopAfterCurrent->blockSignals(true);
            m_actStopAfterCurrent->setChecked(on);
            m_actStopAfterCurrent->blockSignals(false);
        }
        if (on) {
            m_audio->clearPreloadedNext();
            if (m_scanStatusLabel) m_scanStatusLabel->setText("Will stop after current track");
        } else {
            preloadNextGaplessTrack();
        }
    });

    tLayout->addWidget(m_shuffleBtn);
    tLayout->addWidget(prevBtn);
    tLayout->addWidget(m_playPauseBtn);
    tLayout->addWidget(nextBtn);
    tLayout->addWidget(m_repeatBtn);
    tLayout->addWidget(m_stopAfterBtn);
    tLayout->addWidget(m_abLoopBtn);
    tLayout->addWidget(m_transportTrackLabel);
    tLayout->addWidget(m_seekSlider, 1);
    tLayout->addWidget(m_timeLabel);
    tLayout->addWidget(m_transportRating);
    tLayout->addWidget(new QLabel("🔊", transportBar));
    tLayout->addWidget(m_volumeSlider);
    tLayout->addWidget(m_vuMeter);
    tLayout->addWidget(audioBtn);
    tLayout->addWidget(m_castBtn);
    tLayout->addWidget(theaterBtn);
    tLayout->addWidget(miniBtn);

    rootLayout->addWidget(transportBar);

    connect(theaterBtn, &QPushButton::clicked, this, &MainWindow::enterTheaterMode);
    connect(miniBtn, &QPushButton::clicked, this, &MainWindow::enterMiniPlayer);
    connect(m_backBtn, &QPushButton::clicked, this, &MainWindow::navigateBack);
    connect(m_fwdBtn, &QPushButton::clicked, this, &MainWindow::navigateForward);

    // --- CONNECTIONS ---
    connect(m_editColBtn, &QPushButton::clicked, this, &MainWindow::onEditCurrentCollection);

    connect(m_sidebarList, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        const QString id = item->data(Qt::UserRole).toString();
        if (id.isEmpty() || id == "__lib_root__" || id == "__col_root__" ||
            id == "__smart_pl_root__" || id == "__pl_root__") {
            return;
        }
        if (id == "__now_playing__") {
            activateNowPlaying();
            return;
        }
        if (id == "__inbox__") {
            activateInbox();
            return;
        }
        if (id == "__audiobooks__") {
            activateAudiobooks();
            return;
        }
        if (id == "__explorer__") {
            m_viewingInbox = false;
            if (m_inboxBar) m_inboxBar->setVisible(false);
            if (m_trackTable) m_trackTable->setInboxMode(false);
            m_activePlaylistId.clear();
            m_activeCollectionId.clear();
            closeAlbumDrawer();
            m_viewStack->setCurrentWidget(m_explorerPage);
            updateStatusSelection("Music Explorer");
            updateCurrentTabTitle("Music Explorer");
            if (m_queueIndex >= 0 && m_queueIndex < m_queue.size()) {
                m_explorerPage->onNowPlayingTrackChanged(m_queue[m_queueIndex]);
            }
            return;
        }
        if (id == "__stats__") {
            m_viewingInbox = false;
            if (m_inboxBar) m_inboxBar->setVisible(false);
            if (m_trackTable) m_trackTable->setInboxMode(false);
            m_activePlaylistId.clear();
            m_activeCollectionId.clear();
            closeAlbumDrawer();
            m_statsPage->refresh();
            m_viewStack->setCurrentWidget(m_statsPage);
            updateStatusSelection("Listening History & Statistics");
            updateCurrentTabTitle("Stats & History");
            return;
        }
        if (id == "__folders__") {
            m_viewingInbox = false;
            if (m_inboxBar) m_inboxBar->setVisible(false);
            if (m_trackTable) m_trackTable->setInboxMode(false);
            m_activePlaylistId.clear();
            m_activeCollectionId.clear();
            closeAlbumDrawer();
            const auto mode = static_cast<ViewMode>(m_viewModeCombo->currentData().toInt());
            m_folderPage->setViewMode(mode);
            m_folderPage->setArtworkSize(m_artZoomSlider->value());
            m_folderPage->setGroupByFolder(m_groupByFolderBtn && m_groupByFolderBtn->isChecked());
            m_artZoomSlider->setVisible(mode == ViewMode::AlbumCovers);
            m_folderPage->refreshRoots();
            m_viewStack->setCurrentWidget(m_folderPage);
            updateStatusSelection("Folder Tree Browser");
            updateCurrentTabTitle("Folders");
            return;
        }
        if (id == "__radio__") {
            m_viewingInbox = false;
            if (m_inboxBar) m_inboxBar->setVisible(false);
            if (m_trackTable) m_trackTable->setInboxMode(false);
            m_activePlaylistId.clear();
            m_activeCollectionId.clear();
            closeAlbumDrawer();
            m_viewStack->setCurrentWidget(m_radioPage);
            updateStatusSelection("Internet Radio");
            updateCurrentTabTitle("Internet Radio");
            return;
        }
        if (id == "__podcasts__") {
            m_viewingInbox = false;
            if (m_inboxBar) m_inboxBar->setVisible(false);
            if (m_trackTable) m_trackTable->setInboxMode(false);
            m_activePlaylistId.clear();
            m_activeCollectionId.clear();
            closeAlbumDrawer();
            m_viewStack->setCurrentWidget(m_podcastPage);
            updateStatusSelection("Podcasts");
            updateCurrentTabTitle("Podcasts");
            return;
        }
        if (id.startsWith("__col_folder__:")) {
            toggleCollectionFolderCollapsed(id.mid(15));
            loadCollectionsSidebar();
            return;
        }
        if (id == "__col_root__") {
            return;
        }
        if (item->data(Qt::UserRole + 1).toBool()) {
            activatePlaylist(id);
        } else {
            activateCollection(id);
        }
    });

    connect(m_sidebarList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QListWidgetItem* item = m_sidebarList->itemAt(pos);
        if (!item) {
            QMenu menu(this);
            QAction* newColAct = menu.addAction("+ New Collection / Smart Playlist...");
            QAction* newFolderAct = menu.addAction("+ New Collection Folder...");
            menu.addSeparator();
            QAction* newPlAct = menu.addAction("+ New Playlist...");
            QAction* impPlAct = menu.addAction("Import Playlist (M3U / M3U8 / PLS / XSPF)...");
            menu.addSeparator();
            QAction* foldersAct = menu.addAction("Manage Library Folders...");
            QAction* toInboxAct = menu.addAction("Scan Folder to Inbox...");
            QAction* rescanAct = menu.addAction("Rescan Library");
            QAction* chosen = menu.exec(m_sidebarList->viewport()->mapToGlobal(pos));
            if (chosen == newColAct) onNewCollection();
            else if (chosen == newFolderAct) onNewCollectionFolder();
            else if (chosen == newPlAct) onNewPlaylist();
            else if (chosen == impPlAct) onImportM3U();
            else if (chosen == foldersAct) openLibraryFoldersDialog();
            else if (chosen == toInboxAct) onScanFolderToInbox();
            else if (chosen == rescanAct) {
                const QStringList folders = m_db.libraryFolders();
                if (folders.isEmpty()) openLibraryFoldersDialog();
                else m_scanner->startScan(folders);
            }
            return;
        }
        const QString id = item->data(Qt::UserRole).toString();
        if (id == "__lib_root__" || id == "__folders__" || id == "all") {
            QMenu menu(this);
            QAction* foldersAct = menu.addAction("Manage Library Folders...");
            QAction* addFolderAct = menu.addAction("Add Music Folder...");
            QAction* toInboxAct = menu.addAction("Scan Folder to Inbox...");
            menu.addSeparator();
            QAction* rescanAct = menu.addAction("Rescan Library (Fast Incremental)");
            QAction* deepAct = menu.addAction("Force Full Deep Rescan");
            QAction* chosen = menu.exec(m_sidebarList->viewport()->mapToGlobal(pos));
            if (chosen == foldersAct) openLibraryFoldersDialog();
            else if (chosen == addFolderAct) onAddMusicFolder();
            else if (chosen == toInboxAct) onScanFolderToInbox();
            else if (chosen == rescanAct) {
                const QStringList folders = m_db.libraryFolders();
                if (folders.isEmpty()) openLibraryFoldersDialog();
                else m_scanner->startScan(folders, false, false);
            } else if (chosen == deepAct) {
                const QStringList folders = m_db.libraryFolders();
                if (!folders.isEmpty()) m_scanner->startScan(folders, false, true);
            }
            return;
        }
        if (id == "__inbox__") {
            QMenu menu(this);
            QAction* openAct = menu.addAction("Open Inbox");
            QAction* scanInboxAct = menu.addAction("Scan Folder into Inbox...");
            QAction* chosen = menu.exec(m_sidebarList->viewport()->mapToGlobal(pos));
            if (chosen == openAct) activateInbox();
            else if (chosen == scanInboxAct) onScanFolderToInbox();
            return;
        }
        if (id == "__col_root__") {
            QMenu menu(this);
            QAction* newColAct = menu.addAction("+ New Collection...");
            QAction* newFolderAct = menu.addAction("+ New Collection Folder...");
            menu.addSeparator();
            QAction* sortAlphaAct = menu.addAction("Sort Collections Alphabetically (A–Z)");
            QAction* chosen = menu.exec(m_sidebarList->viewport()->mapToGlobal(pos));
            if (chosen == newFolderAct) {
                onNewCollectionFolder();
            } else if (chosen == newColAct) {
                onNewCollection();
            } else if (chosen == sortAlphaAct) {
                QVector<Collection> sorted = m_collections;
                std::sort(sorted.begin(), sorted.end(), [](const Collection& a, const Collection& b) {
                    if (a.isSystem != b.isSystem) return a.isSystem;
                    return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
                });
                QStringList orderedIds;
                orderedIds.reserve(sorted.size());
                for (const auto& c : sorted) orderedIds.append(c.id);
                m_db.updateCollectionOrder(orderedIds);

                QStringList folders = collectionFolders();
                folders.sort(Qt::CaseInsensitive);
                saveCollectionFolders(folders);

                loadCollectionsSidebar();
                updateStatusSelection("Sorted Collections alphabetically (A–Z)");
            }
            return;
        }
        if (id == "__smart_pl_root__") {
            QMenu menu(this);
            QAction* newSmartAct = menu.addAction("+ New Smart Playlist...");
            if (menu.exec(m_sidebarList->viewport()->mapToGlobal(pos)) == newSmartAct) {
                onNewCollection();
            }
            return;
        }
        if (id == "__pl_root__") {
            QMenu menu(this);
            QAction* newPlAct = menu.addAction("+ New Playlist...");
            QAction* impPlAct = menu.addAction("Import Playlist (M3U / M3U8 / PLS / XSPF)...");
            QAction* chosen = menu.exec(m_sidebarList->viewport()->mapToGlobal(pos));
            if (chosen == newPlAct) onNewPlaylist();
            else if (chosen == impPlAct) onImportM3U();
            return;
        }
        if (id.startsWith("__col_folder__:")) {
            const QString folderName = id.mid(15);
            QMenu menu(this);
            QAction* newInAct = menu.addAction(QString("+ New Collection in \"%1\"...").arg(folderName));
            QAction* renameAct = menu.addAction("Rename Folder...");
            menu.addSeparator();
            QAction* delAct = menu.addAction("Delete Folder (Keep Collections)");
            QAction* chosen = menu.exec(m_sidebarList->viewport()->mapToGlobal(pos));
            if (!chosen) return;
            if (chosen == newInAct) {
                onNewCollectionInFolder(folderName);
            } else if (chosen == renameAct) {
                bool ok = false;
                const QString newName = QInputDialog::getText(this, "Rename Collection Folder", "Folder name:", QLineEdit::Normal, folderName, &ok).trimmed();
                if (!ok || newName.isEmpty() || newName == folderName) return;
                QStringList folders = collectionFolders();
                folders.removeAll(folderName);
                if (!folders.contains(newName, Qt::CaseInsensitive)) folders.append(newName);
                saveCollectionFolders(folders);
                for (Collection c : m_collections) {
                    if (!c.isSystem && c.folder.compare(folderName, Qt::CaseInsensitive) == 0) {
                        c.folder = newName;
                        m_db.saveCollection(c);
                    }
                }
                loadCollectionsSidebar();
            } else if (chosen == delAct) {
                QStringList folders = collectionFolders();
                folders.removeAll(folderName);
                saveCollectionFolders(folders);
                for (Collection c : m_collections) {
                    if (!c.isSystem && c.folder.compare(folderName, Qt::CaseInsensitive) == 0) {
                        c.folder.clear();
                        m_db.saveCollection(c);
                    }
                }
                loadCollectionsSidebar();
            }
            return;
        }
        if (id.isEmpty()) return;

        if (item->data(Qt::UserRole + 1).toBool()) {
            QMenu menu(this);
            QAction* playAct = menu.addAction("Play Playlist");
            QAction* renameAct = menu.addAction("Rename Playlist...");
            QAction* dedupAct = menu.addAction("Remove Duplicate Tracks");
            menu.addSeparator();
            QAction* newPlAct = menu.addAction("+ New Playlist...");
            QAction* impPlAct = menu.addAction("Import Playlist (M3U / M3U8 / PLS / XSPF)...");
            menu.addSeparator();
            QAction* exportAct = menu.addAction("Export Playlist (M3U8 / PLS / XSPF)...");
            QAction* exportFilesAct = menu.addAction("Export Playlist + Audio Files...");
            menu.addSeparator();
            QAction* delAct = menu.addAction("Delete Playlist");
            QAction* chosen = menu.exec(m_sidebarList->viewport()->mapToGlobal(pos));
            if (!chosen) return;
            if (chosen == newPlAct) {
                onNewPlaylist();
                return;
            }
            if (chosen == impPlAct) {
                onImportM3U();
                return;
            }
            if (chosen == playAct) {
                const auto tracks = m_db.queryPlaylistTracks(id);
                if (!tracks.isEmpty()) playQueue(tracks, 0);
            } else if (chosen == renameAct) {
                QString curName;
                for (const auto& pl : m_playlists) {
                    if (pl.id == id) { curName = pl.name; break; }
                }
                bool ok = false;
                const QString newName = QInputDialog::getText(
                    this, "Rename Playlist", "Playlist name:", QLineEdit::Normal, curName, &ok);
                if (ok && !newName.trimmed().isEmpty()) {
                    m_db.renamePlaylist(id, newName.trimmed());
                    loadCollectionsSidebar();
                    if (m_activePlaylistId == id) activatePlaylist(id);
                }
            } else if (chosen == dedupAct) {
                const int removed = m_db.deduplicatePlaylist(id);
                loadCollectionsSidebar();
                if (m_activePlaylistId == id) activatePlaylist(id);
                QMessageBox::information(this, "Remove Duplicates",
                                         removed > 0
                                             ? QString("Removed %1 duplicate track(s) from the playlist.").arg(removed)
                                             : QString("No duplicate tracks were found in this playlist."));
            } else if (chosen == exportAct) {
                onExportM3U(id);
            } else if (chosen == exportFilesAct) {
                onExportPlaylistWithFiles(id);
            } else if (chosen == delAct) {
                m_db.deletePlaylist(id);
                if (m_activePlaylistId == id) {
                    m_activePlaylistId.clear();
                    loadCollectionsSidebar();
                    if (!m_collections.isEmpty()) activateCollection(m_collections.first().id);
                } else {
                    loadCollectionsSidebar();
                }
            }
            return;
        }

        for (const auto& c : m_collections) {
            if (c.id == id && !c.isSystem) {
                QMenu menu(this);
                QAction* editAct = menu.addAction("Edit Collection / Rules...");
                menu.addSeparator();
                QAction* thumbAct = menu.addAction("Set Thumbnail Image...");
                QAction* clearThumbAct = nullptr;
                if (!c.iconPath.isEmpty()) {
                    clearThumbAct = menu.addAction("Clear Thumbnail");
                }
                QMenu* moveMenu = menu.addMenu("Move to Folder");
                QAction* topLevelAct = moveMenu->addAction("(Top Level — No Folder)");
                topLevelAct->setCheckable(true);
                topLevelAct->setChecked(c.folder.isEmpty());
                const QStringList folders = collectionFolders();
                QList<QPair<QAction*, QString>> folderActs;
                if (!folders.isEmpty()) moveMenu->addSeparator();
                for (const QString& f : folders) {
                    QAction* fa = moveMenu->addAction("📁 " + f);
                    fa->setCheckable(true);
                    fa->setChecked(c.folder.compare(f, Qt::CaseInsensitive) == 0);
                    folderActs.append({fa, f});
                }
                moveMenu->addSeparator();
                QAction* newFolderMoveAct = moveMenu->addAction("+ New Folder...");

                menu.addSeparator();
                QAction* delAct = menu.addAction("Delete Collection");
                QAction* chosen = menu.exec(m_sidebarList->viewport()->mapToGlobal(pos));
                if (!chosen) break;
                if (chosen == editAct) {
                    activateCollection(id);
                    onEditCurrentCollection();
                } else if (chosen == thumbAct) {
                    setCollectionThumbnail(id);
                } else if (clearThumbAct && chosen == clearThumbAct) {
                    clearCollectionThumbnail(id);
                } else if (chosen == topLevelAct) {
                    moveCollectionToFolder(id, QString());
                } else if (chosen == newFolderMoveAct) {
                    bool ok = false;
                    const QString fn = QInputDialog::getText(this, "New Collection Folder", "Folder name:", QLineEdit::Normal, QString(), &ok).trimmed();
                    if (ok && !fn.isEmpty()) {
                        QStringList fl = collectionFolders();
                        if (!fl.contains(fn, Qt::CaseInsensitive)) {
                            fl.append(fn);
                            saveCollectionFolders(fl);
                        }
                        moveCollectionToFolder(id, fn);
                    }
                } else if (chosen == delAct) {
                    m_db.deleteCollection(id);
                    loadCollectionsSidebar();
                    if (!m_collections.isEmpty()) activateCollection(m_collections.first().id);
                } else {
                    for (const auto& pair : folderActs) {
                        if (chosen == pair.first) {
                            moveCollectionToFolder(id, pair.second);
                            break;
                        }
                    }
                }
                break;
            }
        }
    });

    auto* searchTimer = new QTimer(this);
    searchTimer->setSingleShot(true);
    searchTimer->setInterval(180);
    connect(m_searchEdit, &QLineEdit::textChanged, searchTimer, qOverload<>(&QTimer::start));
    connect(searchTimer, &QTimer::timeout, this, [this]() { refreshCurrentView(true); });

    connect(m_colBrowserBtn, &QPushButton::toggled, this, [this](bool on) {
        m_colBrowser->setVisible(on);
        if (!on) m_colBrowser->clearSelection();
        saveCurrentCollectionViewState();
        refreshCurrentView(on);
    });
    connect(m_thumbBrowserBtn, &QPushButton::toggled, this, [this](bool on) {
        m_thumbBrowser->setVisible(on);
        if (!on) m_thumbBrowser->clearSelection();
        QSettings("Honeycomb", "Honeycomb").setValue("ui/panels/thumbBrowser", on);
        refreshCurrentView(on);
    });
    connect(m_thumbBrowser, &ThumbnailBrowser::filterChanged, this, [this]() {
        refreshCurrentView(false);
    });
    connect(m_thumbBrowser, &ThumbnailBrowser::manageTagsRequested, this, &MainWindow::openCustomTagsDialog);
    connect(m_groupByFolderBtn, &QPushButton::toggled, this, [this](bool on) {
        closeAlbumDrawer();
        if (m_folderPage) m_folderPage->setGroupByFolder(on);
        saveCurrentCollectionViewState();
        refreshCurrentView(false);
    });
    connect(m_colBrowser, &ColumnBrowser::filterChanged, this, [this]() {
        refreshCurrentView(false);
    });

    connect(m_viewModeCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        const auto mode = static_cast<ViewMode>(m_viewModeCombo->currentData().toInt());
        if (m_folderPage) m_folderPage->setViewMode(mode);
        if (m_viewStack->currentWidget() == m_folderPage) {
            m_artZoomSlider->setVisible(mode == ViewMode::AlbumCovers);
            if (mode != ViewMode::AlbumCovers) closeAlbumDrawer();
        }
        saveCurrentCollectionViewState();
        refreshCurrentView(false);
    });
    connect(m_sortCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        saveCurrentCollectionViewState();
        refreshCurrentView(false);
    });
    connect(m_artZoomSlider, &QSlider::valueChanged, this, [this](int val) {
        m_albumGrid->setArtworkSize(val);
        if (m_folderPage) m_folderPage->setArtworkSize(val);
        saveCurrentCollectionViewState();
    });
    connect(m_albumGrid, &AlbumGridView::artworkSizeChanged, this, [this](int val) {
        m_artZoomSlider->blockSignals(true);
        m_artZoomSlider->setValue(val);
        m_artZoomSlider->blockSignals(false);
        saveCurrentCollectionViewState();
    });

    // Album Grid Click (Drawer) & Double-Click (Play)
    auto activeColForGrid = [this]() -> Collection {
        for (const auto& c : m_collections) {
            if (c.id == m_activeCollectionId) return c;
        }
        return Collection{};
    };
    auto wireAlbumGrid = [&](AlbumGridView* grid) {
    connect(grid, &AlbumGridView::albumClicked, this, &MainWindow::openAlbumDrawer);
    connect(grid, &AlbumGridView::albumActivated, this, [this, activeColForGrid](const Album& alb) {
        if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
        playQueue(queryTracksForAlbum(activeColForGrid(), alb), 0);
    });
    connect(grid, &AlbumGridView::albumPlayNextRequested, this, [this, activeColForGrid](const Album& alb) {
        if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
        playNextTracks(queryTracksForAlbum(activeColForGrid(), alb));
    });
    connect(grid, &AlbumGridView::albumQueueRequested, this, [this, activeColForGrid](const Album& alb) {
        if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
        const auto tracks = queryTracksForAlbum(activeColForGrid(), alb);
        for (const auto& t : tracks) enqueueTrack(t);
    });
    auto collectTracksForAlbums = [this, activeColForGrid](const QVector<Album>& albums) -> QVector<Track> {
        QVector<Track> all;
        if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return all;
        const Collection c = activeColForGrid();
        for (const Album& alb : albums) {
            all.append(queryTracksForAlbum(c, alb));
        }
        return all;
    };
    connect(grid, &AlbumGridView::albumsActivated, this, [this, collectTracksForAlbums](const QVector<Album>& albums) {
        const auto all = collectTracksForAlbums(albums);
        if (!all.isEmpty()) playQueue(all, 0);
    });
    connect(grid, &AlbumGridView::albumsPlayNextRequested, this, [this, collectTracksForAlbums](const QVector<Album>& albums) {
        const auto all = collectTracksForAlbums(albums);
        if (!all.isEmpty()) playNextTracks(all);
    });
    connect(grid, &AlbumGridView::albumsQueueRequested, this, [this, collectTracksForAlbums](const QVector<Album>& albums) {
        const auto all = collectTracksForAlbums(albums);
        for (const auto& t : all) enqueueTrack(t);
    });
    connect(grid, &AlbumGridView::editAlbumsTagsRequested, this, [this, collectTracksForAlbums](const QVector<Album>& albums) {
        const auto all = collectTracksForAlbums(albums);
        if (!all.isEmpty()) openTagEditor(all);
    });
    connect(grid, &AlbumGridView::combineAlbumsRequested, this, &MainWindow::combineAlbumsAsMultiDisc);
    connect(grid, &AlbumGridView::promoteAlbumsFromInboxRequested, this, [this, collectTracksForAlbums](const QVector<Album>& albums) {
        const auto all = collectTracksForAlbums(albums);
        QStringList paths;
        paths.reserve(all.size());
        for (const Track& t : all) paths.append(t.path);
        if (!paths.isEmpty()) {
            m_db.promoteInboxTracks(paths);
            loadCollectionsSidebar();
            refreshCurrentView(true);
            updateStatusSelection(QString("Promoted %1 album(s) (%2 tracks) from Inbox to Library")
                                      .arg(albums.size()).arg(paths.size()));
        }
    });
    connect(grid, &AlbumGridView::startRadioFromAlbumRequested, this, &MainWindow::startSmartRadioFromAlbum);
    connect(grid, &AlbumGridView::batchTagToolsAlbumsRequested, this, [this, collectTracksForAlbums](const QVector<Album>& albums) {
        const auto all = collectTracksForAlbums(albums);
        if (!all.isEmpty()) openBatchTagTools(all);
    });
    connect(grid, &AlbumGridView::setCustomTagAlbumsRequested, this, [this, collectTracksForAlbums](const QVector<Album>& albums) {
        const auto all = collectTracksForAlbums(albums);
        if (!all.isEmpty()) assignCustomTagToTracks(all);
    });
    connect(grid, &AlbumGridView::organizeAlbumsRequested, this, [this, collectTracksForAlbums](const QVector<Album>& albums) {
        const auto all = collectTracksForAlbums(albums);
        if (!all.isEmpty()) openAutoOrganize(all);
    });
    connect(grid, &AlbumGridView::convertAlbumsRequested, this, [this, collectTracksForAlbums](const QVector<Album>& albums) {
        const auto all = collectTracksForAlbums(albums);
        if (!all.isEmpty()) openConverter(all);
    });
    connect(grid, &AlbumGridView::analyzeReplayGainAlbumsRequested, this, [this, collectTracksForAlbums](const QVector<Album>& albums) {
        const auto all = collectTracksForAlbums(albums);
        if (!all.isEmpty()) openReplayGainScanner(all);
    });
    connect(grid, &AlbumGridView::albumsAddToPlaylistRequested, this, [this, collectTracksForAlbums](const QVector<Album>& albums, const QString& plId) {
        const auto all = collectTracksForAlbums(albums);
        QStringList paths;
        paths.reserve(all.size());
        for (const auto& t : all) paths.append(t.path);
        if (!paths.isEmpty()) {
            m_db.addTracksToPlaylist(plId, paths);
            loadCollectionsSidebar();
        }
    });
    connect(grid, &AlbumGridView::albumsAddToNewPlaylistRequested, this, [this, collectTracksForAlbums](const QVector<Album>& albums) {
        const auto all = collectTracksForAlbums(albums);
        QStringList paths;
        paths.reserve(all.size());
        for (const auto& t : all) paths.append(t.path);
        if (!paths.isEmpty()) onNewPlaylist(paths);
    });
    connect(grid, &AlbumGridView::findArtistRequested, this, &MainWindow::findArtist);
    connect(grid, &AlbumGridView::albumTypeChangeRequested, this, [this, activeColForGrid](const Album& alb, const QString& albumType) {
        if (!alb.folderPath.isEmpty()) {
            if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
            QVector<Track> tracks = queryTracksForAlbum(activeColForGrid(), alb);
            for (Track& t : tracks) t.albumType = albumType;
            m_db.upsertTracks(tracks, m_viewingInbox);
            refreshCurrentView(true);
        } else if (m_db.setAlbumType(alb.album, alb.albumArtist, alb.isCompilation, albumType)) {
            refreshCurrentView(true);
        }
    });
    connect(grid, &AlbumGridView::editAlbumTagsRequested, this, [this, activeColForGrid](const Album& alb) {
        if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
        openTagEditor(queryTracksForAlbum(activeColForGrid(), alb));
    });
    connect(grid, &AlbumGridView::autoTagAlbumRequested, this, [this, activeColForGrid](const Album& alb) {
        if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
        openAutoTagger(queryTracksForAlbum(activeColForGrid(), alb));
    });
    connect(grid, &AlbumGridView::autoTagFromFilenameAlbumRequested, this, [this, activeColForGrid](const Album& alb) {
        if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
        openAutoTagFromFilename(queryTracksForAlbum(activeColForGrid(), alb));
    });
    connect(grid, &AlbumGridView::batchTagToolsAlbumRequested, this, [this, activeColForGrid](const Album& alb) {
        if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
        openBatchTagTools(queryTracksForAlbum(activeColForGrid(), alb));
    });
    connect(grid, &AlbumGridView::setCustomTagAlbumRequested, this, [this, activeColForGrid](const Album& alb) {
        if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
        assignCustomTagToTracks(queryTracksForAlbum(activeColForGrid(), alb));
    });
    connect(grid, &AlbumGridView::organizeAlbumRequested, this, [this, activeColForGrid](const Album& alb) {
        if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
        openAutoOrganize(queryTracksForAlbum(activeColForGrid(), alb));
    });
    connect(grid, &AlbumGridView::convertAlbumRequested, this, [this, activeColForGrid](const Album& alb) {
        if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
        openConverter(queryTracksForAlbum(activeColForGrid(), alb));
    });
    connect(grid, &AlbumGridView::pickLocalCoverArtRequested, this, [this, activeColForGrid](const Album& alb) {
        if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
        QVector<Track> tracks = queryTracksForAlbum(activeColForGrid(), alb);
        const QString samplePath = !tracks.isEmpty() ? tracks.first().path : alb.firstTrackPath;
        const QString imgPath = pickCoverFromAlbumFolder(samplePath, this);
        if (imgPath.isEmpty()) return;

        QFile f(imgPath);
        if (!f.open(QIODevice::ReadOnly)) return;
        const QByteArray bytes = f.readAll();
        QImage img;
        if (!img.loadFromData(bytes)) return;

        const QString ext = QFileInfo(imgPath).suffix().toLower();
        const QString mime = (ext == "png") ? "image/png" : "image/jpeg";
        const QString newHash = saveArtBytesToCache(bytes, m_artCacheDir);
        if (newHash.isEmpty()) return;

        int embeddedOk = 0;
        for (Track& t : tracks) {
            t.artHash = newHash;
            if (writeEmbeddedCoverArt(t.path, false, bytes, mime)) {
                ++embeddedOk;
            }
        }
        if (!tracks.isEmpty()) {
            m_db.updateTracksTags(tracks);
        }
        refreshCurrentView(false);
        updateStatusSelection(QString("Updated album cover from %1 (%2/%3 files embedded)")
                                  .arg(QFileInfo(imgPath).fileName())
                                  .arg(embeddedOk)
                                  .arg(tracks.size()));
    });
    connect(grid, &AlbumGridView::searchCoverArtRequested, this, &MainWindow::openCoverArtSearch);
    connect(grid, &AlbumGridView::analyzeReplayGainAlbumRequested, this, [this, activeColForGrid](const Album& alb) {
        if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
        openReplayGainScanner(queryTracksForAlbum(activeColForGrid(), alb));
    });
    connect(grid, &AlbumGridView::analyzeDynamicRangeAlbumRequested, this, [this, activeColForGrid](const Album& alb) {
        if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
        const auto tracks = queryTracksForAlbum(activeColForGrid(), alb);
        if (!tracks.isEmpty()) {
            DynamicRangeDialog dlg(tracks, this);
            dlg.exec();
        }
    });
    connect(grid, &AlbumGridView::verifyIntegrityAlbumsRequested, this, [this, collectTracksForAlbums](const QVector<Album>& albums) {
        const auto all = collectTracksForAlbums(albums);
        if (!all.isEmpty()) openAudioIntegrityDialog(all);
    });
    connect(grid, &AlbumGridView::copyAlbumsToFolderRequested, this, [this, collectTracksForAlbums](const QVector<Album>& albums) {
        const auto all = collectTracksForAlbums(albums);
        if (!all.isEmpty()) copyTracksToFolder(all);
    });
    connect(grid, &AlbumGridView::albumAddToPlaylistRequested, this, [this, activeColForGrid](const Album& alb, const QString& plId) {
        if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
        const auto tracks = queryTracksForAlbum(activeColForGrid(), alb);
        QStringList paths;
        for (const Track& t : tracks) paths.append(t.path);
        m_db.addTracksToPlaylist(plId, paths);
        loadCollectionsSidebar();
    });
    connect(grid, &AlbumGridView::albumAddToNewPlaylistRequested, this, [this, activeColForGrid](const Album& alb) {
        if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
        const auto tracks = queryTracksForAlbum(activeColForGrid(), alb);
        QStringList paths;
        for (const Track& t : tracks) paths.append(t.path);
        onNewPlaylist(paths);
    });
    };
    wireAlbumGrid(m_albumGrid);
    if (m_artistsView && m_artistsView->albumGrid()) {
        wireAlbumGrid(m_artistsView->albumGrid());
    }
    if (m_albumTracks) {
        connect(m_albumTracks, &AlbumTracksView::albumPlayNextRequested, this, [this, activeColForGrid](const Album& alb) {
            if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
            playNextTracks(queryTracksForAlbum(activeColForGrid(), alb));
        });
        connect(m_albumTracks, &AlbumTracksView::albumQueueRequested, this, [this, activeColForGrid](const Album& alb) {
            if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
            for (const auto& t : queryTracksForAlbum(activeColForGrid(), alb)) enqueueTrack(t);
        });
        connect(m_albumTracks, &AlbumTracksView::editAlbumTagsRequested, this, [this, activeColForGrid](const Album& alb) {
            if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
            openTagEditor(queryTracksForAlbum(activeColForGrid(), alb));
        });
        connect(m_albumTracks, &AlbumTracksView::albumTypeChangeRequested, this, [this, activeColForGrid](const Album& alb, const QString& albumType) {
            if (!alb.folderPath.isEmpty()) {
                if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
                QVector<Track> tracks = queryTracksForAlbum(activeColForGrid(), alb);
                for (Track& t : tracks) t.albumType = albumType;
                m_db.upsertTracks(tracks, m_viewingInbox);
                refreshCurrentView(true);
            } else if (m_db.setAlbumType(alb.album, alb.albumArtist, alb.isCompilation, albumType)) {
                refreshCurrentView(true);
            }
        });
        connect(m_albumTracks, &AlbumTracksView::pickLocalCoverArtRequested, this, [this, activeColForGrid](const Album& alb) {
            if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
            QVector<Track> tracks = queryTracksForAlbum(activeColForGrid(), alb);
            const QString samplePath = !tracks.isEmpty() ? tracks.first().path : alb.firstTrackPath;
            const QString imgPath = pickCoverFromAlbumFolder(samplePath, this);
            if (imgPath.isEmpty()) return;
            QFile f(imgPath);
            if (!f.open(QIODevice::ReadOnly)) return;
            const QByteArray bytes = f.readAll();
            const QString ext = QFileInfo(imgPath).suffix().toLower();
            const QString mime = (ext == "png") ? "image/png" : "image/jpeg";
            const QString newHash = saveArtBytesToCache(bytes, m_artCacheDir);
            if (newHash.isEmpty()) return;
            for (Track& t : tracks) {
                t.artHash = newHash;
                writeEmbeddedCoverArt(t.path, false, bytes, mime);
            }
            if (!tracks.isEmpty()) m_db.updateTracksTags(tracks);
            refreshCurrentView(false);
        });
        connect(m_albumTracks, &AlbumTracksView::searchCoverArtRequested, this, &MainWindow::openCoverArtSearch);
        connect(m_albumTracks, &AlbumTracksView::analyzeReplayGainAlbumRequested, this, [this, activeColForGrid](const Album& alb) {
            if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
            openReplayGainScanner(queryTracksForAlbum(activeColForGrid(), alb));
        });
        connect(m_albumTracks, &AlbumTracksView::analyzeDynamicRangeAlbumRequested, this, [this, activeColForGrid](const Album& alb) {
            if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
            const auto tracks = queryTracksForAlbum(activeColForGrid(), alb);
            if (!tracks.isEmpty()) { DynamicRangeDialog dlg(tracks, this); dlg.exec(); }
        });
        connect(m_albumTracks, &AlbumTracksView::verifyIntegrityAlbumRequested, this, [this, activeColForGrid](const Album& alb) {
            if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
            const auto tracks = queryTracksForAlbum(activeColForGrid(), alb);
            if (!tracks.isEmpty()) openAudioIntegrityDialog(tracks);
        });
        connect(m_albumTracks, &AlbumTracksView::copyAlbumToFolderRequested, this, [this, activeColForGrid](const Album& alb) {
            if (!m_viewingInbox && m_activeCollectionId.isEmpty()) return;
            const auto tracks = queryTracksForAlbum(activeColForGrid(), alb);
            if (!tracks.isEmpty()) copyTracksToFolder(tracks);
        });
    }

    // Drawer controls
    connect(dCloseBtn, &QPushButton::clicked, this, &MainWindow::closeAlbumDrawer);
    connect(dPlayBtn, &QPushButton::clicked, this, [this]() {
        if (!m_drawerTracks.isEmpty()) playQueue(m_drawerTracks, 0);
    });
    connect(dQueueBtn, &QPushButton::clicked, this, [this]() {
        for (const auto& t : m_drawerTracks) enqueueTrack(t);
    });
    auto connectDrawerTable = [this](QTableWidget* tbl, const QVector<int>& rowMap) {
        connect(tbl, &QTableWidget::cellDoubleClicked, this, [this, &rowMap](int row, int) {
            if (row >= 0 && row < rowMap.size()) {
                const int idx = rowMap[row];
                if (idx >= 0 && idx < m_drawerTracks.size()) {
                    playQueue(m_drawerTracks, idx);
                }
            }
        });
        connect(tbl, &QTableWidget::customContextMenuRequested, this, [this, tbl, &rowMap](const QPoint& pos) {
            const int row = tbl->rowAt(pos.y());
            if (row < 0 || row >= rowMap.size()) return;
            const int idx = rowMap[row];
            if (idx < 0 || idx >= m_drawerTracks.size()) return;
            const Track& t = m_drawerTracks[idx];

            QMenu menu(this);
            QAction* playAct = menu.addAction("Play Track");
            QAction* playNextAct = menu.addAction("Play Next");
            QAction* queueAct = menu.addAction("Add to Queue");
            menu.addSeparator();
            QAction* openFolderAct = (!t.path.isEmpty() && !t.path.startsWith("http", Qt::CaseInsensitive))
                                         ? menu.addAction("Open Folder in File Manager")
                                         : nullptr;
            QAction* findArtistAct = !t.artist.isEmpty() ? menu.addAction(QString("Find Artist: %1").arg(t.artist)) : nullptr;
            QAction* findTrackAct = !t.title.isEmpty() ? menu.addAction(QString("Find Track: %1").arg(t.title)) : nullptr;
            QAction* chosen = menu.exec(tbl->viewport()->mapToGlobal(pos));
            if (chosen == playAct) {
                playQueue(m_drawerTracks, idx);
            } else if (chosen == playNextAct) {
                playNextTrack(t);
            } else if (chosen == queueAct) {
                enqueueTrack(t);
            } else if (openFolderAct && chosen == openFolderAct) {
                QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(t.path).absolutePath()));
            } else if (findArtistAct && chosen == findArtistAct) {
                findArtist(t.artist);
            } else if (findTrackAct && chosen == findTrackAct) {
                findTrack(t.title);
            }
        });
    };
    connectDrawerTable(m_drawerTable, m_drawerRowToTrack);
    connectDrawerTable(m_drawerTable2, m_drawerRowToTrack2);

    connect(m_albumTracks, &AlbumTracksView::trackActivated, this, &MainWindow::playQueue);
    connect(m_albumTracks, &AlbumTracksView::trackPlayNextRequested, this, &MainWindow::playNextTrack);
    connect(m_albumTracks, &AlbumTracksView::trackQueueRequested, this, &MainWindow::enqueueTrack);
    connect(m_albumTracks, &AlbumTracksView::findArtistRequested, this, &MainWindow::findArtist);
    connect(m_albumTracks, &AlbumTracksView::findTrackRequested, this, &MainWindow::findTrack);

    connect(m_trackTable, &TrackTableView::trackActivated, this, &MainWindow::playQueue);
    connect(m_trackTable, &TrackTableView::trackPlayNextRequested, this, &MainWindow::playNextTrack);
    connect(m_trackTable, &TrackTableView::trackQueueRequested, this, &MainWindow::enqueueTrack);
    connect(m_trackTable, &TrackTableView::findArtistRequested, this, &MainWindow::findArtist);
    connect(m_trackTable, &TrackTableView::findTrackRequested, this, &MainWindow::findTrack);
    connect(m_trackTable, &TrackTableView::promoteFromInboxRequested, this, [this](const QStringList& paths) {
        m_db.promoteInboxTracks(paths);
        loadCollectionsSidebar();
        refreshCurrentView(false);
        m_scanStatusLabel->setText(QString("%1 tracks in library").arg(m_db.trackCount()));
    });
    connect(m_trackTable, &TrackTableView::removeFromInboxRequested, this, [this](const QStringList& paths) {
        m_db.removeTracksByPath(paths);
        loadCollectionsSidebar();
        refreshCurrentView(false);
    });
    connect(m_trackTable, &TrackTableView::editTagsRequested, this, &MainWindow::openTagEditor);
    connect(m_trackTable, &TrackTableView::autoTagTracksRequested, this, &MainWindow::openAutoTagger);
    connect(m_trackTable, &TrackTableView::identifyTracksRequested, this, &MainWindow::openAcoustIdDialog);
    connect(m_trackTable, &TrackTableView::playMoreLikeThisRequested, this, &MainWindow::playMoreLikeThis);
    connect(m_trackTable, &TrackTableView::autoTagFromFilenameRequested, this, &MainWindow::openAutoTagFromFilename);
    connect(m_trackTable, &TrackTableView::batchTagToolsRequested, this, &MainWindow::openBatchTagTools);
    connect(m_trackTable, &TrackTableView::setCustomTagRequested, this, &MainWindow::assignCustomTagToTracks);
    connect(m_trackTable, &TrackTableView::organizeTracksRequested, this, &MainWindow::openAutoOrganize);
    connect(m_trackTable, &TrackTableView::convertTracksRequested, this, &MainWindow::openConverter);
    connect(m_trackTable, &TrackTableView::analyzeReplayGainTracksRequested, this, &MainWindow::openReplayGainScanner);
    connect(m_trackTable, &TrackTableView::groupAsSinglesChartRequested, this, &MainWindow::groupTracksAsSinglesChart);
    connect(m_trackTable, &TrackTableView::addToPlaylistRequested, this, [this](const QString& plId, const QStringList& paths) {
        m_db.addTracksToPlaylist(plId, paths);
        loadCollectionsSidebar();
        if (m_activePlaylistId == plId) refreshCurrentView(false);
    });
    connect(m_trackTable, &TrackTableView::addToNewPlaylistRequested, this, [this](const QStringList& paths) {
        onNewPlaylist(paths);
    });
    connect(m_trackTable, &TrackTableView::removeFromPlaylistRequested, this, [this](const QString& plId, int row) {
        m_db.removeTrackFromPlaylist(plId, row);
        loadCollectionsSidebar();
        if (m_activePlaylistId == plId) refreshCurrentView(false);
    });
    connect(m_trackTable, &TrackTableView::movePlaylistTrackRequested, this, [this](const QString& plId, int fromRow, int toRow) {
        m_db.movePlaylistTrack(plId, fromRow, toRow);
        if (m_activePlaylistId == plId) refreshCurrentView(false);
    });
    connect(m_trackTable, &TrackTableView::trackRatingChanged, this, [this](int64_t trackId, int rating) {
        m_db.setTrackRating(trackId, rating);
        if (m_queueIndex >= 0 && m_queueIndex < m_queue.size() && m_queue[m_queueIndex].id == trackId) {
            m_queue[m_queueIndex].rating = rating;
            m_npRating->setRating(rating);
            m_transportRating->setRating(rating);
        }
    });
    connect(m_trackTable, &TrackTableView::trackLovedToggled, this, [this](int64_t trackId, bool loved) {
        m_db.setTrackLoved(trackId, loved);
        if (m_queueIndex >= 0 && m_queueIndex < m_queue.size() && m_queue[m_queueIndex].id == trackId) {
            m_queue[m_queueIndex].isLoved = loved;
            if (m_npLoveBtn) {
                m_npLoveBtn->blockSignals(true);
                m_npLoveBtn->setChecked(loved);
                m_npLoveBtn->setText(loved ? "❤️" : "♡");
                m_npLoveBtn->blockSignals(false);
            }
        }
    });
    connect(m_trackTable, &TrackTableView::trackInlineEdited, this, [this](const Track& updated) {
        if (!checkPartyModeAllowed()) return;
        writeTrackTagsToFile(updated);
        m_db.upsertTracks({updated});
        if (m_queueIndex >= 0 && m_queueIndex < m_queue.size() && m_queue[m_queueIndex].id == updated.id) {
            m_queue[m_queueIndex] = updated;
            updateNowPlayingPanel(updated);
        }
        if (m_scanStatusLabel) {
            m_scanStatusLabel->setText(QString("Saved inline tag edit: %1").arg(updated.title));
        }
    });
    connect(m_trackTable, &TrackTableView::autoNumberTracksRequested, this, &MainWindow::autoNumberTracks);

    auto applyNowPlayingRating = [this](int newRating) {
        if (m_queueIndex >= 0 && m_queueIndex < m_queue.size()) {
            m_queue[m_queueIndex].rating = newRating;
            m_db.setTrackRating(m_queue[m_queueIndex].id, newRating);
            m_trackTable->updateTrackRating(m_queue[m_queueIndex].id, newRating);
            m_npRating->setRating(newRating);
            m_transportRating->setRating(newRating);
        }
    };
    connect(m_npRating, &StarRatingWidget::ratingChanged, this, applyNowPlayingRating);
    connect(m_transportRating, &StarRatingWidget::ratingChanged, this, applyNowPlayingRating);

    connect(m_autoDjBtn, &QPushButton::toggled, this, [this](bool on) {
        m_autoDj = on;
        if (on) {
            fillAutoDjQueue(true);
        }
    });

    connect(m_queueList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        playTrackAtIndex(m_queueList->row(item));
    });
    connect(m_queueList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const int row = m_queueList->row(m_queueList->itemAt(pos));
        if (row < 0 || row >= m_queue.size()) {
            QMenu menu(this);
            QAction* styleAct = menu.addAction("🎨 Customize Queue Appearance...");
            if (menu.exec(m_queueList->viewport()->mapToGlobal(pos)) == styleAct) {
                openQueueStyleDialog();
            }
            return;
        }
        const Track t = m_queue[row];

        QMenu menu(this);
        QAction* playAct = menu.addAction("Play Now");
        QAction* removeAct = menu.addAction("Remove from Queue");
        menu.addSeparator();
        QAction* openFolderAct = (!t.path.isEmpty() && !t.path.startsWith("http", Qt::CaseInsensitive))
                                     ? menu.addAction("Open Folder in File Manager")
                                     : nullptr;
        QAction* findArtistAct = !t.artist.isEmpty() ? menu.addAction(QString("Find Artist: %1").arg(t.artist)) : nullptr;
        QAction* findTrackAct = !t.title.isEmpty() ? menu.addAction(QString("Find Track: %1").arg(t.title)) : nullptr;
        menu.addSeparator();
        QAction* styleAct = menu.addAction("🎨 Customize Queue Appearance...");

        QAction* chosen = menu.exec(m_queueList->viewport()->mapToGlobal(pos));
        if (chosen == playAct) {
            playTrackAtIndex(row);
        } else if (chosen == removeAct) {
            m_queue.removeAt(row);
            if (row < m_queueIndex) {
                --m_queueIndex;
            } else if (row == m_queueIndex) {
                if (m_queue.isEmpty()) {
                    m_queueIndex = -1;
                    activeStop();
                } else {
                    playTrackAtIndex(qMin(m_queueIndex, m_queue.size() - 1));
                    return;
                }
            }
            refreshQueueWidget();
        } else if (openFolderAct && chosen == openFolderAct) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(t.path).absolutePath()));
        } else if (findArtistAct && chosen == findArtistAct) {
            findArtist(t.artist);
        } else if (findTrackAct && chosen == findTrackAct) {
            findTrack(t.title);
        } else if (chosen == styleAct) {
            openQueueStyleDialog();
        }
    });
    connect(clearQBtn, &QPushButton::clicked, this, [this]() {
        m_queue.clear();
        m_queueIndex = -1;
        activeStop();
        refreshQueueWidget();
    });

    connect(m_playPauseBtn, &QPushButton::clicked, this, &MainWindow::activeTogglePause);
    connect(nextBtn, &QPushButton::clicked, this, &MainWindow::playNext);
    connect(prevBtn, &QPushButton::clicked, this, &MainWindow::playPrev);
    m_shuffleBtn->setCheckable(false);
    auto syncShuffleBtn = [this]() {
        if (m_shuffle) {
            m_shuffleBtn->setText("🔀 Trk");
            m_shuffleBtn->setToolTip("Shuffle: Track Shuffle (click for Album Shuffle)");
            m_shuffleBtn->setStyleSheet("color: #f5a623; font-weight: 700;");
        } else if (m_shuffleAlbums) {
            m_shuffleBtn->setText("🔀 Alb");
            m_shuffleBtn->setToolTip("Shuffle: Album Shuffle (click to turn Off)");
            m_shuffleBtn->setStyleSheet("color: #4dd0e1; font-weight: 700;");
        } else {
            m_shuffleBtn->setText("🔀");
            m_shuffleBtn->setToolTip("Shuffle: Off (click for Track Shuffle)");
            m_shuffleBtn->setStyleSheet("");
        }
    };
    syncShuffleBtn();
    connect(m_shuffleBtn, &QPushButton::clicked, this, [this, syncShuffleBtn]() {
        if (!m_shuffle && !m_shuffleAlbums) {
            m_shuffle = true;
            m_shuffleAlbums = false;
        } else if (m_shuffle) {
            m_shuffle = false;
            m_shuffleAlbums = true;
        } else {
            m_shuffle = false;
            m_shuffleAlbums = false;
        }
        QSettings("Honeycomb", "Honeycomb").setValue("playback/shuffleAlbums", m_shuffleAlbums);
        syncShuffleBtn();
    });
    connect(m_repeatBtn, &QPushButton::toggled, this, [this](bool on) { m_repeat = on; });
    connect(m_volumeSlider, &QSlider::valueChanged, this, [this](int val) {
        activeSetVolume(val);
        if (m_vuMeter) m_vuMeter->setVolume(val);
        if (m_mpris) m_mpris->setVolume(val / 100.0);
    });

    connect(m_seekSlider, &QSlider::sliderPressed, this, [this]() { m_userSeeking = true; });
    connect(m_seekSlider, &QSlider::sliderReleased, this, [this]() {
        m_userSeeking = false;
        if (m_currentDurationSec > 0.0) {
            const double target = (m_seekSlider->value() / 1000.0) * m_currentDurationSec;
            activeSeekSeconds(target);
        }
    });
}

void MainWindow::loadCollectionsSidebar() {
    m_collections = m_db.loadCollections();
    m_playlists = m_db.loadPlaylists();
    m_sidebarList->clear();

    QVector<QPair<QString, QString>> plPairs;
    for (const auto& pl : m_playlists) {
        plPairs.append({pl.id, pl.name});
    }
    if (m_albumGrid) m_albumGrid->setAvailablePlaylists(plPairs);
    if (m_artistsView && m_artistsView->albumGrid()) m_artistsView->albumGrid()->setAvailablePlaylists(plPairs);
    if (m_trackTable) m_trackTable->setAvailablePlaylists(plPairs);

    auto addHeader = [&](const QString& text, const QString& ctxId = QString()) {
        auto* h = new QListWidgetItem(text);
        h->setFlags(ctxId.isEmpty() ? Qt::NoItemFlags : Qt::ItemIsEnabled);
        h->setForeground(QColor("#788096"));
        QFont f = h->font();
        f.setPointSize(8);
        f.setBold(true);
        h->setFont(f);
        if (!ctxId.isEmpty()) {
            h->setData(Qt::UserRole, ctxId);
            h->setToolTip("Right-click for options");
        }
        m_sidebarList->addItem(h);
    };

    addHeader("LIBRARY", "__lib_root__");
    for (const auto& c : m_collections) {
        if (c.isSystem) {
            auto* item = new QListWidgetItem("  " + c.name);
            item->setData(Qt::UserRole, c.id);
            item->setData(Qt::UserRole + 1, false);
            m_sidebarList->addItem(item);
        }
    }
    {
        auto* npItem = new QListWidgetItem("  ▶ Now Playing");
        npItem->setData(Qt::UserRole, "__now_playing__");
        npItem->setData(Qt::UserRole + 1, false);
        m_sidebarList->addItem(npItem);
    }
    {
        const int inCnt = m_db.inboxCount();
        auto* inboxItem = new QListWidgetItem(
            inCnt > 0 ? QString("  📥 Inbox (%1)").arg(inCnt) : QString("  📥 Inbox"));
        inboxItem->setData(Qt::UserRole, "__inbox__");
        inboxItem->setData(Qt::UserRole + 1, false);
        m_sidebarList->addItem(inboxItem);

        auto* abItem = new QListWidgetItem("  🎧 Audiobooks");
        abItem->setData(Qt::UserRole, "__audiobooks__");
        abItem->setData(Qt::UserRole + 1, false);
        m_sidebarList->addItem(abItem);

        auto* expItem = new QListWidgetItem("  🧭 Music Explorer");
        expItem->setData(Qt::UserRole, "__explorer__");
        expItem->setData(Qt::UserRole + 1, false);
        m_sidebarList->addItem(expItem);

        auto* statsItem = new QListWidgetItem("  📊 Stats & History");
        statsItem->setData(Qt::UserRole, "__stats__");
        statsItem->setData(Qt::UserRole + 1, false);
        m_sidebarList->addItem(statsItem);

        auto* folderItem = new QListWidgetItem("  📁 Folders");
        folderItem->setData(Qt::UserRole, "__folders__");
        folderItem->setData(Qt::UserRole + 1, false);
        m_sidebarList->addItem(folderItem);
    }

    {
        auto* colHdr = new QListWidgetItem("COLLECTIONS (drop here for top level)");
        colHdr->setFlags(Qt::ItemIsEnabled);
        colHdr->setForeground(QColor("#788096"));
        QFont f = colHdr->font();
        f.setPointSize(8);
        f.setBold(true);
        colHdr->setFont(f);
        colHdr->setData(Qt::UserRole, "__col_root__");
        m_sidebarList->addItem(colHdr);
    }

    auto addCollectionItem = [&](const Collection& c, bool indented) {
        const QIcon thumb = buildCollectionThumbnailIcon(c.iconPath);
        const QString prefix = indented ? (thumb.isNull() ? "      ◆ " : "    ")
                                        : (thumb.isNull() ? "  ◆ " : " ");
        auto* item = new QListWidgetItem(prefix + c.name);
        if (!thumb.isNull()) {
            item->setIcon(thumb);
        }
        item->setData(Qt::UserRole, c.id);
        item->setData(Qt::UserRole + 1, false);
        item->setToolTip(c.folder.isEmpty()
                             ? QString("%1 (drag onto a folder to group)").arg(c.name)
                             : QString("%1  •  Folder: %2").arg(c.name, c.folder));
        m_sidebarList->addItem(item);
    };

    const QStringList colFolders = collectionFolders();
    for (const QString& folder : colFolders) {
        QVector<const Collection*> members;
        for (const auto& c : m_collections) {
            if (!c.isSystem && !c.isSmartPlaylist && c.folder.compare(folder, Qt::CaseInsensitive) == 0) {
                members.append(&c);
            }
        }
        const bool collapsed = isCollectionFolderCollapsed(folder);
        auto* fItem = new QListWidgetItem(
            QString("  %1 📁 %2 (%3)").arg(collapsed ? "▸" : "▾", folder).arg(members.size()));
        fItem->setData(Qt::UserRole, "__col_folder__:" + folder);
        fItem->setData(Qt::UserRole + 1, false);
        QFont ff = fItem->font();
        ff.setBold(true);
        fItem->setFont(ff);
        fItem->setForeground(QColor("#d9dfee"));
        fItem->setToolTip("Click to expand/collapse • Drag any collection here to group");
        m_sidebarList->addItem(fItem);

        if (!collapsed) {
            for (const Collection* c : members) {
                addCollectionItem(*c, true);
            }
        }
    }

    for (const auto& c : m_collections) {
        if (!c.isSystem && !c.isSmartPlaylist && c.folder.trimmed().isEmpty()) {
            addCollectionItem(c, false);
        }
    }

    addHeader("SMART PLAYLISTS", "__smart_pl_root__");
    for (const auto& c : m_collections) {
        if (!c.isSystem && c.isSmartPlaylist) {
            const QIcon thumb = buildCollectionThumbnailIcon(c.iconPath);
            auto* item = new QListWidgetItem((thumb.isNull() ? "  ♫ " : " ") + c.name);
            if (!thumb.isNull()) item->setIcon(thumb);
            item->setData(Qt::UserRole, c.id);
            item->setData(Qt::UserRole + 1, false);
            m_sidebarList->addItem(item);
        }
    }

    addHeader("PLAYLISTS", "__pl_root__");
    for (const auto& pl : m_playlists) {
        auto* item = new QListWidgetItem(QString("  ♪ %1 (%2)").arg(pl.name).arg(pl.trackCount));
        item->setData(Qt::UserRole, pl.id);
        item->setData(Qt::UserRole + 1, true);
        m_sidebarList->addItem(item);
    }

    addHeader("RADIO & PODCASTS");
    {
        auto* rItem = new QListWidgetItem("  📻 Internet Radio");
        rItem->setData(Qt::UserRole, "__radio__");
        rItem->setData(Qt::UserRole + 1, false);
        m_sidebarList->addItem(rItem);

        auto* pItem = new QListWidgetItem("  🎙 Podcasts");
        pItem->setData(Qt::UserRole, "__podcasts__");
        pItem->setData(Qt::UserRole + 1, false);
        m_sidebarList->addItem(pItem);
    }
}

void MainWindow::activateCollection(const QString& id) {
    m_viewingInbox = false;
    if (m_inboxBar) m_inboxBar->setVisible(false);
    if (m_trackTable) m_trackTable->setInboxMode(false);
    m_activePlaylistId.clear();
    if (m_trackTable) m_trackTable->setActiveStaticPlaylistId(QString());
    m_activeCollectionId = id;
    closeAlbumDrawer();

    for (int i = 0; i < m_sidebarList->count(); ++i) {
        auto* item = m_sidebarList->item(i);
        if (!item->data(Qt::UserRole + 1).toBool() && item->data(Qt::UserRole).toString() == id) {
            m_sidebarList->setCurrentItem(item);
            break;
        }
    }

    for (auto& c : m_collections) {
        if (c.id == id) {
            // One-time heal for collections previously saved with the old m_sortCombo index bug
            if (c.id == "sys_recently_played" && c.sortOrder == SortOrder::TrackTitle) {
                QSettings mig("Honeycomb", "Honeycomb");
                if (!mig.value("migrations/healedRecentlyPlayedSort", false).toBool()) {
                    c.sortOrder = SortOrder::RecentlyPlayed;
                    m_db.saveCollection(c);
                    mig.setValue("migrations/healedRecentlyPlayedSort", true);
                }
            } else if (c.id == "sys_recent" && c.sortOrder == SortOrder::AlbumTitle) {
                QSettings mig("Honeycomb", "Honeycomb");
                if (!mig.value("migrations/healedRecentlyAddedSort", false).toBool()) {
                    c.sortOrder = SortOrder::RecentlyAdded;
                    m_db.saveCollection(c);
                    mig.setValue("migrations/healedRecentlyAddedSort", true);
                }
            }

            m_viewModeCombo->blockSignals(true);
            m_sortCombo->blockSignals(true);
            m_artZoomSlider->blockSignals(true);
            m_colBrowserBtn->blockSignals(true);
            m_groupByFolderBtn->blockSignals(true);

            const int vmIdx = m_viewModeCombo->findData(static_cast<int>(c.viewMode));
            if (vmIdx >= 0) m_viewModeCombo->setCurrentIndex(vmIdx);
            const int sortIdx = m_sortCombo->findData(static_cast<int>(c.sortOrder));
            if (sortIdx >= 0) m_sortCombo->setCurrentIndex(sortIdx);
            m_artZoomSlider->setValue(c.artworkSize);
            m_albumGrid->setArtworkSize(c.artworkSize);
            m_colBrowserBtn->setChecked(c.showColumnBrowser);
            m_colBrowser->setVisible(c.showColumnBrowser);
            m_groupByFolderBtn->setChecked(c.groupByFolder);
            m_editColBtn->setEnabled(!c.isSystem);

            m_viewModeCombo->blockSignals(false);
            m_sortCombo->blockSignals(false);
            m_artZoomSlider->blockSignals(false);
            m_colBrowserBtn->blockSignals(false);
            m_groupByFolderBtn->blockSignals(false);
            updateCurrentTabTitle(c.name);
            break;
        }
    }

    refreshCurrentView(true);
    pushNavHistory();
}

void MainWindow::saveCurrentCollectionViewState() {
    if (m_viewingInbox) {
        QSettings s("Honeycomb", "Honeycomb");
        s.setValue("ui/inbox/viewMode", m_viewModeCombo->currentData().toInt());
        s.setValue("ui/inbox/sortOrder", m_sortCombo->currentData().toInt());
        s.setValue("ui/inbox/artworkSize", m_artZoomSlider->value());
        s.setValue("ui/inbox/groupByFolder", m_groupByFolderBtn->isChecked());
        return;
    }
    for (auto& c : m_collections) {
        if (c.id == m_activeCollectionId) {
            c.viewMode = static_cast<ViewMode>(m_viewModeCombo->currentData().toInt());
            c.sortOrder = static_cast<SortOrder>(m_sortCombo->currentData().toInt());
            c.artworkSize = m_artZoomSlider->value();
            c.showColumnBrowser = m_colBrowserBtn->isChecked();
            c.groupByFolder = m_groupByFolderBtn->isChecked();
            m_db.saveCollection(c);
            break;
        }
    }
}

RuleGroup MainWindow::effectiveRules(const Collection& active) const {
    RuleGroup combined;
    combined.logic = RuleGroup::Logic::All;
    if (!active.rules.isEmpty()) {
        combined.subGroups.append(active.rules);
    }

    if (m_colBrowser->isVisible()) {
        const QString g = m_colBrowser->selectedGenre();
        if (!g.isEmpty()) {
            if (g == "Unknown Genre") {
                combined.conditions.append({FilterField::Genre, FilterOp::Is, ""});
            } else {
                combined.conditions.append({FilterField::Genre, FilterOp::Contains, g});
            }
        }
        const QString aa = m_colBrowser->selectedAlbumArtist();
        if (!aa.isEmpty()) {
            if (aa == "Various Artists") {
                combined.conditions.append({FilterField::IsCompilation, FilterOp::IsTrue, ""});
            } else {
                RuleGroup artistOr;
                artistOr.logic = RuleGroup::Logic::Any;
                artistOr.conditions.append({FilterField::AlbumArtist, FilterOp::Is, aa});
                artistOr.conditions.append({FilterField::Artist, FilterOp::Is, aa});
                combined.subGroups.append(artistOr);
            }
        }
        const QString alb = m_colBrowser->selectedAlbum();
        if (!alb.isEmpty()) {
            combined.conditions.append({FilterField::Album, FilterOp::Is, alb == "Unknown Album" ? "" : alb});
        }
    }
    return combined;
}

void MainWindow::activatePlaylist(const QString& id) {
    m_viewingInbox = false;
    if (m_inboxBar) m_inboxBar->setVisible(false);
    if (m_trackTable) m_trackTable->setInboxMode(false);
    m_activePlaylistId = id;
    if (m_trackTable) m_trackTable->setActiveStaticPlaylistId(id);
    closeAlbumDrawer();
    m_colBrowser->setVisible(false);
    m_artZoomSlider->setVisible(false);

    for (int i = 0; i < m_sidebarList->count(); ++i) {
        auto* item = m_sidebarList->item(i);
        if (item->data(Qt::UserRole + 1).toBool() && item->data(Qt::UserRole).toString() == id) {
            m_sidebarList->setCurrentItem(item);
            break;
        }
    }

    for (const auto& pl : m_playlists) {
        if (pl.id == id) {
            updateCurrentTabTitle(pl.name);
            break;
        }
    }
    refreshCurrentView(false);
}

void MainWindow::refreshCurrentView(bool resetColumnBrowser) {
    auto matchesAlpha = [this](const QString& text) -> bool {
        if (m_alphaFilter.isEmpty()) return true;
        const QString trimmed = Database::ignoreLeadingArticles()
            ? stripLeadingArticle(text)
            : text.trimmed();
        if (trimmed.isEmpty()) return m_alphaFilter == "#";
        const QChar first = trimmed.at(0).toUpper();
        if (m_alphaFilter == "#") return !first.isLetter();
        return first == m_alphaFilter.at(0);
    };
    auto filterTracksByAlpha = [&](const QVector<Track>& in, bool byTitle) {
        if (m_alphaFilter.isEmpty()) return in;
        QVector<Track> out;
        for (const Track& t : in) {
            const QString key = byTitle ? t.title : (!t.albumArtist.isEmpty() ? t.albumArtist : t.artist);
            if (matchesAlpha(key)) out.append(t);
        }
        return out;
    };
    auto filterAlbumsByAlpha = [&](const QVector<Album>& in, bool byAlbum) {
        if (m_alphaFilter.isEmpty()) return in;
        QVector<Album> out;
        for (const Album& a : in) {
            const QString key = byAlbum ? a.album : a.albumArtist;
            if (matchesAlpha(key)) out.append(a);
        }
        return out;
    };

    if (!m_activePlaylistId.isEmpty()) {
        m_artZoomSlider->setVisible(false);
        closeAlbumDrawer();
        m_viewStack->setCurrentWidget(m_trackTable);
        const auto plTracks = filterTracksByAlpha(m_db.queryPlaylistTracks(m_activePlaylistId, m_searchEdit->text()), false);
        m_trackTable->setTracks(plTracks);
        updateStatusSelection(QString("%1 tracks in playlist").arg(plTracks.size()));
        return;
    }

    Collection active;
    bool found = m_viewingInbox;
    if (!m_viewingInbox) {
        for (const auto& c : m_collections) {
            if (c.id == m_activeCollectionId) {
                active = c;
                found = true;
                break;
            }
        }
    }
    if (!found) return;

    const QString search = m_searchEdit->text();
    const auto mode = static_cast<ViewMode>(m_viewModeCombo->currentData().toInt());
    const auto sort = static_cast<SortOrder>(m_sortCombo->currentData().toInt());

    auto queryInboxFiltered = [&]() -> QVector<Track> {
        QVector<Track> tracks = m_db.queryInboxTracks(search);
        if (m_colBrowser && m_colBrowser->isVisible()) {
            const QString g = m_colBrowser->selectedGenre();
            const QString aa = m_colBrowser->selectedAlbumArtist();
            const QString alb = m_colBrowser->selectedAlbum();
            if (!g.isEmpty() || !aa.isEmpty() || !alb.isEmpty()) {
                QVector<Track> out;
                out.reserve(tracks.size());
                for (const Track& t : tracks) {
                    if (!g.isEmpty()) {
                        const QString tg = t.genre.isEmpty() ? "Unknown Genre" : t.genre;
                        if (tg.compare(g, Qt::CaseInsensitive) != 0) continue;
                    }
                    if (!aa.isEmpty()) {
                        if (aa == "Various Artists") {
                            const bool isVa = t.isCompilation ||
                                              t.albumArtist.compare("Various Artists", Qt::CaseInsensitive) == 0;
                            if (!isVa) continue;
                        } else {
                            bool matchedAa = false;
                            for (const QString& part : t.albumArtist.split(';', Qt::SkipEmptyParts)) {
                                if (part.trimmed().compare(aa, Qt::CaseInsensitive) == 0) { matchedAa = true; break; }
                            }
                            if (!matchedAa) {
                                for (const QString& part : t.artist.split(';', Qt::SkipEmptyParts)) {
                                    if (part.trimmed().compare(aa, Qt::CaseInsensitive) == 0) { matchedAa = true; break; }
                                }
                            }
                            if (!matchedAa) continue;
                        }
                    }
                    if (!alb.isEmpty()) {
                        const QString talb = t.album.isEmpty() ? "Unknown Album" : t.album;
                        if (talb.compare(alb, Qt::CaseInsensitive) != 0) continue;
                    }
                    out.append(t);
                }
                tracks = std::move(out);
            }
        }
        return tracks;
    };

    if (resetColumnBrowser && (m_colBrowser->isVisible() || (m_thumbBrowser && m_thumbBrowser->isVisible()))) {
        const auto baseTracks = m_viewingInbox
            ? m_db.queryInboxTracks(search)
            : m_db.queryTracks(active.rules, search, sort);
        if (m_colBrowser->isVisible()) m_colBrowser->setTracks(baseTracks);
        if (m_thumbBrowser && m_thumbBrowser->isVisible()) m_thumbBrowser->setTracks(baseTracks);
    }

    const RuleGroup rules = m_viewingInbox ? RuleGroup{} : effectiveRules(active);
    m_artZoomSlider->setVisible(mode == ViewMode::AlbumCovers);
    if (mode != ViewMode::AlbumCovers) {
        closeAlbumDrawer();
    }

    const bool groupByFolder = m_groupByFolderBtn && m_groupByFolderBtn->isChecked();
    const bool alphaByAlbum = (sort == SortOrder::AlbumTitle) || groupByFolder;
    const bool alphaByTitle = (sort == SortOrder::TrackTitle);
    const bool thumbActive = m_thumbBrowser && m_thumbBrowser->isVisible() && m_thumbBrowser->hasActiveFilter();

    auto filterTracksByThumb = [&](const QVector<Track>& in) {
        if (!thumbActive) return in;
        QVector<Track> out;
        out.reserve(in.size());
        for (const Track& t : in) {
            if (m_thumbBrowser->matchesTrack(t)) out.append(t);
        }
        return out;
    };

    auto albumsFromTracks = [&](const QVector<Track>& tracks) {
        QHash<QString, Album> map;
        QHash<QString, QSet<QString>> artistsPerKey;
        QHash<QString, int64_t> maxLastPlayed;
        QHash<QString, int64_t> maxDateAdded;
        for (const Track& t : tracks) {
            QString key;
            if (groupByFolder) {
                const QString dirPath = QDir::cleanPath(QFileInfo(t.path).absolutePath());
                key = dirPath.toLower();
                auto it = map.find(key);
                if (it == map.end()) {
                    Album a;
                    a.folderPath = dirPath;
                    a.album = QFileInfo(dirPath).fileName();
                    if (a.album.isEmpty()) a.album = dirPath;
                    a.albumArtist = !t.albumArtist.isEmpty() ? t.albumArtist : (!t.artist.isEmpty() ? t.artist : "Various Artists");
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
                    ++it.value().trackCount;
                    it.value().totalDurationMs += t.durationMs;
                    if (t.year > it.value().year) it.value().year = t.year;
                    if (it.value().artHash.isEmpty() && !t.artHash.isEmpty()) it.value().artHash = t.artHash;
                }
                if (!t.artist.isEmpty()) artistsPerKey[key].insert(t.artist.toLower());
            } else {
                const QString alb = t.album.isEmpty() ? "Unknown Album" : t.album;
                const bool isComp = t.isCompilation || t.albumArtist.compare("Various Artists", Qt::CaseInsensitive) == 0;
                const QString aa = isComp ? "Various Artists"
                                 : (!t.albumArtist.isEmpty() ? t.albumArtist : (!t.artist.isEmpty() ? t.artist : "Unknown Artist"));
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
                    ++it.value().trackCount;
                    it.value().totalDurationMs += t.durationMs;
                    if (t.discNumber > it.value().discCount) it.value().discCount = t.discNumber;
                    if (t.year > it.value().year) it.value().year = t.year;
                    if (it.value().artHash.isEmpty() && !t.artHash.isEmpty()) it.value().artHash = t.artHash;
                }
            }
            if (t.lastPlayed > maxLastPlayed.value(key, 0)) maxLastPlayed[key] = t.lastPlayed;
            if (t.dateAdded > maxDateAdded.value(key, 0)) maxDateAdded[key] = t.dateAdded;
        }
        struct AlbumSortEntry {
            Album album;
            int64_t lastPlayed = 0;
            int64_t dateAdded = 0;
        };
        QVector<AlbumSortEntry> entries;
        entries.reserve(map.size());
        for (auto it = map.begin(); it != map.end(); ++it) {
            Album a = it.value();
            if (groupByFolder && artistsPerKey[it.key()].size() > 1) a.albumArtist = "Various Artists";
            entries.append({a, maxLastPlayed.value(it.key(), 0), maxDateAdded.value(it.key(), 0)});
        }
        std::sort(entries.begin(), entries.end(), [sort](const AlbumSortEntry& x, const AlbumSortEntry& y) {
            const Album& a = x.album;
            const Album& b = y.album;
            switch (sort) {
            case SortOrder::RecentlyPlayed:
                if (x.lastPlayed != y.lastPlayed) return x.lastPlayed > y.lastPlayed;
                return a.album.compare(b.album, Qt::CaseInsensitive) < 0;
            case SortOrder::RecentlyAdded:
                if (x.dateAdded != y.dateAdded) return x.dateAdded > y.dateAdded;
                return a.album.compare(b.album, Qt::CaseInsensitive) < 0;
            case SortOrder::YearDesc:
                if (a.year != b.year) return a.year > b.year;
                return a.album.compare(b.album, Qt::CaseInsensitive) < 0;
            case SortOrder::AlbumTitle:
            case SortOrder::TrackTitle: {
                const int c = a.album.compare(b.album, Qt::CaseInsensitive);
                if (c != 0) return c < 0;
                return a.albumArtist.compare(b.albumArtist, Qt::CaseInsensitive) < 0;
            }
            case SortOrder::AlbumTypeYear: {
                const int tc = a.albumType.compare(b.albumType, Qt::CaseInsensitive);
                if (tc != 0) return tc < 0;
                const int ac = a.albumArtist.compare(b.albumArtist, Qt::CaseInsensitive);
                if (ac != 0) return ac < 0;
                if (a.year != b.year) return a.year < b.year;
                return a.album.compare(b.album, Qt::CaseInsensitive) < 0;
            }
            case SortOrder::AlbumArtistTypeYear: {
                const int ac = a.albumArtist.compare(b.albumArtist, Qt::CaseInsensitive);
                if (ac != 0) return ac < 0;
                const int tc = a.albumType.compare(b.albumType, Qt::CaseInsensitive);
                if (tc != 0) return tc < 0;
                if (a.year != b.year) return a.year < b.year;
                return a.album.compare(b.album, Qt::CaseInsensitive) < 0;
            }
            case SortOrder::AlbumArtistYear:
            default: {
                const int c = a.albumArtist.compare(b.albumArtist, Qt::CaseInsensitive);
                if (c != 0) return c < 0;
                if (a.year != b.year) return a.year < b.year;
                return a.album.compare(b.album, Qt::CaseInsensitive) < 0;
            }
            }
        });
        QVector<Album> out;
        out.reserve(entries.size());
        for (const auto& e : entries) out.append(e.album);
        return out;
    };

    const QString inboxNote = m_viewingInbox ? QString(" in Inbox") : QString();
    const QString thumbNote = thumbActive ? QString("  [%1]").arg(m_thumbBrowser->activeFilterSummary()) : QString();

    int limitMinutes = 0;
    int limitMb = 0;
    if (!m_viewingInbox && !active.id.isEmpty()) {
        QSettings limS("Honeycomb", "Honeycomb");
        limitMinutes = limS.value("collectionLimits/" + active.id + "/minutes", 0).toInt();
        limitMb = limS.value("collectionLimits/" + active.id + "/mb", 0).toInt();
    }
    auto applyCollectionLimits = [&](const QVector<Track>& in) -> QVector<Track> {
        if (limitMinutes <= 0 && limitMb <= 0) return in;
        const int64_t maxMs = int64_t(limitMinutes) * 60000;
        const int64_t maxBytes = int64_t(limitMb) * 1024 * 1024;
        int64_t accMs = 0;
        int64_t accBytes = 0;
        QVector<Track> out;
        out.reserve(in.size());
        for (const Track& t : in) {
            const int64_t tBytes = t.fileSize > 0 ? t.fileSize : QFileInfo(t.path).size();
            if (maxMs > 0 && !out.isEmpty() && (accMs + t.durationMs) > maxMs) break;
            if (maxBytes > 0 && !out.isEmpty() && (accBytes + tBytes) > maxBytes) break;
            out.append(t);
            accMs += t.durationMs;
            accBytes += tBytes;
        }
        return out;
    };
    const bool hasDurOrSizeLimit = (limitMinutes > 0 || limitMb > 0);

    if (mode == ViewMode::AlbumCovers) {
        m_viewStack->setCurrentWidget(m_albumGrid);
        m_albumGrid->setInboxMode(m_viewingInbox);
        m_albumGrid->setAvailableAlbumTypes(m_db.distinctAlbumTypes());
        QVector<Album> rawAlbums;
        if (m_viewingInbox || thumbActive || hasDurOrSizeLimit) {
            const auto filtered = applyCollectionLimits(filterTracksByThumb(
                m_viewingInbox ? queryInboxFiltered()
                               : m_db.queryTracks(rules, search, sort, QString(), QString(), active.limitCount, active.limitOrder)));
            rawAlbums = albumsFromTracks(filtered);
        } else {
            rawAlbums = groupByFolder
                            ? m_db.queryFoldersAsAlbums(rules, search, sort)
                            : m_db.queryAlbums(rules, search, sort);
        }
        const auto albums = filterAlbumsByAlpha(rawAlbums, alphaByAlbum);
        QString groupMode;
        if (m_showAlbumGroupHeaders) {
            switch (sort) {
            case SortOrder::YearDesc: groupMode = "decade"; break;
            case SortOrder::AlbumTypeYear: groupMode = "type"; break;
            case SortOrder::AlbumTitle:
            case SortOrder::TrackTitle: groupMode = "album"; break;
            case SortOrder::RecentlyAdded:
            case SortOrder::RecentlyPlayed: groupMode = ""; break;
            default: groupMode = "artist"; break;
            }
        }
        m_albumGrid->setAlbums(albums, m_showAlbumGroupHeaders, groupMode);
        updateStatusSelection(QString("%1 %2%3%4").arg(albums.size()).arg(groupByFolder ? "folders" : "albums", inboxNote, thumbNote));
    } else if (mode == ViewMode::AlbumAndTracks) {
        m_viewStack->setCurrentWidget(m_albumTracks);
        const auto tracks = applyCollectionLimits(filterTracksByThumb(
            m_viewingInbox
                ? queryInboxFiltered()
                : m_db.queryTracks(rules, search, sort, QString(), QString(), active.limitCount, active.limitOrder)));
        const auto rawAlbums = (m_viewingInbox || thumbActive || hasDurOrSizeLimit)
                                   ? albumsFromTracks(tracks)
                                   : (groupByFolder
                                          ? m_db.queryFoldersAsAlbums(rules, search, sort)
                                          : m_db.queryAlbums(rules, search, sort));
        const auto albums = filterAlbumsByAlpha(rawAlbums, alphaByAlbum);
        m_albumTracks->setData(albums, tracks);
        updateStatusSelection(QString("%1 %2, %3 tracks%4%5")
                                  .arg(albums.size())
                                  .arg(groupByFolder ? "folders" : "albums")
                                  .arg(tracks.size())
                                  .arg(inboxNote, thumbNote));
    } else if (mode == ViewMode::Artists) {
        m_viewStack->setCurrentWidget(m_artistsView);
        if (m_artistsView->albumGrid()) {
            m_artistsView->albumGrid()->setInboxMode(m_viewingInbox);
            m_artistsView->albumGrid()->setAvailableAlbumTypes(m_db.distinctAlbumTypes());
        }
        const auto tracks = filterTracksByAlpha(
            applyCollectionLimits(filterTracksByThumb(
                m_viewingInbox
                    ? queryInboxFiltered()
                    : m_db.queryTracks(rules, search, sort, QString(), QString(), active.limitCount, active.limitOrder))),
            false);
        m_artistsView->setTracks(tracks);
        updateStatusSelection(QString("%1 tracks (Artists View)%2%3").arg(tracks.size()).arg(inboxNote, thumbNote));
    } else {
        m_viewStack->setCurrentWidget(m_trackTable);
        const auto tracks = filterTracksByAlpha(
            applyCollectionLimits(filterTracksByThumb(
                m_viewingInbox
                    ? queryInboxFiltered()
                    : m_db.queryTracks(rules, search, sort, QString(), QString(), active.limitCount, active.limitOrder))),
            alphaByTitle);
        m_trackTable->setTracks(tracks);
        updateStatusSelection(QString("%1 tracks%2%3").arg(tracks.size()).arg(inboxNote, thumbNote));
    }
}

QVector<Track> MainWindow::queryTracksForAlbum(const Collection& active, const Album& album) const {
    const QString search = m_searchEdit ? m_searchEdit->text() : QString();
    QVector<Track> tracks;
    if (m_viewingInbox) {
        const auto allInbox = m_db.queryInboxTracks(search);
        for (const Track& t : allInbox) {
            if (!album.folderPath.isEmpty()) {
                const QString dirPath = QDir::cleanPath(QFileInfo(t.path).absolutePath());
                if (dirPath.compare(album.folderPath, Qt::CaseInsensitive) == 0) {
                    tracks.append(t);
                }
            } else {
                const QString alb = t.album.isEmpty() ? "Unknown Album" : t.album;
                const bool isComp = t.isCompilation || t.albumArtist.compare("Various Artists", Qt::CaseInsensitive) == 0;
                const QString aa = isComp ? "Various Artists"
                                 : (!t.albumArtist.isEmpty() ? t.albumArtist : (!t.artist.isEmpty() ? t.artist : "Unknown Artist"));
                if (alb.compare(album.album, Qt::CaseInsensitive) == 0 &&
                    aa.compare(album.albumArtist, Qt::CaseInsensitive) == 0) {
                    tracks.append(t);
                }
            }
        }
    } else {
        const RuleGroup rules = effectiveRules(active);
        tracks = !album.folderPath.isEmpty()
            ? m_db.queryTracksInFolder(rules, search, album.folderPath)
            : m_db.queryTracks(rules, search, SortOrder::AlbumArtistYear, album.album, album.albumArtist);
    }

    if (m_thumbBrowser && m_thumbBrowser->isVisible() && m_thumbBrowser->hasActiveFilter()) {
        QVector<Track> filtered;
        filtered.reserve(tracks.size());
        for (const Track& t : tracks) {
            if (m_thumbBrowser->matchesTrack(t)) filtered.append(t);
        }
        return filtered;
    }
    return tracks;
}

void MainWindow::groupTracksAsSinglesChart(const QVector<Track>& tracks) {
    if (tracks.isEmpty()) return;

    const QString sampleFolder = QFileInfo(tracks.first().path).dir().dirName();
    const auto ans = QMessageBox::question(
        this,
        "Group as Singles Chart",
        QString("Tag %1 selected track(s) as a Singles Chart using their parent folder name?\n\n"
                "• Album → parent folder name (e.g. \"%2\")\n"
                "• Album Artist → Various Artists\n"
                "• Compilation → Yes\n"
                "• Album Type → Singles Chart\n\n"
                "Track Artist and Title tags will be preserved.")
            .arg(tracks.size())
            .arg(sampleFolder),
        QMessageBox::Yes | QMessageBox::Cancel,
        QMessageBox::Yes);
    if (ans != QMessageBox::Yes) return;

    QVector<Track> updated;
    updated.reserve(tracks.size());
    int diskOk = 0;
    for (Track t : tracks) {
        if (t.path.isEmpty() || t.path.startsWith("http", Qt::CaseInsensitive)) continue;
        const QString folderName = QFileInfo(t.path).dir().dirName();
        if (!folderName.isEmpty()) {
            t.album = folderName;
        }
        t.albumArtist = "Various Artists";
        t.isCompilation = true;
        t.albumType = "Singles Chart";
        if (writeTrackTagsToFile(t)) {
            ++diskOk;
        }
        updated.append(t);
    }
    if (updated.isEmpty()) return;

    m_db.upsertTracks(updated);
    refreshCurrentView(true);
    updateStatusSelection(QString("Grouped %1 track(s) as Singles Chart (%2 written to file tags)")
                              .arg(updated.size())
                              .arg(diskOk));
}

void MainWindow::combineAlbumsAsMultiDisc(const QVector<Album>& albums) {
    if (albums.size() < 2) return;

    Collection active;
    if (!m_viewingInbox) {
        for (const auto& c : m_collections) {
            if (c.id == m_activeCollectionId) {
                active = c;
                break;
            }
        }
        if (active.id.isEmpty()) return;
    }

    struct DiscEntry {
        Album album;
        QVector<Track> tracks;
        int discNumber = 0;
        QString subtitle;
        QString cleanedBase;
    };

    const QRegularExpression discRe(
        R"((?:[\s,\-\x{2013}\x{2014}/:]*[\(\[]?\s*(?:CD|Disc|Disk|Vol\.?|Volume|Part)\s*0*(\d+)\s*[\)\]]?)(?:\s*[\-\x{2013}\x{2014}:]\s*|\s+)?(.*)?$)",
        QRegularExpression::CaseInsensitiveOption);

    QVector<DiscEntry> entries;
    entries.reserve(albums.size());
    QSet<QString> artistSet;
    bool anyCompilation = false;

    for (const Album& alb : albums) {
        DiscEntry e;
        e.album = alb;
        e.tracks = queryTracksForAlbum(active, alb);
        if (e.tracks.isEmpty()) continue;

        const QRegularExpressionMatch m = discRe.match(alb.album);
        if (m.hasMatch()) {
            e.discNumber = m.captured(1).toInt();
            e.cleanedBase = alb.album.left(m.capturedStart()).trimmed();
            QString after = m.captured(2).trimmed();
            while (after.startsWith('-') || after.startsWith(':') || after.startsWith(QChar(0x2013)) || after.startsWith(QChar(0x2014))) {
                after = after.mid(1).trimmed();
            }
            if (e.cleanedBase.isEmpty() && !after.isEmpty()) {
                e.cleanedBase = after;
            } else {
                e.subtitle = after;
            }
        } else {
            e.cleanedBase = alb.album.trimmed();
        }

        // Fall back to existing disc subtitle on tracks if none parsed from album title
        if (e.subtitle.isEmpty()) {
            for (const Track& t : e.tracks) {
                if (!t.discSubtitle.trimmed().isEmpty()) {
                    e.subtitle = t.discSubtitle.trimmed();
                    break;
                }
            }
        }
        if (!alb.albumArtist.isEmpty()) artistSet.insert(alb.albumArtist);
        if (alb.isCompilation) anyCompilation = true;
        entries.append(std::move(e));
    }

    if (entries.size() < 2) return;

    // Sort detected discs in natural order (detected disc # first, then album name)
    std::sort(entries.begin(), entries.end(), [](const DiscEntry& a, const DiscEntry& b) {
        if (a.discNumber > 0 && b.discNumber > 0 && a.discNumber != b.discNumber) {
            return a.discNumber < b.discNumber;
        }
        if ((a.discNumber > 0) != (b.discNumber > 0)) {
            return a.discNumber > 0;
        }
        return a.album.album.compare(b.album.album, Qt::CaseInsensitive) < 0;
    });

    // Assign sequential disc numbers for any entries without a parsed number
    QSet<int> usedDiscs;
    for (const auto& e : entries) {
        if (e.discNumber > 0) usedDiscs.insert(e.discNumber);
    }
    int nextDisc = 1;
    for (auto& e : entries) {
        if (e.discNumber <= 0) {
            while (usedDiscs.contains(nextDisc)) ++nextDisc;
            e.discNumber = nextDisc;
            usedDiscs.insert(nextDisc);
        }
    }

    // Pick best default album title (most frequent non-empty cleanedBase)
    QHash<QString, int> baseCounts;
    QString defaultAlbumName = entries.first().cleanedBase;
    int bestCount = 0;
    for (const auto& e : entries) {
        if (!e.cleanedBase.isEmpty()) {
            const int c = ++baseCounts[e.cleanedBase];
            if (c > bestCount) {
                bestCount = c;
                defaultAlbumName = e.cleanedBase;
            }
        }
    }
    if (defaultAlbumName.isEmpty()) defaultAlbumName = entries.first().album.album;

    QString defaultAlbumArtist;
    if (artistSet.size() == 1) {
        defaultAlbumArtist = *artistSet.begin();
    } else if (anyCompilation || artistSet.size() > 1) {
        defaultAlbumArtist = "Various Artists";
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QString("Combine %1 Albums into Multi-Disc Album").arg(entries.size()));
    dlg.resize(680, 440);
    auto* lay = new QVBoxLayout(&dlg);
    lay->setSpacing(10);

    auto* infoLbl = new QLabel(
        "Merge the selected albums into a single multi-disc album. "
        "Review the combined album name, disc numbers, and optional disc subtitles below:",
        &dlg);
    infoLbl->setWordWrap(true);
    lay->addWidget(infoLbl);

    auto* form = new QFormLayout();
    auto* albumEdit = new QLineEdit(defaultAlbumName, &dlg);
    albumEdit->setPlaceholderText("Combined album name...");
    auto* artistEdit = new QLineEdit(defaultAlbumArtist, &dlg);
    artistEdit->setPlaceholderText("Album Artist (leave blank to keep each track's existing Album Artist)");
    form->addRow("Album Name:", albumEdit);
    form->addRow("Album Artist:", artistEdit);
    lay->addLayout(form);

    auto* table = new QTableWidget(entries.size(), 4, &dlg);
    table->setHorizontalHeaderLabels({"Original Album", "Tracks", "Disc #", "Disc Subtitle (optional)"});
    table->verticalHeader()->setVisible(false);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);

    QVector<QSpinBox*> discSpins;
    discSpins.reserve(entries.size());
    for (int i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        auto* origItem = new QTableWidgetItem(e.album.album);
        origItem->setFlags(origItem->flags() & ~Qt::ItemIsEditable);
        table->setItem(i, 0, origItem);

        auto* cntItem = new QTableWidgetItem(QString::number(e.tracks.size()));
        cntItem->setFlags(cntItem->flags() & ~Qt::ItemIsEditable);
        cntItem->setTextAlignment(Qt::AlignCenter);
        table->setItem(i, 1, cntItem);

        auto* spin = new QSpinBox(table);
        spin->setRange(1, 99);
        spin->setValue(e.discNumber);
        table->setCellWidget(i, 2, spin);
        discSpins.append(spin);

        auto* subItem = new QTableWidgetItem(e.subtitle);
        table->setItem(i, 3, subItem);
    }
    lay->addWidget(table, 1);

    auto* writeDiskChk = new QCheckBox("Write updated Album, Album Artist, Disc #, and Disc Subtitle tags to audio files on disk", &dlg);
    writeDiskChk->setChecked(true);
    lay->addWidget(writeDiskChk);

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    btns->button(QDialogButtonBox::Ok)->setText("Combine Albums");
    connect(btns, &QDialogButtonBox::accepted, &dlg, [&]() {
        if (albumEdit->text().trimmed().isEmpty()) {
            QMessageBox::warning(&dlg, "Album Name Required", "Please enter a name for the combined album.");
            return;
        }
        dlg.accept();
    });
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(btns);

    if (dlg.exec() != QDialog::Accepted) return;

    const QString targetAlbum = albumEdit->text().trimmed();
    const QString targetArtist = artistEdit->text().trimmed();
    const bool writeToDisk = writeDiskChk->isChecked();

    QVector<Track> updated;
    int diskOk = 0;
    for (int i = 0; i < entries.size(); ++i) {
        const int discNum = discSpins[i]->value();
        const QString discSub = table->item(i, 3) ? table->item(i, 3)->text().trimmed() : QString();
        for (Track t : entries[i].tracks) {
            t.album = targetAlbum;
            if (!targetArtist.isEmpty()) {
                t.albumArtist = targetArtist;
                if (targetArtist.compare("Various Artists", Qt::CaseInsensitive) == 0) {
                    t.isCompilation = true;
                }
            }
            t.discNumber = discNum;
            t.discSubtitle = discSub;
            if (writeToDisk && !t.path.isEmpty() && !t.path.startsWith("http", Qt::CaseInsensitive)) {
                if (writeTrackTagsToFile(t)) {
                    ++diskOk;
                    const QFileInfo fi(t.path);
                    t.fileMtime = fi.lastModified().toSecsSinceEpoch();
                    t.fileSize = fi.size();
                }
            }
            updated.append(t);
        }
    }

    if (updated.isEmpty()) return;

    m_db.upsertTracks(updated, m_viewingInbox);
    closeAlbumDrawer();
    refreshCurrentView(true);
    updateStatusSelection(QString("Combined %1 albums (%2 tracks) into \"%3\"%4")
                              .arg(entries.size())
                              .arg(updated.size())
                              .arg(targetAlbum)
                              .arg(writeToDisk ? QString(" (%1/%2 file tags written)").arg(diskOk).arg(updated.size()) : QString()));
    if (writeToDisk && diskOk < updated.size()) {
        QMessageBox::warning(
            this,
            "Some File Tags Could Not Be Written",
            QString("Combined %1 tracks in the database, but only %2 of %3 audio files could be updated on disk.\n\n"
                    "Check that the remaining files are writable (not read-only) and in a supported audio format.")
                .arg(updated.size())
                .arg(diskOk)
                .arg(updated.size()));
    }
}

void MainWindow::openAlbumDrawer(const Album& album) {
    if (m_albumDrawer && m_albumDrawer->isVisible() &&
        m_drawerAlbum.album == album.album &&
        m_drawerAlbum.albumArtist == album.albumArtist &&
        m_drawerAlbum.folderPath == album.folderPath) {
        closeAlbumDrawer();
        return;
    }

    Collection active;
    for (const auto& c : m_collections) {
        if (c.id == m_activeCollectionId) {
            active = c;
            break;
        }
    }

    m_drawerAlbum = album;
    if (m_viewStack && m_viewStack->currentWidget() == m_folderPage && m_folderPage) {
        m_drawerTracks = m_folderPage->tracksForAlbum(album);
    } else {
        m_drawerTracks = queryTracksForAlbum(active, album);
    }
    if (album.folderPath.isEmpty()) {
        std::sort(m_drawerTracks.begin(), m_drawerTracks.end(), [](const Track& x, const Track& y) {
            if (x.discNumber != y.discNumber) return x.discNumber < y.discNumber;
            if (x.trackNumber != y.trackNumber) return x.trackNumber < y.trackNumber;
            return x.title.compare(y.title, Qt::CaseInsensitive) < 0;
        });
    }

    const QPixmap drawerPm = m_artCache->getFullArtwork(album.artHash, 180);
    m_drawerArt->setPixmap(drawerPm);
    applyAdaptivePanelTint(m_albumDrawer, "albumDrawer", drawerPm,
                           "QWidget#albumDrawer { background: #181a22; border-top: 2px solid #f5a623; }");
    m_drawerTitle->setText(album.album);
    m_drawerTitle->setToolTip(album.album);
    const QString discStr = album.discCount > 1 ? QString("  •  %1 discs").arg(album.discCount) : "";
    const QString yearStr = album.year > 0 ? QString("  •  %1").arg(album.year) : "";
    const QString subTxt = QString("%1  •  %2 tracks%3%4").arg(album.albumArtist).arg(m_drawerTracks.size()).arg(discStr, yearStr);
    m_drawerSub->setText(subTxt);
    m_drawerSub->setToolTip(subTxt);

    const QString samplePath = !m_drawerTracks.isEmpty() ? m_drawerTracks.first().path : album.firstTrackPath;
    m_drawerBookletFiles = findAlbumExtraFiles(samplePath);
    if (m_drawerBookletBtn) {
        m_drawerBookletBtn->setVisible(!m_drawerBookletFiles.isEmpty());
        if (!m_drawerBookletFiles.isEmpty()) {
            m_drawerBookletBtn->setText(
                m_drawerBookletFiles.size() > 1
                    ? QString("📖 Booklet / Notes (%1)").arg(m_drawerBookletFiles.size())
                    : QStringLiteral("📖 Booklet / Notes"));
        }
    }

    qint64 totalBytes = 0;
    qint64 totalMs = 0;
    for (const Track& t : m_drawerTracks) {
        totalBytes += QFileInfo(t.path).size();
        totalMs += t.durationMs;
    }
    const double mb = totalBytes / (1024.0 * 1024.0);
    updateStatusSelection(QString("selected: 1 album, %1 tracks, %2 MB, %3")
                              .arg(m_drawerTracks.size())
                              .arg(mb, 0, 'f', 1)
                              .arg(formatMs(totalMs)));

    bool multiDisc = album.discCount > 1;
    if (!multiDisc && !m_drawerTracks.isEmpty()) {
        const int firstDisc = m_drawerTracks.first().discNumber;
        for (const Track& t : m_drawerTracks) {
            if (t.discNumber != firstDisc || t.discNumber > 1) {
                multiDisc = true;
                break;
            }
        }
    }

    auto starsText = [](int r) {
        if (r <= 0) return QString();
        return QString(r, QChar(0x2605));
    };

    auto appendTrackRow = [&](QTableWidget* tbl, QVector<int>& rowMap, int trackIdx) {
        const Track& t = m_drawerTracks[trackIdx];
        const int row = tbl->rowCount();
        tbl->insertRow(row);
        rowMap.append(trackIdx);
        tbl->setItem(row, 0, new QTableWidgetItem(t.trackNumber > 0 ? QString::number(t.trackNumber) : "-"));
        tbl->setItem(row, 1, new QTableWidgetItem(t.title));
        tbl->setItem(row, 2, new QTableWidgetItem(t.artist));
        tbl->setItem(row, 3, new QTableWidgetItem(t.format));
        auto* starItem = new QTableWidgetItem(starsText(t.rating));
        starItem->setForeground(QColor("#f5a623"));
        tbl->setItem(row, 4, starItem);
        tbl->setItem(row, 5, new QTableWidgetItem(formatMs(t.durationMs)));
    };

    m_drawerTable->clearSpans();
    m_drawerTable->setRowCount(0);
    m_drawerRowToTrack.clear();
    m_drawerTable2->setVisible(false);

    QHash<int, QString> discSubtitles;
    if (multiDisc) {
        for (const Track& t : m_drawerTracks) {
            const int d = qMax(1, t.discNumber);
            if (!t.discSubtitle.trimmed().isEmpty() && !discSubtitles.contains(d)) {
                discSubtitles.insert(d, t.discSubtitle.trimmed());
            }
        }
        // Live fallback for tracks scanned before disc_subtitle support or tagged with SUBTITLE/TIT3
        for (const Track& t : m_drawerTracks) {
            const int d = qMax(1, t.discNumber);
            if (!discSubtitles.contains(d)) {
                const QString liveSub = readDiscSubtitleFromFile(t.path);
                if (!liveSub.isEmpty()) {
                    discSubtitles.insert(d, liveSub);
                } else {
                    discSubtitles.insert(d, QString()); // mark checked so we only probe once per disc
                }
            }
        }
    }

    int lastDisc = -1;
    for (int i = 0; i < m_drawerTracks.size(); ++i) {
        const Track& t = m_drawerTracks[i];
        if (multiDisc && t.discNumber != lastDisc) {
            lastDisc = t.discNumber;
            const int hdrRow = m_drawerTable->rowCount();
            m_drawerTable->insertRow(hdrRow);
            m_drawerRowToTrack.append(-1);
            const int d = qMax(1, t.discNumber);
            const QString sub = discSubtitles.value(d);
            const QString discLabel = sub.isEmpty()
                                          ? QString("Disc %1").arg(d)
                                          : QString("Disc %1  —  %2").arg(d).arg(sub);
            auto* hdr = new QTableWidgetItem(discLabel);
            hdr->setFlags(Qt::ItemIsEnabled);
            hdr->setForeground(QColor("#f5a623"));
            hdr->setBackground(QColor("#1a1c24"));
            QFont hf = hdr->font();
            hf.setBold(true);
            hdr->setFont(hf);
            m_drawerTable->setItem(hdrRow, 0, hdr);
            m_drawerTable->setSpan(hdrRow, 0, 1, 6);
        }
        appendTrackRow(m_drawerTable, m_drawerRowToTrack, i);
    }

    m_albumDrawer->setVisible(true);
}

void MainWindow::closeAlbumDrawer() {
    m_albumDrawer->setVisible(false);
}

void MainWindow::pushQueueUndoSnapshot() {
    if (m_queue.isEmpty()) return;
    m_queueUndoStack.append({m_queue, m_queueIndex});
    if (m_queueUndoStack.size() > 15) {
        m_queueUndoStack.removeFirst();
    }
    if (m_queueUndoBtn) m_queueUndoBtn->setEnabled(true);
}

void MainWindow::undoQueueChange() {
    if (m_queueUndoStack.isEmpty()) return;
    const auto snap = m_queueUndoStack.takeLast();
    if (m_queueUndoBtn) m_queueUndoBtn->setEnabled(!m_queueUndoStack.isEmpty());
    m_queue = snap.first;
    m_queueIndex = qBound(-1, snap.second, m_queue.size() - 1);
    refreshQueueWidget();
    preloadNextGaplessTrack();
    if (m_scanStatusLabel) {
        m_scanStatusLabel->setText(QString("Restored previous queue (%1 tracks)").arg(m_queue.size()));
    }
}

void MainWindow::playQueue(const QVector<Track>& tracks, int startIndex) {
    if (tracks.isEmpty()) return;
    pushQueueUndoSnapshot();
    m_queue = tracks;
    playTrackAtIndex(qBound(0, startIndex, m_queue.size() - 1));
}

void MainWindow::playNextTrack(const Track& track) {
    if (m_queue.isEmpty() || m_queueIndex < 0) {
        enqueueTrack(track);
        return;
    }
    m_queue.insert(m_queueIndex + 1, track);
    refreshQueueWidget();
}

void MainWindow::playNextTracks(const QVector<Track>& tracks) {
    if (tracks.isEmpty()) return;
    if (m_queue.isEmpty() || m_queueIndex < 0) {
        playQueue(tracks, 0);
        return;
    }
    int insertPos = m_queueIndex + 1;
    for (const Track& t : tracks) {
        m_queue.insert(insertPos++, t);
    }
    refreshQueueWidget();
}

void MainWindow::enqueueTrack(const Track& track) {
    m_queue.append(track);
    refreshQueueWidget();
    if (m_queueIndex < 0) {
        playTrackAtIndex(0);
    }
}

void MainWindow::findArtist(const QString& artist) {
    if (artist.isEmpty()) return;
    closeAlbumDrawer();
    m_searchEdit->setText(artist);
    if (m_activeCollectionId.isEmpty() && m_activePlaylistId.isEmpty() && !m_viewingInbox && !m_collections.isEmpty()) {
        activateCollection(m_collections.first().id);
        return;
    }
    refreshCurrentView(true);
}

void MainWindow::findTrack(const QString& title) {
    if (title.isEmpty()) return;
    closeAlbumDrawer();
    m_searchEdit->setText(title);
    if (m_activeCollectionId.isEmpty() && m_activePlaylistId.isEmpty() && !m_viewingInbox && !m_collections.isEmpty()) {
        activateCollection(m_collections.first().id);
        return;
    }
    refreshCurrentView(true);
}

void MainWindow::openTagEditor(const QVector<Track>& tracks) {
    if (!checkPartyModeAllowed() || tracks.isEmpty()) return;
    TagEditorDialog dlg(tracks, &m_db, m_artCache, m_artCacheDir, this);
    if (dlg.exec() == QDialog::Accepted && dlg.hasChanges()) {
        const auto& updated = dlg.updatedTracks();
        QHash<int64_t, Track> byId;
        for (const Track& t : updated) {
            byId.insert(t.id, t);
        }
        for (Track& q : m_queue) {
            auto it = byId.find(q.id);
            if (it != byId.end()) {
                q = it.value();
            }
        }
        if (m_queueIndex >= 0 && m_queueIndex < m_queue.size() && byId.contains(m_queue[m_queueIndex].id)) {
            const Track& cur = m_queue[m_queueIndex];
            updateNowPlayingPanel(cur);
            if (m_mpris) m_mpris->setCurrentTrack(cur);
            if (m_trayIcon) m_trayIcon->setToolTip(QString("Honeycomb — %1 - %2").arg(cur.title, cur.artist));
            if (m_trayNowPlayingAct) m_trayNowPlayingAct->setText(QString("▶ %1 — %2").arg(cur.title, cur.artist));
        }
        refreshQueueWidget();
        refreshCurrentView(true);
    }
}

void MainWindow::openAutoTagFromFilename(const QVector<Track>& tracks) {
    if (!checkPartyModeAllowed() || tracks.isEmpty()) return;
    AutoTagFilenameDialog dlg(tracks, this);
    if (dlg.exec() == QDialog::Accepted) {
        m_db.upsertTracks(dlg.updatedTracks());
        refreshCurrentView(true);
    }
}

void MainWindow::openCoverArtSearch(const Album& album) {
    Collection active;
    for (const auto& c : m_collections) {
        if (c.id == m_activeCollectionId) {
            active = c;
            break;
        }
    }
    const QVector<Track> tracks = queryTracksForAlbum(active, album);
    QString folder;
    if (!album.folderPath.isEmpty()) {
        folder = album.folderPath;
    } else if (!album.firstTrackPath.isEmpty()) {
        folder = QFileInfo(album.firstTrackPath).absolutePath();
    } else if (!tracks.isEmpty()) {
        folder = QFileInfo(tracks.first().path).absolutePath();
    }

    CoverArtDialog dlg(album.albumArtist, album.album, folder, m_artCacheDir, this);
    if (dlg.exec() == QDialog::Accepted && !dlg.appliedArtHash().isEmpty()) {
        const QString newHash = dlg.appliedArtHash();
        const bool doEmbed = dlg.embedInFiles() && !dlg.appliedImageBytes().isEmpty();
        QStringList paths;
        paths.reserve(tracks.size());
        for (const Track& t : tracks) {
            paths.append(t.path);
            if (doEmbed && !t.path.contains("#cue=") && !t.path.startsWith("http", Qt::CaseInsensitive)) {
                writeEmbeddedCoverArt(t.path, false, dlg.appliedImageBytes(), "image/jpeg");
            }
        }
        m_db.setArtHashForPaths(paths, newHash);

        for (Track& q : m_queue) {
            if (paths.contains(q.path)) q.artHash = newHash;
        }
        if (m_queueIndex >= 0 && m_queueIndex < m_queue.size() && paths.contains(m_queue[m_queueIndex].path)) {
            updateNowPlayingPanel(m_queue[m_queueIndex]);
        }
        refreshCurrentView(false);
    }
}

void MainWindow::reloadCurrentLyrics() {
    if (m_queueIndex < 0 || m_queueIndex >= m_queue.size()) return;
    const Track& t = m_queue[m_queueIndex];

    m_currentLyrics = loadLyricsForTrack(t.path);
    m_sidebarActiveLyric = -1;
    m_sidebarLyricsList->clear();
    if (m_currentLyrics.lines.isEmpty()) {
        auto* item = new QListWidgetItem("No lyrics found.\n\nClick '⬇ Fetch' to download from LRCLIB, or place a .lrc file next to the track.");
        item->setForeground(QColor("#8c92a4"));
        item->setTextAlignment(Qt::AlignCenter);
        m_sidebarLyricsList->addItem(item);
        if (m_lyricsStatusLabel) m_lyricsStatusLabel->setText("");
    } else {
        for (const auto& l : m_currentLyrics.lines) {
            auto* item = new QListWidgetItem(l.text.isEmpty() ? " " : l.text);
            item->setForeground(m_currentLyrics.isSynced ? QColor("#8c92a4") : QColor("#e8eaf0"));
            m_sidebarLyricsList->addItem(item);
        }
        if (m_lyricsStatusLabel) {
            m_lyricsStatusLabel->setText(m_currentLyrics.isSynced ? "Synced" : "Plain");
        }
    }
    if (m_theater) m_theater->setTrack(t, m_currentLyrics);
}

void MainWindow::setupTrayAndMpris(const QString& artCacheDir) {
    m_mpris = new MprisService(artCacheDir, this);
    connect(m_mpris, &MprisService::playRequested, this, [this]() { activeSetPaused(false); });
    connect(m_mpris, &MprisService::pauseRequested, this, [this]() { activeSetPaused(true); });
    connect(m_mpris, &MprisService::playPauseRequested, this, &MainWindow::activeTogglePause);
    connect(m_mpris, &MprisService::stopRequested, this, &MainWindow::activeStop);
    connect(m_mpris, &MprisService::nextRequested, this, &MainWindow::playNext);
    connect(m_mpris, &MprisService::previousRequested, this, &MainWindow::playPrev);
    connect(m_mpris, &MprisService::seekAbsoluteRequested, this, &MainWindow::activeSeekSeconds);
    connect(m_mpris, &MprisService::seekRelativeRequested, this, [this](double delta) {
        const double cur = (m_seekSlider->value() / 1000.0) * m_currentDurationSec;
        activeSeekSeconds(qMax(0.0, cur + delta));
    });
    connect(m_mpris, &MprisService::volumeRequested, this, [this](double vol) {
        const int v = qBound(0, static_cast<int>(vol * 100.0), 100);
        m_volumeSlider->setValue(v);
    });
    connect(m_mpris, &MprisService::raiseRequested, this, [this]() {
        showNormal();
        raise();
        activateWindow();
    });
    connect(m_mpris, &MprisService::quitRequested, this, [this]() {
        m_forceQuit = true;
        qApp->quit();
    });

    if (QSystemTrayIcon::isSystemTrayAvailable()) {
        m_trayIcon = new QSystemTrayIcon(createHoneycombIcon(), this);
        m_trayIcon->setToolTip("Honeycomb");
        auto* trayMenu = new QMenu(this);
        m_trayNowPlayingAct = trayMenu->addAction("Not Playing");
        m_trayNowPlayingAct->setEnabled(false);
        trayMenu->addSeparator();
        trayMenu->addAction("Play / Pause", this, &MainWindow::activeTogglePause);
        trayMenu->addAction("Stop", this, &MainWindow::activeStop);
        trayMenu->addAction("Next", this, &MainWindow::playNext);
        trayMenu->addAction("Previous", this, &MainWindow::playPrev);
        trayMenu->addSeparator();
        trayMenu->addAction("Theater Mode", this, &MainWindow::enterTheaterMode);
        trayMenu->addAction("Mini Player", this, &MainWindow::enterMiniPlayer);
        trayMenu->addAction("Show / Hide", this, [this]() {
            if (isVisible()) hide();
            else { showNormal(); raise(); activateWindow(); }
        });
        trayMenu->addAction("Quit", this, [this]() {
            m_forceQuit = true;
            qApp->quit();
        });
        m_trayIcon->setContextMenu(trayMenu);
        connect(m_trayIcon, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger) {
                if (isVisible()) hide();
                else { showNormal(); raise(); activateWindow(); }
            }
        });
        m_trayIcon->show();
    }
}

void MainWindow::playTrackAtIndex(int index) {
    if (index < 0 || index >= m_queue.size()) return;
    if (m_queueIndex >= 0 && m_queueIndex < m_queue.size() && m_queueIndex != index) {
        if (m_currentDurationSec >= 600.0 || m_queue[m_queueIndex].format == "PODCAST") {
            m_db.saveResumePosition(m_queue[m_queueIndex].path, m_currentPosSec);
        }
        // Record a skip if the user moved away early (3s .. 25% of a >20s track)
        if (m_currentDurationSec > 20.0 && m_currentPosSec >= 3.0 &&
            m_currentPosSec < m_currentDurationSec * 0.25) {
            m_db.incrementSkipCount(m_queue[m_queueIndex].path);
            m_queue[m_queueIndex].skipCount += 1;
        }
    }
    m_queueIndex = index;
    const Track& t = m_queue[m_queueIndex];
    m_autoTheaterDismissedForTrack = false;
    if (m_autoTheaterTimer) {
        if (m_autoTheaterMode && !(m_theater && m_theater->isVisible())) {
            m_autoTheaterTimer->start(qMax(5, m_autoTheaterSeconds) * 1000);
        } else {
            m_autoTheaterTimer->stop();
        }
    }
    m_currentPosSec = 0.0;
    m_lastResumeSavedSec = 0.0;
    m_loopA = -1.0;
    m_loopB = -1.0;
    if (m_waveform) m_waveform->setLoopRange(-1.0, -1.0);
    if (m_abLoopBtn) {
        m_abLoopBtn->setText("A-B");
        m_abLoopBtn->setStyleSheet("");
    }
    const double resumeSec = m_db.loadResumePosition(t.path);
    if (m_castingActive) {
        m_cast->playTrack(t, artFileForHash(t.artHash), resumeSec > 5.0 ? resumeSec : 0.0);
    } else {
        const QString autoEq = EqualizerDialog::applyPresetForGenre(m_audio, t.genre);
        if (!autoEq.isEmpty() && m_scanStatusLabel) {
            m_scanStatusLabel->setText(QString("Auto-EQ: %1").arg(autoEq));
        }
        m_audio->playFile(t.path, t.startTimeSec, t.stopTimeSec);
        if (resumeSec > 5.0) {
            const QString targetPath = t.path;
            QTimer::singleShot(350, this, [this, resumeSec, targetPath]() {
                if (m_queueIndex >= 0 && m_queueIndex < m_queue.size() &&
                    m_queue[m_queueIndex].path == targetPath) {
                    activeSeekSeconds(resumeSec);
                    m_scanStatusLabel->setText(QString("Resumed at %1").arg(formatSec(resumeSec)));
                }
            });
        }
    }
    m_db.incrementPlayCount(t.path);
    m_trackStartedEpoch = QDateTime::currentSecsSinceEpoch();
    m_scrobbledCurrent = false;
    if (m_scrobble) m_scrobble->sendNowPlaying(t);
    if (m_explorerPage) m_explorerPage->onNowPlayingTrackChanged(t);
    updateNowPlayingPanel(t);
    notifyTrackChange(t);
    if (m_autoDj) {
        fillAutoDjQueue(false);
    }
    refreshQueueWidget();
    preloadNextGaplessTrack();
    if (m_mpris) m_mpris->setCurrentTrack(t);
    if (m_trayIcon) m_trayIcon->setToolTip(QString("Honeycomb — %1 - %2").arg(t.title, t.artist));
    if (m_trayNowPlayingAct) m_trayNowPlayingAct->setText(QString("▶ %1 — %2").arg(t.title, t.artist));
}

void MainWindow::preloadNextGaplessTrack() {
    if (!m_audio || m_castingActive || m_stopAfterCurrent || m_shuffle || m_sleepAfterTrack) {
        if (m_audio) m_audio->clearPreloadedNext();
        return;
    }
    const int nextIdx = m_queueIndex + 1;
    if (nextIdx >= 0 && nextIdx < m_queue.size()) {
        const Track& nextT = m_queue[nextIdx];
        if (nextT.startTimeSec <= 0.0 && nextT.stopTimeSec <= 0.0) {
            m_audio->preloadNextFile(nextT.path);
            return;
        }
    }
    m_audio->clearPreloadedNext();
}

void MainWindow::onGaplessTrackAdvanced() {
    const int nextIdx = m_queueIndex + 1;
    if (nextIdx < 0 || nextIdx >= m_queue.size()) return;
    m_queueIndex = nextIdx;
    const Track& t = m_queue[m_queueIndex];
    m_currentPosSec = 0.0;
    m_lastResumeSavedSec = 0.0;
    m_loopA = -1.0;
    m_loopB = -1.0;
    if (m_waveform) m_waveform->setLoopRange(-1.0, -1.0);

    m_db.incrementPlayCount(t.path);
    m_trackStartedEpoch = QDateTime::currentSecsSinceEpoch();
    m_scrobbledCurrent = false;
    if (m_scrobble) m_scrobble->sendNowPlaying(t);
    if (m_explorerPage) m_explorerPage->onNowPlayingTrackChanged(t);
    updateNowPlayingPanel(t);
    notifyTrackChange(t);
    if (m_autoDj) fillAutoDjQueue(false);
    refreshQueueWidget();
    preloadNextGaplessTrack();
    if (m_mpris) m_mpris->setCurrentTrack(t);
    if (m_trayIcon) m_trayIcon->setToolTip(QString("Honeycomb — %1 - %2").arg(t.title, t.artist));
    if (m_trayNowPlayingAct) m_trayNowPlayingAct->setText(QString("▶ %1 — %2").arg(t.title, t.artist));
}

void MainWindow::fillAutoDjQueue(bool autoStartIfEmpty) {
    if (!m_autoDj) return;

    const int targetUpcoming = qMax(1, m_autoDjConfig.queueDepth);
    const int upcoming = (m_queueIndex < 0)
                             ? m_queue.size()
                             : qMax(0, m_queue.size() - 1 - m_queueIndex);
    if (upcoming >= targetUpcoming) return;

    Collection active;
    for (const auto& c : m_collections) {
        if (c.id == m_activeCollectionId) {
            active = c;
            break;
        }
    }

    const auto picked = pickAutoDjTracks(
        m_autoDjConfig,
        m_db,
        m_collections,
        m_activeCollectionId,
        m_searchEdit->text(),
        effectiveRules(active),
        m_queue,
        m_queueIndex,
        targetUpcoming - upcoming);

    if (picked.isEmpty()) return;
    for (const Track& t : picked) {
        m_queue.append(t);
    }

    refreshQueueWidget();

    if (autoStartIfEmpty && m_queueIndex < 0 && !m_queue.isEmpty()) {
        playTrackAtIndex(0);
    }
}

void MainWindow::openAutoDjSettings() {
    Collection active;
    for (const auto& c : m_collections) {
        if (c.id == m_activeCollectionId) {
            active = c;
            break;
        }
    }

    AutoDjConfig initialCfg = m_autoDjConfig;
    if (initialCfg.customRules.conditions.isEmpty() &&
        initialCfg.sourceMode == AutoDjConfig::SourceMode::ActiveCollection) {
        initialCfg.sourceMode = AutoDjConfig::SourceMode::CustomRules;
    }

    AutoDjDialog dlg(initialCfg, &m_db, m_collections, m_activeCollectionId,
                     m_searchEdit->text(), effectiveRules(active), m_queue, m_queueIndex, this);
    if (dlg.exec() != QDialog::Accepted) return;

    m_autoDjConfig = dlg.resultConfig();
    m_autoDjConfig.save();

    if (dlg.startRequested() || m_autoDj) {
        // Refresh upcoming queue tracks using the updated rules
        if (m_queueIndex >= 0 && m_queueIndex < m_queue.size()) {
            m_queue.resize(m_queueIndex + 1);
        } else {
            m_queue.clear();
            m_queueIndex = -1;
        }
        if (!m_autoDj) {
            m_autoDjBtn->setChecked(true); // triggers fillAutoDjQueue(true)
        } else {
            fillAutoDjQueue(true);
            refreshQueueWidget();
        }
    }
}

void MainWindow::playNext() {
    if (m_queue.isEmpty()) {
        if (m_autoDj) {
            fillAutoDjQueue(true);
        }
        return;
    }
    if (m_shuffle && m_queue.size() > 1) {
        const int next = QRandomGenerator::global()->bounded(m_queue.size());
        playTrackAtIndex(next);
        return;
    }
    if (m_queueIndex + 1 < m_queue.size()) {
        playTrackAtIndex(m_queueIndex + 1);
    } else if (m_autoDj) {
        fillAutoDjQueue(false);
        if (m_queueIndex + 1 < m_queue.size()) {
            playTrackAtIndex(m_queueIndex + 1);
        }
    } else if ((m_continueNextAlbum || m_shuffleAlbums) && playNextAlbumInCollection()) {
        return;
    } else if (m_repeat) {
        playTrackAtIndex(0);
    } else {
        activeStop();
    }
}

bool MainWindow::playNextAlbumInCollection() {
    if (m_queue.isEmpty() || m_queueIndex < 0 || m_queueIndex >= m_queue.size()) return false;

    Collection active;
    bool foundCol = false;
    for (const auto& c : m_collections) {
        if (c.id == m_activeCollectionId) {
            active = c;
            foundCol = true;
            break;
        }
    }
    if (!foundCol && !m_collections.isEmpty()) {
        active = m_collections.first();
    }

    const auto sort = static_cast<SortOrder>(m_sortCombo->currentData().toInt());
    const RuleGroup rules = effectiveRules(active);
    const QString search = m_searchEdit ? m_searchEdit->text() : QString();
    const bool groupByFolder = m_groupByFolderBtn && m_groupByFolderBtn->isChecked();
    const QVector<Album> albums = groupByFolder
                                      ? m_db.queryFoldersAsAlbums(rules, search, sort)
                                      : m_db.queryAlbums(rules, search, sort);
    if (albums.isEmpty()) return false;

    const Track& cur = m_queue[m_queueIndex];
    int curIdx = -1;
    if (groupByFolder) {
        const QString curFolder = QFileInfo(cur.path).absolutePath();
        for (int i = 0; i < albums.size(); ++i) {
            if (albums[i].folderPath == curFolder) {
                curIdx = i;
                break;
            }
        }
    } else {
        const QString curAlbum = cur.album.isEmpty() ? QString("Unknown Album") : cur.album;
        const QString curAlbumArtist = (cur.isCompilation || cur.albumArtist.compare("Various Artists", Qt::CaseInsensitive) == 0)
                                           ? QString("Various Artists")
                                           : (!cur.albumArtist.isEmpty() ? cur.albumArtist : cur.artist);

        for (int i = 0; i < albums.size(); ++i) {
            if (albums[i].album.compare(curAlbum, Qt::CaseInsensitive) == 0 &&
                albums[i].albumArtist.compare(curAlbumArtist, Qt::CaseInsensitive) == 0) {
                curIdx = i;
                break;
            }
        }
        if (curIdx < 0) {
            for (int i = 0; i < albums.size(); ++i) {
                if (albums[i].album.compare(curAlbum, Qt::CaseInsensitive) == 0) {
                    curIdx = i;
                    break;
                }
            }
        }
    }
    if (curIdx < 0 && !m_shuffleAlbums) return false;

    int nextIdx = 0;
    if (m_shuffleAlbums && albums.size() > 1) {
        do {
            nextIdx = QRandomGenerator::global()->bounded(albums.size());
        } while (nextIdx == curIdx);
    } else {
        nextIdx = curIdx + 1;
        if (nextIdx >= albums.size()) {
            if (!m_repeat) return false;
            nextIdx = 0;
        }
    }

    const Album& nextAlb = albums[nextIdx];
    QVector<Track> nextTracks = queryTracksForAlbum(active, nextAlb);
    if (nextTracks.isEmpty()) return false;

    if (nextAlb.folderPath.isEmpty()) {
        std::sort(nextTracks.begin(), nextTracks.end(), [](const Track& x, const Track& y) {
            if (x.discNumber != y.discNumber) return x.discNumber < y.discNumber;
            if (x.trackNumber != y.trackNumber) return x.trackNumber < y.trackNumber;
            return x.title.compare(y.title, Qt::CaseInsensitive) < 0;
        });
    }

    playQueue(nextTracks, 0);
    return true;
}

void MainWindow::playPrev() {
    if (m_queue.isEmpty()) return;
    if (m_queueIndex > 0) {
        playTrackAtIndex(m_queueIndex - 1);
    } else if (m_repeat) {
        playTrackAtIndex(m_queue.size() - 1);
    }
}

void MainWindow::updateNowPlayingPanel(const Track& t) {
    const QPixmap npArt = m_artCache->getFullArtwork(t.artHash, 260);
    m_npArtLabel->setPixmap(npArt);
    applyAdaptivePanelTint(m_rightPane, "rightPane", npArt, QString());
    if (m_npLogoLabel) {
        const QString logoArtist = (!t.albumArtist.trimmed().isEmpty() &&
                                    t.albumArtist.compare("Various Artists", Qt::CaseInsensitive) != 0)
                                       ? t.albumArtist
                                       : t.artist;
        const QPixmap logo = TheaterWindow::prepareLogoForDarkBg(TheaterWindow::findArtistLogo(logoArtist, t.path));
        if (!logo.isNull()) {
            m_npLogoLabel->setPixmap(logo.scaled(220, 34, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            m_npLogoLabel->setVisible(true);
        } else {
            m_npLogoLabel->clear();
            m_npLogoLabel->setVisible(false);
        }
    }
    m_npTitleLabel->setText(t.title);
    {
        const QString targetArtist = (!t.albumArtist.trimmed().isEmpty() &&
                                      t.albumArtist.compare("Various Artists", Qt::CaseInsensitive) != 0)
                                         ? t.albumArtist.split(';', Qt::SkipEmptyParts).value(0).trimmed()
                                         : t.artist.split(';', Qt::SkipEmptyParts).value(0).trimmed();
        m_npArtistLabel->setText(QString("<a href=\"%1\" style=\"color:#f5a623; text-decoration:none;\">%2</a>")
                                     .arg(targetArtist.toHtmlEscaped(), t.artist.toHtmlEscaped()));
    }
    const QString discSub = !t.discSubtitle.trimmed().isEmpty()
                                ? t.discSubtitle.trimmed()
                                : readDiscSubtitleFromFile(t.path);
    QString npAlbText = t.year > 0 ? QString("%1 (%2)").arg(t.album).arg(t.year) : t.album;
    if (!discSub.isEmpty()) {
        npAlbText += QString("\nDisc %1 — %2").arg(qMax(1, t.discNumber)).arg(discSub);
    }
    m_npAlbumLabel->setText(npAlbText);
    m_npFormatLabel->setText(QString("%1  •  %2 kbps").arg(t.format).arg(t.bitrate));
    m_npRating->setRating(t.rating);
    if (m_npLoveBtn) {
        m_npLoveBtn->blockSignals(true);
        m_npLoveBtn->setChecked(t.isLoved);
        m_npLoveBtn->setText(t.isLoved ? "❤️" : "♡");
        m_npLoveBtn->blockSignals(false);
    }
    if (m_transportTrackLabel) {
        m_transportTrackLabel->setText(QString("%1 — %2").arg(t.artist, t.title));
        m_transportTrackLabel->setToolTip(QString("%1 — %2 (%3)").arg(t.artist, t.title, t.album));
    }
    if (m_transportRating) m_transportRating->setRating(t.rating);
    m_currentTrackBookletFiles = findAlbumExtraFiles(t.path);
    m_lyricsOffsetMs = 0;
    if (m_theater) m_theater->setLyricsOffsetMs(0);
    if (m_nowPlayingPage) {
        Track npTrack = t;
        if (npTrack.discSubtitle.isEmpty() && !discSub.isEmpty()) npTrack.discSubtitle = discSub;
        m_nowPlayingPage->updateNowPlaying(npTrack);
        m_nowPlayingPage->setBookletAvailable(!m_currentTrackBookletFiles.isEmpty(), m_currentTrackBookletFiles.size());
        m_nowPlayingPage->resetLyricsOffset();
    }
    if (m_waveform) {
        m_waveform->setTrack(t.path, t.durationMs / 1000.0);
        refreshWaveformBookmarks();
    }
    if (m_spectrum) m_spectrum->setTrack(t.path);
    if (m_audio) {
        bool isSequentialAlbum = false;
        if (!m_shuffle && m_queue.size() >= 2 && m_queueIndex >= 0 && m_queueIndex < m_queue.size()) {
            const QString curAlb = t.album;
            const bool samePrev = (m_queueIndex > 0 && m_queue[m_queueIndex - 1].album.compare(curAlb, Qt::CaseInsensitive) == 0);
            const bool sameNext = (m_queueIndex + 1 < m_queue.size() && m_queue[m_queueIndex + 1].album.compare(curAlb, Qt::CaseInsensitive) == 0);
            isSequentialAlbum = !curAlb.isEmpty() && (samePrev || sameNext);
        }
        m_audio->applySmartReplayGainContext(isSequentialAlbum);
    }
    if (m_detailsLabel) {
        const qint64 bytes = QFileInfo(t.path).size();
        const double mb = bytes / (1024.0 * 1024.0);
        const QString discRow = discSub.isEmpty()
                                    ? QString()
                                    : QString("<b>Disc Subtitle:</b> Disc %1 — %2<br>")
                                          .arg(qMax(1, t.discNumber))
                                          .arg(discSub.toHtmlEscaped());

        // Dynamic Virtual Tags (MusicBee-style computed metadata)
        const QString fmtUp = t.format.trimmed().toUpper();
        const bool isLossless = (fmtUp == "FLAC" || fmtUp == "WAV" || fmtUp == "ALAC" ||
                                 fmtUp == "WV" || fmtUp == "APE" || fmtUp == "AIFF" || fmtUp == "DSF");
        QString qualityTier;
        if (isLossless && t.sampleRate > 48000) qualityTier = QString("Hi-Res Lossless (%1 kHz)").arg(t.sampleRate / 1000.0, 0, 'f', 1);
        else if (isLossless) qualityTier = "CD Lossless";
        else if (t.bitrate >= 256) qualityTier = "High-Bitrate Lossy";
        else if (t.bitrate > 0) qualityTier = "Standard Lossy";
        else qualityTier = "Unknown";

        const QString decadeStr = (t.year >= 1900 && t.year <= 2099)
            ? QString("%1s").arg((t.year / 10) * 10)
            : QString("-");
        const int curYear = QDate::currentDate().year();
        const QString ageStr = (t.year >= 1900 && t.year <= curYear)
            ? QString("%1 yrs").arg(curYear - t.year)
            : QString("-");
        const int64_t secs = t.durationMs / 1000;
        const QString lenTier = secs < 120 ? "Short (<2m)"
                              : (secs < 360 ? "Standard (2–6m)"
                              : (secs < 600 ? "Extended (6–10m)" : "Epic (10m+)"));
        const QString playStatus = (t.isLoved || t.rating >= 8) ? "Favorite"
                                 : (t.playCount > 0 ? "Played" : "Unplayed");

        const QString virtualBlock = QString(
            "<hr><b>Virtual Tags:</b><br>"
            "<b>Quality Tier:</b> %1<br>"
            "<b>Decade / Age:</b> %2  (%3)<br>"
            "<b>Length Tier:</b> %4<br>"
            "<b>Status:</b> %5")
            .arg(qualityTier, decadeStr, ageStr, lenTier, playStatus);

        m_detailsLabel->setText(QString(
            "<b>Title:</b> %1<br>"
            "<b>Artist:</b> %2<br>"
            "<b>Album:</b> %3<br>"
            "%14"
            "<b>Album Artist:</b> %4<br>"
            "<b>Genre:</b> %5<br>"
            "<b>Year:</b> %6<br>"
            "<b>Album Type:</b> %7<br>"
            "<b>Format:</b> %8 (%9 kbps)<br>"
            "<b>Duration:</b> %10<br>"
            "<b>File Size:</b> %11 MB<br>"
            "<b>Plays:</b> %12<br>"
            "<b>Path:</b> %13"
            "%15")
            .arg(t.title.toHtmlEscaped(),
                 t.artist.toHtmlEscaped(),
                 t.album.toHtmlEscaped(),
                 t.albumArtist.toHtmlEscaped(),
                 t.genre.toHtmlEscaped(),
                 t.year > 0 ? QString::number(t.year) : "-",
                 t.albumType.isEmpty() ? QString("-") : t.albumType.toHtmlEscaped(),
                 t.format.toHtmlEscaped())
            .arg(t.bitrate)
            .arg(formatMs(t.durationMs))
            .arg(mb, 0, 'f', 2)
            .arg(t.playCount)
            .arg(t.path.toHtmlEscaped())
            .arg(discRow)
            .arg(virtualBlock));
    }

    reloadCurrentLyrics();
    if (m_currentLyrics.lines.isEmpty() && m_autoLyricsBtn && m_autoLyricsBtn->isChecked() && m_lyricsFetcher) {
        if (m_lyricsStatusLabel) m_lyricsStatusLabel->setText("Auto-fetching...");
        m_lyricsFetcher->fetchForTrack(t);
    }
    const QString bioArtist = !t.artist.isEmpty() ? t.artist : t.albumArtist;
    if (m_bioFetcher && bioArtist.compare(m_lastBioArtist, Qt::CaseInsensitive) != 0) {
        m_lastBioArtist = bioArtist;
        m_currentFanart = QPixmap();
        if (m_artistImageCache) {
            const QPixmap cachedArt = m_artistImageCache->getArtistImage(bioArtist, t.path);
            if (!cachedArt.isNull()) {
                const QPixmap portrait = ArtistImageCache::makeCircularPixmap(cachedArt, 168);
                if (m_bioPhotoLabel) {
                    m_bioPhotoLabel->setPixmap(portrait);
                    m_bioPhotoLabel->setVisible(true);
                }
                m_currentFanart = cachedArt;
                if (m_theater) m_theater->setFanartBackdrop(m_currentFanart);
            } else {
                if (m_bioPhotoLabel) m_bioPhotoLabel->setVisible(false);
                m_artistImageCache->requestArtistImage(bioArtist, t.path);
            }
        }
        if (m_bioTextLabel) m_bioTextLabel->setText(QString("Loading biography for %1...").arg(bioArtist));
        m_bioFetcher->fetchArtist(bioArtist);
    } else if (!m_currentFanart.isNull() && m_theater) {
        m_theater->setFanartBackdrop(m_currentFanart);
    }
    m_embeddedArts = extractAllEmbeddedArtworks(t.path);
    m_embeddedArtIdx = 0;
    if (m_artRotateTimer) {
        if (m_rotateEmbeddedArt && m_embeddedArts.size() >= 2) {
            m_artRotateTimer->start();
            if (m_npArtLabel) {
                m_npArtLabel->setToolTip(QString("Embedded Artwork (1 / %1): %2")
                                             .arg(m_embeddedArts.size())
                                             .arg(m_embeddedArts.first().typeName));
            }
        } else {
            m_artRotateTimer->stop();
        }
    }
    if (m_miniPlayer) m_miniPlayer->setTrack(t);
    if (m_compactPlayer) m_compactPlayer->setTrack(t);
}

void MainWindow::updateSidebarLyrics(int64_t posMs) {
    if (!m_currentLyrics.isSynced || m_currentLyrics.lines.isEmpty()) return;

    const int64_t adjMs = posMs + m_lyricsOffsetMs;
    int active = -1;
    for (int i = 0; i < m_currentLyrics.lines.size(); ++i) {
        if (m_currentLyrics.lines[i].timeMs <= adjMs) active = i;
        else break;
    }
    if (m_nowPlayingPage) m_nowPlayingPage->setActiveLyricLine(active);
    if (active == m_sidebarActiveLyric) return;

    if (m_sidebarActiveLyric >= 0 && m_sidebarActiveLyric < m_sidebarLyricsList->count()) {
        auto* prev = m_sidebarLyricsList->item(m_sidebarActiveLyric);
        prev->setForeground(QColor("#8c92a4"));
        QFont f = prev->font();
        f.setBold(false);
        prev->setFont(f);
    }
    m_sidebarActiveLyric = active;
    if (m_sidebarActiveLyric >= 0 && m_sidebarActiveLyric < m_sidebarLyricsList->count()) {
        auto* cur = m_sidebarLyricsList->item(m_sidebarActiveLyric);
        cur->setForeground(QColor("#f5a623"));
        QFont f = cur->font();
        f.setBold(true);
        cur->setFont(f);
        m_sidebarLyricsList->scrollToItem(cur, QAbstractItemView::PositionAtCenter);
    }
}

void MainWindow::enterTheaterMode() {
    if (!m_theater) {
        m_theater = new TheaterWindow(m_artCache, nullptr);
        m_theater->setWindowIcon(createHoneycombIcon());
        connect(m_theater, &TheaterWindow::playPauseRequested, this, &MainWindow::activeTogglePause);
        connect(m_theater, &TheaterWindow::nextRequested, this, &MainWindow::playNext);
        connect(m_theater, &TheaterWindow::prevRequested, this, &MainWindow::playPrev);
        connect(m_theater, &TheaterWindow::seekRequested, this, &MainWindow::activeSeekSeconds);
        connect(m_theater, &TheaterWindow::exitRequested, this, &MainWindow::exitTheaterMode);
    }
    if (m_queueIndex >= 0 && m_queueIndex < m_queue.size()) {
        m_theater->setTrack(m_queue[m_queueIndex], m_currentLyrics);
        if (!m_currentFanart.isNull()) m_theater->setFanartBackdrop(m_currentFanart);
    }
    m_theater->setPlaybackState(activePlaybackState());
    m_theater->showFullScreen();
    m_theater->raise();
    m_theater->activateWindow();
}

void MainWindow::exitTheaterMode() {
    m_autoTheaterDismissedForTrack = true;
    if (m_autoTheaterTimer) m_autoTheaterTimer->stop();
    if (m_theater) m_theater->hide();
    showNormal();
    raise();
    activateWindow();
}

void MainWindow::enterMiniPlayer() {
    if (!m_miniPlayer) {
        m_miniPlayer = new MiniPlayerWindow(m_artCache, nullptr);
        m_miniPlayer->setWindowIcon(createHoneycombIcon());
        connect(m_miniPlayer, &MiniPlayerWindow::playPauseRequested, this, &MainWindow::activeTogglePause);
        connect(m_miniPlayer, &MiniPlayerWindow::nextRequested, this, &MainWindow::playNext);
        connect(m_miniPlayer, &MiniPlayerWindow::prevRequested, this, &MainWindow::playPrev);
        connect(m_miniPlayer, &MiniPlayerWindow::expandRequested, this, &MainWindow::exitMiniPlayer);
    }
    if (m_queueIndex >= 0 && m_queueIndex < m_queue.size()) {
        m_miniPlayer->setTrack(m_queue[m_queueIndex]);
    }
    m_miniPlayer->setPlaybackState(activePlaybackState());
    hide();
    m_miniPlayer->show();
    m_miniPlayer->raise();
}

void MainWindow::exitMiniPlayer() {
    if (m_miniPlayer) m_miniPlayer->hide();
    showNormal();
    raise();
    activateWindow();
}

void MainWindow::refreshQueueWidget() {
    m_queueList->clear();
    const bool showArt = m_queueStyle.showArtwork;
    const int artPx = qBound(24, m_queueStyle.artworkSizePx, 56);
    m_queueList->setIconSize(showArt ? QSize(artPx, artPx) : QSize(0, 0));

    QHash<QString, QIcon> iconCache;
    qint64 queuedMs = 0;
    for (int i = 0; i < m_queue.size(); ++i) {
        const Track& t = m_queue[i];
        queuedMs += t.durationMs;

        const QString l1 = QueueDisplayConfig::formatTemplate(m_queueStyle.line1Template, t, i);
        const QString l2 = QueueDisplayConfig::formatTemplate(m_queueStyle.line2Template, t, i);
        const QString l3 = QueueDisplayConfig::formatTemplate(m_queueStyle.line3Template, t, i);
        const QString rightTxt = QueueDisplayConfig::formatTemplate(m_queueStyle.rightTemplate, t, i);

        // DisplayRole holds combined searchable text for live queue filtering
        const QString searchBlob = QString("%1 %2 %3 %4 %5").arg(l1, l2, l3, t.title, t.artist);
        auto* item = new QListWidgetItem(searchBlob);
        item->setData(QueueLine1Role, l1);
        item->setData(QueueLine2Role, l2);
        item->setData(QueueLine3Role, l3);
        item->setData(QueueRightRole, rightTxt);
        item->setData(QueueIsPlayingRole, i == m_queueIndex);

        QString tip = QString("%1 — %2\n%3").arg(t.artist, t.title, t.album);
        if (t.year > 0) tip += QString(" (%1)").arg(t.year);
        if (!t.discSubtitle.trimmed().isEmpty()) {
            tip += QString("\nDisc %1 — %2").arg(qMax(1, t.discNumber)).arg(t.discSubtitle.trimmed());
        }
        if (!t.format.isEmpty()) {
            tip += QString("\n%1%2").arg(t.format, t.bitrate > 0 ? QString(" • %1 kbps").arg(t.bitrate) : QString());
        }
        item->setToolTip(tip);

        if (showArt && m_artCache && !t.artHash.isEmpty()) {
            auto it = iconCache.find(t.artHash);
            if (it == iconCache.end()) {
                QPixmap px = m_artCache->getFullArtwork(t.artHash, artPx);
                it = iconCache.insert(t.artHash, px.isNull() ? QIcon() : QIcon(px));
            }
            if (!it.value().isNull()) {
                item->setIcon(it.value());
            }
        }
        m_queueList->addItem(item);
    }
    m_queueList->doItemsLayout();
    if (m_queueFilterEdit && !m_queueFilterEdit->text().trimmed().isEmpty()) {
        const QString needle = m_queueFilterEdit->text().trimmed();
        for (int i = 0; i < m_queueList->count(); ++i) {
            if (auto* it = m_queueList->item(i)) {
                it->setHidden(!it->text().contains(needle, Qt::CaseInsensitive));
            }
        }
    }
    if (m_queueIndex >= 0 && m_queueIndex < m_queueList->count()) {
        m_queueList->scrollToItem(m_queueList->item(m_queueIndex));
    }
    if (m_nowPlayingPage) m_nowPlayingPage->updateQueue(m_queue, m_queueIndex);
    if (m_statusRightLabel) {
        const qint64 totalSec = queuedMs / 1000;
        const qint64 hrs = totalSec / 3600;
        const qint64 mins = (totalSec % 3600) / 60;
        const qint64 secs = totalSec % 60;
        const QString durText = (hrs > 0)
            ? QString("%1:%2:%3").arg(hrs).arg(mins, 2, 10, QChar('0')).arg(secs, 2, 10, QChar('0'))
            : QString("%1:%2").arg(mins).arg(secs, 2, 10, QChar('0'));
        m_statusRightLabel->setText(QString("queued: %1 (%2 tracks)").arg(durText).arg(m_queue.size()));
    }
}

void MainWindow::onAddMusicFolder() {
    const QString dir = QFileDialog::getExistingDirectory(
        this, "Select Music Folder",
        QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
    if (dir.isEmpty()) return;

    m_db.addLibraryFolder(dir);
    m_scanner->startScan(m_db.libraryFolders());
}

void MainWindow::onNewCollection() {
    onNewCollectionInFolder(QString());
}

void MainWindow::onNewCollectionInFolder(const QString& folderName) {
    Collection blank;
    blank.folder = folderName;
    RuleBuilderDialog dlg(blank, &m_db, this, collectionFolders());
    if (dlg.exec() == QDialog::Accepted) {
        Collection created = dlg.resultCollection();
        if (!created.iconPath.isEmpty()) {
            created.iconPath = cacheCollectionThumbnail(created.id, created.iconPath);
        }
        if (!created.folder.isEmpty()) {
            QStringList fl = collectionFolders();
            if (!fl.contains(created.folder, Qt::CaseInsensitive)) {
                fl.append(created.folder);
                saveCollectionFolders(fl);
            }
        }
        m_db.saveCollection(created);
        loadCollectionsSidebar();
        activateCollection(created.id);
    }
}

void MainWindow::onNewCollectionFolder() {
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, "New Collection Folder",
        "Folder name (e.g. Decades, Soundtracks, Moods):",
        QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || name.isEmpty()) return;

    QStringList folders = collectionFolders();
    if (!folders.contains(name, Qt::CaseInsensitive)) {
        folders.append(name);
        saveCollectionFolders(folders);
    }
    loadCollectionsSidebar();
}

void MainWindow::moveCollectionToFolder(const QString& colId, const QString& folderName) {
    for (Collection c : m_collections) {
        if (c.id == colId && !c.isSystem) {
            c.folder = folderName.trimmed();
            if (!c.folder.isEmpty()) {
                QStringList folders = collectionFolders();
                if (!folders.contains(c.folder, Qt::CaseInsensitive)) {
                    folders.append(c.folder);
                    saveCollectionFolders(folders);
                }
                // Auto-expand destination folder so user sees it land cleanly
                QSettings s("Honeycomb", "Honeycomb");
                QStringList collapsed = s.value("collections/collapsedFolders").toStringList();
                collapsed.removeAll(c.folder);
                s.setValue("collections/collapsedFolders", collapsed);
            }
            m_db.saveCollection(c);
            loadCollectionsSidebar();
            updateStatusSelection(c.folder.isEmpty()
                                      ? QString("Moved \"%1\" to top-level Collections").arg(c.name)
                                      : QString("Moved \"%1\" into folder \"%2\"").arg(c.name, c.folder));
            break;
        }
    }
}

void MainWindow::setCollectionThumbnail(const QString& colId) {
    const QString file = QFileDialog::getOpenFileName(
        this, "Choose Collection Thumbnail", QString(),
        "Images (*.png *.jpg *.jpeg *.webp *.bmp *.svg)");
    if (file.isEmpty()) return;

    for (Collection c : m_collections) {
        if (c.id == colId && !c.isSystem) {
            const QString cached = cacheCollectionThumbnail(c.id, file);
            if (cached.isEmpty()) {
                QMessageBox::warning(this, "Invalid Image", "Could not load the selected image file.");
                return;
            }
            c.iconPath = cached;
            m_db.saveCollection(c);
            loadCollectionsSidebar();
            break;
        }
    }
}

void MainWindow::clearCollectionThumbnail(const QString& colId) {
    for (Collection c : m_collections) {
        if (c.id == colId && !c.isSystem) {
            c.iconPath.clear();
            m_db.saveCollection(c);
            loadCollectionsSidebar();
            break;
        }
    }
}

QStringList MainWindow::collectionFolders() const {
    QSettings s("Honeycomb", "Honeycomb");
    QStringList folders = s.value("collections/folders").toStringList();
    for (const auto& c : m_collections) {
        if (!c.isSystem && !c.isSmartPlaylist && !c.folder.trimmed().isEmpty()) {
            if (!folders.contains(c.folder.trimmed(), Qt::CaseInsensitive)) {
                folders.append(c.folder.trimmed());
            }
        }
    }
    folders.removeAll(QString());
    std::sort(folders.begin(), folders.end(), [](const QString& a, const QString& b) {
        return a.compare(b, Qt::CaseInsensitive) < 0;
    });
    return folders;
}

void MainWindow::saveCollectionFolders(const QStringList& folders) {
    QSettings s("Honeycomb", "Honeycomb");
    s.setValue("collections/folders", folders);
}

bool MainWindow::isCollectionFolderCollapsed(const QString& folder) const {
    QSettings s("Honeycomb", "Honeycomb");
    return s.value("collections/collapsedFolders").toStringList().contains(folder, Qt::CaseInsensitive);
}

void MainWindow::toggleCollectionFolderCollapsed(const QString& folder) {
    QSettings s("Honeycomb", "Honeycomb");
    QStringList list = s.value("collections/collapsedFolders").toStringList();
    if (list.contains(folder, Qt::CaseInsensitive)) {
        for (int i = list.size() - 1; i >= 0; --i) {
            if (list[i].compare(folder, Qt::CaseInsensitive) == 0) list.removeAt(i);
        }
    } else {
        list.append(folder);
    }
    s.setValue("collections/collapsedFolders", list);
}

QIcon MainWindow::buildCollectionThumbnailIcon(const QString& iconPath) const {
    if (iconPath.isEmpty() || !QFileInfo::exists(iconPath)) return QIcon();
    QPixmap src(iconPath);
    if (src.isNull()) return QIcon();

    constexpr int sz = 24;
    QPixmap scaled = src.scaled(sz, sz, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    QPixmap rounded(sz, sz);
    rounded.fill(Qt::transparent);
    QPainter p(&rounded);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath path;
    path.addRoundedRect(QRectF(0, 0, sz, sz), 5.0, 5.0);
    p.setClipPath(path);
    const int ox = (scaled.width() - sz) / 2;
    const int oy = (scaled.height() - sz) / 2;
    p.drawPixmap(0, 0, scaled, ox, oy, sz, sz);
    p.end();
    return QIcon(rounded);
}

QString MainWindow::cacheCollectionThumbnail(const QString& colId, const QString& srcImagePath) {
    if (srcImagePath.isEmpty()) return QString();
    const QString dest = QDir(m_artCacheDir).filePath("col_" + colId + ".png");
    if (QFileInfo(srcImagePath).absoluteFilePath() == QFileInfo(dest).absoluteFilePath()) {
        return dest;
    }
    QImage img(srcImagePath);
    if (img.isNull()) return QString();
    QImage scaled = img.scaled(64, 64, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    const int ox = (scaled.width() - 64) / 2;
    const int oy = (scaled.height() - 64) / 2;
    QImage cropped = scaled.copy(ox, oy, 64, 64);
    QDir().mkpath(m_artCacheDir);
    if (cropped.save(dest, "PNG")) {
        return dest;
    }
    return srcImagePath;
}

void MainWindow::onNewPlaylist(const QStringList& initialPaths) {
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, "New Playlist", "Playlist name:", QLineEdit::Normal, QString(), &ok);
    if (!ok || name.trimmed().isEmpty()) return;

    const QString id = "pl_" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (m_db.createPlaylist(id, name.trimmed())) {
        if (!initialPaths.isEmpty()) {
            m_db.addTracksToPlaylist(id, initialPaths);
        }
        loadCollectionsSidebar();
        activatePlaylist(id);
    }
}

void MainWindow::onImportM3U() {
    const QString file = QFileDialog::getOpenFileName(
        this, "Import Playlist (M3U / M3U8 / PLS / XSPF)", QString(),
        "All Playlists (*.m3u *.m3u8 *.pls *.xspf);;M3U / M3U8 (*.m3u *.m3u8);;PLS (*.pls);;XSPF (*.xspf)");
    if (file.isEmpty()) return;

    QFile f(file);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Import Playlist", "Could not open playlist file.");
        return;
    }

    const QDir baseDir = QFileInfo(file).dir();
    const QString ext = QFileInfo(file).suffix().toLower();
    QStringList paths;

    auto resolveAndAdd = [&](QString entry) {
        entry = entry.trimmed();
        if (entry.isEmpty()) return;
        if (entry.startsWith("file://", Qt::CaseInsensitive)) {
            entry = QUrl(entry).toLocalFile();
        }
        QFileInfo fi(entry);
        if (fi.isRelative()) {
            fi = QFileInfo(baseDir.filePath(entry));
        }
        if (fi.exists()) {
            paths.append(fi.absoluteFilePath());
        }
    };

    if (ext == "pls") {
        QTextStream in(&f);
        while (!in.atEnd()) {
            const QString line = in.readLine().trimmed();
            if (line.startsWith("File", Qt::CaseInsensitive)) {
                const int eq = line.indexOf('=');
                if (eq > 4) {
                    resolveAndAdd(line.mid(eq + 1));
                }
            }
        }
    } else if (ext == "xspf") {
        QXmlStreamReader xml(&f);
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement() && xml.name().compare(QStringLiteral("location"), Qt::CaseInsensitive) == 0) {
                resolveAndAdd(xml.readElementText());
            }
        }
    } else {
        QTextStream in(&f);
        while (!in.atEnd()) {
            const QString line = in.readLine().trimmed();
            if (line.isEmpty() || line.startsWith('#')) continue;
            resolveAndAdd(line);
        }
    }

    const QString defaultName = QFileInfo(file).completeBaseName();
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, "Import Playlist", "Playlist name:", QLineEdit::Normal, defaultName, &ok);
    if (!ok || name.trimmed().isEmpty()) return;

    const QString id = "pl_" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (m_db.createPlaylist(id, name.trimmed())) {
        m_db.addTracksToPlaylist(id, paths);
        loadCollectionsSidebar();
        activatePlaylist(id);
    }
}

void MainWindow::onExportM3U(const QString& playlistId) {
    QString plName = "playlist";
    for (const auto& pl : m_playlists) {
        if (pl.id == playlistId) { plName = pl.name; break; }
    }

    const QString dest = QFileDialog::getSaveFileName(
        this, "Export Playlist", plName + ".m3u8",
        "M3U8 Playlist (*.m3u8);;M3U Playlist (*.m3u);;PLS Playlist (*.pls);;XSPF Playlist (*.xspf)");
    if (dest.isEmpty()) return;

    QFile f(dest);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Export Playlist", "Could not write playlist file.");
        return;
    }

    const auto tracks = m_db.queryPlaylistTracks(playlistId);
    const QString ext = QFileInfo(dest).suffix().toLower();

    if (ext == "pls") {
        QTextStream out(&f);
        out << "[playlist]\n";
        for (int i = 0; i < tracks.size(); ++i) {
            const Track& t = tracks[i];
            const int n = i + 1;
            out << "File" << n << "=" << t.path << "\n";
            out << "Title" << n << "=" << t.artist << " - " << t.title << "\n";
            out << "Length" << n << "=" << static_cast<int>(t.durationMs / 1000) << "\n";
        }
        out << "NumberOfEntries=" << tracks.size() << "\n";
        out << "Version=2\n";
    } else if (ext == "xspf") {
        QXmlStreamWriter xml(&f);
        xml.setAutoFormatting(true);
        xml.writeStartDocument();
        xml.writeStartElement("playlist");
        xml.writeAttribute("version", "1");
        xml.writeAttribute("xmlns", "http://xspf.org/ns/0/");
        xml.writeTextElement("title", plName);
        xml.writeStartElement("trackList");
        for (const Track& t : tracks) {
            xml.writeStartElement("track");
            xml.writeTextElement("location", QUrl::fromLocalFile(t.path).toString());
            if (!t.title.isEmpty()) xml.writeTextElement("title", t.title);
            if (!t.artist.isEmpty()) xml.writeTextElement("creator", t.artist);
            if (!t.album.isEmpty()) xml.writeTextElement("album", t.album);
            if (t.durationMs > 0) xml.writeTextElement("duration", QString::number(t.durationMs));
            xml.writeEndElement();
        }
        xml.writeEndElement();
        xml.writeEndElement();
        xml.writeEndDocument();
    } else {
        QTextStream out(&f);
        out << "#EXTM3U\n";
        for (const Track& t : tracks) {
            const int secs = static_cast<int>(t.durationMs / 1000);
            out << "#EXTINF:" << secs << "," << t.artist << " - " << t.title << "\n";
            out << t.path << "\n";
        }
    }
}

void MainWindow::onExportPlaylistWithFiles(const QString& playlistId) {
    QString plName = "playlist";
    for (const auto& pl : m_playlists) {
        if (pl.id == playlistId) { plName = pl.name; break; }
    }
    const auto tracks = m_db.queryPlaylistTracks(playlistId);
    if (tracks.isEmpty()) {
        QMessageBox::information(this, "Export Playlist + Files", "This playlist has no tracks to export.");
        return;
    }

    const QString destDir = QFileDialog::getExistingDirectory(this, "Select Export Folder (e.g. USB Drive)");
    if (destDir.isEmpty()) return;

    QDir dir(destDir);
    int copied = 0;
    int skipped = 0;
    QStringList relEntries;

    auto sanitize = [](QString s) {
        static const QString bad = "/\\:*?\"<>|";
        for (QChar c : bad) s.replace(c, '_');
        return s.trimmed();
    };

    for (int i = 0; i < tracks.size(); ++i) {
        const Track& t = tracks[i];
        if (t.path.startsWith("cue://") || !QFileInfo::exists(t.path)) {
            ++skipped;
            continue;
        }
        const QFileInfo srcFi(t.path);
        const QString base = QString("%1 - %2 - %3.%4")
                                 .arg(i + 1, 2, 10, QChar('0'))
                                 .arg(sanitize(t.artist.isEmpty() ? "Unknown" : t.artist))
                                 .arg(sanitize(t.title.isEmpty() ? srcFi.completeBaseName() : t.title))
                                 .arg(srcFi.suffix());
        const QString targetPath = dir.filePath(base);
        if (QFileInfo::exists(targetPath) || QFile::copy(t.path, targetPath)) {
            ++copied;
            relEntries.append(base);
        } else {
            ++skipped;
        }
    }

    const QString m3uPath = dir.filePath(sanitize(plName) + ".m3u8");
    QFile m3uFile(m3uPath);
    if (m3uFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream out(&m3uFile);
        out << "#EXTM3U\n";
        for (const QString& rel : relEntries) {
            out << rel << "\n";
        }
    }

    QMessageBox::information(this, "Export Complete",
                             QString("Exported %1 audio file(s) and portable playlist '%2' to:\n%3%4")
                                 .arg(copied)
                                 .arg(QFileInfo(m3uPath).fileName())
                                 .arg(destDir)
                                 .arg(skipped > 0 ? QString("\n(%1 track(s) skipped)").arg(skipped) : QString()));
}

void MainWindow::onEditCurrentCollection() {
    for (const auto& c : m_collections) {
        if (c.id == m_activeCollectionId && !c.isSystem) {
            RuleBuilderDialog dlg(c, &m_db, this, collectionFolders());
            if (dlg.exec() == QDialog::Accepted) {
                Collection updated = dlg.resultCollection();
                if (!updated.iconPath.isEmpty()) {
                    updated.iconPath = cacheCollectionThumbnail(updated.id, updated.iconPath);
                }
                if (!updated.folder.isEmpty()) {
                    QStringList fl = collectionFolders();
                    if (!fl.contains(updated.folder, Qt::CaseInsensitive)) {
                        fl.append(updated.folder);
                        saveCollectionFolders(fl);
                    }
                }
                m_db.saveCollection(updated);
                loadCollectionsSidebar();
                activateCollection(updated.id);
            }
            break;
        }
    }
}

void MainWindow::onDeleteCurrentCollection() {
    for (const auto& c : m_collections) {
        if (c.id == m_activeCollectionId && !c.isSystem) {
            m_db.deleteCollection(c.id);
            loadCollectionsSidebar();
            if (!m_collections.isEmpty()) activateCollection(m_collections.first().id);
            break;
        }
    }
}

QString MainWindow::artFileForHash(const QString& artHash) const {
    if (artHash.isEmpty() || m_artCacheDir.isEmpty()) return {};
    const QString jpg = m_artCacheDir + "/" + artHash + ".jpg";
    if (QFileInfo::exists(jpg)) return jpg;
    const QString png = m_artCacheDir + "/" + artHash + ".png";
    if (QFileInfo::exists(png)) return png;
    return {};
}

void MainWindow::rebuildCastMenu() {
    if (!m_castMenu) return;
    m_castMenu->clear();

    QAction* localAct = m_castMenu->addAction("This Computer (Local Audio)");
    localAct->setCheckable(true);
    localAct->setChecked(!m_castingActive);
    connect(localAct, &QAction::triggered, this, [this]() {
        if (m_castingActive) stopCasting(true);
    });

    m_castMenu->addSeparator();

    if (m_castDevices.isEmpty()) {
        QAction* emptyAct = m_castMenu->addAction(
            m_castDiscovery->isScanning() ? "Searching for speakers..." : "No Google Cast speakers found");
        emptyAct->setEnabled(false);
    } else {
        const QString activeId = m_castingActive ? m_cast->currentDevice().id : QString();
        for (const auto& dev : m_castDevices) {
            const QString label = dev.isGroup()
                                      ? QString("🔊 %1 (Group)").arg(dev.name)
                                      : QString("🔈 %1 (%2)").arg(dev.name, dev.model);
            QAction* act = m_castMenu->addAction(label);
            act->setCheckable(true);
            act->setChecked(m_castingActive && dev.id == activeId);
            connect(act, &QAction::triggered, this, [this, dev]() {
                startCastToDevice(dev);
            });
        }
    }

    m_castMenu->addSeparator();
    QAction* refreshAct = m_castMenu->addAction("Refresh Speakers");
    connect(refreshAct, &QAction::triggered, m_castDiscovery, &CastDiscovery::refresh);
}

void MainWindow::startCastToDevice(const CastDevice& dev) {
    const double resumePos = m_currentPosSec;
    const bool hadTrack = (m_queueIndex >= 0 && m_queueIndex < m_queue.size());

    m_audio->stop();
    m_castingActive = true;
    m_castBtn->setText(QString("Cast: %1… ▾").arg(dev.name));
    m_cast->setVolume(m_volumeSlider->value());
    m_cast->connectToDevice(dev);

    if (hadTrack) {
        const Track& t = m_queue[m_queueIndex];
        m_cast->playTrack(t, artFileForHash(t.artHash), resumePos);
    }
    rebuildCastMenu();
}

void MainWindow::stopCasting(bool resumeLocal) {
    const double resumePos = m_currentPosSec;
    const bool wasPlaying = (m_cast->state() == AudioEngine::State::Playing);

    m_castingActive = false;
    m_cast->disconnectFromDevice();
    m_castBtn->setText("Cast ▾");
    m_castBtn->setStyleSheet("");
    rebuildCastMenu();

    if (resumeLocal && wasPlaying && m_queueIndex >= 0 && m_queueIndex < m_queue.size()) {
        m_audio->playFile(m_queue[m_queueIndex].path);
        if (resumePos > 1.0) {
            QTimer::singleShot(350, this, [this, resumePos]() {
                if (!m_castingActive) m_audio->seekSeconds(resumePos);
            });
        }
    }
}

void MainWindow::activeTogglePause() {
    if (m_castingActive) m_cast->togglePause();
    else m_audio->togglePause();
}

void MainWindow::activeSetPaused(bool paused) {
    if (m_castingActive) m_cast->setPaused(paused);
    else m_audio->setPaused(paused);
}

void MainWindow::activeStop() {
    if (m_castingActive) m_cast->stop();
    else m_audio->stop();
}

void MainWindow::activeSeekSeconds(double pos) {
    if (m_castingActive) m_cast->seekSeconds(pos);
    else m_audio->seekSeconds(pos);
}

void MainWindow::activeSetVolume(int vol) {
    if (m_castingActive) m_cast->setVolume(vol);
    else m_audio->setVolume(vol);
}

AudioEngine::State MainWindow::activePlaybackState() const {
    return m_castingActive ? m_cast->state() : m_audio->state();
}

void MainWindow::updateStatusSelection(const QString& text) {
    if (m_statusLeftLabel) {
        m_statusLeftLabel->setText(text);
    }
}

void MainWindow::pushNavHistory() {
    if (m_navigating) return;
    NavState st;
    st.collectionId = m_activeCollectionId;
    st.playlistId = m_activePlaylistId;
    st.searchText = m_searchEdit ? m_searchEdit->text() : QString();
    st.viewMode = m_viewModeCombo ? m_viewModeCombo->currentIndex() : 0;
    st.sortOrder = m_sortCombo ? m_sortCombo->currentIndex() : 0;

    if (m_navIndex >= 0 && m_navIndex < m_navHistory.size()) {
        const NavState& cur = m_navHistory[m_navIndex];
        if (cur.collectionId == st.collectionId && cur.playlistId == st.playlistId &&
            cur.searchText == st.searchText) {
            return;
        }
        m_navHistory.resize(m_navIndex + 1);
    }
    m_navHistory.append(st);
    m_navIndex = m_navHistory.size() - 1;
    if (m_backBtn) m_backBtn->setEnabled(m_navIndex > 0);
    if (m_fwdBtn) m_fwdBtn->setEnabled(false);
}

void MainWindow::navigateBack() {
    if (m_navIndex <= 0) return;
    --m_navIndex;
    applyNavState(m_navHistory[m_navIndex]);
}

void MainWindow::navigateForward() {
    if (m_navIndex + 1 >= m_navHistory.size()) return;
    ++m_navIndex;
    applyNavState(m_navHistory[m_navIndex]);
}

void MainWindow::applyNavState(const NavState& st) {
    m_navigating = true;
    if (m_searchEdit) {
        m_searchEdit->blockSignals(true);
        m_searchEdit->setText(st.searchText);
        m_searchEdit->blockSignals(false);
    }
    if (!st.playlistId.isEmpty()) {
        activatePlaylist(st.playlistId);
    } else if (!st.collectionId.isEmpty()) {
        activateCollection(st.collectionId);
    }
    m_navigating = false;
    if (m_backBtn) m_backBtn->setEnabled(m_navIndex > 0);
    if (m_fwdBtn) m_fwdBtn->setEnabled(m_navIndex + 1 < m_navHistory.size());
}

void MainWindow::openAutoTagger(const QVector<Track>& tracks) {
    if (tracks.isEmpty()) return;
    AutoTagDialog dlg(tracks, &m_db, m_artCacheDir, this);
    if (dlg.exec() == QDialog::Accepted && dlg.hasChanges()) {
        refreshCurrentView(true);
    }
}

void MainWindow::applySleepTimerConfig(const SleepTimerConfig& cfg) {
    m_sleepTimer->stop();
    m_sleepFadeTimer->stop();
    m_sleepConfig = cfg;
    m_sleepAfterTrack = false;
    m_sleepTracksRemaining = 0;

    if (!cfg.enabled) {
        m_scanStatusLabel->setText(QString("%1 tracks in library").arg(m_db.trackCount()));
        return;
    }

    if (cfg.afterTracksMode) {
        m_sleepAfterTrack = true;
        m_sleepTracksRemaining = qMax(1, cfg.trackCount);
        m_scanStatusLabel->setText(QString("Sleep timer: after %1 track(s)").arg(m_sleepTracksRemaining));
    } else if (cfg.minutes > 0) {
        m_sleepTimer->start(cfg.minutes * 60 * 1000);
        m_scanStatusLabel->setText(QString("Sleep timer: %1 min%2").arg(cfg.minutes).arg(cfg.fadeOut ? " (fade)" : ""));
    }
}

void MainWindow::triggerSleepTimerExpiry() {
    m_sleepTimer->stop();
    if (m_sleepConfig.fadeOut && activePlaybackState() == AudioEngine::State::Playing) {
        m_sleepFadeSavedVol = m_volumeSlider ? m_volumeSlider->value() : m_audio->volume();
        m_sleepFadeStepsLeft = 50; // 50 * 200ms = 10 seconds smooth fade
        m_scanStatusLabel->setText("Sleep timer: fading out...");
        m_sleepFadeTimer->start();
        return;
    }

    if (m_sleepConfig.postAction == 0) {
        activeSetPaused(true);
    } else {
        activeStop();
    }
    m_sleepConfig.enabled = false;
    m_scanStatusLabel->setText("Sleep timer stopped playback.");
    if (m_sleepConfig.postAction == 2) {
        m_forceQuit = true;
        qApp->quit();
    }
}

void MainWindow::openLibraryHealthDialog() {
    LibraryHealthDialog dlg(&m_db, this);
    connect(&dlg, &LibraryHealthDialog::libraryModified, this, [this]() {
        m_scanStatusLabel->setText(QString("%1 tracks in library").arg(m_db.trackCount()));
        loadCollectionsSidebar();
        refreshCurrentView(true);
    });
    connect(&dlg, &LibraryHealthDialog::editTagsRequested, this, [this](const QVector<Track>& tracks) {
        openTagEditor(tracks);
    });
    connect(&dlg, &LibraryHealthDialog::findCoverArtRequested, this, [this](const Album& album) {
        openCoverArtSearch(album);
    });
    dlg.exec();
}

void MainWindow::openCdRipperDialog() {
    const QStringList libFolders = m_db.libraryFolders();
    const QString defaultOut = !libFolders.isEmpty()
                                   ? libFolders.first()
                                   : QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    CdRipperDialog dlg(defaultOut, m_scanNewToInbox, this);
    dlg.exec();
    if (dlg.ripCompleted() && !dlg.rippedOutputDir().isEmpty()) {
        m_scanner->startScan({dlg.rippedOutputDir()}, dlg.importToInbox());
        if (dlg.importToInbox()) {
            activateInbox();
        }
    }
}

void MainWindow::openAppearanceDialog() {
    AppearanceDialog dlg(this);
    connect(&dlg, &AppearanceDialog::preferencesApplied, this, [this](const UiPreferences& p) {
        applyUiPreferences(p);
    });
    dlg.exec();
}

void MainWindow::setupMenuBar() {
    QMenuBar* mb = menuBar();
    mb->clear();

    // File
    QMenu* fileMenu = mb->addMenu("&File");
    connect(fileMenu->addAction("Add Music Folder..."), &QAction::triggered, this, &MainWindow::onAddMusicFolder);
    connect(fileMenu->addAction("Manage Library Folders..."), &QAction::triggered, this, &MainWindow::openLibraryFoldersDialog);
    connect(fileMenu->addAction("Rescan Library (Fast Incremental)"), &QAction::triggered, this, [this]() {
        const QStringList folders = m_db.libraryFolders();
        if (!folders.isEmpty()) m_scanner->startScan(folders, false, false);
    });
    connect(fileMenu->addAction("Force Full Deep Rescan"), &QAction::triggered, this, [this]() {
        const QStringList folders = m_db.libraryFolders();
        if (!folders.isEmpty()) m_scanner->startScan(folders, false, true);
    });
    fileMenu->addSeparator();
    connect(fileMenu->addAction("Rip Audio CD..."), &QAction::triggered, this, &MainWindow::openCdRipperDialog);
    connect(fileMenu->addAction("Sync to USB / Portable Device..."), &QAction::triggered, this, &MainWindow::openDeviceSyncDialog);
    fileMenu->addSeparator();
    connect(fileMenu->addAction("Backup Library & Settings..."), &QAction::triggered, this, &MainWindow::backupLibrary);
    connect(fileMenu->addAction("Restore Library from Backup..."), &QAction::triggered, this, &MainWindow::restoreLibrary);
    connect(fileMenu->addAction("Auto-Backup & Snapshots..."), &QAction::triggered, this, &MainWindow::openBackupManager);
    connect(fileMenu->addAction("Optimize & Compact Database (VACUUM)..."), &QAction::triggered, this, &MainWindow::optimizeDatabase);
    connect(fileMenu->addAction("Export Library / Collection Report (HTML / CSV)..."), &QAction::triggered, this, &MainWindow::exportLibraryReport);
    fileMenu->addSeparator();
    connect(fileMenu->addAction("&Quit"), &QAction::triggered, this, [this]() {
        m_forceQuit = true;
        qApp->quit();
    });

    // Edit
    QMenu* editMenu = mb->addMenu("&Edit");
    connect(editMenu->addAction("&Preferences (UI, Fonts & Layout)..."), &QAction::triggered, this, &MainWindow::openAppearanceDialog);
    connect(editMenu->addAction("Track Highlighting Rules..."), &QAction::triggered, this, &MainWindow::openHighlightRulesDialog);
    connect(editMenu->addAction("Custom / Virtual Tags..."), &QAction::triggered, this, &MainWindow::openCustomTagsDialog);
    connect(editMenu->addAction("Keyboard Shortcuts..."), &QAction::triggered, this, &MainWindow::openShortcutsDialog);

    // View
    QMenu* viewMenu = mb->addMenu("&View");
    QAction* toggleMbAct = viewMenu->addAction("Show Menu Bar\tCtrl+M");
    toggleMbAct->setCheckable(true);
    toggleMbAct->setChecked(QSettings("Honeycomb", "Honeycomb").value("ui/showMenuBar", true).toBool());
    auto setMenuBarVisible = [this, toggleMbAct](bool on) {
        if (menuBar()) menuBar()->setVisible(on);
        toggleMbAct->blockSignals(true);
        toggleMbAct->setChecked(on);
        toggleMbAct->blockSignals(false);
        if (m_actShowMenuBar) {
            m_actShowMenuBar->blockSignals(true);
            m_actShowMenuBar->setChecked(on);
            m_actShowMenuBar->blockSignals(false);
        }
        QSettings("Honeycomb", "Honeycomb").setValue("ui/showMenuBar", on);
    };
    connect(toggleMbAct, &QAction::toggled, this, setMenuBarVisible);
    // Single conflict-free Ctrl+M shortcut that works even when menu bar is hidden
    auto* mbShortcut = new QShortcut(QKeySequence("Ctrl+M"), this);
    mbShortcut->setContext(Qt::WindowShortcut);
    connect(mbShortcut, &QShortcut::activated, this, [this, setMenuBarVisible]() {
        setMenuBarVisible(!(menuBar() && menuBar()->isVisible()));
    });

    viewMenu->addSeparator();
    connect(viewMenu->addAction("Toggle Left Sidebar"), &QAction::triggered, this, [this]() {
        if (m_leftPane) m_leftPane->setVisible(!m_leftPane->isVisible());
    });
    connect(viewMenu->addAction("Toggle Right Sidebar (Now Playing)"), &QAction::triggered, this, [this]() {
        if (m_rightPane) m_rightPane->setVisible(!m_rightPane->isVisible());
    });
    connect(viewMenu->addAction("Toggle Column Browser"), &QAction::triggered, this, [this]() {
        if (m_colBrowserBtn) m_colBrowserBtn->toggle();
    });
    connect(viewMenu->addAction("Toggle Thumbnail Browser"), &QAction::triggered, this, [this]() {
        if (m_thumbBrowserBtn) m_thumbBrowserBtn->toggle();
    });
    m_showAlbumGroupHeaders = QSettings("Honeycomb", "Honeycomb").value("ui/showAlbumGroupHeaders", false).toBool();
    QAction* groupHdrAct = viewMenu->addAction("Show Album Group Headers (A-Z / Decade / Type)");
    groupHdrAct->setCheckable(true);
    groupHdrAct->setChecked(m_showAlbumGroupHeaders);
    connect(groupHdrAct, &QAction::toggled, this, [this](bool on) {
        m_showAlbumGroupHeaders = on;
        QSettings("Honeycomb", "Honeycomb").setValue("ui/showAlbumGroupHeaders", on);
        refreshCurrentView(false);
    });
    connect(viewMenu->addAction("🎨 Customize Queue Appearance..."), &QAction::triggered, this, &MainWindow::openQueueStyleDialog);
    viewMenu->addSeparator();
    connect(viewMenu->addAction("Compact Player Mode"), &QAction::triggered, this, &MainWindow::toggleCompactPlayer);
    connect(viewMenu->addAction("Mini Player"), &QAction::triggered, this, &MainWindow::enterMiniPlayer);
    connect(viewMenu->addAction("Theater Mode (Full Screen)"), &QAction::triggered, this, &MainWindow::enterTheaterMode);

    // Controls
    QMenu* ctrlMenu = mb->addMenu("&Controls");
    connect(ctrlMenu->addAction("Play / Pause"), &QAction::triggered, this, &MainWindow::activeTogglePause);
    connect(ctrlMenu->addAction("Previous Track"), &QAction::triggered, this, &MainWindow::playPrev);
    connect(ctrlMenu->addAction("Next Track"), &QAction::triggered, this, &MainWindow::playNext);
    connect(ctrlMenu->addAction("Stop"), &QAction::triggered, this, &MainWindow::activeStop);
    m_actStopAfterCurrent = ctrlMenu->addAction("Stop After Current Track\tCtrl+Shift+S");
    m_actStopAfterCurrent->setCheckable(true);
    m_actStopAfterCurrent->setChecked(m_stopAfterCurrent);
    connect(m_actStopAfterCurrent, &QAction::toggled, this, [this](bool on) {
        if (m_stopAfterBtn) m_stopAfterBtn->setChecked(on);
    });
    auto* stopAfterSc = new QShortcut(QKeySequence("Ctrl+Shift+S"), this);
    stopAfterSc->setContext(Qt::WindowShortcut);
    connect(stopAfterSc, &QShortcut::activated, this, [this]() {
        if (m_stopAfterBtn) m_stopAfterBtn->toggle();
    });
    connect(ctrlMenu->addAction("Undo Last Queue Change\tCtrl+Shift+Z"), &QAction::triggered, this, &MainWindow::undoQueueChange);
    auto* undoQSc = new QShortcut(QKeySequence("Ctrl+Shift+Z"), this);
    undoQSc->setContext(Qt::WindowShortcut);
    connect(undoQSc, &QShortcut::activated, this, &MainWindow::undoQueueChange);
    ctrlMenu->addSeparator();
    connect(ctrlMenu->addAction("✨ Play More Like This (Current Track)"), &QAction::triggered, this, [this]() {
        if (m_queueIndex >= 0 && m_queueIndex < m_queue.size()) {
            playMoreLikeThis(m_queue[m_queueIndex]);
        }
    });
    connect(ctrlMenu->addAction("Jump to Playing Track\tCtrl+J"), &QAction::triggered, this, &MainWindow::jumpToPlayingTrack);
    auto* jumpSc = new QShortcut(QKeySequence("Ctrl+J"), this);
    jumpSc->setContext(Qt::WindowShortcut);
    connect(jumpSc, &QShortcut::activated, this, &MainWindow::jumpToPlayingTrack);
    connect(ctrlMenu->addAction("Save Queue as Playlist..."), &QAction::triggered, this, &MainWindow::saveQueueAsPlaylist);
    ctrlMenu->addSeparator();
    connect(ctrlMenu->addAction("🎲 Spin the Crate (Visual Album Discovery)..."), &QAction::triggered, this, &MainWindow::openCratePickerDialog);
    connect(ctrlMenu->addAction("Auto-DJ Settings..."), &QAction::triggered, this, &MainWindow::openAutoDjSettings);
    connect(ctrlMenu->addAction("10-Band Equalizer..."), &QAction::triggered, this, &MainWindow::openEqualizer);
    connect(ctrlMenu->addAction("DSP Effects & Sleep Timer..."), &QAction::triggered, this, &MainWindow::openDspSleepDialog);
    ctrlMenu->addSeparator();
    QMenu* audioOutMenu = ctrlMenu->addMenu("🔊 Audio Output Device");
    // Restore saved audio output device & exclusive mode on startup
    {
        QSettings audioCfg("Honeycomb", "Honeycomb");
        const QString savedDev = audioCfg.value("audio/device", "auto").toString();
        const bool savedExcl = audioCfg.value("audio/exclusive", false).toBool();
        if (m_audio) {
            if (!savedDev.isEmpty() && savedDev != "auto") m_audio->setAudioDevice(savedDev);
            if (savedExcl) m_audio->setExclusiveAudio(true);
        }
    }
    connect(audioOutMenu, &QMenu::aboutToShow, this, [this, audioOutMenu]() {
        audioOutMenu->clear();
        if (!m_audio) return;
        const QString curDev = m_audio->currentAudioDevice();
        const auto devs = m_audio->availableAudioDevices();
        for (const auto& d : devs) {
            QAction* act = audioOutMenu->addAction(d.description);
            act->setCheckable(true);
            act->setChecked(d.name == curDev);
            connect(act, &QAction::triggered, this, [this, devName = d.name, devDesc = d.description]() {
                m_audio->setAudioDevice(devName);
                QSettings("Honeycomb", "Honeycomb").setValue("audio/device", devName);
                updateStatusSelection(QString("Audio Output → %1").arg(devDesc));
            });
        }
        audioOutMenu->addSeparator();
        QAction* exclAct = audioOutMenu->addAction("Exclusive Hardware Mode (Bit-Perfect)");
        exclAct->setCheckable(true);
        exclAct->setChecked(m_audio->exclusiveAudio());
        connect(exclAct, &QAction::toggled, this, [this](bool on) {
            m_audio->setExclusiveAudio(on);
            QSettings("Honeycomb", "Honeycomb").setValue("audio/exclusive", on);
            updateStatusSelection(on ? "Exclusive Hardware Audio enabled (Bit-Perfect)"
                                     : "Exclusive Hardware Audio disabled");
        });
    });

    // Tools
    QMenu* toolsMenu = mb->addMenu("&Tools");
    connect(toolsMenu->addAction("🎲 Spin the Crate (Visual Album Discovery)..."), &QAction::triggered, this, &MainWindow::openCratePickerDialog);
    toolsMenu->addSeparator();
    connect(toolsMenu->addAction("Batch Download Missing Cover Art..."), &QAction::triggered, this, &MainWindow::openBatchCoverArtDialog);
    connect(toolsMenu->addAction("Export Embedded Art → cover.jpg (Album Folders)..."), &QAction::triggered, this, &MainWindow::exportEmbeddedArtToFolders);
    connect(toolsMenu->addAction("Embed Local Folder Art (cover.jpg) → Audio Files..."), &QAction::triggered, this, &MainWindow::embedFolderArtIntoFiles);
    connect(toolsMenu->addAction("Batch Download Missing Artist Pictures..."), &QAction::triggered, this, [this]() {
        if (!m_artistImageCache) return;
        QStringList artists = m_db.distinctValuesForField(FilterField::AlbumArtist);
        artists.append(m_db.distinctValuesForField(FilterField::Artist));
        if (m_scanStatusLabel) m_scanStatusLabel->setText("Checking missing artist pictures...");
        m_artistImageCache->fetchBatch(artists);
    });
    connect(toolsMenu->addAction("Batch Download Missing Artist Logos (TheAudioDB)..."), &QAction::triggered, this, [this]() {
        if (!m_artistImageCache) return;
        QStringList artists = m_db.distinctValuesForField(FilterField::AlbumArtist);
        artists.append(m_db.distinctValuesForField(FilterField::Artist));
        if (m_scanStatusLabel) m_scanStatusLabel->setText("Checking missing artist logos...");
        m_artistImageCache->fetchLogoBatch(artists);
    });
    connect(toolsMenu->addAction("Batch Fetch Band Members & Related Artists (MusicBrainz)..."), &QAction::triggered, this, &MainWindow::openBatchArtistLinksDialog);
    toolsMenu->addSeparator();
    connect(toolsMenu->addAction("Verify Audio File Integrity (FLAC / ffmpeg)..."), &QAction::triggered, this, [this]() { openAudioIntegrityDialog(); });
    connect(toolsMenu->addAction("Incomplete Albums & Track-Gap Auditor..."), &QAction::triggered, this, &MainWindow::openIncompleteAlbumsDialog);
    connect(toolsMenu->addAction("Sync Ratings, Love & Play Counts → Audio File Tags..."), &QAction::triggered, this, &MainWindow::syncRatingsToAudioFiles);
    connect(toolsMenu->addAction("Identify Tracks (AcoustID Fingerprint)..."), &QAction::triggered, this, [this]() { openAcoustIdDialog(); });
    connect(toolsMenu->addAction("Analyze BPM (Tempo)..."), &QAction::triggered, this, [this]() { openBpmAnalyzer(); });
    connect(toolsMenu->addAction("Quick Command Palette (Ctrl+K)..."), &QAction::triggered, this, &MainWindow::openCommandPalette);
    connect(toolsMenu->addAction("Duplicate Track Finder & Quality Comparator..."), &QAction::triggered, this, &MainWindow::openDuplicateFinder);
    connect(toolsMenu->addAction("Genre, Artist & Album Artist Cleanup / Merge..."), &QAction::triggered, this, &MainWindow::openTagCleanupDialog);
    connect(toolsMenu->addAction("Library Health & Missing Tracks..."), &QAction::triggered, this, &MainWindow::openLibraryHealthDialog);
    connect(toolsMenu->addAction("Auto-Rate Tracks (Smart Rating Engine)..."), &QAction::triggered, this, &MainWindow::openAutoRateDialog);
    connect(toolsMenu->addAction("Playlist Mixer..."), &QAction::triggered, this, &MainWindow::openPlaylistMixerDialog);
    connect(toolsMenu->addAction("Synced Lyrics Editor..."), &QAction::triggered, this, &MainWindow::openLyricsEditor);

    // Help
    QMenu* helpMenu = mb->addMenu("&Help");
    auto openUserGuide = [this]() {
        HelpDialog dlg(this);
        dlg.exec();
    };
    connect(helpMenu->addAction("🍯 Honeycomb User Guide...\tF1"), &QAction::triggered, this, openUserGuide);
    auto* helpSc = new QShortcut(QKeySequence::HelpContents, this);
    helpSc->setContext(Qt::WindowShortcut);
    connect(helpSc, &QShortcut::activated, this, openUserGuide);
    connect(helpMenu->addAction("Keyboard Shortcuts..."), &QAction::triggered, this, &MainWindow::openShortcutsDialog);
    helpMenu->addSeparator();
    connect(helpMenu->addAction("About Honeycomb"), &QAction::triggered, this, [this]() {
        QMessageBox::about(
            this, "About Honeycomb",
            QString("<b>Honeycomb %1</b><br><br>"
                    "High-performance Linux music library manager & audiophile player.<br>"
                    "Press <b>F1</b> for the complete User Guide, or <b>Ctrl+M</b> to toggle the top menu bar.")
                .arg(qApp->applicationVersion()));
    });
}

void MainWindow::applyUiPreferences(const UiPreferences& prefs) {
    applyUiDensity(prefs.tableRowHeightPx);

    if (m_scanner) {
        const bool watchOn = QSettings("Honeycomb", "Honeycomb").value("library/autoWatch", true).toBool();
        m_scanner->setAutoWatchEnabled(watchOn);
        if (watchOn) m_scanner->watchFolders(m_db.libraryFolders());
    }

    if (menuBar()) menuBar()->setVisible(prefs.showMenuBar);
    if (m_actShowMenuBar) {
        m_actShowMenuBar->blockSignals(true);
        m_actShowMenuBar->setChecked(prefs.showMenuBar);
        m_actShowMenuBar->blockSignals(false);
    }

    ArtistImageCache::setSquareArtistPictures(prefs.squareArtistPictures);
    AlbumGridView::setSquareCovers(prefs.squareAlbumCovers);
    if (m_albumGrid && m_albumGrid->viewport()) m_albumGrid->viewport()->update();

    if (m_drawerArt) {
        m_drawerArt->setStyleSheet(prefs.squareAlbumCovers
                                       ? "background: #1b1c22; border: 1px solid #2b2f3f;"
                                       : "background: #1b1c22; border-radius: 6px;");
    }

    applyThumbBrowserOrientation(prefs.thumbBrowserVertical);
    applyDrawerArtSide(prefs.drawerArtSide);

    m_showQueueArtwork = prefs.showQueueArtwork;
    m_autoTheaterMode = prefs.autoTheaterMode;
    m_autoTheaterSeconds = qBound(5, prefs.autoTheaterSeconds, 300);
    m_adaptivePanelTint = prefs.adaptivePanelTint;

    if (m_autoTheaterTimer) {
        if (m_autoTheaterMode && activePlaybackState() == AudioEngine::State::Playing &&
            !m_autoTheaterDismissedForTrack && !(m_theater && m_theater->isVisible())) {
            m_autoTheaterTimer->start(m_autoTheaterSeconds * 1000);
        } else if (!m_autoTheaterMode) {
            m_autoTheaterTimer->stop();
        }
    }

    refreshQueueWidget();

    if (m_albumDrawer) {
        const QPixmap pm = (m_drawerArt && !m_drawerArt->pixmap().isNull()) ? m_drawerArt->pixmap() : QPixmap();
        applyAdaptivePanelTint(m_albumDrawer, "albumDrawer", pm,
                               "QWidget#albumDrawer { background: #181a22; border-top: 2px solid #f5a623; }");
    }
    if (m_rightPane) {
        const QPixmap pm = (m_npArtLabel && !m_npArtLabel->pixmap().isNull()) ? m_npArtLabel->pixmap() : QPixmap();
        applyAdaptivePanelTint(m_rightPane, "rightPane", pm, QString());
    }

    if (m_thumbBrowser && m_thumbBrowser->isVisible()) {
        m_thumbBrowser->refreshIcons();
    }
    if (m_artistImageCache && !m_lastBioArtist.isEmpty() && m_bioPhotoLabel && m_bioPhotoLabel->isVisible()) {
        QPixmap px = m_artistImageCache->getArtistImage(m_lastBioArtist);
        if (!px.isNull()) {
            const QPixmap portrait = ArtistImageCache::makeCircularPixmap(px, 168);
            m_bioPhotoLabel->setPixmap(portrait);
            if (m_nowPlayingPage && m_bioTextLabel) {
                m_nowPlayingPage->setArtistBio(m_bioTextLabel->text(), portrait);
            }
        }
    }
}

void MainWindow::applyAdaptivePanelTint(QWidget* panel,
                                        const QString& objectName,
                                        const QPixmap& art,
                                        const QString& defaultStyle) {
    if (!panel) return;
    if (art.isNull()) {
        panel->setStyleSheet(defaultStyle);
        if (objectName == "rightPane" && m_spectrum) {
            m_spectrum->setAccentColor(QColor("#f5a623"));
        }
        return;
    }

    const QImage img = art.toImage().scaled(16, 16, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                           .convertToFormat(QImage::Format_RGB32);
    double rSum = 0.0, gSum = 0.0, bSum = 0.0, wSum = 0.0;
    double rAll = 0.0, gAll = 0.0, bAll = 0.0;
    const int totalPx = img.width() * img.height();

    for (int y = 0; y < img.height(); ++y) {
        const QRgb* line = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const QColor c(line[x]);
            rAll += c.red();
            gAll += c.green();
            bAll += c.blue();
            const int sat = c.saturation();
            const int val = c.value();
            if (val > 25 && val < 245 && sat > 35) {
                const double w = (sat / 255.0) * (sat / 255.0);
                rSum += c.red() * w;
                gSum += c.green() * w;
                bSum += c.blue() * w;
                wSum += w;
            }
        }
    }

    int r = 24, g = 26, b = 34;
    if (wSum > 0.05) {
        r = qBound(0, static_cast<int>(rSum / wSum), 255);
        g = qBound(0, static_cast<int>(gSum / wSum), 255);
        b = qBound(0, static_cast<int>(bSum / wSum), 255);
    } else if (totalPx > 0) {
        r = qBound(0, static_cast<int>(rAll / totalPx), 255);
        g = qBound(0, static_cast<int>(gAll / totalPx), 255);
        b = qBound(0, static_cast<int>(bAll / totalPx), 255);
    }

    if (objectName == "rightPane" && m_spectrum) {
        m_spectrum->setAccentColor(QColor(r, g, b));
    }

    if (!m_adaptivePanelTint) {
        panel->setStyleSheet(defaultStyle);
        return;
    }

    // Build a smooth, dark, high-contrast frosted tint matching the album cover's dominant color
    const int topR = qBound(14, (r * 38 + 20 * 62) / 100, 120);
    const int topG = qBound(16, (g * 38 + 22 * 62) / 100, 120);
    const int topB = qBound(22, (b * 38 + 30 * 62) / 100, 130);
    const int botR = qBound(12, (r * 16 + 18 * 84) / 100, 70);
    const int botG = qBound(14, (g * 16 + 20 * 84) / 100, 70);
    const int botB = qBound(20, (b * 16 + 28 * 84) / 100, 80);

    const QString borderCss = (objectName == "albumDrawer")
                                  ? QString("border-top: 2px solid rgb(%1,%2,%3);").arg(r).arg(g).arg(b)
                                  : QString("border-left: 2px solid rgb(%1,%2,%3);").arg(r).arg(g).arg(b);

    panel->setStyleSheet(
        QString("QWidget#%1 { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, "
                "stop:0 rgb(%2,%3,%4), stop:1 rgb(%5,%6,%7)); %8 }")
            .arg(objectName)
            .arg(topR).arg(topG).arg(topB)
            .arg(botR).arg(botG).arg(botB)
            .arg(borderCss));
}

void MainWindow::applyThumbBrowserOrientation(bool vertical) {
    if (!m_thumbBrowser || !m_thumbTopSlot || !m_thumbCenterSplitter) return;
    const bool wasVisible = m_thumbBrowser->isVisible();
    m_thumbBrowser->setVerticalMode(vertical);

    if (vertical) {
        m_thumbTopSlot->removeWidget(m_thumbBrowser);
        if (m_thumbCenterSplitter->indexOf(m_thumbBrowser) < 0) {
            m_thumbCenterSplitter->insertWidget(0, m_thumbBrowser);
            m_thumbCenterSplitter->setStretchFactor(0, 0);
            m_thumbCenterSplitter->setStretchFactor(1, 1);
            m_thumbCenterSplitter->setSizes({230, 900});
        }
    } else {
        m_thumbBrowser->setParent(m_thumbTopSlot->parentWidget());
        m_thumbTopSlot->addWidget(m_thumbBrowser);
    }
    m_thumbBrowser->setVisible(wasVisible);
}

void MainWindow::applyDrawerArtSide(const QString& side) {
    if (!m_drawerOuterLayout || !m_drawerArt || !m_drawerContentPane) return;
    m_drawerOuterLayout->removeWidget(m_drawerArt);
    m_drawerOuterLayout->removeWidget(m_drawerContentPane);
    if (side == "right") {
        m_drawerOuterLayout->addWidget(m_drawerContentPane, 1);
        m_drawerOuterLayout->addWidget(m_drawerArt, 0, Qt::AlignTop);
    } else {
        m_drawerOuterLayout->addWidget(m_drawerArt, 0, Qt::AlignTop);
        m_drawerOuterLayout->addWidget(m_drawerContentPane, 1);
    }
}

void MainWindow::playMoreLikeThis(const Track& seed) {
    const QVector<Track> all = m_db.queryTracks(RuleGroup{}, QString(), SortOrder::AlbumArtistYear);
    if (all.isEmpty()) return;

    QSet<QString> seedGenres;
    for (const QString& g : seed.genre.split(';', Qt::SkipEmptyParts)) {
        const QString t = g.trimmed().toLower();
        if (!t.isEmpty()) seedGenres.insert(t);
    }

    struct ScoredTrack {
        Track track;
        double score = 0.0;
    };
    QVector<ScoredTrack> scored;
    scored.reserve(all.size());

    for (const Track& t : all) {
        if (t.path == seed.path) continue;
        if (t.rating > 0 && t.rating <= 2) continue; // skip 1-star tracks

        double s = 0.0;
        if (!seedGenres.isEmpty() && !t.genre.isEmpty()) {
            for (const QString& g : t.genre.split(';', Qt::SkipEmptyParts)) {
                if (seedGenres.contains(g.trimmed().toLower())) {
                    s += 50.0;
                    break;
                }
            }
        }
        if (seed.year > 0 && t.year > 0) {
            const int diff = qAbs(seed.year - t.year);
            if (diff <= 4) s += 25.0;
            else if (diff <= 8) s += 16.0;
            else if ((seed.year / 10) == (t.year / 10)) s += 10.0;
        }
        if (seed.bpm > 0 && t.bpm > 0) {
            const int bDiff = qAbs(seed.bpm - t.bpm);
            if (bDiff <= 8) s += 22.0;
            else if (bDiff <= 15) s += 12.0;
        }
        if (!seed.mood.isEmpty() && !t.mood.isEmpty() &&
            seed.mood.compare(t.mood, Qt::CaseInsensitive) == 0) {
            s += 18.0;
        }
        if (t.rating >= 8) s += 10.0;
        if (s > 0.0) {
            // Slight randomness so repeated runs feel fresh
            s += QRandomGenerator::global()->bounded(12);
            scored.append({t, s});
        }
    }

    std::sort(scored.begin(), scored.end(), [](const ScoredTrack& a, const ScoredTrack& b) {
        return a.score > b.score;
    });

    QVector<Track> mix;
    mix.append(seed);
    QSet<QString> recentArtists;
    recentArtists.insert(seed.artist.toLower());
    for (const auto& sc : scored) {
        if (mix.size() >= 25) break;
        const QString aKey = sc.track.artist.toLower();
        if (recentArtists.contains(aKey) && scored.size() > 35) continue;
        mix.append(sc.track);
        recentArtists.insert(aKey);
        if (recentArtists.size() > 6) recentArtists.clear();
    }

    playQueue(mix, 0);
    if (m_scanStatusLabel) {
        m_scanStatusLabel->setText(QString("✨ Playing %1 tracks similar to \"%2\"").arg(mix.size()).arg(seed.title));
    }
}

void MainWindow::jumpToPlayingTrack() {
    if (m_queueIndex < 0 || m_queueIndex >= m_queue.size()) return;
    const Track& cur = m_queue[m_queueIndex];

    // Switch back to All Music collection if viewing a special page
    if (!m_collections.isEmpty() && (m_viewingInbox || !m_activePlaylistId.isEmpty() || m_activeCollectionId.isEmpty())) {
        activateCollection(m_collections.first().id);
    }
    if (m_searchEdit) {
        m_searchEdit->setText(QString("artist:\"%1\" album:\"%2\"").arg(cur.artist, cur.album));
    }
    if (m_scanStatusLabel) {
        m_scanStatusLabel->setText(QString("Jumped to: %1 — %2").arg(cur.artist, cur.title));
    }
}

void MainWindow::saveQueueAsPlaylist() {
    if (m_queue.isEmpty()) {
        QMessageBox::information(this, "Save Queue", "The queue is currently empty.");
        return;
    }
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, "Save Queue as Playlist", "Playlist name:",
        QLineEdit::Normal, QString("Queue %1").arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm")), &ok).trimmed();
    if (!ok || name.isEmpty()) return;

    const QString plId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!m_db.createPlaylist(plId, name)) return;
    QStringList paths;
    paths.reserve(m_queue.size());
    for (const Track& t : m_queue) paths.append(t.path);
    m_db.addTracksToPlaylist(plId, paths);
    loadCollectionsSidebar();
    if (m_scanStatusLabel) {
        m_scanStatusLabel->setText(QString("Saved %1 tracks to playlist \"%2\"").arg(paths.size()).arg(name));
    }
}

void MainWindow::openPlaylistMixerDialog() {
    PlaylistMixerDialog dlg(&m_db, m_collections, m_playlists, this);
    if (dlg.exec() != QDialog::Accepted) return;

    if (dlg.playImmediately() && !dlg.generatedTracks().isEmpty()) {
        playQueue(dlg.generatedTracks(), 0);
        activateNowPlaying();
    } else if (!dlg.savedPlaylistId().isEmpty()) {
        loadCollectionsSidebar();
        activatePlaylist(dlg.savedPlaylistId());
    }
}

void MainWindow::openBpmAnalyzer(const QVector<Track>& tracks) {
    QVector<Track> target = tracks;
    if (target.isEmpty()) {
        target = m_db.queryTracks(RuleGroup{}, QString(), SortOrder::AlbumArtistYear);
    }
    if (target.isEmpty()) {
        QMessageBox::information(this, "BPM Analyzer", "No tracks found in library to analyze.");
        return;
    }
    BpmAnalyzerDialog dlg(&m_db, target, this);
    dlg.exec();
    if (dlg.hasChanges()) {
        refreshCurrentView(false);
    }
}

void MainWindow::openBatchCoverArtDialog() {
    BatchCoverArtDialog dlg(&m_db, m_artCacheDir, this);
    dlg.exec();
    if (dlg.hasChanges()) {
        refreshCurrentView(true);
    }
}

void MainWindow::openAcoustIdDialog(const QVector<Track>& tracks) {
    QVector<Track> target = tracks;
    if (target.isEmpty()) {
        // Default to currently playing track or tracks missing title/artist
        const auto all = m_db.queryTracks(RuleGroup{}, QString(), SortOrder::AlbumArtistYear);
        for (const Track& t : all) {
            if (t.artist.trimmed().isEmpty() || t.album.trimmed().isEmpty() ||
                t.artist.compare("Unknown Artist", Qt::CaseInsensitive) == 0) {
                target.append(t);
            }
        }
        if (target.isEmpty() && m_queueIndex >= 0 && m_queueIndex < m_queue.size()) {
            target.append(m_queue[m_queueIndex]);
        }
        if (target.isEmpty()) {
            target = all.mid(0, qMin(50, static_cast<int>(all.size())));
        }
    }
    if (target.isEmpty()) {
        QMessageBox::information(this, "AcoustID Fingerprint", "No tracks found to identify.");
        return;
    }
    AcoustIdDialog dlg(&m_db, target, this);
    dlg.exec();
    if (dlg.hasChanges()) {
        refreshCurrentView(true);
    }
}

void MainWindow::openHighlightRulesDialog() {
    HighlightRulesDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        if (m_trackTable) m_trackTable->reloadHighlightRules();
    }
}

void MainWindow::openAutoRateDialog() {
    if (!checkPartyModeAllowed()) return;
    AutoRateDialog dlg(&m_db, this);
    dlg.exec();
    if (dlg.hasChanges()) {
        refreshCurrentView(false);
    }
}

void MainWindow::autoNumberTracks(const QVector<Track>& tracks) {
    if (!checkPartyModeAllowed()) return;
    if (tracks.isEmpty()) return;

    bool ok = false;
    const int startNum = QInputDialog::getInt(
        this, "Auto-Number Tracks",
        QString("Sequentially number %1 selected track(s) in current order.\nStarting track number:").arg(tracks.size()),
        1, 1, 999, 1, &ok);
    if (!ok) return;

    QVector<Track> updated;
    updated.reserve(tracks.size());
    int savedFiles = 0;
    for (int i = 0; i < tracks.size(); ++i) {
        Track t = tracks[i];
        t.trackNumber = startNum + i;
        if (writeTrackTagsToFile(t)) {
            ++savedFiles;
        }
        updated.append(t);
    }
    m_db.upsertTracks(updated);
    refreshCurrentView(false);
    if (m_scanStatusLabel) {
        m_scanStatusLabel->setText(
            QString("Auto-numbered %1 track(s) (%2..%3, %4 file tag(s) updated)")
                .arg(updated.size())
                .arg(startNum)
                .arg(startNum + updated.size() - 1)
                .arg(savedFiles));
    }
}

void MainWindow::toggleCompactPlayer() {
    if (!m_compactPlayer) {
        m_compactPlayer = new CompactPlayerWindow(m_artCache, nullptr);
        m_compactPlayer->setWindowIcon(createHoneycombIcon());
        connect(m_compactPlayer, &CompactPlayerWindow::prevClicked, this, &MainWindow::playPrev);
        connect(m_compactPlayer, &CompactPlayerWindow::playPauseClicked, this, &MainWindow::activeTogglePause);
        connect(m_compactPlayer, &CompactPlayerWindow::nextClicked, this, &MainWindow::playNext);
        connect(m_compactPlayer, &CompactPlayerWindow::seekRequested, this, &MainWindow::activeSeekSeconds);
        connect(m_compactPlayer, &CompactPlayerWindow::volumeChanged, this, [this](int v) {
            activeSetVolume(v);
            if (m_volumeSlider) {
                m_volumeSlider->blockSignals(true);
                m_volumeSlider->setValue(v);
                m_volumeSlider->blockSignals(false);
            }
        });
        connect(m_compactPlayer, &CompactPlayerWindow::restoreMainRequested, this, [this]() {
            if (m_compactPlayer) m_compactPlayer->hide();
            showNormal();
            raise();
            activateWindow();
        });
    }

    if (m_compactPlayer->isVisible()) {
        m_compactPlayer->hide();
        showNormal();
        raise();
        activateWindow();
        return;
    }

    if (m_queueIndex >= 0 && m_queueIndex < m_queue.size()) {
        m_compactPlayer->setTrack(m_queue[m_queueIndex]);
    }
    m_compactPlayer->setPlaying(activePlaybackState() == AudioEngine::State::Playing);
    m_compactPlayer->setPosition(m_currentPosSec, m_currentDurationSec);
    if (m_volumeSlider) m_compactPlayer->setVolume(m_volumeSlider->value());

    hide();
    m_compactPlayer->show();
    m_compactPlayer->raise();
}

void MainWindow::embedExtraPictureForCurrentTrack() {
    if (m_queueIndex < 0 || m_queueIndex >= m_queue.size()) {
        QMessageBox::information(this, "Embed Extra Picture", "Start playing a track first to embed additional artwork.");
        return;
    }
    const Track& cur = m_queue[m_queueIndex];
    const QString file = QFileDialog::getOpenFileName(
        this, QString("Add Extra Artwork to %1").arg(cur.title),
        QString(), "Images (*.jpg *.jpeg *.png *.webp)");
    if (file.isEmpty()) return;

    const QStringList types = {"Back Cover", "Leaflet / Booklet", "Disc / Media", "Artist"};
    bool ok = false;
    const QString picked = QInputDialog::getItem(this, "Picture Type", "Select artwork role:", types, 0, false, &ok);
    if (!ok) return;
    int picType = 4;
    if (picked == "Leaflet / Booklet") picType = 5;
    else if (picked == "Disc / Media") picType = 6;
    else if (picked == "Artist") picType = 8;

    QImage img(file);
    if (img.isNull()) {
        QMessageBox::warning(this, "Embed Extra Picture", "Could not read image file.");
        return;
    }
    if (img.width() > 1000 || img.height() > 1000) {
        img = img.scaled(1000, 1000, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "JPEG", 90);

    if (appendEmbeddedArtwork(cur.path, bytes, picType)) {
        m_embeddedArts = extractAllEmbeddedArtworks(cur.path);
        if (m_artRotateTimer && m_rotateEmbeddedArt && m_embeddedArts.size() >= 2) {
            m_artRotateTimer->start();
        }
        QMessageBox::information(this, "Embed Extra Picture",
                                 QString("Embedded %1 into track (%2 total embedded pictures).")
                                     .arg(picked)
                                     .arg(m_embeddedArts.size()));
    } else {
        QMessageBox::warning(this, "Embed Extra Picture", "Could not embed artwork into this file format.");
    }
}

void MainWindow::openLyricsEditor() {
    if (m_queueIndex < 0 || m_queueIndex >= m_queue.size()) {
        QMessageBox::information(this, "Lyrics Editor", "Start playing a track first to edit or sync its lyrics.");
        return;
    }
    const Track& cur = m_queue[m_queueIndex];
    QString initialText;

    // Prefer existing sidecar .lrc/.txt file verbatim if present
    const QFileInfo fi(cur.path);
    const QString lrcPath = fi.absolutePath() + "/" + fi.completeBaseName() + ".lrc";
    const QString txtPath = fi.absolutePath() + "/" + fi.completeBaseName() + ".txt";
    QFile f(QFile::exists(lrcPath) ? lrcPath : (QFile::exists(txtPath) ? txtPath : QString()));
    if (!f.fileName().isEmpty() && f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        initialText = QString::fromUtf8(f.readAll());
        f.close();
    } else if (!m_currentLyrics.lines.isEmpty()) {
        QStringList out;
        for (const auto& ln : m_currentLyrics.lines) {
            if (m_currentLyrics.isSynced && ln.timeMs >= 0) {
                const qint64 mins = ln.timeMs / 60000;
                const qint64 secs = (ln.timeMs % 60000) / 1000;
                const qint64 cs   = (ln.timeMs % 1000) / 10;
                out.append(QString("[%1:%2.%3]%4")
                               .arg(mins, 2, 10, QChar('0'))
                               .arg(secs, 2, 10, QChar('0'))
                               .arg(cs, 2, 10, QChar('0'))
                               .arg(ln.text));
            } else {
                out.append(ln.text);
            }
        }
        initialText = out.join('\n');
    }

    LyricsEditorDialog dlg(cur, initialText, [this]() { return m_currentPosSec; }, this);
    dlg.exec();
    if (dlg.savedChanges()) {
        reloadCurrentLyrics();
        if (m_lyricsStatusLabel) {
            m_lyricsStatusLabel->setText("Lyrics updated");
        }
    }
}

void MainWindow::onSaveSearchAsSmartPlaylist() {
    const QString q = m_searchEdit ? m_searchEdit->text().trimmed() : QString();
    if (q.isEmpty()) return;

    Collection col;
    col.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    col.name = "Search: " + q;
    col.isSmartPlaylist = true;
    col.rules = Database::parseSearchToRuleGroup(q);

    RuleBuilderDialog dlg(col, &m_db, this, collectionFolders());
    if (dlg.exec() == QDialog::Accepted) {
        Collection saved = dlg.resultCollection();
        saved.isSmartPlaylist = true;
        m_db.saveCollection(saved);
        loadCollectionsSidebar();
        m_searchEdit->clear();
        activateCollection(saved.id);
    }
}

void MainWindow::activateNowPlaying() {
    m_viewingInbox = false;
    if (m_inboxBar) m_inboxBar->setVisible(false);
    if (m_trackTable) m_trackTable->setInboxMode(false);
    m_activePlaylistId.clear();
    m_activeCollectionId.clear();
    closeAlbumDrawer();
    if (m_nowPlayingPage) {
        if (m_queueIndex >= 0 && m_queueIndex < m_queue.size()) {
            m_nowPlayingPage->updateNowPlaying(m_queue[m_queueIndex]);
        }
        m_nowPlayingPage->updateQueue(m_queue, m_queueIndex);
        m_nowPlayingPage->setLyrics(m_currentLyrics, m_lyricsStatusLabel ? m_lyricsStatusLabel->text() : QString());
        if (m_bioTextLabel) {
            QPixmap bioPm = (m_bioPhotoLabel && m_bioPhotoLabel->isVisible()) ? m_bioPhotoLabel->pixmap() : QPixmap();
            m_nowPlayingPage->setArtistBio(m_bioTextLabel->text(), bioPm);
        }
        m_viewStack->setCurrentWidget(m_nowPlayingPage);
    }
    updateStatusSelection("Now Playing");
    updateCurrentTabTitle("Now Playing");
}

void MainWindow::applyUiDensity(int rowHeightPx) {
    const int h = qBound(20, rowHeightPx, 44);
    if (m_trackTable && m_trackTable->verticalHeader()) {
        m_trackTable->verticalHeader()->setDefaultSectionSize(h);
    }
    if (m_folderPage && m_folderPage->trackTable() && m_folderPage->trackTable()->verticalHeader()) {
        m_folderPage->trackTable()->verticalHeader()->setDefaultSectionSize(h);
    }
    if (m_drawerTable && m_drawerTable->verticalHeader()) {
        m_drawerTable->verticalHeader()->setDefaultSectionSize(h);
    }
    if (m_drawerTable2 && m_drawerTable2->verticalHeader()) {
        m_drawerTable2->verticalHeader()->setDefaultSectionSize(h);
    }
}

void MainWindow::openDspSleepDialog() {
    QString statusText;
    if (m_sleepTimer->isActive()) {
        const int remSec = qMax(0, m_sleepTimer->remainingTime() / 1000);
        statusText = QString("Active: %1m %2s remaining%3")
                         .arg(remSec / 60)
                         .arg(remSec % 60, 2, 10, QChar('0'))
                         .arg(m_sleepConfig.fadeOut ? " (with fade-out)" : "");
    } else if (m_sleepAfterTrack && m_sleepTracksRemaining > 0) {
        statusText = QString("Active: %1 track(s) remaining").arg(m_sleepTracksRemaining);
    }

    DspSleepDialog dlg(m_audio, m_sleepConfig, statusText, this);
    connect(&dlg, &DspSleepDialog::dspChanged, this, [this]() {
        QSettings s("Honeycomb", "Honeycomb");
        s.setValue("audio/crossfadeSec", m_audio->crossfadeSeconds());
        s.setValue("audio/speed", m_audio->speed());
        s.setValue("audio/pitchCorrection", m_audio->pitchCorrection());
        s.setValue("audio/skipSilence", m_audio->skipSilence());
        s.setValue("audio/replayGain", static_cast<int>(m_audio->replayGain()));
        s.setValue("audio/stereoBalance", m_audio->stereoBalance());
        s.setValue("audio/monoDownmix", m_audio->monoDownmix());
    });
    connect(&dlg, &DspSleepDialog::sleepTimerConfigured, this, &MainWindow::applySleepTimerConfig);
    connect(&dlg, &DspSleepDialog::sleepTimerCancelled, this, [this]() {
        SleepTimerConfig off = m_sleepConfig;
        off.enabled = false;
        applySleepTimerConfig(off);
    });
    dlg.exec();
}

void MainWindow::activateAudiobooks() {
    m_viewingInbox = false;
    if (m_inboxBar) m_inboxBar->setVisible(false);
    if (m_trackTable) m_trackTable->setInboxMode(false);
    m_activePlaylistId.clear();
    m_activeCollectionId.clear();
    closeAlbumDrawer();
    const Track* cur = (m_queueIndex >= 0 && m_queueIndex < m_queue.size()) ? &m_queue[m_queueIndex] : nullptr;
    if (m_audiobooksPage) {
        m_audiobooksPage->setCurrentPlayback(cur, m_currentPosSec);
        m_audiobooksPage->refresh();
        m_viewStack->setCurrentWidget(m_audiobooksPage);
    }
    updateStatusSelection("Audiobooks & Bookmarks");
    updateCurrentTabTitle("Audiobooks");
}

void MainWindow::setScanNewToInbox(bool enabled) {
    m_scanNewToInbox = enabled;
    QSettings("Honeycomb", "Honeycomb").setValue("library/scanNewToInbox", enabled);
    if (m_scanner) m_scanner->setNewFilesToInbox(enabled);
    if (m_inboxQuarantineCheck) {
        m_inboxQuarantineCheck->blockSignals(true);
        m_inboxQuarantineCheck->setChecked(enabled);
        m_inboxQuarantineCheck->blockSignals(false);
    }
}

void MainWindow::applyLayoutPreset(const QString& presetName) {
    auto setPanels = [this](bool left, bool right, bool colB, bool thumbB, bool alpha, bool npArt, bool wave, bool spec, bool ql, bool stat) {
        if (m_actLeftSidebar) m_actLeftSidebar->setChecked(left);
        if (m_actRightSidebar) m_actRightSidebar->setChecked(right);
        if (m_actColBrowser) m_actColBrowser->setChecked(colB);
        if (m_actThumbBrowser) m_actThumbBrowser->setChecked(thumbB);
        if (m_actAlphaBar) m_actAlphaBar->setChecked(alpha);
        if (m_actNpArt) m_actNpArt->setChecked(npArt);
        if (m_actWaveform) m_actWaveform->setChecked(wave);
        if (m_actSpectrum) m_actSpectrum->setChecked(spec);
        if (m_actQueueLyrics) m_actQueueLyrics->setChecked(ql);
        if (m_actStatusBar) m_actStatusBar->setChecked(stat);
    };

    if (presetName == "Default") {
        setPanels(true, true, false, false, true, true, true, true, true, true);
        return;
    }
    if (presetName == "Minimal / Focus") {
        setPanels(false, false, false, false, false, false, false, false, false, false);
        return;
    }
    if (presetName == "Discovery") {
        setPanels(true, true, false, true, false, true, true, true, true, true);
        return;
    }
    if (presetName == "Tagging & Library") {
        setPanels(true, false, true, false, true, false, false, false, false, true);
        if (m_viewModeCombo) m_viewModeCombo->setCurrentIndex(2); // Track List
        return;
    }
    if (presetName == "Compact") {
        setPanels(false, true, false, false, false, true, false, false, true, false);
        return;
    }

    QSettings s("Honeycomb", "Honeycomb");
    s.beginGroup("layoutPresets/" + presetName);
    if (s.contains("left")) {
        setPanels(s.value("left", true).toBool(),
                  s.value("right", true).toBool(),
                  s.value("colB", false).toBool(),
                  s.value("thumbB", false).toBool(),
                  s.value("alpha", true).toBool(),
                  s.value("npArt", true).toBool(),
                  s.value("wave", true).toBool(),
                  s.value("spec", true).toBool(),
                  s.value("ql", true).toBool(),
                  s.value("stat", true).toBool());
    }
    s.endGroup();
}

void MainWindow::rebuildLayoutPresetsMenu(QMenu* menu) {
    if (!menu) return;
    menu->clear();

    const QStringList builtins = {"Default", "Minimal / Focus", "Discovery", "Tagging & Library", "Compact"};
    for (const QString& name : builtins) {
        connect(menu->addAction(name), &QAction::triggered, this, [this, name]() {
            applyLayoutPreset(name);
        });
    }

    QSettings s("Honeycomb", "Honeycomb");
    s.beginGroup("layoutPresets");
    const QStringList customNames = s.childGroups();
    s.endGroup();

    if (!customNames.isEmpty()) {
        menu->addSeparator();
        for (const QString& name : customNames) {
            connect(menu->addAction("★ " + name), &QAction::triggered, this, [this, name]() {
                applyLayoutPreset(name);
            });
        }
    }

    menu->addSeparator();
    connect(menu->addAction("Save Current Layout as Preset..."), &QAction::triggered, this, [this]() {
        bool ok = false;
        const QString name = QInputDialog::getText(this, "Save Workspace Preset", "Preset name:", QLineEdit::Normal, QString(), &ok);
        const QString trimmed = name.trimmed();
        if (!ok || trimmed.isEmpty()) return;
        QSettings st("Honeycomb", "Honeycomb");
        st.beginGroup("layoutPresets/" + trimmed);
        st.setValue("left", m_actLeftSidebar && m_actLeftSidebar->isChecked());
        st.setValue("right", m_actRightSidebar && m_actRightSidebar->isChecked());
        st.setValue("colB", m_colBrowser && m_colBrowser->isVisible());
        st.setValue("thumbB", m_thumbBrowser && m_thumbBrowser->isVisible());
        st.setValue("alpha", m_actAlphaBar && m_actAlphaBar->isChecked());
        st.setValue("npArt", m_actNpArt && m_actNpArt->isChecked());
        st.setValue("wave", m_actWaveform && m_actWaveform->isChecked());
        st.setValue("spec", m_actSpectrum && m_actSpectrum->isChecked());
        st.setValue("ql", m_actQueueLyrics && m_actQueueLyrics->isChecked());
        st.setValue("stat", m_actStatusBar && m_actStatusBar->isChecked());
        st.endGroup();
    });

    if (!customNames.isEmpty()) {
        QMenu* delMenu = menu->addMenu("Delete Custom Preset");
        for (const QString& name : customNames) {
            connect(delMenu->addAction(name), &QAction::triggered, this, [name]() {
                QSettings st("Honeycomb", "Honeycomb");
                st.remove("layoutPresets/" + name);
            });
        }
    }
}

void MainWindow::openScrobbleSettings() {
    ScrobbleConfig cfg = m_scrobble->config();

    QDialog dlg(this);
    dlg.setWindowTitle("Scrobbling Settings (ListenBrainz & Last.fm)");
    dlg.resize(460, 340);

    auto* root = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout();

    auto* lbEnable = new QCheckBox("Enable ListenBrainz scrobbling", &dlg);
    lbEnable->setChecked(cfg.listenBrainzEnabled);
    auto* lbToken = new QLineEdit(cfg.listenBrainzToken, &dlg);
    lbToken->setPlaceholderText("Paste ListenBrainz User Token");
    lbToken->setEchoMode(QLineEdit::PasswordEchoOnEdit);

    auto* lfmEnable = new QCheckBox("Enable Last.fm scrobbling", &dlg);
    lfmEnable->setChecked(cfg.lastFmEnabled);
    auto* lfmKey = new QLineEdit(cfg.lastFmApiKey, &dlg);
    auto* lfmSecret = new QLineEdit(cfg.lastFmApiSecret, &dlg);
    lfmSecret->setEchoMode(QLineEdit::PasswordEchoOnEdit);
    auto* lfmSession = new QLineEdit(cfg.lastFmSessionKey, &dlg);
    lfmSession->setPlaceholderText("Session key (auto-filled below or pasted)");

    form->addRow(lbEnable);
    form->addRow("ListenBrainz Token:", lbToken);
    form->addRow(new QLabel(" ", &dlg));
    form->addRow(lfmEnable);
    form->addRow("Last.fm API Key:", lfmKey);
    form->addRow("Last.fm API Secret:", lfmSecret);
    form->addRow("Last.fm Session Key:", lfmSession);

    auto* authBtn = new QPushButton("Sign In to Last.fm (Get Session Key)...", &dlg);
    form->addRow("", authBtn);
    root->addLayout(form);

    connect(authBtn, &QPushButton::clicked, &dlg, [&]() {
        if (lfmKey->text().trimmed().isEmpty() || lfmSecret->text().trimmed().isEmpty()) {
            QMessageBox::information(&dlg, "Last.fm", "Enter your Last.fm API Key and Secret first.");
            return;
        }
        bool okUser = false;
        const QString user = QInputDialog::getText(&dlg, "Last.fm Sign In", "Last.fm Username:", QLineEdit::Normal, "", &okUser);
        if (!okUser || user.trimmed().isEmpty()) return;
        bool okPass = false;
        const QString pass = QInputDialog::getText(&dlg, "Last.fm Sign In", "Last.fm Password:", QLineEdit::Password, "", &okPass);
        if (!okPass || pass.isEmpty()) return;

        authBtn->setEnabled(false);
        auto conn = std::make_shared<QMetaObject::Connection>();
        *conn = connect(m_scrobble, &ScrobbleService::lastFmSessionObtained, &dlg,
                        [&dlg, authBtn, lfmSession, conn](bool ok, const QString& val) {
                            QObject::disconnect(*conn);
                            authBtn->setEnabled(true);
                            if (ok) {
                                lfmSession->setText(val);
                                QMessageBox::information(&dlg, "Last.fm", "Signed in! Session key saved.");
                            } else {
                                QMessageBox::warning(&dlg, "Last.fm Sign In Failed", val);
                            }
                        });
        m_scrobble->fetchLastFmSession(lfmKey->text().trimmed(), lfmSecret->text().trimmed(), user.trimmed(), pass);
    });

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dlg);
    root->addWidget(btns);
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    if (dlg.exec() == QDialog::Accepted) {
        cfg.listenBrainzEnabled = lbEnable->isChecked();
        cfg.listenBrainzToken = lbToken->text().trimmed();
        cfg.lastFmEnabled = lfmEnable->isChecked();
        cfg.lastFmApiKey = lfmKey->text().trimmed();
        cfg.lastFmApiSecret = lfmSecret->text().trimmed();
        cfg.lastFmSessionKey = lfmSession->text().trimmed();
        cfg.save();
        m_scrobble->setConfig(cfg);
    }
}

void MainWindow::loadLibraryProfiles() {
    m_libraries.clear();
    QSettings s("Honeycomb", "Honeycomb");
    const QByteArray raw = s.value("libraries/profiles").toByteArray();
    if (!raw.isEmpty()) {
        const QJsonArray arr = QJsonDocument::fromJson(raw).array();
        for (const QJsonValue& v : arr) {
            const QJsonObject o = v.toObject();
            LibraryProfile p;
            p.id = o.value("id").toString();
            p.name = o.value("name").toString();
            p.dbPath = o.value("dbPath").toString();
            if (!p.id.isEmpty() && !p.name.isEmpty() && !p.dbPath.isEmpty()) {
                m_libraries.append(p);
            }
        }
    }

    bool hasDefault = false;
    for (const auto& p : m_libraries) {
        if (p.id == "default") {
            hasDefault = true;
            break;
        }
    }
    if (!hasDefault) {
        m_libraries.prepend({"default", "Main Library", m_dataDir + "/honeycomb.db"});
        saveLibraryProfiles();
    }

    m_activeLibraryId = s.value("libraries/activeId", "default").toString();
    bool validActive = false;
    for (const auto& p : m_libraries) {
        if (p.id == m_activeLibraryId) {
            validActive = true;
            break;
        }
    }
    if (!validActive) m_activeLibraryId = m_libraries.first().id;
}

void MainWindow::saveLibraryProfiles() const {
    QJsonArray arr;
    for (const auto& p : m_libraries) {
        arr.append(QJsonObject{
            {"id", p.id},
            {"name", p.name},
            {"dbPath", p.dbPath}
        });
    }
    QSettings s("Honeycomb", "Honeycomb");
    s.setValue("libraries/profiles", QJsonDocument(arr).toJson(QJsonDocument::Compact));
    s.setValue("libraries/activeId", m_activeLibraryId);
}

void MainWindow::rebuildLibraryMenu() {
    if (!m_libraryMenu || !m_libraryBtn) return;
    m_libraryMenu->clear();

    QString activeName = "Main Library";
    auto* grp = new QActionGroup(m_libraryMenu);
    for (const auto& lib : m_libraries) {
        QAction* act = m_libraryMenu->addAction("📚 " + lib.name);
        act->setCheckable(true);
        const bool isCur = (lib.id == m_activeLibraryId);
        act->setChecked(isCur);
        if (isCur) activeName = lib.name;
        grp->addAction(act);
        connect(act, &QAction::triggered, this, [this, id = lib.id]() {
            if (id != m_activeLibraryId) switchLibrary(id);
        });
    }
    m_libraryBtn->setText(activeName + " ▾");

    m_libraryMenu->addSeparator();
    connect(m_libraryMenu->addAction("New Library..."), &QAction::triggered, this, &MainWindow::onNewLibrary);
    connect(m_libraryMenu->addAction("Rename Current Library..."), &QAction::triggered, this, &MainWindow::onRenameLibrary);
    QAction* delAct = m_libraryMenu->addAction("Delete Current Library");
    delAct->setEnabled(m_activeLibraryId != "default");
    connect(delAct, &QAction::triggered, this, &MainWindow::onDeleteLibrary);
    m_libraryMenu->addSeparator();
    connect(m_libraryMenu->addAction("Manage Library Folders..."), &QAction::triggered, this, &MainWindow::openLibraryFoldersDialog);
    QAction* inboxQuarAct = m_libraryMenu->addAction("Send New Scanned Files to Inbox (Quarantine)");
    inboxQuarAct->setCheckable(true);
    inboxQuarAct->setChecked(m_scanNewToInbox);
    connect(inboxQuarAct, &QAction::toggled, this, &MainWindow::setScanNewToInbox);

    QAction* ignoreArtAct = m_libraryMenu->addAction("Ignore 'The / A / An' When Sorting");
    ignoreArtAct->setCheckable(true);
    ignoreArtAct->setChecked(Database::ignoreLeadingArticles());
    connect(ignoreArtAct, &QAction::toggled, this, [this](bool on) {
        Database::setIgnoreLeadingArticles(on);
        QSettings("Honeycomb", "Honeycomb").setValue("ui/ignoreLeadingArticles", on);
        refreshCurrentView(true);
    });

    connect(m_libraryMenu->addAction("Force Full Deep Rescan"), &QAction::triggered, this, [this]() {
        const QStringList folders = m_db.libraryFolders();
        if (folders.isEmpty()) {
            QMessageBox::information(this, "Full Deep Rescan", "No library folders configured yet.");
            return;
        }
        m_scanner->startScan(folders, false, true);
    });

    connect(m_libraryMenu->addAction("Batch Download Missing Cover Art..."), &QAction::triggered, this, &MainWindow::openBatchCoverArtDialog);
    connect(m_libraryMenu->addAction("Batch Download Missing Artist Pictures..."), &QAction::triggered, this, [this]() {
        if (!m_artistImageCache) return;
        if (m_artistImageCache->isBatchRunning()) {
            m_artistImageCache->cancelBatch();
            return;
        }
        QStringList artists = m_db.distinctValuesForField(FilterField::AlbumArtist);
        artists.append(m_db.distinctValuesForField(FilterField::Artist));
        if (m_scanStatusLabel) m_scanStatusLabel->setText("Checking missing artist pictures...");
        m_artistImageCache->fetchBatch(artists);
    });
    connect(m_libraryMenu->addAction("Identify Tracks (AcoustID Fingerprint)..."), &QAction::triggered, this, [this]() { openAcoustIdDialog(); });
    connect(m_libraryMenu->addAction("Track Highlighting Rules..."), &QAction::triggered, this, &MainWindow::openHighlightRulesDialog);
    connect(m_libraryMenu->addAction("Library Health & Duplicate Finder..."), &QAction::triggered, this, &MainWindow::openLibraryHealthDialog);
    connect(m_libraryMenu->addAction("Auto-Rate Tracks (Smart Rating Engine)..."), &QAction::triggered, this, &MainWindow::openAutoRateDialog);
    connect(m_libraryMenu->addAction("Playlist Mixer..."), &QAction::triggered, this, &MainWindow::openPlaylistMixerDialog);
    connect(m_libraryMenu->addAction("Analyze BPM (Tempo)..."), &QAction::triggered, this, [this]() { openBpmAnalyzer(); });
    connect(m_libraryMenu->addAction("Rip Audio CD..."), &QAction::triggered, this, &MainWindow::openCdRipperDialog);
    connect(m_libraryMenu->addAction("Sync to USB / Portable Device..."), &QAction::triggered, this, &MainWindow::openDeviceSyncDialog);
    m_libraryMenu->addSeparator();
    connect(m_libraryMenu->addAction("Backup Library & Settings..."), &QAction::triggered, this, &MainWindow::backupLibrary);
    connect(m_libraryMenu->addAction("Restore Library from Backup..."), &QAction::triggered, this, &MainWindow::restoreLibrary);
    connect(m_libraryMenu->addAction("Auto-Backup & Snapshots..."), &QAction::triggered, this, &MainWindow::openBackupManager);
    connect(m_libraryMenu->addAction("Optimize & Compact Database (VACUUM)..."), &QAction::triggered, this, &MainWindow::optimizeDatabase);
}

void MainWindow::switchLibrary(const QString& id) {
    QString targetDb;
    QString targetName;
    for (const auto& p : m_libraries) {
        if (p.id == id) {
            targetDb = p.dbPath;
            targetName = p.name;
            break;
        }
    }
    if (targetDb.isEmpty()) return;

    if (m_scanner->isScanning()) {
        m_scanner->cancel();
    }

    m_activeLibraryId = id;
    saveLibraryProfiles();

    m_db.open(targetDb);
    m_viewingInbox = false;
    if (m_inboxBar) m_inboxBar->setVisible(false);
    if (m_trackTable) m_trackTable->setInboxMode(false);
    m_activePlaylistId.clear();
    m_navHistory.clear();
    m_navIndex = -1;
    if (m_backBtn) m_backBtn->setEnabled(false);
    if (m_fwdBtn) m_fwdBtn->setEnabled(false);

    rebuildLibraryMenu();
    loadCollectionsSidebar();
    if (m_radioPage) m_radioPage->reload();
    if (m_podcastPage) m_podcastPage->reload();
    m_scanner->watchFolders(m_db.libraryFolders());

    if (!m_collections.isEmpty()) {
        activateCollection(m_collections.first().id);
    } else {
        refreshCurrentView(true);
    }
    m_scanStatusLabel->setText(QString("%1 — %2 tracks").arg(targetName).arg(m_db.trackCount()));
}

void MainWindow::onNewLibrary() {
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, "Create New Library",
        "Library Name (e.g., Soundtracks, Christmas Albums):",
        QLineEdit::Normal, "", &ok).trimmed();
    if (!ok || name.isEmpty()) return;

    const QString id = QUuid::createUuid().toString(QUuid::Id128).left(12);
    LibraryProfile p;
    p.id = id;
    p.name = name;
    p.dbPath = m_dataDir + "/honeycomb_" + id + ".db";
    m_libraries.append(p);
    saveLibraryProfiles();
    switchLibrary(id);

    const auto reply = QMessageBox::question(
        this, "Add Folders",
        QString("Created library \"%1\". Would you like to add music folders to it now?").arg(name));
    if (reply == QMessageBox::Yes) {
        openLibraryFoldersDialog();
    }
}

void MainWindow::onRenameLibrary() {
    for (auto& p : m_libraries) {
        if (p.id == m_activeLibraryId) {
            bool ok = false;
            const QString name = QInputDialog::getText(
                this, "Rename Library", "Library Name:", QLineEdit::Normal, p.name, &ok).trimmed();
            if (ok && !name.isEmpty()) {
                p.name = name;
                saveLibraryProfiles();
                rebuildLibraryMenu();
            }
            break;
        }
    }
}

void MainWindow::onDeleteLibrary() {
    if (m_activeLibraryId == "default") return;
    QString curName;
    QString curDb;
    int idx = -1;
    for (int i = 0; i < m_libraries.size(); ++i) {
        if (m_libraries[i].id == m_activeLibraryId) {
            curName = m_libraries[i].name;
            curDb = m_libraries[i].dbPath;
            idx = i;
            break;
        }
    }
    if (idx < 0) return;

    const auto ans = QMessageBox::question(
        this, "Delete Library",
        QString("Delete library \"%1\"? (Your audio files on disk will NOT be deleted.)").arg(curName));
    if (ans != QMessageBox::Yes) return;

    m_libraries.removeAt(idx);
    switchLibrary("default");
    if (!curDb.isEmpty() && curDb != m_dataDir + "/honeycomb.db") {
        QFile::remove(curDb);
        QFile::remove(curDb + "-wal");
        QFile::remove(curDb + "-shm");
    }
}

void MainWindow::openLibraryFoldersDialog() {
    QDialog dlg(this);
    dlg.setWindowTitle("Manage Library Folders");
    dlg.resize(540, 340);

    auto* root = new QVBoxLayout(&dlg);
    auto* info = new QLabel("Add folders from any drive or mount point. All folders below are scanned into the active library.", &dlg);
    info->setWordWrap(true);
    info->setStyleSheet("color: #9aa0b0; font-size: 12px;");
    root->addWidget(info);

    auto* list = new QListWidget(&dlg);
    auto reloadList = [&]() {
        list->clear();
        for (const QString& f : m_db.libraryFolders()) {
            list->addItem(f);
        }
    };
    reloadList();
    root->addWidget(list, 1);

    auto* inboxQuarCheck = new QCheckBox("Send newly scanned files & folders to Inbox (quarantine for tagging before moving to Library)", &dlg);
    inboxQuarCheck->setChecked(m_scanNewToInbox);
    connect(inboxQuarCheck, &QCheckBox::toggled, this, &MainWindow::setScanNewToInbox);
    root->addWidget(inboxQuarCheck);

    auto* btnRow = new QHBoxLayout();
    auto* addBtn = new QPushButton("+ Add Folder...", &dlg);
    auto* remBtn = new QPushButton("Remove Selected", &dlg);
    auto* scanBtn = new QPushButton("Rescan All", &dlg);
    auto* closeBtn = new QPushButton("Close", &dlg);
    btnRow->addWidget(addBtn);
    btnRow->addWidget(remBtn);
    btnRow->addStretch();
    btnRow->addWidget(scanBtn);
    btnRow->addWidget(closeBtn);
    root->addLayout(btnRow);

    bool changed = false;
    connect(addBtn, &QPushButton::clicked, &dlg, [&]() {
        const QString dir = QFileDialog::getExistingDirectory(
            &dlg, "Select Music Folder",
            QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
        if (dir.isEmpty()) return;
        m_db.addLibraryFolder(dir);
        reloadList();
        changed = true;
    });
    connect(remBtn, &QPushButton::clicked, &dlg, [&]() {
        auto* item = list->currentItem();
        if (!item) return;
        const QString folder = item->text();
        m_db.removeLibraryFolder(folder);
        m_db.removeTracksUnderFolder(folder);
        reloadList();
        changed = true;
    });
    connect(scanBtn, &QPushButton::clicked, &dlg, [&]() {
        const QStringList folders = m_db.libraryFolders();
        if (!folders.isEmpty()) m_scanner->startScan(folders);
        dlg.accept();
    });
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);

    dlg.exec();
    if (changed) {
        m_scanner->watchFolders(m_db.libraryFolders());
        const QStringList folders = m_db.libraryFolders();
        if (!folders.isEmpty()) {
            m_scanner->startScan(folders);
        } else {
            loadCollectionsSidebar();
            refreshCurrentView(true);
            m_scanStatusLabel->setText(QString("%1 tracks in library").arg(m_db.trackCount()));
        }
    }
}

void MainWindow::activateInbox() {
    m_viewingInbox = true;
    m_activePlaylistId.clear();
    m_activeCollectionId.clear();
    if (m_inboxBar) m_inboxBar->setVisible(true);
    if (m_trackTable) {
        m_trackTable->setActiveStaticPlaylistId(QString());
        m_trackTable->setInboxMode(true);
    }
    if (m_albumGrid) m_albumGrid->setInboxMode(true);
    closeAlbumDrawer();

    QSettings s("Honeycomb", "Honeycomb");
    const int savedMode = s.value("ui/inbox/viewMode", static_cast<int>(ViewMode::AlbumCovers)).toInt();
    const int savedSort = s.value("ui/inbox/sortOrder", static_cast<int>(SortOrder::RecentlyAdded)).toInt();
    const int savedArtSize = qBound(100, s.value("ui/inbox/artworkSize", 200).toInt(), 360);
    const bool savedGroupByFolder = s.value("ui/inbox/groupByFolder", false).toBool();

    {
        QSignalBlocker b1(m_viewModeCombo);
        const int idx = m_viewModeCombo->findData(savedMode);
        if (idx >= 0) m_viewModeCombo->setCurrentIndex(idx);
    }
    {
        QSignalBlocker b2(m_sortCombo);
        const int idx = m_sortCombo->findData(savedSort);
        if (idx >= 0) m_sortCombo->setCurrentIndex(idx);
    }
    {
        QSignalBlocker b3(m_artZoomSlider);
        m_artZoomSlider->setValue(savedArtSize);
    }
    if (m_albumGrid) m_albumGrid->setArtworkSize(savedArtSize);
    if (m_groupByFolderBtn) {
        QSignalBlocker b4(m_groupByFolderBtn);
        m_groupByFolderBtn->setChecked(savedGroupByFolder);
    }
    m_artZoomSlider->setVisible(static_cast<ViewMode>(savedMode) == ViewMode::AlbumCovers);

    for (int i = 0; i < m_sidebarList->count(); ++i) {
        auto* item = m_sidebarList->item(i);
        if (item->data(Qt::UserRole).toString() == "__inbox__") {
            m_sidebarList->setCurrentItem(item);
            break;
        }
    }
    updateCurrentTabTitle("Inbox");
    refreshCurrentView(true);
}

void MainWindow::onScanFolderToInbox() {
    const QString dir = QFileDialog::getExistingDirectory(
        this, "Select Folder to Scan into Inbox",
        QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
    if (dir.isEmpty()) return;

    activateInbox();
    m_scanner->startScan({dir}, true);
}

void MainWindow::openReplayGainScanner(const QVector<Track>& tracks) {
    if (tracks.isEmpty()) return;
    ReplayGainDialog dlg(tracks, this);
    dlg.exec();
}

void MainWindow::openDeviceSyncDialog() {
    DeviceSyncDialog dlg(&m_db, m_collections, m_playlists, this);
    dlg.exec();
}

void MainWindow::openShortcutsDialog() {
    ShortcutsDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        reloadShortcuts();
    }
}

void MainWindow::setupShortcuts() {
    auto addSc = [&](const QString& id, const QString& defKey, std::function<void()> fn) {
        auto* sc = new QShortcut(ShortcutsDialog::loadShortcut(id, defKey), this);
        sc->setContext(Qt::WindowShortcut);
        connect(sc, &QShortcut::activated, this, [this, id, fn]() {
            if (id == "play_pause" && qobject_cast<QLineEdit*>(focusWidget())) return;
            fn();
        });
        m_shortcuts.insert(id, sc);
    };

    addSc("play_pause", "Space", [this]() { activeTogglePause(); });
    addSc("next_track", "Ctrl+Right", [this]() { playNext(); });
    addSc("prev_track", "Ctrl+Left", [this]() { playPrev(); });
    addSc("vol_up", "Ctrl+Up", [this]() { m_volumeSlider->setValue(qMin(100, m_volumeSlider->value() + 5)); });
    addSc("vol_down", "Ctrl+Down", [this]() { m_volumeSlider->setValue(qMax(0, m_volumeSlider->value() - 5)); });
    addSc("seek_fwd", "Alt+Right", [this]() { activeSeekSeconds(m_currentPosSec + 10.0); });
    addSc("seek_back", "Alt+Left", [this]() { activeSeekSeconds(qMax(0.0, m_currentPosSec - 10.0)); });
    addSc("focus_search", "Ctrl+F", [this]() {
        m_searchEdit->setFocus();
        m_searchEdit->selectAll();
    });
    addSc("add_bookmark", "Ctrl+B", [this]() { addBookmarkAtCurrentPos(); });
    addSc("new_tab", "Ctrl+T", [this]() { openNewBrowseTab(); });
    addSc("close_tab", "Ctrl+W", [this]() {
        if (m_browseTabs && m_browseTabs->count() > 1) closeBrowseTab(m_browseTabs->currentIndex());
    });
    addSc("theater_mode", "F11", [this]() { enterTheaterMode(); });
    addSc("mini_player", "Ctrl+Shift+M", [this]() { enterMiniPlayer(); });
    addSc("command_palette", "Ctrl+K", [this]() { openCommandPalette(); });

    // Instant rating (Ctrl+0..Ctrl+5) and Love toggle (Ctrl+L) for currently playing track
    auto rateCurrent = [this](int rating10) {
        if (m_queueIndex < 0 || m_queueIndex >= m_queue.size()) return;
        Track& cur = m_queue[m_queueIndex];
        cur.rating = rating10;
        m_db.setTrackRating(cur.id, rating10);
        if (m_npRating) m_npRating->setRating(rating10);
        if (m_transportRating) m_transportRating->setRating(rating10);
        if (m_trackTable) m_trackTable->updateTrackRating(cur.id, rating10);
        if (m_nowPlayingPage) m_nowPlayingPage->syncRating(rating10);
        const QString stars = rating10 == 0 ? "Unrated" : QString(rating10 / 2, QChar(0x2605));
        updateStatusSelection(QString("Rated \"%1\": %2").arg(cur.title, stars));
    };
    addSc("rate_0", "Ctrl+0", [rateCurrent]() { rateCurrent(0); });
    addSc("rate_1", "Ctrl+1", [rateCurrent]() { rateCurrent(2); });
    addSc("rate_2", "Ctrl+2", [rateCurrent]() { rateCurrent(4); });
    addSc("rate_3", "Ctrl+3", [rateCurrent]() { rateCurrent(6); });
    addSc("rate_4", "Ctrl+4", [rateCurrent]() { rateCurrent(8); });
    addSc("rate_5", "Ctrl+5", [rateCurrent]() { rateCurrent(10); });
    addSc("toggle_love", "Ctrl+L", [this]() {
        if (m_queueIndex < 0 || m_queueIndex >= m_queue.size()) return;
        if (m_npLoveBtn) {
            m_npLoveBtn->toggle();
            const Track& cur = m_queue[m_queueIndex];
            updateStatusSelection(cur.isLoved
                                      ? QString("❤️ Loved \"%1\"").arg(cur.title)
                                      : QString("Removed Love from \"%1\"").arg(cur.title));
        }
    });
}

void MainWindow::reloadShortcuts() {
    for (const auto& d : ShortcutsDialog::definitions()) {
        if (m_shortcuts.contains(d.id)) {
            m_shortcuts[d.id]->setKey(ShortcutsDialog::loadShortcut(d.id, d.defaultKey));
        }
    }
}

void MainWindow::addBookmarkAtCurrentPos() {
    addBookmarkAtTime(m_currentPosSec);
}

void MainWindow::addBookmarkAtTime(double posSec) {
    if (m_queueIndex < 0 || m_queueIndex >= m_queue.size()) return;
    const Track& t = m_queue[m_queueIndex];
    bool ok = false;
    const QString defLabel = QString("Bookmark @ %1").arg(formatSec(posSec));
    const QString label = QInputDialog::getText(
        this, "Add Bookmark",
        QString("Bookmark label for \"%1\" at %2:").arg(t.title, formatSec(posSec)),
        QLineEdit::Normal, defLabel, &ok).trimmed();
    if (!ok || label.isEmpty()) return;

    m_db.addBookmark(t.path, posSec, label);
    refreshWaveformBookmarks();
    m_scanStatusLabel->setText(QString("Saved bookmark: %1").arg(label));
}

void MainWindow::refreshWaveformBookmarks() {
    if (!m_waveform) return;
    if (m_queueIndex < 0 || m_queueIndex >= m_queue.size()) {
        m_waveform->setBookmarks({});
        return;
    }
    const auto bms = m_db.loadBookmarks(m_queue[m_queueIndex].path);
    QVector<WaveformBookmark> pins;
    pins.reserve(bms.size());
    for (const auto& b : bms) {
        pins.append({b.id, b.positionSec, b.label});
    }
    m_waveform->setBookmarks(pins);
}

void MainWindow::rebuildBookmarksMenu(QMenu* menu) {
    menu->clear();
    const bool hasTrack = (m_queueIndex >= 0 && m_queueIndex < m_queue.size());
    QAction* addAct = menu->addAction("Add Bookmark at Current Time... (Ctrl+B)");
    addAct->setEnabled(hasTrack);
    connect(addAct, &QAction::triggered, this, &MainWindow::addBookmarkAtCurrentPos);

    if (!hasTrack) return;
    const auto bms = m_db.loadBookmarks(m_queue[m_queueIndex].path);
    menu->addSeparator();
    if (bms.isEmpty()) {
        QAction* none = menu->addAction("No bookmarks for this track");
        none->setEnabled(false);
        return;
    }

    for (const auto& b : bms) {
        QAction* act = menu->addAction(QString("🔖 %1  (%2)").arg(b.label, formatSec(b.positionSec)));
        connect(act, &QAction::triggered, this, [this, pos = b.positionSec]() {
            activeSeekSeconds(pos);
        });
    }
    menu->addSeparator();
    QAction* clearAct = menu->addAction("Clear Bookmarks for This Track");
    connect(clearAct, &QAction::triggered, this, [this, bms]() {
        for (const auto& b : bms) m_db.deleteBookmark(b.id);
        refreshWaveformBookmarks();
    });
}

void MainWindow::saveCurrentTabState() {
    if (!m_browseTabs || m_switchingTab) return;
    const int idx = m_browseTabs->currentIndex();
    if (idx < 0 || idx >= m_tabStates.size()) return;

    BrowseTabState& st = m_tabStates[idx];
    st.collectionId = m_activeCollectionId;
    st.playlistId = m_activePlaylistId;
    st.isNowPlaying = (m_viewStack && m_viewStack->currentWidget() == m_nowPlayingPage);
    st.isInbox = m_viewingInbox;
    st.isAudiobooks = (m_viewStack && m_viewStack->currentWidget() == m_audiobooksPage);
    st.isRadio = (m_viewStack && m_viewStack->currentWidget() == m_radioPage);
    st.isPodcasts = (m_viewStack && m_viewStack->currentWidget() == m_podcastPage);
    st.isExplorer = (m_viewStack && m_viewStack->currentWidget() == m_explorerPage);
    st.isStats = (m_viewStack && m_viewStack->currentWidget() == m_statsPage);
    st.isFolders = (m_viewStack && m_viewStack->currentWidget() == m_folderPage);
    st.searchText = m_searchEdit ? m_searchEdit->text() : QString();
    st.title = m_browseTabs->tabText(idx);
}

void MainWindow::updateCurrentTabTitle(const QString& title) {
    if (!m_browseTabs || m_switchingTab) return;
    const int idx = m_browseTabs->currentIndex();
    if (idx >= 0 && idx < m_tabStates.size()) {
        m_browseTabs->setTabText(idx, title);
        m_tabStates[idx].title = title;
        saveCurrentTabState();
    }
}

void MainWindow::openNewBrowseTab(const QString& title) {
    if (!m_browseTabs) return;
    saveCurrentTabState();
    BrowseTabState st;
    st.title = title;
    st.collectionId = !m_collections.isEmpty() ? m_collections.first().id : QString();
    m_switchingTab = true;
    m_tabStates.append(st);
    const int newIdx = m_browseTabs->addTab(title);
    m_browseTabs->setCurrentIndex(newIdx);
    m_switchingTab = false;
    restoreBrowseTab(newIdx);
}

void MainWindow::closeBrowseTab(int index) {
    if (!m_browseTabs || m_browseTabs->count() <= 1) return;
    if (index < 0 || index >= m_tabStates.size()) return;
    m_switchingTab = true;
    m_tabStates.removeAt(index);
    m_browseTabs->removeTab(index);
    m_switchingTab = false;
    restoreBrowseTab(m_browseTabs->currentIndex());
}

void MainWindow::restoreBrowseTab(int index) {
    if (index < 0 || index >= m_tabStates.size()) return;
    const BrowseTabState st = m_tabStates[index];
    m_switchingTab = true;
    if (m_searchEdit) {
        m_searchEdit->blockSignals(true);
        m_searchEdit->setText(st.searchText);
        m_searchEdit->blockSignals(false);
    }
    if (st.isNowPlaying) {
        activateNowPlaying();
    } else if (st.isInbox) {
        activateInbox();
    } else if (st.isAudiobooks) {
        activateAudiobooks();
    } else if (st.isRadio) {
        m_viewingInbox = false;
        if (m_inboxBar) m_inboxBar->setVisible(false);
        m_viewStack->setCurrentWidget(m_radioPage);
    } else if (st.isPodcasts) {
        m_viewingInbox = false;
        if (m_inboxBar) m_inboxBar->setVisible(false);
        m_viewStack->setCurrentWidget(m_podcastPage);
    } else if (st.isExplorer) {
        m_viewingInbox = false;
        if (m_inboxBar) m_inboxBar->setVisible(false);
        m_viewStack->setCurrentWidget(m_explorerPage);
    } else if (st.isStats) {
        m_viewingInbox = false;
        if (m_inboxBar) m_inboxBar->setVisible(false);
        m_statsPage->refresh();
        m_viewStack->setCurrentWidget(m_statsPage);
    } else if (st.isFolders) {
        m_viewingInbox = false;
        if (m_inboxBar) m_inboxBar->setVisible(false);
        m_folderPage->refreshRoots();
        m_viewStack->setCurrentWidget(m_folderPage);
    } else if (!st.playlistId.isEmpty()) {
        activatePlaylist(st.playlistId);
    } else if (!st.collectionId.isEmpty()) {
        activateCollection(st.collectionId);
    }
    m_switchingTab = false;
}

bool MainWindow::checkPartyModeAllowed() {
    if (!m_partyMode) return true;
    QMessageBox::information(this, "Party Mode Active",
                             "Editing and library management are locked while Party Mode is active.\n"
                             "Unlock via Panels ▾ → Unlock Party Mode...");
    return false;
}

void MainWindow::togglePartyMode() {
    if (!m_partyMode) {
        bool ok = false;
        const QString pin = QInputDialog::getText(
            this, "Enable Party Mode (Kiosk Lock)",
            "Enter a PIN to lock editing, tagging, and library management\n"
            "(guests can still browse and queue music):",
            QLineEdit::Password, "", &ok).trimmed();
        if (!ok || pin.isEmpty()) return;

        m_partyMode = true;
        m_partyPin = pin;
        if (m_actPartyMode) m_actPartyMode->setText("Unlock Party Mode...");
        if (m_libraryBtn) m_libraryBtn->setEnabled(false);
        if (m_editColBtn) m_editColBtn->setEnabled(false);
        if (m_newColBtn) m_newColBtn->setEnabled(false);
        if (m_addFolderBtn) m_addFolderBtn->setEnabled(false);
        if (m_rescanBtn) m_rescanBtn->setEnabled(false);
        updateStatusSelection("Party Mode LOCKED — Browse & Queue enabled");
    } else {
        bool ok = false;
        const QString pin = QInputDialog::getText(
            this, "Unlock Party Mode",
            "Enter Party Mode PIN to unlock:",
            QLineEdit::Password, "", &ok).trimmed();
        if (!ok) return;
        if (pin != m_partyPin) {
            QMessageBox::warning(this, "Incorrect PIN", "That PIN does not match.");
            return;
        }
        m_partyMode = false;
        m_partyPin.clear();
        if (m_actPartyMode) m_actPartyMode->setText("Party Mode (Lock UI)...");
        if (m_libraryBtn) m_libraryBtn->setEnabled(true);
        if (m_editColBtn) m_editColBtn->setEnabled(true);
        if (m_newColBtn) m_newColBtn->setEnabled(true);
        if (m_addFolderBtn) m_addFolderBtn->setEnabled(true);
        if (m_rescanBtn) m_rescanBtn->setEnabled(true);
        updateStatusSelection("Party Mode unlocked");
    }
}

void MainWindow::openBatchTagTools(const QVector<Track>& tracks) {
    if (!checkPartyModeAllowed() || tracks.isEmpty()) return;
    BatchTagToolsDialog dlg(tracks, this);
    if (dlg.exec() == QDialog::Accepted) {
        m_db.upsertTracks(dlg.updatedTracks());
        refreshCurrentView(true);
    }
}

void MainWindow::openAutoOrganize(const QVector<Track>& tracks) {
    if (!checkPartyModeAllowed() || tracks.isEmpty()) return;
    const QStringList folders = m_db.libraryFolders();
    const QString defRoot = !folders.isEmpty()
                                ? folders.first()
                                : QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    AutoOrganizeDialog dlg(tracks, &m_db, defRoot, this);
    if (dlg.exec() == QDialog::Accepted && dlg.movedCount() > 0) {
        refreshCurrentView(true);
    }
}

void MainWindow::openConverter(const QVector<Track>& tracks) {
    if (!checkPartyModeAllowed() || tracks.isEmpty()) return;
    ConvertDialog dlg(tracks, this);
    dlg.exec();
}

void MainWindow::openEqualizer() {
    EqualizerDialog dlg(m_audio, this);
    dlg.exec();
}

bool MainWindow::createBackupArchive(const QString& destPath, int* dbCountOut,
                                     bool* bundledConfOut, int* thumbCountOut) {
    if (destPath.isEmpty()) return false;
    QDir().mkpath(QFileInfo(destPath).absolutePath());

    saveSession();
    QSettings settings("Honeycomb", "Honeycomb");
    settings.sync();
    const QString confPath = settings.fileName();

    QTemporaryDir stageDir;
    if (!stageDir.isValid()) return false;

    int dbCount = 0;
    QDir dataDir(m_dataDir);
    for (const QString& f : dataDir.entryList({"*.db", "*.db-wal", "*.db-shm"}, QDir::Files)) {
        if (QFile::copy(dataDir.filePath(f), stageDir.filePath(f))) {
            ++dbCount;
        }
    }
    if (dbCount == 0) return false;

    bool bundledConf = false;
    if (!confPath.isEmpty() && QFileInfo::exists(confPath)) {
        bundledConf = QFile::copy(confPath, stageDir.filePath("Honeycomb.conf"));
    }

    int thumbCount = 0;
    const QString thumbsSrc = m_dataDir + "/collection_thumbs";
    if (QDir(thumbsSrc).exists()) {
        QDir().mkpath(stageDir.filePath("collection_thumbs"));
        QDir srcDir(thumbsSrc);
        for (const QString& tf : srcDir.entryList(QDir::Files)) {
            if (QFile::copy(srcDir.filePath(tf), stageDir.filePath("collection_thumbs/" + tf))) {
                ++thumbCount;
            }
        }
    }

    if (dbCountOut) *dbCountOut = dbCount;
    if (bundledConfOut) *bundledConfOut = bundledConf;
    if (thumbCountOut) *thumbCountOut = thumbCount;

    const int rc = QProcess::execute("tar", {"-czf", destPath, "-C", stageDir.path(), "."});
    return (rc == 0);
}

void MainWindow::backupLibrary() {
    if (!checkPartyModeAllowed()) return;
    const QString defName = QString("honeycomb-backup-%1.tar.gz")
                                .arg(QDateTime::currentDateTime().toString("yyyyMMdd-HHmm"));
    const QString dest = QFileDialog::getSaveFileName(
        this, "Backup Library & Settings",
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/" + defName,
        "Backup Archive (*.tar.gz)");
    if (dest.isEmpty()) return;

    int dbCount = 0;
    bool bundledConf = false;
    int thumbCount = 0;
    if (createBackupArchive(dest, &dbCount, &bundledConf, &thumbCount)) {
        QMessageBox::information(
            this, "Backup Complete",
            QString("Full backup saved to:\n%1\n\nIncluded:\n"
                    "• %2 database file(s) (tracks, collections, playlists, ratings, history)\n"
                    "• Preferences & settings (Honeycomb.conf): %3\n"
                    "• %4 custom collection thumbnail(s)")
                .arg(dest)
                .arg(dbCount)
                .arg(bundledConf ? "Yes" : "Not found")
                .arg(thumbCount));
    } else {
        QMessageBox::warning(this, "Backup Failed", "Could not create tar.gz backup archive.");
    }
}

bool MainWindow::restoreBackupFromFile(const QString& archive) {
    if (archive.isEmpty() || !QFileInfo::exists(archive)) return false;

    const auto ans = QMessageBox::question(
        this, "Restore Library & Settings",
        QString("Restoring from:\n%1\n\nThis will replace your current Honeycomb database(s), "
                "settings, themes, and custom collection thumbnails.\nContinue?").arg(archive),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (ans != QMessageBox::Yes) return false;

    QTemporaryDir extractDir;
    if (!extractDir.isValid()) {
        QMessageBox::warning(this, "Restore Failed", "Could not create temporary extraction directory.");
        return false;
    }

    const int rc = QProcess::execute("tar", {"-xzf", archive, "-C", extractDir.path()});
    if (rc != 0) {
        QMessageBox::warning(this, "Restore Failed", "tar reported an error while extracting the backup.");
        return false;
    }

    activeStop();
    m_db.close();

    QDir extDir(extractDir.path());
    for (const QString& f : extDir.entryList({"*.db", "*.db-wal", "*.db-shm"}, QDir::Files)) {
        const QString dst = m_dataDir + "/" + f;
        QFile::remove(dst);
        QFile::copy(extDir.filePath(f), dst);
    }

    const QString extThumbs = extractDir.filePath("collection_thumbs");
    if (QDir(extThumbs).exists()) {
        const QString dstThumbs = m_dataDir + "/collection_thumbs";
        QDir().mkpath(dstThumbs);
        QDir tDir(extThumbs);
        for (const QString& tf : tDir.entryList(QDir::Files)) {
            const QString dst = dstThumbs + "/" + tf;
            QFile::remove(dst);
            QFile::copy(tDir.filePath(tf), dst);
        }
    }

    const QString extConf = extractDir.filePath("Honeycomb.conf");
    bool restoredConf = false;
    if (QFileInfo::exists(extConf)) {
        QSettings settings("Honeycomb", "Honeycomb");
        const QString confPath = settings.fileName();
        if (!confPath.isEmpty()) {
            QDir().mkpath(QFileInfo(confPath).absolutePath());
            QFile::remove(confPath);
            restoredConf = QFile::copy(extConf, confPath);
            settings.sync();
        }
    }

    loadLibraryProfiles();
    QString activeDb = m_dataDir + "/honeycomb.db";
    for (const auto& p : m_libraries) {
        if (p.id == m_activeLibraryId) {
            activeDb = p.dbPath;
            break;
        }
    }
    m_db.open(activeDb);
    if (restoredConf) {
        ThemeManager::applySavedTheme(qApp);
        applyUiPreferences(ThemeManager::loadPreferences());
        reloadShortcuts();
    }
    rebuildLibraryMenu();
    loadCollectionsSidebar();
    if (!m_collections.isEmpty()) activateCollection(m_collections.first().id);
    m_scanStatusLabel->setText(QString("%1 tracks in library").arg(m_db.trackCount()));

    QMessageBox::information(
        this, "Restore Complete",
        QString("Library database%1 restored successfully!")
            .arg(restoredConf ? ", settings, themes, and collection thumbnails" : ""));
    return true;
}

void MainWindow::restoreLibrary() {
    if (!checkPartyModeAllowed()) return;
    const QString archive = QFileDialog::getOpenFileName(
        this, "Restore Library from Backup",
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
        "Backup Archive (*.tar.gz)");
    if (archive.isEmpty()) return;
    restoreBackupFromFile(archive);
}

void MainWindow::openBackupManager() {
    if (!checkPartyModeAllowed()) return;

    QSettings s("Honeycomb", "Honeycomb");
    const QString defDir = m_dataDir + "/backups";

    QDialog dlg(this);
    dlg.setWindowTitle("Auto-Backup & Snapshot Manager");
    dlg.resize(740, 520);
    auto* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(14, 12, 14, 12);
    lay->setSpacing(10);

    auto* enableCheck = new QCheckBox("Automatically back up library, ratings, playlists & settings on exit", &dlg);
    enableCheck->setChecked(s.value("backup/autoEnabled", false).toBool());
    lay->addWidget(enableCheck);

    auto* optsRow = new QHBoxLayout();
    auto* freqCombo = new QComboBox(&dlg);
    freqCombo->addItem("Every Exit", 0);
    freqCombo->addItem("Daily (24h)", 86400);
    freqCombo->addItem("Weekly (7d)", 604800);
    const int savedFreq = s.value("backup/frequencySec", 86400).toInt();
    const int fIdx = freqCombo->findData(savedFreq);
    if (fIdx >= 0) freqCombo->setCurrentIndex(fIdx);

    auto* keepSpin = new QSpinBox(&dlg);
    keepSpin->setRange(1, 50);
    keepSpin->setValue(s.value("backup/keepCount", 7).toInt());

    optsRow->addWidget(new QLabel("Frequency:", &dlg));
    optsRow->addWidget(freqCombo);
    optsRow->addSpacing(12);
    optsRow->addWidget(new QLabel("Keep Last:", &dlg));
    optsRow->addWidget(keepSpin);
    optsRow->addWidget(new QLabel("snapshots", &dlg));
    optsRow->addStretch();
    lay->addLayout(optsRow);

    auto* dirRow = new QHBoxLayout();
    auto* dirEdit = new QLineEdit(s.value("backup/dir", defDir).toString(), &dlg);
    auto* browseBtn = new QPushButton("Browse...", &dlg);
    auto* openDirBtn = new QPushButton("Open Folder", &dlg);
    dirRow->addWidget(new QLabel("Backup Folder:", &dlg));
    dirRow->addWidget(dirEdit, 1);
    dirRow->addWidget(browseBtn);
    dirRow->addWidget(openDirBtn);
    lay->addLayout(dirRow);

    auto* table = new QTableWidget(0, 3, &dlg);
    table->setHorizontalHeaderLabels({"Snapshot File", "Date", "Size"});
    table->verticalHeader()->setVisible(false);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    table->setShowGrid(false);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    lay->addWidget(table, 1);

    auto reloadSnapshots = [&]() {
        table->setRowCount(0);
        QDir d(dirEdit->text().trimmed());
        if (!d.exists()) return;
        const auto files = d.entryInfoList({"*.tar.gz"}, QDir::Files, QDir::Time);
        table->setRowCount(files.size());
        for (int i = 0; i < files.size(); ++i) {
            const auto& fi = files[i];
            auto* nameItem = new QTableWidgetItem(fi.fileName());
            nameItem->setData(Qt::UserRole, fi.absoluteFilePath());
            auto* dateItem = new QTableWidgetItem(fi.lastModified().toString("yyyy-MM-dd HH:mm"));
            const double mb = fi.size() / (1024.0 * 1024.0);
            auto* sizeItem = new QTableWidgetItem(
                mb >= 1.0 ? QString("%1 MB").arg(mb, 0, 'f', 2)
                          : QString("%1 KB").arg(fi.size() / 1024.0, 0, 'f', 1));
            sizeItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            table->setItem(i, 0, nameItem);
            table->setItem(i, 1, dateItem);
            table->setItem(i, 2, sizeItem);
        }
    };

    auto saveBackupPrefs = [&]() {
        QSettings cfg("Honeycomb", "Honeycomb");
        cfg.setValue("backup/autoEnabled", enableCheck->isChecked());
        cfg.setValue("backup/frequencySec", freqCombo->currentData().toInt());
        cfg.setValue("backup/keepCount", keepSpin->value());
        cfg.setValue("backup/dir", dirEdit->text().trimmed());
    };

    auto* btnRow = new QHBoxLayout();
    auto* snapNowBtn = new QPushButton("Create Snapshot Now", &dlg);
    auto* restoreBtn = new QPushButton("Restore Selected", &dlg);
    auto* deleteBtn = new QPushButton("Delete Selected", &dlg);
    auto* closeBtn = new QPushButton("Save & Close", &dlg);
    btnRow->addWidget(snapNowBtn);
    btnRow->addWidget(restoreBtn);
    btnRow->addWidget(deleteBtn);
    btnRow->addStretch();
    btnRow->addWidget(closeBtn);
    lay->addLayout(btnRow);

    connect(browseBtn, &QPushButton::clicked, &dlg, [&]() {
        const QString picked = QFileDialog::getExistingDirectory(&dlg, "Choose Backup Folder", dirEdit->text());
        if (!picked.isEmpty()) {
            dirEdit->setText(picked);
            reloadSnapshots();
        }
    });
    connect(openDirBtn, &QPushButton::clicked, &dlg, [&]() {
        const QString p = dirEdit->text().trimmed();
        QDir().mkpath(p);
        QDesktopServices::openUrl(QUrl::fromLocalFile(p));
    });
    connect(snapNowBtn, &QPushButton::clicked, &dlg, [&]() {
        saveBackupPrefs();
        const QString dirPath = dirEdit->text().trimmed();
        QDir().mkpath(dirPath);
        const QString dest = dirPath + "/" + QString("honeycomb-snapshot-%1.tar.gz")
                                                 .arg(QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss"));
        if (createBackupArchive(dest)) {
            QSettings("Honeycomb", "Honeycomb").setValue("backup/lastAutoEpoch", QDateTime::currentSecsSinceEpoch());
            reloadSnapshots();
            updateStatusSelection(QString("Snapshot created: %1").arg(QFileInfo(dest).fileName()));
        } else {
            QMessageBox::warning(&dlg, "Backup Failed", "Could not create snapshot archive.");
        }
    });
    connect(restoreBtn, &QPushButton::clicked, &dlg, [&]() {
        const int row = table->currentRow();
        if (row < 0) return;
        const QString path = table->item(row, 0)->data(Qt::UserRole).toString();
        if (restoreBackupFromFile(path)) {
            dlg.accept();
        }
    });
    connect(deleteBtn, &QPushButton::clicked, &dlg, [&]() {
        const int row = table->currentRow();
        if (row < 0) return;
        const QString path = table->item(row, 0)->data(Qt::UserRole).toString();
        if (QMessageBox::question(&dlg, "Delete Snapshot",
                                  QString("Delete backup file?\n%1").arg(QFileInfo(path).fileName()),
                                  QMessageBox::Yes | QMessageBox::Cancel) == QMessageBox::Yes) {
            QFile::remove(path);
            reloadSnapshots();
        }
    });
    connect(closeBtn, &QPushButton::clicked, &dlg, [&]() {
        saveBackupPrefs();
        dlg.accept();
    });

    reloadSnapshots();
    dlg.exec();
}

void MainWindow::runAutoBackupIfDue() {
    QSettings s("Honeycomb", "Honeycomb");
    if (!s.value("backup/autoEnabled", false).toBool()) return;

    const int freqSec = s.value("backup/frequencySec", 86400).toInt();
    const qint64 lastTs = s.value("backup/lastAutoEpoch", 0).toLongLong();
    const qint64 nowTs = QDateTime::currentSecsSinceEpoch();
    if (freqSec > 0 && lastTs > 0 && (nowTs - lastTs) < freqSec) return;

    const QString dirPath = s.value("backup/dir", m_dataDir + "/backups").toString();
    if (dirPath.isEmpty()) return;
    QDir().mkpath(dirPath);

    const QString dest = dirPath + "/" + QString("honeycomb-auto-%1.tar.gz")
                                             .arg(QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss"));
    if (createBackupArchive(dest)) {
        s.setValue("backup/lastAutoEpoch", nowTs);
        const int keepCount = qMax(1, s.value("backup/keepCount", 7).toInt());
        QDir d(dirPath);
        const auto autos = d.entryInfoList({"honeycomb-auto-*.tar.gz"}, QDir::Files, QDir::Time);
        for (int i = keepCount; i < autos.size(); ++i) {
            QFile::remove(autos[i].absoluteFilePath());
        }
    }
}

void MainWindow::openTagCleanupDialog() {
    if (!checkPartyModeAllowed()) return;
    TagCleanupDialog dlg(&m_db, this);
    dlg.exec();
    if (dlg.wasModified()) {
        loadCollectionsSidebar();
        refreshCurrentView(true);
        updateStatusSelection("Genre / Artist tags merged and library refreshed");
    }
}

void MainWindow::closeEvent(QCloseEvent* event) {
    saveSession();
    if (m_minimizeToTray && !m_forceQuit && m_trayIcon && m_trayIcon->isVisible()) {
        hide();
        event->ignore();
        return;
    }
    runAutoBackupIfDue();
    QMainWindow::closeEvent(event);
}

void MainWindow::saveSession() {
    QSettings s("Honeycomb", "Honeycomb");
    s.setValue("session/geometry", saveGeometry());
    if (m_mainSplitter) s.setValue("session/splitter", m_mainSplitter->saveState());
    s.setValue("session/activeCollectionId", m_activeCollectionId);
    s.setValue("session/activePlaylistId", m_activePlaylistId);
    s.setValue("session/queueIndex", m_queueIndex);
    s.setValue("session/positionSec", m_currentPosSec);

    QStringList qPaths;
    qPaths.reserve(m_queue.size());
    for (const Track& t : m_queue) qPaths.append(t.path);
    s.setValue("session/queuePaths", qPaths);
}

void MainWindow::restoreSession() {
    QSettings s("Honeycomb", "Honeycomb");
    const QByteArray geom = s.value("session/geometry").toByteArray();
    if (!geom.isEmpty()) restoreGeometry(geom);
    const QByteArray split = s.value("session/splitter").toByteArray();
    if (!split.isEmpty() && m_mainSplitter) m_mainSplitter->restoreState(split);

    const QString savedPl = s.value("session/activePlaylistId").toString();
    const QString savedCol = s.value("session/activeCollectionId").toString();
    if (!savedPl.isEmpty()) {
        activatePlaylist(savedPl);
    } else if (!savedCol.isEmpty()) {
        activateCollection(savedCol);
    }

    const QStringList qPaths = s.value("session/queuePaths").toStringList();
    if (!qPaths.isEmpty()) {
        const auto restored = m_db.queryTracksByPaths(qPaths);
        if (!restored.isEmpty()) {
            m_queue = restored;
            m_queueIndex = qBound(0, s.value("session/queueIndex", 0).toInt(), static_cast<int>(m_queue.size()) - 1);
            refreshQueueWidget();
            updateNowPlayingPanel(m_queue[m_queueIndex]);
        }
    }
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData() && event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void MainWindow::dropEvent(QDropEvent* event) {
    if (!event->mimeData() || !event->mimeData()->hasUrls()) return;
    static const QStringList audioExts = {
        "flac", "mp3", "ogg", "opus", "m4a", "mp4", "aac", "wav", "wv", "ape", "wma", "aiff"
    };

    QStringList droppedFiles;
    for (const QUrl& u : event->mimeData()->urls()) {
        if (!u.isLocalFile()) continue;
        const QFileInfo fi(u.toLocalFile());
        if (fi.isDir()) {
            QDirIterator it(fi.absoluteFilePath(), QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                it.next();
                if (audioExts.contains(it.fileInfo().suffix().toLower())) {
                    droppedFiles.append(it.fileInfo().absoluteFilePath());
                }
            }
        } else if (audioExts.contains(fi.suffix().toLower())) {
            droppedFiles.append(fi.absoluteFilePath());
        }
    }
    if (droppedFiles.isEmpty()) return;

    // Look up existing DB tracks first; build ad-hoc Track entries for external files
    const auto existing = m_db.queryTracksByPaths(droppedFiles);
    QHash<QString, Track> byPath;
    for (const Track& t : existing) byPath.insert(t.path, t);

    QVector<Track> toPlay;
    toPlay.reserve(droppedFiles.size());
    for (const QString& p : droppedFiles) {
        if (byPath.contains(p)) {
            toPlay.append(byPath.value(p));
        } else {
            Track t;
            t.path = p;
            t.title = QFileInfo(p).completeBaseName();
            t.format = QFileInfo(p).suffix().toUpper();
            toPlay.append(t);
        }
    }
    if (!toPlay.isEmpty()) {
        playQueue(toPlay, 0);
        updateStatusSelection(QString("Playing %1 dropped file(s)").arg(toPlay.size()));
    }
    event->acceptProposedAction();
}

void MainWindow::exportLibraryReport() {
    Collection active;
    for (const auto& c : m_collections) {
        if (c.id == m_activeCollectionId) {
            active = c;
            break;
        }
    }
    const QString reportName = active.name.isEmpty() ? QString("Honeycomb Library") : active.name;
    const QString defName = QString("honeycomb-catalog-%1.html")
                                .arg(QDateTime::currentDateTime().toString("yyyyMMdd"));
    QString selectedFilter;
    const QString dest = QFileDialog::getSaveFileName(
        this, "Export Library / Collection Report",
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/" + defName,
        "HTML Album Catalog (*.html);;CSV Track Spreadsheet (*.csv)", &selectedFilter);
    if (dest.isEmpty()) return;

    const auto rules = effectiveRules(active);
    const QString search = m_searchEdit ? m_searchEdit->text().trimmed() : QString();
    const auto sort = static_cast<SortOrder>(m_sortCombo ? m_sortCombo->currentData().toInt() : 0);
    const QVector<Track> tracks = m_db.queryTracks(rules, search, sort);
    const QVector<Album> albums = m_db.queryAlbums(rules, search, sort);

    QFile outFile(dest);
    if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QMessageBox::warning(this, "Export Failed", "Could not open destination file for writing.");
        return;
    }
    QTextStream out(&outFile);

    const bool isCsv = dest.endsWith(".csv", Qt::CaseInsensitive) || selectedFilter.contains("CSV", Qt::CaseInsensitive);
    if (isCsv) {
        auto csvEsc = [](QString s) {
            s.replace('"', "\"\"");
            return QString("\"%1\"").arg(s);
        };
        out << "Album Artist,Album,Year,Disc,Track,Title,Artist,Genre,Album Type,Composer,Publisher,Format,Bitrate,Rating,Plays,Path\n";
        for (const Track& t : tracks) {
            out << csvEsc(t.albumArtist) << ","
                << csvEsc(t.album) << ","
                << (t.year > 0 ? QString::number(t.year) : "") << ","
                << t.discNumber << ","
                << t.trackNumber << ","
                << csvEsc(t.title) << ","
                << csvEsc(t.artist) << ","
                << csvEsc(t.genre) << ","
                << csvEsc(t.albumType) << ","
                << csvEsc(t.composer) << ","
                << csvEsc(t.publisher) << ","
                << csvEsc(t.format) << ","
                << t.bitrate << ","
                << QString::number(t.rating / 2.0, 'f', 1) << ","
                << t.playCount << ","
                << csvEsc(t.path) << "\n";
        }
    } else {
        out << "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
            << "<title>" << reportName.toHtmlEscaped() << " — Honeycomb Catalog</title>"
            << "<style>"
            << "body{font-family:system-ui,-apple-system,sans-serif;background:#121318;color:#e8eaf0;margin:28px;}"
            << "h1{color:#f5a623;margin-bottom:4px;} .meta{color:#8c92a4;margin-bottom:18px;}"
            << "input{background:#1c1e26;color:#e8eaf0;border:1px solid #323646;padding:8px 12px;border-radius:6px;width:320px;margin-bottom:18px;}"
            << "table{width:100%;border-collapse:collapse;font-size:13px;}"
            << "th{text-align:left;padding:10px;border-bottom:2px solid #f5a623;color:#f5a623;}"
            << "td{padding:8px 10px;border-bottom:1px solid #242733;}"
            << "tr:hover{background:#1b1d26;}"
            << "</style></head><body>"
            << "<h1>" << reportName.toHtmlEscaped() << "</h1>"
            << "<div class=\"meta\">" << albums.size() << " albums &bull; " << tracks.size()
            << " tracks &bull; Exported " << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm") << "</div>"
            << "<input id=\"q\" placeholder=\"Filter albums, artists, types...\" oninput=\"flt()\">"
            << "<table id=\"tbl\"><thead><tr><th>Album Artist</th><th>Album</th><th>Year</th><th>Type</th><th>Tracks</th><th>Duration</th></tr></thead><tbody>\n";
        for (const Album& a : albums) {
            const qint64 mins = a.totalDurationMs / 60000;
            const qint64 secs = (a.totalDurationMs / 1000) % 60;
            out << "<tr><td>" << a.albumArtist.toHtmlEscaped()
                << "</td><td>" << a.album.toHtmlEscaped()
                << "</td><td>" << (a.year > 0 ? QString::number(a.year) : "-")
                << "</td><td>" << (a.albumType.isEmpty() ? "Studio" : a.albumType.toHtmlEscaped())
                << "</td><td>" << a.trackCount
                << "</td><td>" << QString("%1:%2").arg(mins).arg(secs, 2, 10, QChar('0'))
                << "</td></tr>\n";
        }
        out << "</tbody></table><script>"
            << "function flt(){var v=document.getElementById('q').value.toLowerCase();"
            << "document.querySelectorAll('#tbl tbody tr').forEach(function(r){"
            << "r.style.display=r.textContent.toLowerCase().indexOf(v)>=0?'':'none';});}"
            << "</script></body></html>\n";
    }
    outFile.close();
    QMessageBox::information(
        this, "Export Complete",
        QString("Exported %1 album(s) / %2 track(s) to:\n%3").arg(albums.size()).arg(tracks.size()).arg(dest));
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    auto tracksFromMime = [this](const QMimeData* mime) -> QVector<Track> {
        QVector<Track> out;
        if (!mime) return out;
        if (mime->hasFormat("application/x-honeycomb-tracks")) {
            const QString raw = QString::fromUtf8(mime->data("application/x-honeycomb-tracks"));
            const QStringList paths = raw.split('\n', Qt::SkipEmptyParts);
            if (!paths.isEmpty()) out = m_db.queryTracksByPaths(paths);
        } else if (mime->hasFormat("application/x-honeycomb-albums")) {
            const QJsonArray arr = QJsonDocument::fromJson(mime->data("application/x-honeycomb-albums")).array();
            Collection active;
            for (const auto& c : m_collections) {
                if (c.id == m_activeCollectionId) { active = c; break; }
            }
            for (const QJsonValue& v : arr) {
                const QJsonObject o = v.toObject();
                Album a;
                a.album = o.value("album").toString();
                a.albumArtist = o.value("albumArtist").toString();
                a.isCompilation = o.value("isCompilation").toBool();
                a.folderPath = o.value("folderPath").toString();
                out.append(queryTracksForAlbum(active, a));
            }
        }
        return out;
    };

    if (m_queueList && watched == m_queueList->viewport()) {
        if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove) {
            auto* de = static_cast<QDragMoveEvent*>(event);
            if (de->mimeData() && (de->mimeData()->hasFormat("application/x-honeycomb-tracks") ||
                                   de->mimeData()->hasFormat("application/x-honeycomb-albums"))) {
                de->acceptProposedAction();
                return true;
            }
        } else if (event->type() == QEvent::Drop) {
            auto* de = static_cast<QDropEvent*>(event);
            if (de->mimeData() && (de->mimeData()->hasFormat("application/x-honeycomb-tracks") ||
                                   de->mimeData()->hasFormat("application/x-honeycomb-albums"))) {
                const QVector<Track> dropped = tracksFromMime(de->mimeData());
                if (!dropped.isEmpty()) {
                    pushQueueUndoSnapshot();
                    for (const Track& t : dropped) enqueueTrack(t);
                    preloadNextGaplessTrack();
                    updateStatusSelection(QString("Queued %1 track(s)").arg(dropped.size()));
                }
                de->acceptProposedAction();
                return true;
            }
        }
    }

    if (m_sidebarList && watched == m_sidebarList->viewport()) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton) {
                m_sidebarDragStartPos = me->pos();
                m_sidebarDragColId.clear();
                QListWidgetItem* item = m_sidebarList->itemAt(me->pos());
                if (item && !item->data(Qt::UserRole + 1).toBool()) {
                    const QString id = item->data(Qt::UserRole).toString();
                    for (const auto& c : m_collections) {
                        if (c.id == id && !c.isSystem) {
                            m_sidebarDragColId = id;
                            break;
                        }
                    }
                }
            }
        } else if (event->type() == QEvent::MouseMove) {
            auto* me = static_cast<QMouseEvent*>(event);
            if ((me->buttons() & Qt::LeftButton) && !m_sidebarDragColId.isEmpty() &&
                (me->pos() - m_sidebarDragStartPos).manhattanLength() >= QApplication::startDragDistance()) {
                auto* drag = new QDrag(m_sidebarList);
                auto* mime = new QMimeData();
                mime->setData("application/x-honeycomb-collection", m_sidebarDragColId.toUtf8());
                drag->setMimeData(mime);
                m_sidebarDragColId.clear();
                drag->exec(Qt::MoveAction);
                return true;
            }
        } else if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove) {
            auto* de = static_cast<QDragMoveEvent*>(event);
            if (de->mimeData() && (de->mimeData()->hasFormat("application/x-honeycomb-tracks") ||
                                   de->mimeData()->hasFormat("application/x-honeycomb-albums"))) {
                QListWidgetItem* item = m_sidebarList->itemAt(de->position().toPoint());
                if (item && item->data(Qt::UserRole + 1).toBool()) {
                    de->acceptProposedAction();
                    return true;
                }
            } else if (de->mimeData() && de->mimeData()->hasFormat("application/x-honeycomb-collection")) {
                QListWidgetItem* item = m_sidebarList->itemAt(de->position().toPoint());
                if (item) {
                    const QString targetId = item->data(Qt::UserRole).toString();
                    if (targetId.startsWith("__col_folder__:") || targetId == "__col_root__") {
                        de->acceptProposedAction();
                        return true;
                    }
                    if (!item->data(Qt::UserRole + 1).toBool()) {
                        for (const auto& c : m_collections) {
                            if (c.id == targetId && !c.isSystem) {
                                de->acceptProposedAction();
                                return true;
                            }
                        }
                    }
                }
            }
        } else if (event->type() == QEvent::Drop) {
            auto* de = static_cast<QDropEvent*>(event);
            if (de->mimeData() && (de->mimeData()->hasFormat("application/x-honeycomb-tracks") ||
                                   de->mimeData()->hasFormat("application/x-honeycomb-albums"))) {
                QListWidgetItem* item = m_sidebarList->itemAt(de->position().toPoint());
                if (item && item->data(Qt::UserRole + 1).toBool()) {
                    const QString plId = item->data(Qt::UserRole).toString();
                    QStringList paths;
                    if (de->mimeData()->hasFormat("application/x-honeycomb-tracks")) {
                        const QString raw = QString::fromUtf8(de->mimeData()->data("application/x-honeycomb-tracks"));
                        paths = raw.split('\n', Qt::SkipEmptyParts);
                    } else {
                        for (const Track& t : tracksFromMime(de->mimeData())) paths.append(t.path);
                    }
                    if (!paths.isEmpty()) {
                        m_db.addTracksToPlaylist(plId, paths);
                        loadCollectionsSidebar();
                        if (m_activePlaylistId == plId) refreshCurrentView(false);
                        updateStatusSelection(QString("Added %1 track(s) to playlist").arg(paths.size()));
                    }
                    de->acceptProposedAction();
                    return true;
                }
            } else if (de->mimeData() && de->mimeData()->hasFormat("application/x-honeycomb-collection")) {
                QListWidgetItem* item = m_sidebarList->itemAt(de->position().toPoint());
                if (item) {
                    const QString colId = QString::fromUtf8(de->mimeData()->data("application/x-honeycomb-collection"));
                    const QString targetId = item->data(Qt::UserRole).toString();
                    if (targetId.startsWith("__col_folder__:")) {
                        moveCollectionToFolder(colId, targetId.mid(15));
                        de->acceptProposedAction();
                        return true;
                    } else if (targetId == "__col_root__") {
                        moveCollectionToFolder(colId, QString());
                        de->acceptProposedAction();
                        return true;
                    } else if (targetId != colId && !item->data(Qt::UserRole + 1).toBool()) {
                        int srcIdx = -1, dstIdx = -1;
                        for (int i = 0; i < m_collections.size(); ++i) {
                            if (m_collections[i].id == colId) srcIdx = i;
                            if (m_collections[i].id == targetId) dstIdx = i;
                        }
                        if (srcIdx >= 0 && dstIdx >= 0 && !m_collections[dstIdx].isSystem) {
                            Collection moved = m_collections.takeAt(srcIdx);
                            const QString targetFolder = m_collections[dstIdx > srcIdx ? dstIdx - 1 : dstIdx].folder;
                            const bool targetSmart = m_collections[dstIdx > srcIdx ? dstIdx - 1 : dstIdx].isSmartPlaylist;
                            if (!moved.isSmartPlaylist && !targetSmart && moved.folder != targetFolder) {
                                moved.folder = targetFolder;
                                m_db.saveCollection(moved);
                            }
                            m_collections.insert(dstIdx, moved);
                            QStringList orderedIds;
                            orderedIds.reserve(m_collections.size());
                            for (const auto& c : m_collections) orderedIds.append(c.id);
                            m_db.updateCollectionOrder(orderedIds);
                            loadCollectionsSidebar();
                            de->acceptProposedAction();
                            return true;
                        }
                    }
                }
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::toggleWebRemote() {
    if (!m_webRemote) return;
    if (!m_webRemote->isRunning()) {
        if (m_webRemote->start(8765)) {
            if (m_actWebRemote) m_actWebRemote->setText("Stop Phone / LAN Web Remote");
            QMessageBox::information(
                this, "Phone / LAN Web Remote Running",
                QString("Open this address in your phone's browser on the same Wi-Fi:\n\n%1\n\n"
                        "You can control playback, volume, queue, and search your library!")
                    .arg(m_webRemote->localUrl()));
        } else {
            QMessageBox::warning(this, "Web Remote", "Could not bind TCP port 8765.");
        }
    } else {
        m_webRemote->stop();
        if (m_actWebRemote) m_actWebRemote->setText("Phone / LAN Web Remote (Port 8765)...");
        updateStatusSelection("Web Remote stopped");
    }
}

void MainWindow::cycleAbLoop() {
    if (m_queueIndex < 0 || m_queueIndex >= m_queue.size() || m_currentDurationSec <= 1.0) return;

    if (m_loopA < 0.0) {
        m_loopA = m_currentPosSec;
        m_loopB = -1.0;
        if (m_abLoopBtn) {
            m_abLoopBtn->setText("A-");
            m_abLoopBtn->setStyleSheet("background: #3a2d14; color: #f5a623; font-weight: bold;");
        }
        updateStatusSelection(QString("Loop A set at %1 — click A-B again to set B").arg(formatSec(m_loopA)));
    } else if (m_loopB < 0.0) {
        if (m_currentPosSec > m_loopA + 0.5) {
            m_loopB = m_currentPosSec;
            if (m_abLoopBtn) {
                m_abLoopBtn->setText("A↔B");
                m_abLoopBtn->setStyleSheet("background: #f5a623; color: #101116; font-weight: bold;");
            }
            updateStatusSelection(QString("Looping %1 ↔ %2").arg(formatSec(m_loopA), formatSec(m_loopB)));
            activeSeekSeconds(m_loopA);
        } else {
            m_loopA = -1.0;
            if (m_abLoopBtn) {
                m_abLoopBtn->setText("A-B");
                m_abLoopBtn->setStyleSheet("");
            }
        }
    } else {
        m_loopA = -1.0;
        m_loopB = -1.0;
        if (m_abLoopBtn) {
            m_abLoopBtn->setText("A-B");
            m_abLoopBtn->setStyleSheet("");
        }
        updateStatusSelection("A/B Loop cleared");
    }
    if (m_waveform) m_waveform->setLoopRange(m_loopA, m_loopB);
}

void MainWindow::notifyTrackChange(const Track& t) {
    if (!m_notifyTrackChange || isActiveWindow()) return;
    const QString summary = t.title.isEmpty() ? "Now Playing" : t.title;
    const QString body = t.album.isEmpty() ? t.artist : QString("%1 — %2").arg(t.artist, t.album);

    QString artPath = artFileForHash(t.artHash);
    QPixmap artPix;
    if (m_artCache) {
        artPix = m_artCache->getFullArtwork(t.artHash, 128);
        if (artPath.isEmpty() && !artPix.isNull() && !m_artCacheDir.isEmpty()) {
            const QString tmpArt = m_artCacheDir + "/notify_cover.png";
            if (artPix.save(tmpArt, "PNG")) artPath = tmpArt;
        }
    }

    // Native freedesktop D-Bus notification (renders full album art on Plasma, GNOME, XFCE, Cinnamon, etc.)
    static quint32 lastNotifyId = 0;
    QDBusInterface notifyIface(
        "org.freedesktop.Notifications",
        "/org/freedesktop/Notifications",
        "org.freedesktop.Notifications",
        QDBusConnection::sessionBus());
    if (notifyIface.isValid()) {
        QVariantMap hints;
        hints["transient"] = true;
        hints["category"] = QStringLiteral("x-gnome.music");
        if (!artPath.isEmpty()) {
            const QString fileUri = QUrl::fromLocalFile(artPath).toString();
            hints["image-path"] = fileUri;
            hints["image_path"] = fileUri;
        }
        QDBusReply<quint32> reply = notifyIface.call(
            "Notify",
            QStringLiteral("Honeycomb"),
            lastNotifyId,
            artPath.isEmpty() ? QStringLiteral("honeycomb") : artPath,
            summary,
            body,
            QStringList(),
            hints,
            3500);
        if (reply.isValid()) {
            lastNotifyId = reply.value();
            return;
        }
    }

    if (!QStandardPaths::findExecutable("notify-send").isEmpty()) {
        QStringList args = {"-a", "Honeycomb", "-t", "3500"};
        if (!artPath.isEmpty()) {
            args << "-i" << artPath << "-h" << ("string:image-path:" + QUrl::fromLocalFile(artPath).toString());
        }
        args << summary << body;
        QProcess::startDetached("notify-send", args);
    } else if (m_trayIcon && m_trayIcon->isVisible()) {
        if (!artPix.isNull()) {
            m_trayIcon->showMessage(summary, body, QIcon(artPix), 3500);
        } else {
            m_trayIcon->showMessage(summary, body, QSystemTrayIcon::Information, 3500);
        }
    }
}

void MainWindow::openCustomTagsDialog() {
    if (!checkPartyModeAllowed()) return;
    CustomTagsDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        if (m_thumbBrowser) m_thumbBrowser->reloadCategories();
        refreshCurrentView(true);
    }
}

void MainWindow::assignCustomTagToTracks(const QVector<Track>& tracks) {
    if (!checkPartyModeAllowed() || tracks.isEmpty()) return;
    const auto defs = CustomTagsManager::loadCustomTags();
    if (defs.isEmpty()) {
        openCustomTagsDialog();
        return;
    }

    QStringList names;
    for (const auto& d : defs) names.append(d.name);

    bool ok = false;
    const QString tagName = QInputDialog::getItem(
        this, "Set Custom Tag",
        QString("Choose Custom Tag for %1 track(s):").arg(tracks.size()),
        names, 0, false, &ok);
    if (!ok || tagName.isEmpty()) return;

    const QString curVal = tracks.first().customTags.value(tagName);
    const QString val = QInputDialog::getText(
        this, QString("Set \"%1\"").arg(tagName),
        QString("Value for \"%1\" (leave blank to clear):").arg(tagName),
        QLineEdit::Normal, curVal, &ok);
    if (!ok) return;

    QStringList paths;
    paths.reserve(tracks.size());
    for (const Track& t : tracks) paths.append(t.path);
    m_db.setCustomTagForPaths(paths, tagName, val.trimmed());
    refreshCurrentView(true);
    updateStatusSelection(QString("Set custom tag \"%1\" on %2 track(s)").arg(tagName).arg(tracks.size()));
}

void MainWindow::openCommandPalette() {
    CommandPaletteDialog dlg(&m_db, m_collections, m_playlists, this);
    if (dlg.exec() != QDialog::Accepted) return;
    const auto res = dlg.selectedResult();
    switch (res.type) {
    case CommandPaletteDialog::ResultType::Action:
        if (res.id == "theater") enterTheaterMode();
        else if (res.id == "duplicates") openDuplicateFinder();
        else if (res.id == "radio") {
            if (m_queueIndex >= 0 && m_queueIndex < m_queue.size()) playMoreLikeThis(m_queue[m_queueIndex]);
        } else if (res.id == "stats") {
            if (m_statsPage && m_viewStack) {
                m_statsPage->refresh();
                m_viewStack->setCurrentWidget(m_statsPage);
            }
        } else if (res.id == "inbox") activateInbox();
        else if (res.id == "scan_inbox") onScanFolderToInbox();
        else if (res.id == "rescan") {
            const QStringList folders = m_db.libraryFolders();
            if (!folders.isEmpty()) m_scanner->startScan(folders);
        } else if (res.id == "eq") openEqualizer();
        else if (res.id == "export_catalog") exportLibraryReport();
        else if (res.id == "web_remote") toggleWebRemote();
        else if (res.id == "settings") openAppearanceDialog();
        break;
    case CommandPaletteDialog::ResultType::CollectionItem:
        activateCollection(res.id);
        break;
    case CommandPaletteDialog::ResultType::PlaylistItem:
        activatePlaylist(res.id);
        break;
    case CommandPaletteDialog::ResultType::AlbumItem: {
        const auto tracks = m_db.queryTracks(RuleGroup{}, QString(), SortOrder::AlbumArtistYear,
                                             res.album.album, res.album.albumArtist);
        if (!tracks.isEmpty()) playQueue(tracks, 0);
        break;
    }
    case CommandPaletteDialog::ResultType::TrackItem:
        if (!res.track.path.isEmpty()) playQueue({res.track}, 0);
        break;
    case CommandPaletteDialog::ResultType::None:
        break;
    }
}

void MainWindow::openDuplicateFinder() {
    DuplicateFinderDialog dlg(&m_db, this);
    dlg.exec();
    if (dlg.libraryModified()) {
        loadCollectionsSidebar();
        refreshCurrentView(true);
        if (m_scanStatusLabel) m_scanStatusLabel->setText(QString("%1 tracks in library").arg(m_db.trackCount()));
    }
}

QStringList MainWindow::findAlbumExtraFiles(const QString& sampleTrackPath) const {
    QStringList docs;
    QStringList images;
    if (sampleTrackPath.isEmpty() || sampleTrackPath.startsWith("cue://") ||
        sampleTrackPath.startsWith("http", Qt::CaseInsensitive)) {
        return docs;
    }
    QString realPath = sampleTrackPath;
    const int cuePos = realPath.indexOf("#cue=");
    if (cuePos > 0) realPath = realPath.left(cuePos);

    const QDir albumDir = QFileInfo(realPath).absoluteDir();
    if (!albumDir.exists()) return docs;

    const QStringList docFilters = {"*.pdf", "*.txt", "*.log", "*.nfo", "*.md"};
    const QStringList imgFilters = {"*.jpg", "*.jpeg", "*.png", "*.webp", "*.bmp"};
    QSet<QString> seen;

    auto collectDir = [&](const QDir& d) {
        if (!d.exists()) return;
        for (const QFileInfo& fi : d.entryInfoList(docFilters, QDir::Files, QDir::Name)) {
            const QString abs = fi.absoluteFilePath();
            if (!seen.contains(abs)) {
                seen.insert(abs);
                docs.append(abs);
            }
        }
        for (const QFileInfo& fi : d.entryInfoList(imgFilters, QDir::Files, QDir::Name)) {
            const QString abs = fi.absoluteFilePath();
            if (!seen.contains(abs)) {
                seen.insert(abs);
                images.append(abs);
            }
        }
    };

    auto collectWithSubfolders = [&](const QDir& base) {
        collectDir(base);
        const char* subNames[] = {"Art", "Artwork", "Scans", "Covers", "Booklet", "Liner Notes",
                                  "art", "artwork", "scans", "covers", "booklet"};
        for (const char* sub : subNames) {
            QDir sd(base.filePath(QString::fromLatin1(sub)));
            if (sd.exists()) collectDir(sd);
        }
    };

    collectWithSubfolders(albumDir);

    // Also check parent folder if track lives inside a CD 1 / Disc 1 subfolder
    const QString dn = albumDir.dirName();
    if (dn.contains("cd", Qt::CaseInsensitive) || dn.contains("disc", Qt::CaseInsensitive) ||
        dn.contains("disk", Qt::CaseInsensitive)) {
        QDir parentDir = albumDir;
        if (parentDir.cdUp()) collectWithSubfolders(parentDir);
    }

    // Only surface images if there are documents OR more than 1 image (i.e. extra scans beyond a single cover.jpg)
    QStringList out = docs;
    if (!docs.isEmpty() || images.size() > 1) {
        out.append(images);
    } else if (images.size() == 1) {
        const QString base = QFileInfo(images.first()).baseName().toLower();
        if (base != "cover" && base != "folder" && base != "front") {
            out.append(images);
        }
    }
    return out;
}

void MainWindow::openBookletOrNotes(const QStringList& files) {
    if (files.isEmpty()) return;
    AlbumExtrasDialog dlg(files, QString(), this);
    dlg.exec();
}

void MainWindow::startSmartRadioFromAlbum(const Album& album) {
    Collection active;
    if (!m_viewingInbox) {
        for (const auto& c : m_collections) {
            if (c.id == m_activeCollectionId) {
                active = c;
                break;
            }
        }
    }
    const auto tracks = queryTracksForAlbum(active, album);
    if (!tracks.isEmpty()) {
        playMoreLikeThis(tracks.first());
    }
}

void MainWindow::saveShiftedLrcOffset(int64_t offsetMs) {
    if (m_queueIndex < 0 || m_queueIndex >= m_queue.size()) return;
    if (!m_currentLyrics.isSynced || m_currentLyrics.lines.isEmpty()) return;

    const Track& t = m_queue[m_queueIndex];
    if (t.path.isEmpty() || t.path.startsWith("cue://") || t.path.contains("#cue=") ||
        t.path.startsWith("http", Qt::CaseInsensitive)) {
        QMessageBox::warning(this, "Cannot Save .lrc", "Synced .lrc files can only be saved for local audio files.");
        return;
    }

    const QFileInfo fi(t.path);
    const QString lrcPath = fi.absoluteDir().filePath(fi.completeBaseName() + ".lrc");

    QStringList outLines;
    for (auto& ln : m_currentLyrics.lines) {
        ln.timeMs = qMax<int64_t>(0, ln.timeMs - offsetMs);
        const int64_t totalCs = ln.timeMs / 10;
        const int64_t mins = totalCs / 6000;
        const int64_t secs = (totalCs / 100) % 60;
        const int64_t cs = totalCs % 100;
        outLines.append(QString("[%1:%2.%3]%4")
                            .arg(mins, 2, 10, QChar('0'))
                            .arg(secs, 2, 10, QChar('0'))
                            .arg(cs, 2, 10, QChar('0'))
                            .arg(ln.text));
    }

    QFile outFile(lrcPath);
    if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QMessageBox::warning(this, "Save Failed", QString("Could not write %1").arg(lrcPath));
        return;
    }
    outFile.write(outLines.join('\n').toUtf8());
    outFile.close();

    m_lyricsOffsetMs = 0;
    if (m_nowPlayingPage) m_nowPlayingPage->resetLyricsOffset();
    if (m_theater) {
        m_theater->setLyricsOffsetMs(0);
        m_theater->setTrack(t, m_currentLyrics);
    }
    updateStatusSelection(QString("Saved shifted lyrics timing to %1").arg(QFileInfo(lrcPath).fileName()));
}

void MainWindow::optimizeDatabase() {
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const Database::OptimizeResult res = m_db.optimizeAndCompact();
    QApplication::restoreOverrideCursor();

    const double beforeMb = static_cast<double>(res.bytesBefore) / (1024.0 * 1024.0);
    const double afterMb = static_cast<double>(res.bytesAfter) / (1024.0 * 1024.0);
    const double savedMb = qMax(0.0, beforeMb - afterMb);

    if (res.ok) {
        QMessageBox::information(
            this, "Database Integrity & Optimization",
            QString("<b>Integrity Check:</b> %1<br>"
                    "<b>Size Before:</b> %2 MB<br>"
                    "<b>Size After (VACUUM + ANALYZE):</b> %3 MB<br>"
                    "<b>Space Reclaimed:</b> %4 MB")
                .arg(res.integrity.toHtmlEscaped())
                .arg(beforeMb, 0, 'f', 2)
                .arg(afterMb, 0, 'f', 2)
                .arg(savedMb, 0, 'f', 2));
        updateStatusSelection(QString("Database optimized (%1 MB → %2 MB)").arg(beforeMb, 0, 'f', 2).arg(afterMb, 0, 'f', 2));
    } else {
        QMessageBox::warning(
            this, "Database Optimization Failed",
            QString("Integrity / Optimization result: %1").arg(res.integrity));
    }
}

void MainWindow::copyTracksToFolder(const QVector<Track>& tracks) {
    if (tracks.isEmpty()) return;

    const QString destRoot = QFileDialog::getExistingDirectory(
        this, QString("Copy %1 Track(s) to Folder...").arg(tracks.size()),
        QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
    if (destRoot.isEmpty()) return;

    auto sanitize = [](QString s) -> QString {
        s = s.trimmed();
        if (s.isEmpty()) return "Unknown";
        static const QRegularExpression bad(R"([\\/:*?"<>|])");
        s.replace(bad, "_");
        return s;
    };

    QProgressDialog progress("Copying tracks...", "Cancel", 0, tracks.size(), this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(300);

    int copied = 0;
    int skipped = 0;
    int failed = 0;

    for (int i = 0; i < tracks.size(); ++i) {
        if (progress.wasCanceled()) break;
        const Track& t = tracks[i];
        progress.setValue(i);
        progress.setLabelText(QString("Copying %1 / %2: %3").arg(i + 1).arg(tracks.size()).arg(t.title));

        QString srcPath = t.path;
        if (srcPath.startsWith("cue://") || srcPath.contains("#cue=")) {
            ++skipped;
            continue;
        }
        const QFileInfo srcFi(srcPath);
        if (!srcFi.exists() || !srcFi.isFile()) {
            ++failed;
            continue;
        }

        const QString artistDir = sanitize(!t.albumArtist.isEmpty() ? t.albumArtist : t.artist);
        const QString albumDir = sanitize(t.album);
        const QString targetDir = QDir(destRoot).filePath(artistDir + "/" + albumDir);
        QDir().mkpath(targetDir);

        const QString dstPath = QDir(targetDir).filePath(srcFi.fileName());
        if (QFile::exists(dstPath)) {
            ++skipped;
            continue;
        }
        if (QFile::copy(srcPath, dstPath)) {
            ++copied;
        } else {
            ++failed;
        }
    }
    progress.setValue(tracks.size());

    updateStatusSelection(QString("Copied %1 track(s) to %2 (%3 skipped, %4 failed)")
                              .arg(copied).arg(destRoot).arg(skipped).arg(failed));
    QMessageBox::information(
        this, "Copy Complete",
        QString("Copied <b>%1</b> track(s) to:<br>%2<br><br>Skipped (already existed / virtual): %3<br>Failed: %4")
            .arg(copied).arg(destRoot.toHtmlEscaped()).arg(skipped).arg(failed));
}

void MainWindow::exportEmbeddedArtToFolders() {
    const auto ans = QMessageBox::question(
        this, "Export Embedded Art to cover.jpg",
        "Scan all library album folders and export embedded album art as cover.jpg "
        "in every folder that doesn't already have a cover.jpg / folder.jpg file?");
    if (ans != QMessageBox::Yes) return;

    const QVector<Track> allTracks = m_db.queryTracks(
        RuleGroup{}, QString{}, SortOrder::AlbumArtistYear, QString{}, QString{}, 0, LimitOrder::Random);
    QHash<QString, QString> folderToHash;
    for (const Track& t : allTracks) {
        if (t.artHash.isEmpty() || t.path.startsWith("cue://") || t.path.contains("#cue=")) continue;
        const QString dir = QFileInfo(t.path).absolutePath();
        if (!dir.isEmpty() && !folderToHash.contains(dir)) {
            folderToHash.insert(dir, t.artHash);
        }
    }

    QProgressDialog progress("Exporting cover.jpg to album folders...", "Cancel", 0, folderToHash.size(), this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(300);

    int exported = 0;
    int skipped = 0;
    int idx = 0;
    for (auto it = folderToHash.cbegin(); it != folderToHash.cend(); ++it, ++idx) {
        if (progress.wasCanceled()) break;
        progress.setValue(idx);
        const QDir d(it.key());
        if (!d.exists()) { ++skipped; continue; }

        bool hasCover = false;
        for (const char* name : {"cover.jpg", "cover.jpeg", "cover.png", "folder.jpg", "folder.png"}) {
            if (d.exists(QString::fromLatin1(name))) { hasCover = true; break; }
        }
        if (hasCover) { ++skipped; continue; }

        const QString cached = artFileForHash(it.value());
        if (cached.isEmpty() || !QFile::exists(cached)) { ++skipped; continue; }

        QImage img(cached);
        if (!img.isNull() && img.save(d.filePath("cover.jpg"), "JPEG", 92)) {
            ++exported;
        } else {
            ++skipped;
        }
    }
    progress.setValue(folderToHash.size());

    updateStatusSelection(QString("Exported cover.jpg to %1 album folder(s) (%2 skipped)").arg(exported).arg(skipped));
    QMessageBox::information(
        this, "Export Embedded Art Complete",
        QString("Exported <b>cover.jpg</b> to <b>%1</b> album folder(s).<br>Skipped (already had cover or no art): %2")
            .arg(exported).arg(skipped));
}

void MainWindow::embedFolderArtIntoFiles() {
    const auto ans = QMessageBox::question(
        this, "Embed Local Folder Art into Audio Files",
        "Scan library tracks that are missing embedded cover art, look for cover.jpg / folder.jpg / front.jpg "
        "in their album folder, and embed the artwork directly into the audio files?");
    if (ans != QMessageBox::Yes) return;

    const QVector<Track> allTracks = m_db.queryTracks(
        RuleGroup{}, QString{}, SortOrder::AlbumArtistYear, QString{}, QString{}, 0, LimitOrder::Random);
    QVector<Track> missing;
    for (const Track& t : allTracks) {
        if (t.artHash.isEmpty() && !t.path.startsWith("cue://") && !t.path.contains("#cue=")) {
            missing.append(t);
        }
    }
    if (missing.isEmpty()) {
        QMessageBox::information(this, "Embed Folder Art", "All library tracks already have cover art!");
        return;
    }

    QProgressDialog progress("Embedding local folder art into audio files...", "Cancel", 0, missing.size(), this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(300);

    QHash<QString, QString> folderCoverCache;
    QHash<QString, QByteArray> coverBytesCache;
    QHash<QString, QString> coverHashCache;
    QVector<Track> updated;
    int embedded = 0;

    auto findFolderCover = [&](const QString& dirPath) -> QString {
        if (folderCoverCache.contains(dirPath)) return folderCoverCache.value(dirPath);
        static const QStringList names = {
            "cover.jpg", "cover.jpeg", "cover.png",
            "folder.jpg", "folder.jpeg", "folder.png",
            "front.jpg", "front.jpeg", "front.png"
        };
        auto searchDir = [](const QDir& d) -> QString {
            for (const QString& n : names) {
                if (d.exists(n)) return d.filePath(n);
            }
            const auto entries = d.entryInfoList({"*.jpg", "*.jpeg", "*.png"}, QDir::Files);
            for (const QFileInfo& fi : entries) {
                const QString low = fi.fileName().toLower();
                if (low.contains("cover") || low.contains("folder") || low.contains("front")) {
                    return fi.absoluteFilePath();
                }
            }
            return {};
        };
        QString found = searchDir(QDir(dirPath));
        if (found.isEmpty()) {
            QDir parent(dirPath);
            if (parent.cdUp()) {
                found = searchDir(parent);
            }
        }
        folderCoverCache.insert(dirPath, found);
        return found;
    };

    for (int i = 0; i < missing.size(); ++i) {
        if (progress.wasCanceled()) break;
        progress.setValue(i);
        Track t = missing[i];
        const QString dir = QFileInfo(t.path).absolutePath();
        const QString coverPath = findFolderCover(dir);
        if (coverPath.isEmpty()) continue;

        if (!coverBytesCache.contains(coverPath)) {
            QFile f(coverPath);
            if (f.open(QIODevice::ReadOnly)) {
                const QByteArray bytes = f.readAll();
                const QString h = saveArtBytesToCache(bytes, m_artCacheDir);
                coverBytesCache.insert(coverPath, bytes);
                coverHashCache.insert(coverPath, h);
            } else {
                coverBytesCache.insert(coverPath, QByteArray());
                coverHashCache.insert(coverPath, QString());
            }
        }
        const QByteArray bytes = coverBytesCache.value(coverPath);
        const QString newHash = coverHashCache.value(coverPath);
        if (bytes.isEmpty() || newHash.isEmpty()) continue;

        const QString ext = QFileInfo(coverPath).suffix().toLower();
        const QString mime = (ext == "png") ? "image/png" : "image/jpeg";
        if (writeEmbeddedCoverArt(t.path, false, bytes, mime)) {
            t.artHash = newHash;
            updated.append(t);
            ++embedded;
        }
    }
    progress.setValue(missing.size());

    if (!updated.isEmpty()) {
        m_db.updateTracksTags(updated);
        refreshCurrentView(false);
    }

    updateStatusSelection(QString("Embedded folder art into %1 audio file(s)").arg(embedded));
    QMessageBox::information(
        this, "Embed Folder Art Complete",
        QString("Embedded local folder artwork into <b>%1</b> of %2 track(s) that were missing art.")
            .arg(embedded).arg(missing.size()));
}

void MainWindow::openAudioIntegrityDialog(const QVector<Track>& tracks) {
    QVector<Track> target = tracks;
    if (target.isEmpty()) {
        target = m_db.queryTracks(
            RuleGroup{}, QString{}, SortOrder::AlbumArtistYear, QString{}, QString{}, 0, LimitOrder::Random);
    }
    if (target.isEmpty()) {
        QMessageBox::information(this, "Verify Audio Integrity", "No tracks in library to verify.");
        return;
    }
    AudioIntegrityDialog dlg(target, this);
    dlg.exec();
}

void MainWindow::openBatchArtistLinksDialog() {
    QStringList artists = m_db.distinctValuesForField(FilterField::AlbumArtist);
    artists.append(m_db.distinctValuesForField(FilterField::Artist));
    BatchArtistLinksDialog dlg(&m_db, artists, this);
    dlg.exec();
    if (m_artistsView && m_viewStack && m_viewStack->currentWidget() == m_artistsView) {
        refreshCurrentView(false);
    }
}

void MainWindow::openCratePickerDialog() {
    CratePickerDialog dlg(&m_db, m_artCache, this);
    connect(&dlg, &CratePickerDialog::playAlbumRequested, this, [this](const Album& alb) {
        const auto tracks = queryTracksForAlbum(Collection{}, alb);
        if (!tracks.isEmpty()) playQueue(tracks, 0);
    });
    connect(&dlg, &CratePickerDialog::queueAlbumRequested, this, [this](const Album& alb) {
        const auto tracks = queryTracksForAlbum(Collection{}, alb);
        for (const auto& t : tracks) enqueueTrack(t);
        if (!tracks.isEmpty()) {
            updateStatusSelection(QString("Queued \"%1\" (%2 tracks)").arg(alb.album).arg(tracks.size()));
        }
    });
    dlg.exec();
}

void MainWindow::openIncompleteAlbumsDialog() {
    const QVector<Track> allTracks = m_db.queryTracks(
        RuleGroup{}, QString{}, SortOrder::AlbumArtistYear, QString{}, QString{}, 0, LimitOrder::Random);
    IncompleteAlbumsDialog dlg(allTracks, this);
    connect(&dlg, &IncompleteAlbumsDialog::editTracksRequested, this, [this](const QVector<Track>& tracks) {
        if (!tracks.isEmpty()) openTagEditor(tracks);
    });
    dlg.exec();
}

void MainWindow::syncRatingsToAudioFiles() {
    const auto ans = QMessageBox::question(
        this, "Sync Ratings, Love & Play Counts to Audio Files",
        "Write standard FMPS_RATING, RATING (0–100), PLAY_COUNT, and LOVED tags into every rated, loved, "
        "or played audio file in your library so your curation is permanently backed up inside the files?");
    if (ans != QMessageBox::Yes) return;

    const QVector<Track> allTracks = m_db.queryTracks(
        RuleGroup{}, QString{}, SortOrder::AlbumArtistYear, QString{}, QString{}, 0, LimitOrder::Random);
    QVector<Track> toSync;
    for (const Track& t : allTracks) {
        if ((t.rating > 0 || t.playCount > 0 || t.isLoved) &&
            !t.path.startsWith("cue://") && !t.path.contains("#cue=")) {
            toSync.append(t);
        }
    }
    if (toSync.isEmpty()) {
        QMessageBox::information(this, "Sync Ratings & Play Counts",
                                 "No rated, loved, or played tracks found to sync yet.");
        return;
    }

    QProgressDialog progress("Writing ratings & play counts to audio files...", "Cancel", 0, toSync.size(), this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(300);

    int written = 0;
    int failed = 0;
    for (int i = 0; i < toSync.size(); ++i) {
        if (progress.wasCanceled()) break;
        progress.setValue(i);
        const Track& t = toSync[i];

        const QByteArray pathUtf8 = t.path.toUtf8();
        TagLib::FileRef ref(pathUtf8.constData());
        if (ref.isNull() || !ref.file()) {
            ++failed;
            continue;
        }
        TagLib::PropertyMap props = ref.file()->properties();
        if (t.rating > 0) {
            const double fmps = static_cast<double>(t.rating) / 10.0;
            const int pct = t.rating * 10;
            props.replace("FMPS_RATING", TagLib::StringList(TagLib::String(QString::number(fmps, 'f', 1).toStdString())));
            props.replace("RATING", TagLib::StringList(TagLib::String(QString::number(pct).toStdString())));
        }
        if (t.playCount > 0) {
            props.replace("PLAY_COUNT", TagLib::StringList(TagLib::String(QString::number(t.playCount).toStdString())));
        }
        if (t.isLoved) {
            props.replace("LOVED", TagLib::StringList(TagLib::String("1")));
        }
        ref.file()->setProperties(props);
        if (ref.file()->save()) ++written;
        else ++failed;
    }
    progress.setValue(toSync.size());

    updateStatusSelection(QString("Synced ratings/play counts to %1 audio file(s) (%2 failed)").arg(written).arg(failed));
    QMessageBox::information(
        this, "Sync Complete",
        QString("Wrote FMPS_RATING / RATING / PLAY_COUNT / LOVED tags to <b>%1</b> audio file(s).<br>Failed / unsupported: %2")
            .arg(written).arg(failed));
}

void MainWindow::openQueueStyleDialog() {
    QueueStyleDialog dlg(m_queueStyle, this);
    connect(&dlg, &QueueStyleDialog::configChangedLive, this, [this](const QueueDisplayConfig& cfg) {
        m_queueStyle = cfg;
        refreshQueueWidget();
        if (m_nowPlayingPage) m_nowPlayingPage->setQueueStyle(cfg);
    });
    if (dlg.exec() == QDialog::Accepted) {
        m_queueStyle = dlg.config();
        refreshQueueWidget();
        if (m_nowPlayingPage) m_nowPlayingPage->setQueueStyle(m_queueStyle);
    }
}

void MainWindow::openArtistInArtistView(const QString& artistName) {
    const QString clean = artistName.trimmed();
    if (clean.isEmpty() || !m_artistsView) return;

    m_viewingInbox = false;
    if (m_inboxBar) m_inboxBar->setVisible(false);
    m_activePlaylistId.clear();
    if (m_activeCollectionId.isEmpty() && !m_collections.isEmpty()) {
        m_activeCollectionId = m_collections.first().id;
    }
    if (m_searchEdit && !m_searchEdit->text().isEmpty()) {
        m_searchEdit->blockSignals(true);
        m_searchEdit->clear();
        m_searchEdit->blockSignals(false);
    }
    if (m_viewModeCombo) {
        const int idx = m_viewModeCombo->findData(static_cast<int>(ViewMode::Artists));
        if (idx >= 0) {
            m_viewModeCombo->blockSignals(true);
            m_viewModeCombo->setCurrentIndex(idx);
            m_viewModeCombo->blockSignals(false);
        }
    }
    closeAlbumDrawer();
    refreshCurrentView(false);
    m_artistsView->jumpToArtist(clean);
}

} // namespace honeycomb
