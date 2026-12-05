#include "HelpDialog.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QRegularExpression>
#include <QSplitter>
#include <QTextDocument>
#include <QVBoxLayout>

namespace honeycomb {

namespace {

QString wrapHtml(const QString& title, const QString& body) {
    return QString(R"HTML(
<html>
<head>
<style>
body {
    background-color: #141720;
    color: #dfe4f2;
    font-family: sans-serif;
    font-size: 13px;
    line-height: 1.55;
    margin: 14px 18px;
}
h1 {
    color: #f5a623;
    font-size: 21px;
    margin-top: 0;
    margin-bottom: 10px;
    border-bottom: 1px solid #2a2f42;
    padding-bottom: 6px;
}
h2 {
    color: #ffd07a;
    font-size: 15px;
    margin-top: 18px;
    margin-bottom: 6px;
}
h3 {
    color: #9ec5fe;
    font-size: 13px;
    margin-top: 12px;
    margin-bottom: 4px;
}
p { margin: 6px 0; }
ul, ol { margin-top: 4px; margin-bottom: 8px; padding-left: 20px; }
li { margin: 4px 0; }
code {
    background-color: #202536;
    color: #ffd07a;
    padding: 1px 5px;
    border-radius: 4px;
    font-family: monospace;
    font-size: 12px;
}
.tip {
    background-color: #1b2234;
    border-left: 3px solid #f5a623;
    padding: 8px 12px;
    margin: 10px 0;
    color: #d6ddef;
}
table {
    border-collapse: collapse;
    width: 100%;
    margin: 8px 0 12px 0;
}
th {
    background-color: #1e2333;
    color: #f5a623;
    text-align: left;
    padding: 6px 10px;
    border: 1px solid #2b3146;
}
td {
    padding: 6px 10px;
    border: 1px solid #262b3d;
    vertical-align: top;
}
</style>
</head>
<body>
<h1>%1</h1>
%2
</body>
</html>
)HTML").arg(title, body);
}

QString stripHtmlToPlain(const QString& html) {
    QTextDocument doc;
    doc.setHtml(html);
    return doc.toPlainText();
}

} // namespace

HelpDialog::HelpDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(QString("Honeycomb %1 — User Guide & Feature Documentation").arg(qApp->applicationVersion()));
    resize(1080, 740);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    // Top bar
    auto* topBar = new QHBoxLayout();
    auto* titleLbl = new QLabel(QString("🍯 Honeycomb %1 — Complete User Guide").arg(qApp->applicationVersion()), this);
    titleLbl->setStyleSheet("font-size: 16px; font-weight: 700; color: #f5a623;");
    m_prevBtn = new QPushButton("◀ Previous", this);
    m_nextBtn = new QPushButton("Next ▶", this);
    auto* closeBtn = new QPushButton("Close", this);
    topBar->addWidget(titleLbl);
    topBar->addStretch(1);
    topBar->addWidget(m_prevBtn);
    topBar->addWidget(m_nextBtn);
    topBar->addWidget(closeBtn);
    root->addLayout(topBar);

    auto* splitter = new QSplitter(Qt::Horizontal, this);

    // Left: Search + Table of Contents
    auto* leftPane = new QWidget(splitter);
    auto* leftLay = new QVBoxLayout(leftPane);
    leftLay->setContentsMargins(0, 0, 4, 0);
    leftLay->setSpacing(6);

    m_searchEdit = new QLineEdit(leftPane);
    m_searchEdit->setPlaceholderText("Search documentation...");
    m_searchEdit->setClearButtonEnabled(true);
    leftLay->addWidget(m_searchEdit);

    m_tocList = new QListWidget(leftPane);
    m_tocList->setSpacing(2);
    m_tocList->setStyleSheet(
        "QListWidget { background: #161923; border: 1px solid #262b3d; border-radius: 6px; padding: 4px; }"
        "QListWidget::item { padding: 7px 8px; border-radius: 4px; }"
        "QListWidget::item:selected { background: #f5a623; color: #12141c; font-weight: 700; }");
    leftLay->addWidget(m_tocList, 1);

    // Right: HTML Documentation Browser
    m_browser = new QTextBrowser(splitter);
    m_browser->setOpenExternalLinks(true);
    m_browser->setStyleSheet("QTextBrowser { background: #141720; border: 1px solid #262b3d; border-radius: 6px; }");

    splitter->addWidget(leftPane);
    splitter->addWidget(m_browser);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 3);
    splitter->setSizes({280, 780});
    root->addWidget(splitter, 1);

    buildSections();
    filterSections(QString());

    connect(m_searchEdit, &QLineEdit::textChanged, this, &HelpDialog::filterSections);
    connect(m_tocList, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && row < m_visibleIndices.size()) {
            showSection(m_visibleIndices[row], m_searchEdit->text().trimmed());
        }
        m_prevBtn->setEnabled(row > 0);
        m_nextBtn->setEnabled(row >= 0 && row < m_tocList->count() - 1);
    });
    connect(m_prevBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_tocList->currentRow();
        if (r > 0) m_tocList->setCurrentRow(r - 1);
    });
    connect(m_nextBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_tocList->currentRow();
        if (r >= 0 && r < m_tocList->count() - 1) m_tocList->setCurrentRow(r + 1);
    });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    if (m_tocList->count() > 0) {
        m_tocList->setCurrentRow(0);
    }
}

