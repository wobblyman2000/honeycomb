#include "ui/AudiobooksPage.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QVBoxLayout>
#include <algorithm>

namespace honeycomb {

namespace {

QString formatSeconds(double sec) {
    const int total = qMax(0, static_cast<int>(sec));
    const int h = total / 3600;
    const int m = (total % 3600) / 60;
    const int s = total % 60;
    if (h > 0) {
        return QString("%1:%2:%3").arg(h).arg(m, 2, 10, QChar('0')).arg(s, 2, 10, QChar('0'));
    }
    return QString("%1:%2").arg(m).arg(s, 2, 10, QChar('0'));
}

} // namespace

AudiobooksPage::AudiobooksPage(Database* db, QWidget* parent)
    : QWidget(parent), m_db(db) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(10);

    auto* headerRow = new QHBoxLayout();
    auto* titleLbl = new QLabel("🎧 Audiobooks & Bookmarks", this);
    titleLbl->setStyleSheet("font-size: 16px; font-weight: 700;");
    m_filterEdit = new QLineEdit(this);
    m_filterEdit->setPlaceholderText("Filter audiobooks or bookmarks...");
    m_filterEdit->setClearButtonEnabled(true);
    m_filterEdit->setMaximumWidth(280);
    auto* refreshBtn = new QPushButton("Refresh", this);
    headerRow->addWidget(titleLbl);
    headerRow->addStretch();
    headerRow->addWidget(m_filterEdit);
    headerRow->addWidget(refreshBtn);
    root->addLayout(headerRow);

    m_tabs = new QTabWidget(this);
    root->addWidget(m_tabs, 1);

    // ── Tab 1: Audiobooks & In-Progress Long Tracks ────────────────────────
    auto* abPage = new QWidget(this);
    auto* abLayout = new QVBoxLayout(abPage);

    auto* abTop = new QHBoxLayout();
    auto* abHint = new QLabel("Shows albums with Album Type = 'Audiobook' or Genre containing 'Audiobook' / 'Spoken':", this);
    abHint->setStyleSheet("color: #9aa0b0; font-size: 12px;");
    m_showLongCheck = new QCheckBox("Also include long tracks (≥20m) & paused music", this);
    m_showLongCheck->setChecked(false);
    auto* resumeBtn = new QPushButton("▶ Resume Selected", this);
    auto* startOverBtn = new QPushButton("Play from Start", this);
    auto* clearPosBtn = new QPushButton("Clear Progress", this);
    auto* removeAbBtn = new QPushButton("Remove from Audiobooks", this);
    abTop->addWidget(abHint, 1);
    abTop->addWidget(resumeBtn);
    abTop->addWidget(startOverBtn);
    abTop->addWidget(clearPosBtn);
    abTop->addWidget(removeAbBtn);
    abLayout->addLayout(abTop);
    abLayout->addWidget(m_showLongCheck);

    m_audioTable = new QTableWidget(this);
    m_audioTable->setColumnCount(5);
    m_audioTable->setHorizontalHeaderLabels({"Title", "Author / Artist", "Book / Album", "Position", "Progress"});
    m_audioTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_audioTable->horizontalHeader()->setStretchLastSection(true);
    m_audioTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_audioTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_audioTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_audioTable->verticalHeader()->setVisible(false);
    m_audioTable->setColumnWidth(0, 260);
    m_audioTable->setColumnWidth(1, 170);
    m_audioTable->setColumnWidth(2, 180);
    m_audioTable->setColumnWidth(3, 130);
    abLayout->addWidget(m_audioTable, 1);
    m_tabs->addTab(abPage, "Audiobooks & Resume");

    // ── Tab 2: Bookmarks ───────────────────────────────────────────────────
    auto* bmPage = new QWidget(this);
    auto* bmLayout = new QVBoxLayout(bmPage);

    auto* bmTop = new QHBoxLayout();
    m_addBookmarkBtn = new QPushButton("+ Bookmark Current Track", this);
    m_addBookmarkBtn->setEnabled(false);
    auto* jumpBtn = new QPushButton("▶ Jump to Bookmark", this);
    auto* delBmBtn = new QPushButton("Delete Bookmark", this);
    bmTop->addWidget(m_addBookmarkBtn);
    bmTop->addStretch();
    bmTop->addWidget(jumpBtn);
    bmTop->addWidget(delBmBtn);
    bmLayout->addLayout(bmTop);

    m_bmTable = new QTableWidget(this);
    m_bmTable->setColumnCount(4);
    m_bmTable->setHorizontalHeaderLabels({"Timestamp", "Note / Label", "Track", "Author / Artist"});
    m_bmTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_bmTable->horizontalHeader()->setStretchLastSection(true);
    m_bmTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_bmTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_bmTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_bmTable->verticalHeader()->setVisible(false);
    m_bmTable->setColumnWidth(0, 95);
    m_bmTable->setColumnWidth(1, 260);
    m_bmTable->setColumnWidth(2, 260);
    bmLayout->addWidget(m_bmTable, 1);
    m_tabs->addTab(bmPage, "Bookmarks");

