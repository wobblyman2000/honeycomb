# Honeycomb User Guide (v5.0.0)

**Honeycomb** is a high-performance Linux music library manager and audiophile audio player built with Qt 6, SQLite, TagLib, and libmpv. It is designed for large local collections with rich visual browsing, deep metadata tools, and bit-accurate playback.

> You can also browse and search this entire guide directly inside Honeycomb via **Help → Honeycomb User Guide...** (or press **`F1`**).

---

## 1. Overview & Interface Layout

- **Top Menu Bar** (`Ctrl+M` to toggle): File, Edit, View, Controls, Tools, and Help menus.
- **Left Sidebar (Library & Navigation)**: Now Playing, Inbox, Smart Collections, Standard Playlists, Audiobooks, Internet Radio, Podcasts, Music Explorer, Listening Stats, and Folder Tree.
- **Multi-Tab Browsing Bar**: Open multiple independent tabs (`Ctrl+T` / `Ctrl+W`) and **drag tabs left/right to reorder** them. Each tab remembers its own collection, search text, and view mode.
- **Center Workspace**: Displays the active view (Album Covers Grid, Album & Tracks, Artist View, Tracks Table, or dedicated pages) plus optional **Column Browser**, **Thumbnail Browser**, **A–Z Jump Bar**, and slide-out **Album Track Drawer**.
- **Right Sidebar (Now Playing & Queue)**: Current album cover, artist logo, track metadata, audio format badge, interactive star rating, ❤️ Love toggle, clickable waveform seekbar, and tabs for **Play Queue**, **Lyrics**, and **Track Details / Artist Bio**.
- **Bottom Transport Bar**: Play/Pause, Previous/Next, Stop, Seekbar, Volume, Stereo Peak VU Meter, Spectrum Visualizer, 3-state Shuffle, Repeat, A–B Loop, Equalizer, and Compact/Mini/Theater mode launchers.
- **Preferences (`Edit → Preferences`)**: Color themes, custom UI font family & size, table row density, square vs. rounded covers, toggleable album cover format badges (`FLAC`, `24/96`, `DSD`), and panel visibility.
- **Adaptive Panel Tinting**: Now Playing sidebar subtly tints to match the dominant color of the current album cover.
- **Quick Command Palette (`Ctrl+K`)**: Fuzzy-search and trigger any Honeycomb action, view, or tool from the keyboard.

---

## 2. Libraries, Inbox & Scanning

- **Multi-Library Profiles**: Maintain separate SQLite databases (e.g., *Main Music*, *Soundtracks*, *Classical*) from the Library menu. Deleting a library profile never deletes audio files on disk.
- **Manage Library Folders (`File → Manage Library Folders...`)**: Add folders from any local drive, external USB disk, or NAS mount.
- **Fast Incremental Rescan**: Skips unchanged files using mtime/size stamps for ultra-fast rescans.
- **Force Full Deep Rescan**: Re-reads all tags, embedded artwork, and audio properties.
- **Live File Watcher**: Watches library folders automatically for newly added or modified files.
- **CUE Sheet Support**: Supports single-file album images (`.flac + .cue`, `.wav + .cue`) and multi-file EAC `.cue` sheets (skipping 1-track-per-file entries so real audio tags are preserved).
- **Inbox (Quarantine Workflow)**: Send newly scanned files to Inbox, browse them with **full view switching** (Album Covers, Album & Tracks, Artist View, Tracks Table), clean up tags/covers, then right-click → **Move to Library (Promote)**. Normal library rescans preserve Inbox tracks.
- **Backup & Restore (`File → Backup / Restore...`)**: Back up and restore your database, playlists, collections, and settings.
- **Optimize & Compact Database (`File → Optimize & Compact Database (VACUUM)...`)**: Runs SQLite `PRAGMA integrity_check`, WAL checkpoint truncation, `VACUUM`, and `ANALYZE` to verify integrity, reclaim disk space, and optimize query speed.

---

## 3. Views & Browsing Modes