void HelpDialog::buildSections() {
    auto add = [&](const QString& icon, const QString& title, const QString& body) {
        Section s;
        s.icon = icon;
        s.title = title;
        s.htmlBody = body;
        s.plainSearchText = (title + " " + stripHtmlToPlain(body)).toLower();
        m_sections.append(s);
    };

    // 1. Overview & Interface Layout
    add("🏠", "1. Overview & Interface Layout", R"HTML(
<p><b>Honeycomb</b> is a high-performance Linux music library manager and audiophile audio player built with Qt 6, SQLite, TagLib, and libmpv. It is designed for large local collections with rich visual browsing, deep metadata tools, and bit-accurate playback.</p>

<h2>Main Window Layout</h2>
<ul>
  <li><b>Top Menu Bar</b> (toggle anytime with <code>Ctrl+M</code>): File, Edit, View, Controls, Tools, and Help menus.</li>
  <li><b>Left Sidebar (Library &amp; Navigation)</b>: Quick access to Now Playing, Inbox, Smart Collections, Standard Playlists, Audiobooks, Internet Radio, Podcasts, Music Explorer, Listening Stats, and Folder Tree.</li>
  <li><b>Multi-Tab Browsing Bar</b>: Open multiple independent browse tabs (<code>Ctrl+T</code> to open, <code>Ctrl+W</code> to close) and <b>drag tabs left/right to reorder</b> them. Each tab remembers its own collection, search query, and view mode.</li>
  <li><b>Center Workspace</b>: Displays the active view (Album Covers Grid, Album &amp; Tracks, Artist View, Tracks Table, or dedicated pages) plus optional collapsible <b>Column Browser</b>, <b>Thumbnail Browser</b>, <b>A–Z Jump Bar</b>, and bottom slide-out <b>Album Track Drawer</b>.</li>
  <li><b>Right Sidebar (Now Playing &amp; Queue)</b>: Shows current album cover, artist logo, track metadata, audio format badge, interactive star rating, ❤️ Love button, live waveform seekbar, and tabs for <b>Play Queue</b>, <b>Lyrics</b>, and <b>Track Details / Artist Bio</b>.</li>
  <li><b>Bottom Transport Bar</b>: Play/Pause, Previous/Next, Stop, Seekbar with elapsed/remaining time, Volume slider, Stereo Peak VU Meter, Spectrum Visualizer, 3-state Shuffle, Repeat, A–B Loop, Equalizer, and Compact/Mini/Theater mode launchers.</li>
</ul>

<h2>Themes, Appearance &amp; Command Palette</h2>
<ul>
  <li><b>Preferences (<code>Edit → Preferences</code>)</b>: Choose built-in color themes, customize UI font family &amp; size, adjust table row density, toggle square vs. rounded album covers, toggle album cover format badges (<code>FLAC</code>, <code>24/96</code>, <code>DSD</code>), and show/hide panels.</li>
  <li><b>Adaptive Panel Tinting</b>: The Now Playing sidebar subtly tints to match the dominant color of the currently playing album cover.</li>
  <li><b>Quick Command Palette (<code>Ctrl+K</code>)</b>: Fuzzy-search and trigger any Honeycomb action, view, tool, or setting straight from your keyboard.</li>
</ul>
)HTML");

    // 2. Libraries, Inbox & Scanning
    add("📚", "2. Libraries, Inbox & Scanning", R"HTML(
<h2>Multi-Library Profiles</h2>
<p>Maintain completely separate databases (e.g., <i>Main Music</i>, <i>Soundtracks</i>, <i>Classical</i>, <i>Christmas</i>) from the Library switcher menu. Each library has its own folders, playlists, play counts, and collections. Deleting a library profile never deletes audio files on disk.</p>

<h2>Library Folders &amp; Scanning</h2>
<ul>
  <li><b>Manage Library Folders (<code>File → Manage Library Folders...</code>)</b>: Add folders from any local drive, external USB disk, or NAS mount point.</li>
  <li><b>Fast Incremental Rescan</b>: Uses file modification timestamps and sizes to skip unchanged files, scanning massive libraries in seconds.</li>
  <li><b>Force Full Deep Rescan</b>: Re-reads every tag, embedded artwork, and technical property across all files.</li>
  <li><b>Live File Watcher</b>: Automatically watches library folders for newly added or updated tracks.</li>
  <li><b>CUE Sheet Support</b>: Supports both single-file album images (<code>.flac + .cue</code>, <code>.wav + .cue</code>) and multi-file EAC <code>.cue</code> sheets (automatically skipping 1-track-per-file entries so real FLAC/MP3 tags are preserved).</li>
</ul>

<h2>Inbox (Quarantine &amp; Tagging Workflow)</h2>
<ul>
  <li>Enable <b>Send newly scanned files to Inbox</b> in Library Folders to quarantine new downloads/rips before they enter your main library.</li>
  <li><b>Full View Switching inside Inbox</b>: Browse your Inbox using Album Covers Grid, Album &amp; Tracks, Artist View, or Tracks Table with full sorting, cover zoom, Tag Editor, Combine Multi-Disc, and artwork pickers.</li>
  <li>Right-click tracks or albums in Inbox and choose <b>Move to Library (Promote)</b> once their tags and covers are clean.</li>
  <li>Normal library rescans strictly preserve Inbox tracks.</li>
</ul>

<h2>Backup, Restore &amp; Database Maintenance</h2>
<ul>
  <li><b>Backup Library &amp; Settings (<code>File → Backup...</code>)</b>: Exports your SQLite database, playlists, custom collections, and preferences to a safe backup archive.</li>
  <li><b>Restore Library from Backup</b>: Restores a previous backup cleanly.</li>
  <li><b>Optimize &amp; Compact Database (<code>File → Optimize &amp; Compact Database (VACUUM)...</code>)</b>: Runs SQLite <code>PRAGMA integrity_check</code>, WAL checkpoint truncation, <code>VACUUM</code>, and <code>ANALYZE</code> to verify health, reclaim unused disk space, and speed up queries.</li>
</ul>
)HTML");

    // 3. Views & Browsing Modes
    add("🖼", "3. Views & Browsing Modes", R"HTML(
<h2>1. Album Covers Grid</h2>
<ul>
  <li>High-resolution album cover wall with smooth zoom slider and <code>Ctrl+MouseWheel</code> scaling.</li>
  <li>Optional <b>Format &amp; Quality Badges</b> (e.g. <code>FLAC</code>, <code>24/96</code>, <code>DSD</code>, multi-disc count) and <b>Album Group Headers</b> (A–Z, Decade, or Album Type via <code>View → Show Album Group Headers</code>).</li>
  <li><b>Single-click</b> an album to open the slide-out <b>Album Track Drawer</b> at the bottom with tracklist, disc subtitles, play buttons, ratings, and <b>Booklet / Liner Notes / EAC Log Viewer</b> (opens <code>.pdf</code>, <code>.log</code>, <code>.txt</code>, <code>.nfo</code> files inside the album folder).</li>
  <li><b>Double-click</b> an album to play immediately; <b>Ctrl+Click / Shift+Click</b> to multi-select albums for batch actions (Play, Queue, Edit Tags, Combine Multi-Disc, ReplayGain, Copy to Folder, Add to Playlist).</li>
</ul>

<h2>2. Album &amp; Tracks View</h2>
<p>Displays each album's cover art on the left alongside its complete tracklist, disc headers, durations, and ratings on the right — ideal for scanning full discographies without clicking into drawers.</p>

<h2>3. Enhanced Artist View (Large Covers + Band Members)</h2>
<ul>
  <li><b>Left Artist Browser</b>: Circular artist portraits, live filter box, and sort switcher (<b>A–Z</b>, <b>Most Albums</b>, <b>Most Tracks</b>) with live artist count.</li>
  <li><b>Artist Hero Banner</b>: Large circular portrait, Band Logo (with automatic frosted-light contrast for dark transparent PNGs), chronological year span (e.g. <code>1973–2014</code>), album/track counts, total duration, top genres, and quick Play All / Shuffle / Queue / Picture / Logo buttons.</li>
  <li><b>Band Members &amp; Related Artists Strip</b>: Bidirectional relationship graph showing clickable pills for <b>Members</b>, <b>Member of</b>, and <b>Related</b> artists. Click any highlighted pill to jump straight to that artist's page!
    <ul>
      <li>Use <b><code>+ Link Member / Band</code></b> to manually link bands, solo careers, and side projects (with library autocomplete and optional instrument/role).</li>
      <li>Use <b><code>✨ Fetch Members</code></b> to automatically import band members and associated bands from <b>MusicBrainz</b> in one click, or run <b><code>Tools → Batch Fetch Band Members &amp; Related Artists (MusicBrainz)...</code></b> to link your entire library automatically.</li>
      <li>Also auto-imports <code>BAND_MEMBERS</code>, <code>INVOLVEDPEOPLE</code>, and <code>RELATED_ARTISTS</code> tags during library scans.</li>
    </ul>
  </li>
  <li><b>Dynamic Album-Type Filter Pills &amp; "Appears On"</b>: Live counts for the selected artist (e.g. <code>All (14)</code>, <code>Studio (8)</code>, <code>Live (3)</code>, <code>Compilation (2)</code>, <code>Box Set (1)</code>, plus an automatic <b><code>Appears On (N)</code></b> pill for compilations, soundtracks, and guest appearances under other album artists).</li>
  <li><b>Large Album Covers (Default) vs. Tracks Toggle</b>: Defaults to huge crisp album covers (adjustable <code>120px–360px</code> via slider or <code>Ctrl+Wheel</code>) with the <b>exact same right-click menu and track drawer</b> as Album View! Sort by Year ↑, Year ↓, Title A–Z, <b>Group by Type</b>, or <b>Group by Decade</b>, or toggle to <b>☰ Tracks</b> anytime.</li>
</ul>

<h2>4. Tracks Table, Column Browser, Thumbnail Browser &amp; Folder Tree</h2>
<ul>
  <li><b>Tracks Table</b>: Full sortable spreadsheet with customizable columns, inline star ratings, ❤️ Love toggles, and multi-track batch right-click menu.</li>
  <li><b>Column Browser</b>: Multi-column cascading drill-down (Genre → Artist → Album) at the top of the view.</li>
  <li><b>Thumbnail Browser</b>: Horizontal visual artist/album strip for rapid filtering.</li>
  <li><b>Folder Tree Page</b>: Browse your music directly by filesystem directory structure.</li>
  <li><b>A–Z Jump Bar</b>: Single-click letter bar to jump directly to any letter in large libraries.</li>
</ul>
)HTML");

    // 4. Collections, Smart Playlists & Highlighting
    add("⚡", "4. Collections, Smart Playlists & Highlighting", R"HTML(
<h2>Smart Collections &amp; Rule Builder</h2>
<ul>
  <li>Create dynamic collections powered by multi-condition <b>AND / OR rule groups</b> (Artist, Album, Genre, Year, Rating, Play Count, Bitrate, Format, Duration, Album Type, Mood, Composer, Path, Loved, Custom Tags, and more).</li>
  <li><b>Smart Limits</b>: Cap any Smart Collection by <b>Track Count</b>, <b>Total Duration (minutes)</b>, or <b>Total Size (MB)</b>, ordered by Random, Highest Rated, Most Played, Recently Added, or Oldest/Newest Year.</li>
  <li>Each collection remembers its own preferred View Mode, Sort Order, and Group-by-Folder setting.</li>
</ul>

<h2>Standard Playlists &amp; Playlist Mixer</h2>
<ul>
  <li>Create, rename, reorder, and export/import standard playlists (<code>.m3u</code> / <code>.m3u8</code>).</li>
  <li>Drag tracks or albums directly onto playlists in the sidebar, or use the right-click <b>Add to Playlist</b> menu.</li>
  <li><b>Playlist Mixer (<code>Tools → Playlist Mixer...</code>)</b>: Blend multiple playlists, genres, or artists with custom percentage weights to generate fresh mixed queues or playlists.</li>
</ul>

<h2>Track Highlighting Rules &amp; Custom / Virtual Tags</h2>
<ul>
  <li><b>Track Highlighting Rules (<code>Edit → Track Highlighting Rules...</code>)</b>: Automatically color-code tracks in the table based on rules (e.g., highlight Hi-Res FLAC in gold, 5-star tracks in green, or unplayed tracks in blue).</li>
  <li><b>Custom / Virtual Tags (<code>Edit → Custom / Virtual Tags...</code>)</b>: Define your own library tags (e.g., <i>Occasion</i>, <i>Vinyl Rip</i>, <i>Car Mix</i>) and assign them to albums or tracks, then filter and build Smart Collections around them.</li>
</ul>
)HTML");

    // 5. Playback Engine & Audiophile Audio
    add("🎧", "5. Playback Engine & Audiophile Audio", R"HTML(
<h2>libmpv Audiophile Engine &amp; Audio Output Device</h2>
<ul>
  <li>Powered by <b>libmpv</b> for native, gapless playback of FLAC, ALAC, WAV, AIFF, DSD/DSF/DFF, WavPack, APE, Opus, Ogg Vorbis, MP3, AAC/M4A, and WMA.</li>
  <li>Displays real-time format, sample rate, bit depth, and bitrate (e.g., <code>FLAC • 24-bit / 96 kHz • 2840 kbps</code>).</li>
  <li><b>Audio Output Device Switcher &amp; Exclusive Hardware Mode (<code>Controls → 🔊 Audio Output Device</code>)</b>: Switch live between PipeWire, PulseAudio, and ALSA hardware DACs/headphones without leaving Honeycomb, and toggle <b>Exclusive Hardware Mode (Bit-Perfect)</b>.</li>
</ul>

<h2>ReplayGain &amp; Smart Gain</h2>
<ul>
  <li>Supports <b>Off</b>, <b>Track Gain</b>, <b>Album Gain</b>, and <b>Smart Gain</b> (automatically uses Album Gain when playing consecutive tracks from the same album and switches to Track Gain during shuffled or mixed playlist playback).</li>
  <li>Configurable pre-amp gain for tagged and untagged tracks plus peak clipping prevention.</li>
</ul>

<h2>Equalizer, DSP Effects &amp; Sleep Timer</h2>
<ul>
  <li><b>10-Band Parametric Equalizer (<code>Controls → 10-Band Equalizer...</code>)</b>: Live adjustment with built-in presets (Flat, Rock, Jazz, Classical, Bass Boost, Vocal, etc.) and custom saved presets.</li>
  <li><b>DSP Effects &amp; Sleep Timer (<code>Controls → DSP Effects &amp; Sleep Timer...</code>)</b>: Crossfade duration, Pitch/Tempo speed control, Stereo Widening, Mono downmix, Silence Skipping, and Sleep Timer (stop playback after X minutes or after current track).</li>
</ul>

<h2>Transport Controls, A–B Loop &amp; Metering</h2>
<ul>
  <li><b>3-State Shuffle</b>: Cycle between <b>Off</b>, <b>Shuffle Tracks</b>, and <b>Shuffle Albums</b> (keeps album tracks in order while randomizing which album plays next).</li>
  <li><b>Repeat Modes</b>: Off, Repeat Queue, Repeat Single Track.</li>
  <li><b>Native A–B Loop</b>: Set loop start (A) and end (B) points to seamlessly repeat any musical passage for transcription or critical listening.</li>
  <li><b>Stop After Current Track (<code>Ctrl+Shift+S</code>)</b>: Gracefully stops playback when the current song finishes.</li>
  <li><b>Bookmarks (<code>Ctrl+B</code>)</b>: Save named timestamp bookmarks inside long tracks, live concerts, or audiobooks and jump back anytime.</li>
  <li><b>Visual Metering</b>: Live <b>Stereo Peak VU Meter</b>, real-time <b>FFT Spectrum Visualizer</b>, and clickable <b>Waveform Seekbar</b>.</li>
</ul>
)HTML");

    // 6. Play Queue & Auto-DJ
    add("🎶", "6. Play Queue & Auto-DJ", R"HTML(
<h2>Play Queue Management</h2>
<ul>
  <li><b>Drag-and-Drop Reordering</b>: Drag tracks up or down inside the queue to rearrange upcoming playback.</li>
  <li><b>Live Queue Search Filter</b>: Type into the <code>Filter queue...</code> box above the queue to instantly find tracks in a long queue without altering real playback indices.</li>
  <li><b>Queue Undo (<code>Ctrl+Shift+Z</code>)</b>: Accidentally cleared or replaced your queue? Hit Undo to restore the previous queue state immediately.</li>
  <li><b>Save Queue as Playlist</b>, <b>Shuffle Queue</b>, <b>Trim Played Tracks</b>, and <b>Clear Queue</b> buttons right in the queue header.</li>
</ul>

<h2>Auto-DJ &amp; Smart Radio</h2>
<ul>
  <li><b>Auto-DJ (<code>Controls → Auto-DJ Settings...</code>)</b>: Automatically keeps the music playing when your queue runs low by adding tracks matching your rules (genre, minimum rating, avoid recent repeats, prefer unplayed, etc.).</li>
  <li><b>Play More Like This / Album Smart Radio</b>: Right-click any track or album (or use <code>Controls → Play More Like This</code>) to build an instant radio queue of sonically and stylistically related tracks from your library.</li>
</ul>
)HTML");

    // 7. Tagging, File Organization & Audio Conversion
    add("🏷", "7. Tagging, Organization & Conversion", R"HTML(
<h2>Advanced Tag Editor</h2>
<ul>
  <li>Edit single tracks or batch-edit entire albums/multi-selections (preserves differing fields with <code>&lt;Keep&gt;</code>).</li>
  <li>Full metadata fields: Title, Artist, Album Artist, Album, Year, Track/Disc #, Disc Subtitle, Genre, Album Type, <b>Composer, Publisher, Grouping, Comment, Mood, BPM</b> — with <b>live autocomplete</b> from your library.</li>
  <li><b>Cover Art Tools inside Tag Editor</b>: Paste from Clipboard, Save Cover to Disk, <b>Pick Cover from Album Folder...</b>, Search Online, remove cover, live pixel dimensions &amp; file size readout, and <b>Drag-and-Drop any image file directly onto the Tag Editor window</b>.</li>
  <li><b>Lyrics Tab</b>: View, edit, paste, or fetch embedded/sidecar lyrics right inside the Tag Editor.</li>
  <li><b>Quick Fix &amp; Revert</b>: Clean up whitespace/casing or revert unsaved edits, plus inline per-track Rating editing.</li>
  <li><b>Raw Tag Inspector</b>: Inspect every low-level ID3v2 / Vorbis / MP4 tag frame in an audio file.</li>
</ul>

<h2>Batch Tagging &amp; Multi-Disc Tools</h2>
<ul>
  <li><b>Auto-Tag Online (MusicBrainz)</b>: Look up releases on MusicBrainz and write clean metadata.</li>
  <li><b>Auto-Tag from Filename</b>: Parse track number, artist, album, and title from folder/filename patterns.</li>
  <li><b>Batch Tag Tools</b>: Copy Field → Field, Swap Fields, Strip/Trim text, Regular Expression Find &amp; Replace, and Title Case / Smart Case formatting across hundreds of tracks.</li>
  <li><b>Identify Tracks (AcoustID Fingerprint)</b>: Uses <code>fpcalc</code> acoustic fingerprinting to identify untagged or mislabeled audio files by their actual audio waveform.</li>
  <li><b>Combine N Albums into Multi-Disc Album</b>: Select multiple single-disc albums (e.g., <i>Album CD1</i> + <i>Album CD2</i>) → right-click → <b>Combine into Multi-Disc Album...</b> to unify Album name, assign Disc 1/2/3 numbers, and set optional Disc Subtitles in one step.</li>
</ul>

<h2>File Organization, Copying &amp; Format Conversion</h2>
<ul>
  <li><b>Auto-Organize / File Renamer</b>: Move and rename audio files into clean folder templates (e.g. <code>%albumartist%/%year% - %album%/%disc%-%track% %title%</code>) with live preview before moving.</li>
  <li><b>Quick Copy Album(s) to Folder...</b>: Right-click one or more albums → <b>Tools → Copy Album(s) to Folder...</b> to copy files cleanly into <code>&lt;Destination&gt;/&lt;Artist&gt;/&lt;Album&gt;/</code> without moving or altering your library.</li>
  <li><b>Audio Format Converter</b>: Transcode tracks or albums to FLAC, MP3, Opus, AAC, or WAV via <code>ffmpeg</code> while preserving tags and cover art.</li>
</ul>
)HTML");

    // 8. Artwork, Artist Pictures & Band Logos
    add("🎨", "8. Artwork, Artist Pictures & Band Logos", R"HTML(
<h2>Album Cover Art</h2>
<ul>
  <li><b>Pick Cover from Album Folder...</b> (Right-click album → Artwork, or inside Tag Editor): Opens a visual thumbnail gallery scanning the album folder, parent folder, and common subfolders (<code>Art</code>, <code>Artwork</code>, <code>Scans</code>, <code>Covers</code>, <code>Booklet</code>, <code>CD1</code>/<code>CD2</code>) so you can pick your existing high-res front cover in one click.</li>
  <li><b>Drag-and-Drop onto Tag Editor</b>: Drop any image file or browser image directly onto the Tag Editor to embed it immediately.</li>
  <li><b>Search Cover Art Online</b> &amp; <b>Batch Download Missing Cover Art</b> (<code>Tools</code>): Fetches high-resolution covers from MusicBrainz Cover Art Archive / iTunes.</li>
  <li><b>Batch Artwork Sync Tools (<code>Tools</code>)</b>:
    <ul>
      <li><b>Export Embedded Art → cover.jpg (Album Folders)...</b>: Saves embedded album art out to <code>cover.jpg</code> in every album folder that lacks one.</li>
      <li><b>Embed Local Folder Art (cover.jpg) → Audio Files...</b>: Finds tracks missing embedded art, locates <code>cover.jpg</code> / <code>folder.jpg</code> / <code>front.jpg</code> in the album or parent folder, and embeds it into the audio files.</li>
    </ul>
  </li>
</ul>

<h2>Artist Pictures &amp; Band Logos</h2>
<ul>
  <li><b>Artist Portraits</b>: Automatically fetched and cached, or set manually via <b>Change Picture...</b> in Artist View. Batch-download all missing portraits via <code>Tools → Batch Download Missing Artist Pictures...</code>.</li>
  <li><b>Artist / Band Logos</b>: Displayed in the <b>Artist View Banner</b>, the <b>Right Now Playing Sidebar</b>, and <b>Theater Mode</b>.
    <ul>
      <li>Set manually via <b>Set Logo...</b> in Artist View, or batch-download via <code>Tools → Batch Download Missing Artist Logos (TheAudioDB)...</code>.</li>
      <li>Honeycomb also auto-discovers local <code>logo.*</code>, <code>artist_logo.*</code>, <code>band_logo.*</code>, <code>clearlogo.*</code>, or any <code>*logo*.*</code> file in the album folder, parent folder, or grandparent artist folder.</li>
      <li><b>Automatic Dark-Logo Contrast</b>: Transparent PNG logos with dark/black lettering (such as classic ABBA or Beatles logos) are automatically mounted on a crisp frosted-light pill so they remain 100% legible on dark themes.</li>
    </ul>
  </li>
</ul>
)HTML");

    // 9. Lyrics, Theater Mode & Mini/Compact Players
    add("🎤", "9. Lyrics, Theater Mode & Player Modes", R"HTML(
<h2>Synced &amp; Plain Lyrics</h2>
<ul>
  <li>Automatically loads sidecar <code>.lrc</code> files, embedded synchronized/unsynchronized lyrics tags, or fetches live from <b>LRCLIB</b> (with optional <b>Auto</b> toggle).</li>
  <li><b>Live Synced Lyrics Offset (<code>±0.5s</code>)</b>: Nudge synced lyrics timing forward or backward while playing and save the corrected timestamps back to the <code>.lrc</code> file.</li>
  <li><b>Synced Lyrics Editor (<code>Tools → Synced Lyrics Editor...</code>)</b>: Stamp timestamps live while listening to create or fine-tune <code>.lrc</code> files.</li>
</ul>

<h2>Theater Mode, Mini Player &amp; Compact Player</h2>
<ul>
  <li><b>Theater Mode (<code>F11</code>)</b>: Full-screen couch/party display featuring blurred album/fanart backdrops, artist logo, large cover art, live synced lyrics, artist photo slideshow, and <b>4 reactive procedural visualizers</b> (Circular Spectrum, Aurora Waves, Starfield, Oscilloscope — press <code>V</code> to cycle).</li>
  <li><b>Full Now Playing Page</b>: Dedicated center-pane showcase with large cover art, artist biography, and synced lyrics.</li>
  <li><b>Mini Player (<code>Ctrl+Shift+M</code>)</b>: Compact always-on-top floating bar with artwork, playback controls, and seekbar.</li>
  <li><b>Compact Player Mode (<code>View → Compact Player Mode</code>)</b>: Streamlined narrow desktop player view.</li>
</ul>
)HTML");

    // 10. Audiobooks, Internet Radio & Podcasts
    add("🎙", "10. Audiobooks, Radio & Podcasts", R"HTML(
<ul>
  <li><b>Audiobooks Page</b>: Dedicated shelf for long-form audiobooks with automatic per-track resume position memory, chapter/track progress, and timestamp bookmarks.</li>
  <li><b>Internet Radio</b>: Browse and play live online radio streams (MP3/AAC/Opus/HLS), search stations, and save custom stream URLs as favorites.</li>
  <li><b>Podcasts</b>: Subscribe to RSS podcast feeds, browse episode lists with show notes, stream episodes directly, and track playback positions.</li>
</ul>
)HTML");

    // 11. Analysis, Library Health & Statistics
    add("📊", "11. Analysis, Library Health & Statistics", R"HTML(
<h2>Audio Analysis Tools</h2>
<ul>
  <li><b>ReplayGain Scanner</b> (Right-click album/tracks → Tools): Measures Track &amp; Album ReplayGain loudness and writes standard tags.</li>
  <li><b>Audiophile Dynamic Range &amp; Loudness Analyzer</b> (Right-click album → <b>Tools → Analyze Dynamic Range &amp; Loudness (LUFS / DR)...</b>): Runs <code>ffmpeg</code> EBU R128 analysis per track to report <b>Integrated Loudness (LUFS)</b>, <b>Loudness Range (LRA / LU)</b>, <b>True Peak (dBTP)</b>, and album averages.</li>
  <li><b>BPM (Tempo) Analyzer (<code>Tools → Analyze BPM...</code>)</b>: Detects beats-per-minute and writes BPM tags for DJing or workout Smart Collections.</li>
</ul>

<h2>Library Health, Integrity, Duplicates &amp; Discovery</h2>
<ul>
  <li><b>🎲 Spin the Crate (<code>Controls / Tools → Spin the Crate...</code>)</b>: Visual big-cover album discovery with <b>Random Covers</b> (filter by Genre, Decade, or Album Type + Re-Roll), <b>Forgotten Gems</b> (4–5★ or Loved albums unplayed recently), and <b>Never Played</b> albums.</li>
  <li><b>Verify Audio File Integrity (<code>Tools → Verify Audio File Integrity...</code> or right-click album → Tools)</b>: Multi-threaded verifier running <code>flac -t</code> (bit-exact MD5 check) and <code>ffmpeg</code> stream decoding to catch silent bit-rot or corrupted rips, with CSV report export.</li>
  <li><b>Incomplete Albums &amp; Track-Gap Auditor (<code>Tools → Incomplete Albums &amp; Track-Gap Auditor...</code>)</b>: Detects missing Track 1, numbering gaps (e.g., missing track 4), duplicate track numbers, and missing discs in multi-disc sets.</li>
  <li><b>Sync Ratings, Love &amp; Play Counts → Audio File Tags (<code>Tools</code>)</b>: Writes standard <code>FMPS_RATING</code>, <code>RATING</code>, <code>PLAY_COUNT</code>, and <code>LOVED</code> tags into your audio files (and reads them back automatically on fresh scans).</li>
  <li><b>Duplicate Track Finder &amp; Quality Comparator (<code>Tools</code>)</b>: Finds duplicate songs across your library and compares format, sample rate, bit depth, bitrate, and file size side-by-side so you can keep the highest-quality lossless copy.</li>
  <li><b>Library Health &amp; Missing Tracks (<code>Tools</code>)</b>: Audits broken file paths, missing cover art, missing year/genre tags, and incomplete albums.</li>
  <li><b>Auto-Rate Tracks (Smart Rating Engine)</b>: Automatically computes star ratings based on play count, skip count, and love status.</li>
</ul>

<h2>Listening Statistics, Year in Review &amp; Reports</h2>
<ul>
  <li><b>Stats &amp; Play History Page</b>: Full listening timeline, Top Artists, Top Albums, Top Tracks, Top Genres, time-range filters, and a visual <b>Year in Review</b> summary.</li>
  <li><b>Export Library / Collection Report (<code>File → Export Library / Collection Report (HTML / CSV)...</code>)</b>: Generates a shareable HTML catalog or CSV spreadsheet of your entire library or active collection.</li>
</ul>
)HTML");

    // 12. CD Ripping, Device Sync & External Services
    add("📱", "12. CD Ripping, Device Sync & Web Remote", R"HTML(
<ul>
  <li><b>Audio CD Ripper (<code>File → Rip Audio CD...</code>)</b>: Rip physical Audio CDs directly to FLAC, MP3, Opus, or WAV with automatic track metadata lookup.</li>
  <li><b>USB / Portable Device Sync (<code>File → Sync to USB / Portable Device...</code>)</b>: Sync selected playlists or collections to DAPs, USB flash drives, or SD cards with optional on-the-fly transcoding and folder formatting.</li>
  <li><b>Mobile Web Remote (PWA)</b>: Built-in lightweight HTTP server lets you control Honeycomb from any phone, tablet, or browser on your local Wi-Fi — view Now Playing artwork, synced lyrics, play/pause/skip, scrub, adjust volume, and browse/queue your library!</li>
  <li><b>Scrobbling</b>: Native <b>Last.fm</b> and <b>ListenBrainz</b> scrobbling and Now Playing updates.</li>
  <li><b>Linux Desktop Integration (MPRIS2)</b>: Full D-Bus MPRIS2 support for media keys, lock-screen controls, KDE/GNOME applets, and desktop notifications.</li>
</ul>
)HTML");

    // 13. Keyboard Shortcuts Reference
    add("⌨", "13. Keyboard Shortcuts Reference", R"HTML(
<p>Most shortcuts can be customized anytime under <b><code>Edit → Keyboard Shortcuts...</code></b>.</p>
<table>
  <tr><th>Shortcut</th><th>Action</th></tr>
  <tr><td><code>Space</code></td><td>Play / Pause</td></tr>
  <tr><td><code>Ctrl+Right</code> / <code>Ctrl+Left</code></td><td>Next Track / Previous Track</td></tr>
  <tr><td><code>Ctrl+Up</code> / <code>Ctrl+Down</code></td><td>Volume Up / Down (+5% / -5%)</td></tr>
  <tr><td><code>Alt+Right</code> / <code>Alt+Left</code></td><td>Seek Forward / Backward 10 seconds</td></tr>
  <tr><td><code>Ctrl+1</code> – <code>Ctrl+5</code></td><td>Instantly rate currently playing track 1–5 stars</td></tr>
  <tr><td><code>Ctrl+0</code></td><td>Clear rating on currently playing track</td></tr>
  <tr><td><code>Ctrl+L</code></td><td>Toggle ❤️ Love on currently playing track</td></tr>
  <tr><td><code>Ctrl+F</code></td><td>Focus top library search box</td></tr>
  <tr><td><code>Ctrl+K</code></td><td>Open Quick Command Palette</td></tr>
  <tr><td><code>Ctrl+J</code></td><td>Jump to currently playing track</td></tr>
  <tr><td><code>Ctrl+B</code></td><td>Add timestamp Bookmark at current playback position</td></tr>
  <tr><td><code>Ctrl+Shift+S</code></td><td>Toggle Stop After Current Track</td></tr>
  <tr><td><code>Ctrl+Shift+Z</code></td><td>Undo last Play Queue change</td></tr>
  <tr><td><code>Ctrl+T</code> / <code>Ctrl+W</code></td><td>New Browse Tab / Close Current Tab</td></tr>
  <tr><td><code>Ctrl+M</code></td><td>Show / Hide Top Menu Bar</td></tr>
  <tr><td><code>F11</code></td><td>Enter / Exit Theater Mode (press <code>V</code> in Theater to cycle visualizers)</td></tr>
  <tr><td><code>Ctrl+Shift+M</code></td><td>Open Mini Player</td></tr>
  <tr><td><code>F1</code></td><td>Open Honeycomb User Guide</td></tr>
</table>
)HTML");

    // 14. Tips, Custom Tags & File Locations
    add("💡", "14. Tips, Tags & Data Locations", R"HTML(
<h2>Recommended Tags for Power Users</h2>
<ul>
  <li><b>Multi-Value Artists &amp; Genres</b>: Separate multiple artists or genres with a semicolon (<code>;</code>) — Honeycomb automatically splits them so collaborations appear under every artist.</li>
  <li><b>Band Members &amp; Related Artists Tags</b>: You can optionally store <code>BAND_MEMBERS</code>, <code>INVOLVEDPEOPLE</code> (supports <code>Role: Name</code>), or <code>RELATED_ARTISTS</code> in your files; Honeycomb imports them automatically into its bidirectional Artist Graph on scan.</li>
  <li><b>Album Types</b>: Set <code>ALBUMTYPE</code> (or right-click an album → <b>Set Album Type</b>) to <code>Studio</code>, <code>Live</code>, <code>Compilation</code>, <code>Box Set</code>, <code>Soundtrack</code>, <code>EP</code>, or any custom type to unlock clean Artist View pills and grouping.</li>
  <li><b>Disc Subtitles</b>: Use <code>DISCSUBTITLE</code> / <code>SETSUBTITLE</code> (or the Combine Multi-Disc wizard) to label individual discs in box sets (e.g. <i>Disc 1 — Original Album</i>, <i>Disc 2 — Live at Wembley</i>).</li>
</ul>

<h2>Supported Audio Formats</h2>
<p><code>FLAC</code>, <code>ALAC</code>, <code>WAV</code>, <code>AIFF</code>, <code>DSF</code>, <code>DFF</code>, <code>WV</code> (WavPack), <code>APE</code>, <code>MP3</code>, <code>AAC</code>, <code>M4A</code>, <code>OGG</code>, <code>OPUS</code>, <code>WMA</code>, plus <code>.cue</code> sheets.</p>

<h2>Where Honeycomb Stores Data on Linux</h2>
<div class="tip">
  <ul>
    <li><b>Databases &amp; Cache</b>: <code>~/.local/share/Honeycomb/</code> (<code>honeycomb.db</code>, <code>art_cache/</code>, <code>artist_images/</code>, <code>artist_logos/</code>)</li>
    <li><b>Preferences &amp; Shortcuts</b>: <code>~/.config/Honeycomb/Honeycomb.conf</code></li>
  </ul>
</div>
)HTML");
}