    connect(refreshBtn, &QPushButton::clicked, this, &AudiobooksPage::refresh);
    connect(m_filterEdit, &QLineEdit::textChanged, this, [this]() {
        reloadAudiobooks();
        reloadBookmarks();
    });
    connect(m_showLongCheck, &QCheckBox::toggled, this, [this]() {
        reloadAudiobooks();
    });

    connect(resumeBtn, &QPushButton::clicked, this, [this]() {
        const int row = m_audioTable->currentRow();
        if (row < 0 || row >= m_audioItems.size()) return;
        emit playTrackAtPosition(m_audioItems[row].track, m_audioItems[row].resumeSec);
    });
    connect(m_audioTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (row < 0 || row >= m_audioItems.size()) return;
        emit playTrackAtPosition(m_audioItems[row].track, m_audioItems[row].resumeSec);
    });
    connect(startOverBtn, &QPushButton::clicked, this, [this]() {
        const int row = m_audioTable->currentRow();
        if (row < 0 || row >= m_audioItems.size()) return;
        emit playTrackAtPosition(m_audioItems[row].track, 0.0);
    });
    connect(clearPosBtn, &QPushButton::clicked, this, [this]() {
        const int row = m_audioTable->currentRow();
        if (row < 0 || row >= m_audioItems.size() || !m_db) return;
        m_db->saveResumePosition(m_audioItems[row].track.path, 0.0);
        reloadAudiobooks();
    });
    connect(removeAbBtn, &QPushButton::clicked, this, [this]() {
        const int row = m_audioTable->currentRow();
        if (row < 0 || row >= m_audioItems.size() || !m_db) return;
        Track t = m_audioItems[row].track;
        m_db->saveResumePosition(t.path, 0.0);
        bool tagChanged = false;
        if (t.albumType.compare("Audiobook", Qt::CaseInsensitive) == 0) {
            t.albumType.clear();
            tagChanged = true;
        }
        const QString g = t.genre.toLower();
        if (g.contains("audiobook") || g.contains("spoken")) {
            t.genre.clear();
            tagChanged = true;
        }
        if (tagChanged) {
            m_db->updateTracksTags({t});
            m_db->setAlbumType(t.album, !t.albumArtist.isEmpty() ? t.albumArtist : t.artist, t.isCompilation, QString());
        }
        refresh();
    });

    connect(m_addBookmarkBtn, &QPushButton::clicked, this, [this]() {
        if (!m_hasCurrentTrack || !m_db) return;
        bool ok = false;
        const QString defLabel = QString("Bookmark at %1").arg(formatSeconds(m_currentPosSec));
        const QString label = QInputDialog::getText(this, "Add Bookmark", "Bookmark note:", QLineEdit::Normal, defLabel, &ok);
        if (!ok || label.trimmed().isEmpty()) return;
        m_db->addBookmark(m_currentTrack.path, m_currentPosSec, label.trimmed());
        reloadBookmarks();
    });
    connect(jumpBtn, &QPushButton::clicked, this, [this]() {
        const int row = m_bmTable->currentRow();
        if (row < 0 || row >= m_bookmarks.size()) return;
        const auto& bm = m_bookmarks[row];
        auto it = m_tracksByPath.find(bm.trackPath);
        if (it == m_tracksByPath.end()) {
            QMessageBox::warning(this, "Track Not Found", "This bookmarked track is no longer in the library.");
            return;
        }
        emit playTrackAtPosition(it.value(), bm.positionSec);
    });
    connect(m_bmTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (row < 0 || row >= m_bookmarks.size()) return;
        const auto& bm = m_bookmarks[row];
        auto it = m_tracksByPath.find(bm.trackPath);
        if (it == m_tracksByPath.end()) return;
        emit playTrackAtPosition(it.value(), bm.positionSec);
    });
    connect(delBmBtn, &QPushButton::clicked, this, [this]() {
        const int row = m_bmTable->currentRow();
        if (row < 0 || row >= m_bookmarks.size() || !m_db) return;
        m_db->deleteBookmark(m_bookmarks[row].id);
        reloadBookmarks();
    });
}

void AudiobooksPage::setCurrentPlayback(const Track* currentTrack, double currentPosSec) {
    m_currentPosSec = currentPosSec;
    if (currentTrack && !currentTrack->path.isEmpty()) {
        m_currentTrack = *currentTrack;
        m_hasCurrentTrack = true;
    } else {
        m_hasCurrentTrack = false;
    }
    if (m_addBookmarkBtn) m_addBookmarkBtn->setEnabled(m_hasCurrentTrack);
}

