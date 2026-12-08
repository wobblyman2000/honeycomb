cmake_minimum_required(VERSION 3.20)
project(Honeycomb VERSION 5.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Concurrent DBus Network)
find_package(PkgConfig REQUIRED)

pkg_check_modules(TAGLIB REQUIRED IMPORTED_TARGET taglib)
pkg_check_modules(SQLITE3 REQUIRED IMPORTED_TARGET sqlite3)
pkg_check_modules(MPV REQUIRED IMPORTED_TARGET mpv)

add_executable(honeycomb
    src/main.cpp
    src/core/FilterRule.cpp
    src/core/CustomTagsManager.h
    src/core/CustomTagsManager.cpp
    src/core/EmbeddedArtHelper.h
    src/core/EmbeddedArtHelper.cpp
    src/db/Database.cpp
    src/scanner/LibraryScanner.cpp
    src/audio/AudioEngine.cpp
    src/cast/CastDevice.h
    src/cast/CastDiscovery.h
    src/cast/CastDiscovery.cpp
    src/cast/CastMediaServer.h
    src/cast/CastMediaServer.cpp
    src/cast/CastController.h
    src/cast/CastController.cpp
    src/services/ScrobbleService.h
    src/services/ScrobbleService.cpp
    src/services/LyricsFetcher.h
    src/services/LyricsFetcher.cpp
    src/services/ArtistBioFetcher.h
    src/services/ArtistBioFetcher.cpp
    src/services/ArtistImageCache.h
    src/services/ArtistImageCache.cpp
    src/services/WebRemoteServer.h
    src/services/WebRemoteServer.cpp
    src/linux/MprisService.h
    src/linux/MprisService.cpp
    src/ui/ArtCache.cpp
    src/ui/ColumnBrowser.cpp
    src/ui/ThumbnailBrowser.h
    src/ui/ThumbnailBrowser.cpp
    src/ui/CustomTagsDialog.h
    src/ui/CustomTagsDialog.cpp
    src/ui/StarRatingWidget.h
    src/ui/WaveformWidget.h
    src/ui/WaveformWidget.cpp
    src/ui/SpectrumWidget.h
    src/ui/SpectrumWidget.cpp
    src/ui/LyricsReader.h
    src/ui/LyricsEditorDialog.h
    src/ui/LyricsEditorDialog.cpp
    src/ui/TheaterWindow.h
    src/ui/TheaterWindow.cpp
    src/ui/MiniPlayerWindow.h
    src/ui/MiniPlayerWindow.cpp
    src/ui/CompactPlayerWindow.h
    src/ui/CompactPlayerWindow.cpp
    src/ui/AlbumExtrasDialog.h
    src/ui/AlbumExtrasDialog.cpp
    src/ui/AlbumGridView.cpp
    src/ui/AlbumTracksView.cpp
    src/ui/TrackTableView.cpp
    src/ui/ArtistsView.h
    src/ui/ArtistsView.cpp
    src/ui/AcoustIdDialog.h
    src/ui/AcoustIdDialog.cpp
    src/ui/HelpDialog.h
    src/ui/HelpDialog.cpp
    src/ui/AudioIntegrityDialog.h
    src/ui/AudioIntegrityDialog.cpp
    src/ui/BatchArtistLinksDialog.h
    src/ui/BatchArtistLinksDialog.cpp
    src/ui/CratePickerDialog.h
    src/ui/CratePickerDialog.cpp
    src/ui/IncompleteAlbumsDialog.h
    src/ui/IncompleteAlbumsDialog.cpp
    src/ui/QueueStyleDialog.h
    src/ui/QueueStyleDialog.cpp
    src/ui/HighlightRulesDialog.h
    src/ui/HighlightRulesDialog.cpp
    src/ui/RuleBuilderDialog.cpp
    src/ui/AutoDjDialog.h
    src/ui/AutoDjDialog.cpp
    src/ui/AutoRateDialog.h
    src/ui/AutoRateDialog.cpp
    src/ui/PlaylistMixerDialog.h
    src/ui/PlaylistMixerDialog.cpp
    src/ui/NowPlayingPage.h
    src/ui/NowPlayingPage.cpp
    src/ui/BpmAnalyzerDialog.h
    src/ui/BpmAnalyzerDialog.cpp
    src/ui/TagCleanupDialog.h
    src/ui/TagCleanupDialog.cpp
    src/ui/TagEditorDialog.h
    src/ui/TagEditorDialog.cpp
    src/ui/TagInspectorDialog.h
    src/ui/TagInspectorDialog.cpp
    src/ui/CdRipperDialog.h
    src/ui/CdRipperDialog.cpp
    src/ui/AutoTagDialog.h
    src/ui/AutoTagDialog.cpp
    src/ui/AutoTagFilenameDialog.h
    src/ui/AutoTagFilenameDialog.cpp
    src/ui/BatchTagToolsDialog.h
    src/ui/BatchTagToolsDialog.cpp
    src/ui/AutoOrganizeDialog.h
    src/ui/AutoOrganizeDialog.cpp
    src/ui/ConvertDialog.h
    src/ui/ConvertDialog.cpp
    src/ui/EqualizerDialog.h
    src/ui/EqualizerDialog.cpp
    src/ui/DspSleepDialog.h
    src/ui/DspSleepDialog.cpp
    src/ui/LibraryHealthDialog.h
    src/ui/LibraryHealthDialog.cpp
    src/ui/AudiobooksPage.h
    src/ui/AudiobooksPage.cpp
    src/ui/CoverArtDialog.h
    src/ui/CoverArtDialog.cpp
    src/ui/BatchCoverArtDialog.h
    src/ui/BatchCoverArtDialog.cpp
    src/ui/DuplicateFinderDialog.h
    src/ui/DuplicateFinderDialog.cpp
    src/ui/CommandPaletteDialog.h
    src/ui/CommandPaletteDialog.cpp
    src/ui/DynamicRangeDialog.h
    src/ui/DynamicRangeDialog.cpp
    src/ui/RadioPodcastPages.h
    src/ui/RadioPodcastPages.cpp
    src/ui/MusicExplorerPage.h
    src/ui/MusicExplorerPage.cpp
    src/ui/StatsHistoryPage.h
    src/ui/StatsHistoryPage.cpp
    src/ui/FolderTreePage.h
    src/ui/FolderTreePage.cpp
    src/ui/ReplayGainDialog.h
    src/ui/ReplayGainDialog.cpp
    src/ui/DeviceSyncDialog.h
    src/ui/DeviceSyncDialog.cpp
    src/ui/ThemeManager.h
    src/ui/ThemeManager.cpp
    src/ui/AppearanceDialog.h
    src/ui/AppearanceDialog.cpp
    src/ui/ShortcutsDialog.h
    src/ui/ShortcutsDialog.cpp
    src/ui/MainWindow.cpp
)

target_include_directories(honeycomb PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(honeycomb PRIVATE
    Qt6::Widgets
    Qt6::Concurrent
    Qt6::DBus
    Qt6::Network
    PkgConfig::TAGLIB
    PkgConfig::SQLITE3
    PkgConfig::MPV
)

target_compile_options(honeycomb PRIVATE -Wall -Wextra -Wpedantic)