### Album Covers Grid
- High-resolution cover wall with zoom slider and `Ctrl+MouseWheel` scaling.
- Optional **Format Badges** (`FLAC`, `24/96`, `DSD`, multi-disc count) and **Album Group Headers** (A–Z, Decade, Album Type via `View → Show Album Group Headers`).
- **Single-click** an album to open the slide-out **Album Track Drawer** (tracklist, disc subtitles, play buttons, ratings, and **Booklet / Liner Notes / EAC Log Viewer** for `.pdf`, `.log`, `.txt`, `.nfo` files).
- **Double-click** to play immediately; `Ctrl+Click` / `Shift+Click` to multi-select albums for batch actions.

### Album & Tracks View
- Shows each album's cover on the left alongside its complete tracklist, disc headers, durations, and ratings on the right.

### Enhanced Artist View (Large Covers + Band Members)
- **Left Artist Browser**: Circular portraits, live filter box, and sort selector (**A–Z**, **Most Albums**, **Most Tracks**) with live artist count.
- **Artist Hero Banner**: Large circular portrait, Band Logo (with automatic frosted-light contrast for dark transparent PNGs), chronological year span (e.g. `1973–2014`), album/track counts, total listening duration, top genres, and Play All / Shuffle / Queue / Picture / Logo buttons.
- **Bidirectional Band Members & Related Artists Strip**:
  - Clickable pills grouped by **Members**, **Member of**, and **Related** artists. Click any highlighted pill to jump straight to that artist's page!
  - **`+ Link Member / Band`**: Manually link band members, solo careers, or side projects (with library autocomplete + optional role).
  - **`✨ Fetch Members`**: 1-click **MusicBrainz** lookup to automatically import band members & associated bands.
  - Also auto-imports `BAND_MEMBERS`, `INVOLVEDPEOPLE`, and `RELATED_ARTISTS` tags during library scans.
- **Dynamic Album-Type Filter Pills**: Live counts for the selected artist (e.g., `All (14)`, `Studio (8)`, `Live (3)`, `Compilation (2)`, `Box Set (1)`, plus custom types).
- **Large Album Covers (Default) vs. Tracks Toggle**: Defaults to large album covers (`120px–360px` via slider or `Ctrl+Wheel`) with the **exact same full context menu and Album Track Drawer** as Album View. Sort by Year ↑, Year ↓, Title A–Z, **Group by Type**, or **Group by Decade**, or switch to **☰ Tracks** anytime.

### Tracks Table, Column Browser, Thumbnail Browser & Folder Tree
- **Tracks Table**: Sortable spreadsheet with customizable columns, inline star ratings, ❤️ Love toggles, and batch right-click menu.
- **Column Browser**: Cascading multi-column drill-down (Genre → Artist → Album).
- **Thumbnail Browser**: Horizontal visual artist/album filter strip.
- **Folder Tree Page**: Browse directly by filesystem directory structure.
- **A–Z Jump Bar**: Single-click alphabetical jump bar.

---

## 4. Collections, Smart Playlists & Highlighting

- **Smart Collections & Rule Builder**: Multi-condition AND/OR rule groups (Artist, Album, Genre, Year, Rating, Play Count, Bitrate, Format, Duration, Album Type, Mood, Composer, Path, Loved, Custom Tags, etc.) with **Track Count**, **Total Duration (minutes)**, or **Total Size (MB)** limits.
- **Standard Playlists**: Drag-and-drop tracks/albums, reorder, and `.m3u` / `.m3u8` import/export.
- **Playlist Mixer (`Tools → Playlist Mixer...`)**: Blend multiple playlists, genres, or artists with custom percentage weights.
- **Track Highlighting Rules (`Edit → Track Highlighting Rules...`)**: Color-code tracks dynamically based on metadata/quality rules.
- **Custom / Virtual Tags (`Edit → Custom / Virtual Tags...`)**: Create custom tags and use them across views and Smart Collections.

---

## 5. Playback Engine & Audiophile Audio