void HelpDialog::filterSections(const QString& query) {
    const QString q = query.trimmed().toLower();
    m_tocList->blockSignals(true);
    m_tocList->clear();
    m_visibleIndices.clear();

    for (int i = 0; i < m_sections.size(); ++i) {
        const auto& s = m_sections[i];
        if (!q.isEmpty() && !s.plainSearchText.contains(q)) continue;
        m_visibleIndices.append(i);
        m_tocList->addItem(QString("%1  %2").arg(s.icon, s.title));
    }
    m_tocList->blockSignals(false);

    if (m_tocList->count() > 0) {
        m_tocList->setCurrentRow(0);
    } else {
        m_browser->setHtml(wrapHtml("No Matching Topics",
            QString("<p>No documentation sections matched <code>%1</code>. Try a different keyword.</p>").arg(query.toHtmlEscaped())));
        m_prevBtn->setEnabled(false);
        m_nextBtn->setEnabled(false);
    }
}

void HelpDialog::showSection(int sectionIndex, const QString& highlightTerm) {
    if (sectionIndex < 0 || sectionIndex >= m_sections.size()) return;
    const auto& s = m_sections[sectionIndex];
    m_browser->setHtml(wrapHtml(s.icon + " " + s.title, s.htmlBody));
    if (!highlightTerm.isEmpty()) {
        m_browser->find(highlightTerm);
    }
}

} // namespace honeycomb