void AudiobooksPage::refresh() {
    m_tracksByPath.clear();
    if (!m_db) return;
    const QVector<Track> all = m_db->queryTracks(RuleGroup{}, QString(), SortOrder::AlbumArtistYear);
    for (const Track& t : all) {
        m_tracksByPath.insert(t.path, t);
    }
    reloadAudiobooks();
    reloadBookmarks();
}

void AudiobooksPage::reloadAudiobooks() {
    m_audioTable->setRowCount(0);
    m_audioItems.clear();
    if (!m_db) return;

    const QString filter = m_filterEdit ? m_filterEdit->text().trimmed().toLower() : QString();
    const bool includeLong = m_showLongCheck && m_showLongCheck->isChecked();
    const QMap<QString, double> resumes = m_db->loadAllResumePositions();

    for (auto it = m_tracksByPath.begin(); it != m_tracksByPath.end(); ++it) {
        const Track& t = it.value();
        const double pos = resumes.value(t.path, 0.0);
        const QString g = t.genre.toLower();
        const bool isAudiobook = (t.albumType.compare("Audiobook", Qt::CaseInsensitive) == 0) ||
                                 g.contains("audiobook") || g.contains("spoken");
        const bool isLongOrPaused = (pos > 2.0 || t.durationMs >= 20LL * 60LL * 1000LL);
        if (!isAudiobook && !(includeLong && isLongOrPaused)) continue;

        if (!filter.isEmpty()) {
            const bool match = t.title.toLower().contains(filter) ||
                               t.artist.toLower().contains(filter) ||
                               t.album.toLower().contains(filter);
            if (!match) continue;
        }
        m_audioItems.append({t, pos});
    }

    std::sort(m_audioItems.begin(), m_audioItems.end(), [](const AudioItem& a, const AudioItem& b) {
        if ((a.resumeSec > 2.0) != (b.resumeSec > 2.0)) return a.resumeSec > b.resumeSec;
        return a.track.title.compare(b.track.title, Qt::CaseInsensitive) < 0;
    });

    for (const AudioItem& item : m_audioItems) {
        const int row = m_audioTable->rowCount();
        m_audioTable->insertRow(row);
        m_audioTable->setItem(row, 0, new QTableWidgetItem(item.track.title));
        m_audioTable->setItem(row, 1, new QTableWidgetItem(item.track.artist));
        m_audioTable->setItem(row, 2, new QTableWidgetItem(item.track.album));

        const double durSec = item.track.durationMs / 1000.0;
        const QString posStr = QString("%1 / %2").arg(formatSeconds(item.resumeSec), formatSeconds(durSec));
        m_audioTable->setItem(row, 3, new QTableWidgetItem(posStr));

        auto* bar = new QProgressBar(this);
        bar->setRange(0, 100);
        const int pct = durSec > 0.0 ? qBound(0, static_cast<int>((item.resumeSec / durSec) * 100.0), 100) : 0;
        bar->setValue(pct);
        bar->setTextVisible(true);
        bar->setFormat("%p%");
        m_audioTable->setCellWidget(row, 4, bar);
    }
    m_tabs->setTabText(0, QString("Audiobooks & Resume (%1)").arg(m_audioItems.size()));
}

void AudiobooksPage::reloadBookmarks() {
    m_bmTable->setRowCount(0);
    m_bookmarks.clear();
    if (!m_db) return;

    const QString filter = m_filterEdit ? m_filterEdit->text().trimmed().toLower() : QString();
    const auto allBm = m_db->loadAllBookmarks();

    for (const Database::Bookmark& bm : allBm) {
        auto it = m_tracksByPath.find(bm.trackPath);
        const QString title = it != m_tracksByPath.end() ? it->title : QFileInfo(bm.trackPath).fileName();
        const QString artist = it != m_tracksByPath.end() ? it->artist : QString("(Not in library)");
        if (!filter.isEmpty()) {
            const bool match = bm.label.toLower().contains(filter) ||
                               title.toLower().contains(filter) ||
                               artist.toLower().contains(filter);
            if (!match) continue;
        }

        m_bookmarks.append(bm);
        const int row = m_bmTable->rowCount();
        m_bmTable->insertRow(row);
        m_bmTable->setItem(row, 0, new QTableWidgetItem(formatSeconds(bm.positionSec)));
        m_bmTable->setItem(row, 1, new QTableWidgetItem(bm.label));
        m_bmTable->setItem(row, 2, new QTableWidgetItem(title));
        m_bmTable->setItem(row, 3, new QTableWidgetItem(artist));
    }
    m_tabs->setTabText(1, QString("Bookmarks (%1)").arg(m_bookmarks.size()));
}

} // namespace honeycomb