- **libmpv Engine**: Gapless playback for FLAC, ALAC, WAV, AIFF, DSD/DSF/DFF, WavPack, APE, Opus, Ogg Vorbis, MP3, AAC/M4A, and WMA with real-time format/sample-rate/bit-depth readout.
- **ReplayGain & Smart Gain**: Supports Off, Track Gain, Album Gain, and **Smart Gain** (Album Gain for sequential album playback, Track Gain for shuffled/mixed queues), plus pre-amp and clipping protection.
- **10-Band Equalizer (`Controls → 10-Band Equalizer...`)**: Built-in and custom presets.
- **DSP Effects & Sleep Timer (`Controls → DSP Effects & Sleep Timer...`)**: Crossfade, Pitch/Tempo, Stereo Widening, Mono downmix, Silence Skip, and Sleep Timer.
- **3-State Shuffle**: Off, Shuffle Tracks, and **Shuffle Albums**.
- **Repeat Modes**: Off, Repeat Queue, Repeat Track.
- **Native A–B Loop**: Seamlessly loop any section of a track.
- **Stop After Current Track (`Ctrl+Shift+S`)** and **Timestamp Bookmarks (`Ctrl+B`)**.
- **Visual Metering**: Stereo Peak VU Meter, FFT Spectrum Visualizer, and clickable Waveform Seekbar.

---

## 6. Play Queue & Auto-DJ

- **Drag-and-Drop Reordering**, **Queue Undo (`Ctrl+Shift+Z`)**, **Live Queue Search Filter**, **Save Queue as Playlist**, **Shuffle Queue**, **Trim Played**, and **Clear Queue**.
- **Auto-DJ (`Controls → Auto-DJ Settings...`)**: Automatically refills the queue using customizable rules.
- **Play More Like This / Album Smart Radio**: Generates an instant related-tracks queue from any track or album.

---

## 7. Tagging, Organization & Conversion

- **Advanced Tag Editor**: Single or multi-track editing (`<Keep>` for mixed values), Composer/Publisher/Grouping/Comment/Mood/BPM fields with autocomplete, Cover Art tools (Paste, Save, Pick from Album Folder, Search Online, dimensions readout, **Drag-and-Drop image files onto the dialog**), Lyrics tab, Quick Fix & Revert, and per-track Rating column.
- **Raw Tag Inspector**: Inspect all raw tag frames in any audio file.
- **Auto-Tag Online (MusicBrainz)** & **Auto-Tag from Filename**.
- **Batch Tag Tools**: Copy Field → Field, Swap Fields, Strip/Trim, Regex Find & Replace, and Smart Case.
- **AcoustID Fingerprinting (`Tools → Identify Tracks...`)**: Acoustic waveform matching via `fpcalc`.
- **Combine N Albums into Multi-Disc Album**: Unify separate CD1/CD2 albums into a single multi-disc release with optional Disc Subtitles.
- **Auto-Organize / File Renamer**: Template-based file renaming/moving with live preview.
- **Quick Copy Album(s) to Folder...**: Right-click album(s) → **Tools → Copy Album(s) to Folder...** to copy cleanly to `<Dest>/<Artist>/<Album>/`.
- **Audio Format Converter**: Transcode via `ffmpeg` to FLAC, MP3, Opus, AAC, or WAV preserving tags and artwork.

---

## 8. Artwork, Artist Pictures & Band Logos

- **Pick Cover from Album Folder...**: Visual thumbnail gallery scanning the album folder, parent folder, and `Art` / `Artwork` / `Scans` / `Covers` / `Booklet` / `CD1` / `CD2` subfolders.
- **Search Cover Art Online** & **Batch Download Missing Cover Art**.
- **Batch Artwork Sync (`Tools`)**:
  - **Export Embedded Art → cover.jpg (Album Folders)...**
  - **Embed Local Folder Art (cover.jpg) → Audio Files...**
- **Artist Portraits**: Auto-fetched, manual **Change Picture...**, and **Batch Download Missing Artist Pictures**.
- **Artist / Band Logos**: Shown in **Artist View Banner**, **Right Now Playing Sidebar**, and **Theater Mode**. Supports manual **Set Logo...**, **Batch Download Missing Artist Logos (TheAudioDB)**, auto-discovery of `logo.*` / `*logo*.*` up to the grandparent artist folder, and **automatic frosted-light contrast pills for dark transparent PNG logos**.

---

## 9. Lyrics, Theater Mode & Player Modes

- **Lyrics**: Local `.lrc`, embedded lyrics, **LRCLIB** auto-fetch, **Live Synced Lyrics Offset (`±0.5s`) & Save**, and **Synced Lyrics Editor**.
- **Theater Mode (`F11`)**: Full-screen display with blurred fanart backdrop, artist logo, large cover art, synced lyrics, artist slideshow, and **4 reactive procedural visualizers** (`V` to cycle: Circular Spectrum, Aurora Waves, Starfield, Oscilloscope).
- **Full Now Playing Page**, **Mini Player (`Ctrl+Shift+M`)**, and **Compact Player Mode**.

---

## 10. Audiobooks, Internet Radio & Podcasts

- **Audiobooks**: Per-track resume memory, progress tracking, and timestamp bookmarks.
- **Internet Radio**: Live audio streams, directory search, and saved favorite stations.
- **Podcasts**: RSS feed subscriptions, episode lists, show notes, and resume playback.

---

## 11. Analysis, Library Health & Statistics

- **ReplayGain Scanner** (Track & Album gain tagging).
- **Dynamic Range & Loudness Analyzer** (Right-click album → **Tools → Analyze Dynamic Range & Loudness (LUFS / DR)...**): EBU R128 Integrated LUFS, Loudness Range (LRA / LU), True Peak (dBTP), and album averages via `ffmpeg`.
- **BPM (Tempo) Analyzer**.
- **Duplicate Track Finder & Quality Comparator**: Side-by-side lossless/lossy format comparison.
- **Library Health & Missing Tracks** & **Auto-Rate Smart Rating Engine**.
- **Listening Statistics, Play History, Year in Review**, and **HTML / CSV Library Report Export**.

---

## 12. CD Ripping, Device Sync & External Services

- **Audio CD Ripper** (`File → Rip Audio CD...`).
- **USB / Portable Device Sync** (`File → Sync to USB / Portable Device...`).
- **Mobile Web Remote (PWA)**: Control Honeycomb from your phone or tablet over local Wi-Fi.
- **Last.fm & ListenBrainz Scrobbling** and **MPRIS2** Linux desktop media integration.

---

## 13. Keyboard Shortcuts Reference

| Shortcut | Action |
|---|---|
| `Space` | Play / Pause |
| `Ctrl+Right` / `Ctrl+Left` | Next / Previous Track |
| `Ctrl+Up` / `Ctrl+Down` | Volume Up / Down |
| `Alt+Right` / `Alt+Left` | Seek Forward / Backward 10s |
| `Ctrl+1` – `Ctrl+5` | Rate current track 1–5 stars |
| `Ctrl+0` | Clear rating on current track |
| `Ctrl+L` | Toggle ❤️ Love on current track |
| `Ctrl+F` | Focus library search |
| `Ctrl+K` | Open Quick Command Palette |
| `Ctrl+J` | Jump to playing track |
| `Ctrl+B` | Add timestamp Bookmark |
| `Ctrl+Shift+S` | Toggle Stop After Current Track |
| `Ctrl+Shift+Z` | Undo last Queue change |
| `Ctrl+T` / `Ctrl+W` | New / Close Browse Tab |
| `Ctrl+M` | Show / Hide Menu Bar |
| `F11` | Theater Mode (`V` cycles visualizers) |
| `Ctrl+Shift+M` | Mini Player |
| `F1` | Open Honeycomb User Guide |

---

## 14. Data Locations on Linux

- **Database & Artwork/Logo Caches**: `~/.local/share/Honeycomb/` (`honeycomb.db`, `art_cache/`, `artist_images/`, `artist_logos/`)
- **Settings & Shortcuts**: `~/.config/Honeycomb/Honeycomb.conf`
