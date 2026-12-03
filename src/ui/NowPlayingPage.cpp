#include "ui/NowPlayingPage.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTabWidget>
#include <QVBoxLayout>

namespace honeycomb {

namespace {

QString formatDurationMs(int64_t ms) {
    const int64_t totalSec = qMax<int64_t>(0, ms / 1000);
    const int64_t h = totalSec / 3600;
    const int64_t m = (totalSec % 3600) / 60;
    const int64_t s = totalSec % 60;
    if (h > 0) return QString("%1:%2:%3").arg(h).arg(m, 2, 10, QChar('0')).arg(s, 2, 10, QChar('0'));
    return QString("%1:%2").arg(m).arg(s, 2, 10, QChar('0'));
}

} // namespace

NowPlayingPage::NowPlayingPage(Database* db, ArtCache* artCache, QWidget* parent)
    : QWidget(parent), m_db(db), m_artCache(artCache) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(12);

    // ── Hero Now Playing Banner ────────────────────────────────────────────
    auto* heroBox = new QWidget(this);
    heroBox->setStyleSheet("background: rgba(255,255,255,0.035); border: 1px solid #282b38; border-radius: 10px;");
    auto* heroLayout = new QHBoxLayout(heroBox);
    heroLayout->setContentsMargins(14, 14, 14, 14);
    heroLayout->setSpacing(16);

    m_coverLabel = new QLabel(heroBox);
    m_coverLabel->setFixedSize(164, 164);
    m_coverLabel->setAlignment(Qt::AlignCenter);
    m_coverLabel->setStyleSheet("background: #14161e; border-radius: 8px; border: 1px solid #2c3040; color: #6e7588;");
    m_coverLabel->setText("No Track");
    heroLayout->addWidget(m_coverLabel);

    auto* infoCol = new QVBoxLayout();
    infoCol->setSpacing(4);
    m_titleLabel = new QLabel("Not Playing", heroBox);
    m_titleLabel->setStyleSheet("font-size: 20px; font-weight: 700; border: none; background: transparent;");
    m_titleLabel->setWordWrap(true);

    m_artistLabel = new QLabel("Select any album or track to begin listening", heroBox);
    m_artistLabel->setStyleSheet("font-size: 14px; color: #f5a623; font-weight: 600; border: none; background: transparent;");
    m_artistLabel->setWordWrap(true);

    m_albumLabel = new QLabel("", heroBox);
    m_albumLabel->setStyleSheet("font-size: 13px; color: #aeb5c7; border: none; background: transparent;");
    m_albumLabel->setWordWrap(true);

    m_techLabel = new QLabel("", heroBox);
    m_techLabel->setStyleSheet("font-size: 11px; color: #7e8699; border: none; background: transparent;");

    auto* ratingRow = new QHBoxLayout();
    ratingRow->setSpacing(10);
    m_ratingWidget = new StarRatingWidget(heroBox);
    connect(m_ratingWidget, &StarRatingWidget::ratingChanged, this, &NowPlayingPage::ratingChangedRequested);
    m_bookletBtn = new QPushButton("📖 Booklet / Liner Notes", heroBox);
    m_bookletBtn->setVisible(false);
    m_bookletBtn->setStyleSheet("padding: 3px 10px; font-size: 11px;");
    connect(m_bookletBtn, &QPushButton::clicked, this, &NowPlayingPage::openBookletRequested);
    ratingRow->addWidget(m_ratingWidget);
    ratingRow->addWidget(m_bookletBtn);
    ratingRow->addStretch();

    m_queueSummaryLabel = new QLabel("Queue: 0 tracks", heroBox);
    m_queueSummaryLabel->setStyleSheet("font-size: 12px; color: #9aa0b0; border: none; background: transparent;");

    infoCol->addWidget(m_titleLabel);
    infoCol->addWidget(m_artistLabel);
    infoCol->addWidget(m_albumLabel);
    infoCol->addWidget(m_techLabel);
    infoCol->addSpacing(4);
    infoCol->addLayout(ratingRow);
    infoCol->addStretch();
    infoCol->addWidget(m_queueSummaryLabel);
    heroLayout->addLayout(infoCol, 1);
    root->addWidget(heroBox);

    // ── Lower Split: Queue + Quick-Add Assistant | Lyrics & Bio ────────────
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    root->addWidget(splitter, 1);

    // Left: Queue + Quick-Add Search
    auto* leftPane = new QWidget(splitter);
    auto* leftLay = new QVBoxLayout(leftPane);
    leftLay->setContentsMargins(0, 0, 6, 0);
    leftLay->setSpacing(6);

    auto* quickRow = new QHBoxLayout();
    m_quickSearchEdit = new QLineEdit(leftPane);
    m_quickSearchEdit->setPlaceholderText("Now Playing Assistant — search library to queue tracks...");
    m_quickSearchEdit->setClearButtonEnabled(true);
    auto* addNextBtn = new QPushButton("Play Next", leftPane);
    auto* addEndBtn = new QPushButton("+ Enqueue", leftPane);
    quickRow->addWidget(m_quickSearchEdit, 1);
    quickRow->addWidget(addNextBtn);
    quickRow->addWidget(addEndBtn);
    leftLay->addLayout(quickRow);

    m_quickResultsList = new QListWidget(leftPane);
    m_quickResultsList->setMaximumHeight(130);
    m_quickResultsList->setVisible(false);
    leftLay->addWidget(m_quickResultsList);

    auto* qTools = new QHBoxLayout();
    auto* upBtn = new QPushButton("▲ Up", leftPane);
    auto* downBtn = new QPushButton("▼ Down", leftPane);
    auto* remBtn = new QPushButton("Remove", leftPane);
    auto* shufBtn = new QPushButton("Shuffle Queue", leftPane);
    auto* savePlBtn = new QPushButton("Save as Playlist...", leftPane);
    auto* clrBtn = new QPushButton("Clear", leftPane);
    qTools->addWidget(upBtn);
    qTools->addWidget(downBtn);
    qTools->addWidget(remBtn);
    qTools->addStretch();
    qTools->addWidget(shufBtn);
    qTools->addWidget(savePlBtn);
    qTools->addWidget(clrBtn);
    leftLay->addLayout(qTools);

    m_queueTable = new QTableWidget(leftPane);
    m_queueTable->setColumnCount(5);
    m_queueTable->setHorizontalHeaderLabels({"#", "Title", "Artist", "Album", "Time"});
    m_queueTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_queueTable->horizontalHeader()->setStretchLastSection(false);
    m_queueTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_queueTable->setColumnWidth(0, 38);
    m_queueTable->setColumnWidth(2, 150);
    m_queueTable->setColumnWidth(3, 150);
    m_queueTable->setColumnWidth(4, 58);
    m_queueTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_queueTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_queueTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_queueTable->verticalHeader()->setVisible(false);
    leftLay->addWidget(m_queueTable, 1);

    // Right: Synced Lyrics + Artist Bio
    auto* rightTabs = new QTabWidget(splitter);
    auto* lyrPage = new QWidget(rightTabs);
    auto* lyrLay = new QVBoxLayout(lyrPage);
    m_lyricsStatus = new QLabel("Lyrics will appear here when playing.", lyrPage);
    m_lyricsStatus->setStyleSheet("color: #8c92a4; font-size: 11px;");

    m_lyricsOffsetBar = new QWidget(lyrPage);
    auto* offLay = new QHBoxLayout(m_lyricsOffsetBar);
    offLay->setContentsMargins(0, 0, 0, 0);
    offLay->setSpacing(4);
    auto* earlierBtn = new QPushButton("-0.5s", m_lyricsOffsetBar);
    auto* resetOffBtn = new QPushButton("0.0s", m_lyricsOffsetBar);
    auto* laterBtn = new QPushButton("+0.5s", m_lyricsOffsetBar);
    auto* saveOffBtn = new QPushButton("Save .lrc", m_lyricsOffsetBar);
    m_lyricsOffsetLabel = new QLabel("Sync: 0.0s", m_lyricsOffsetBar);
    m_lyricsOffsetLabel->setStyleSheet("color: #f5a623; font-size: 11px; font-weight: 600;");
    for (QPushButton* b : {earlierBtn, resetOffBtn, laterBtn, saveOffBtn}) {
        b->setStyleSheet("padding: 2px 7px; font-size: 11px;");
    }
    offLay->addWidget(m_lyricsOffsetLabel);
    offLay->addStretch();
    offLay->addWidget(earlierBtn);
    offLay->addWidget(resetOffBtn);
    offLay->addWidget(laterBtn);
    offLay->addWidget(saveOffBtn);
    m_lyricsOffsetBar->setVisible(false);

    connect(earlierBtn, &QPushButton::clicked, this, [this]() { adjustLyricsOffset(-500); });
    connect(laterBtn, &QPushButton::clicked, this, [this]() { adjustLyricsOffset(500); });
    connect(resetOffBtn, &QPushButton::clicked, this, [this]() {
        m_lyricsOffsetMs = 0;
        adjustLyricsOffset(0);
    });
    connect(saveOffBtn, &QPushButton::clicked, this, [this]() {
        emit saveLyricsOffsetRequested(m_lyricsOffsetMs);
    });

    m_lyricsList = new QListWidget(lyrPage);
    m_lyricsList->setWordWrap(true);
    lyrLay->addWidget(m_lyricsStatus);
    lyrLay->addWidget(m_lyricsOffsetBar);
    lyrLay->addWidget(m_lyricsList, 1);
    rightTabs->addTab(lyrPage, "Lyrics");

    auto* bioScroll = new QScrollArea(rightTabs);
    bioScroll->setWidgetResizable(true);
    bioScroll->setFrameShape(QFrame::NoFrame);
    auto* bioInner = new QWidget(bioScroll);
    auto* bioLay = new QVBoxLayout(bioInner);
    m_bioPhotoLabel = new QLabel(bioInner);
    m_bioPhotoLabel->setAlignment(Qt::AlignCenter);
    m_bioPhotoLabel->setVisible(false);
    m_bioTextLabel = new QLabel("Artist biography will appear here.", bioInner);
    m_bioTextLabel->setWordWrap(true);
    m_bioTextLabel->setOpenExternalLinks(true);
    m_bioTextLabel->setTextFormat(Qt::RichText);
    bioLay->addWidget(m_bioPhotoLabel);
    bioLay->addWidget(m_bioTextLabel);
    bioLay->addStretch();
    bioScroll->setWidget(bioInner);
    rightTabs->addTab(bioScroll, "Artist Bio");

    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);

    // Connections
    connect(m_quickSearchEdit, &QLineEdit::textChanged, this, &NowPlayingPage::runQuickSearch);
    connect(addNextBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_quickResultsList->currentRow();
        if (r >= 0 && r < m_quickResults.size()) emit playNextTrackRequested(m_quickResults[r]);
    });
    connect(addEndBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_quickResultsList->currentRow();
        if (r >= 0 && r < m_quickResults.size()) emit enqueueTrackRequested(m_quickResults[r]);
    });
    connect(m_quickResultsList, &QListWidget::itemDoubleClicked, this, [this]() {
        const int r = m_quickResultsList->currentRow();
        if (r >= 0 && r < m_quickResults.size()) emit enqueueTrackRequested(m_quickResults[r]);
    });

    connect(m_queueTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        emit playQueueIndexRequested(row);
    });
    connect(upBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_queueTable->currentRow();
        if (r > 0) emit moveQueueIndexRequested(r, r - 1);
    });
    connect(downBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_queueTable->currentRow();
        if (r >= 0 && r + 1 < m_queueTable->rowCount()) emit moveQueueIndexRequested(r, r + 1);
    });
    connect(remBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_queueTable->currentRow();
        if (r >= 0) emit removeQueueIndexRequested(r);
    });
    connect(shufBtn, &QPushButton::clicked, this, &NowPlayingPage::shuffleQueueRequested);
    connect(savePlBtn, &QPushButton::clicked, this, &NowPlayingPage::saveQueueAsPlaylistRequested);
    connect(clrBtn, &QPushButton::clicked, this, &NowPlayingPage::clearQueueRequested);
}

void NowPlayingPage::updateNowPlaying(const Track& track) {
    m_titleLabel->setText(track.title.isEmpty() ? "Unknown Title" : track.title);
    m_artistLabel->setText(track.artist.isEmpty() ? "Unknown Artist" : track.artist);
    QString albText = track.year > 0 ? QString("%1 (%2)").arg(track.album).arg(track.year) : track.album;
    if (!track.discSubtitle.trimmed().isEmpty()) {
        albText += QString("  —  Disc %1: %2").arg(qMax(1, track.discNumber)).arg(track.discSubtitle.trimmed());
    }
    m_albumLabel->setText(albText);

    QStringList tech;
    if (!track.format.isEmpty()) tech << track.format.toUpper();
    if (track.bitrate > 0) tech << QString("%1 kbps").arg(track.bitrate);
    if (track.sampleRate > 0) tech << QString("%1 kHz").arg(track.sampleRate / 1000.0, 0, 'f', 1);
    if (track.bpm > 0) tech << QString("%1 BPM").arg(track.bpm);
    m_techLabel->setText(tech.join("  •  "));

    m_ratingWidget->blockSignals(true);
    m_ratingWidget->setRating(track.rating);
    m_ratingWidget->blockSignals(false);

    if (m_artCache) {
        const QPixmap pm = m_artCache->getFullArtwork(track.artHash, 160);
        if (!pm.isNull()) {
            m_coverLabel->setPixmap(pm);
            m_coverLabel->setText("");
            return;
        }
    }
    m_coverLabel->setPixmap(QPixmap());
    m_coverLabel->setText("No Cover");
}

void NowPlayingPage::syncRating(int halfStars) {
    m_ratingWidget->blockSignals(true);
    m_ratingWidget->setRating(halfStars);
    m_ratingWidget->blockSignals(false);
}

void NowPlayingPage::updateQueue(const QVector<Track>& queue, int currentIndex) {
    m_currentIndex = currentIndex;
    m_queueTable->setRowCount(queue.size());

    int64_t totalMs = 0;
    int64_t remainingMs = 0;
    for (int i = 0; i < queue.size(); ++i) {
        const Track& t = queue[i];
        totalMs += t.durationMs;
        if (i >= currentIndex) remainingMs += t.durationMs;

        auto* numItem = new QTableWidgetItem(i == currentIndex ? "▶" : QString::number(i + 1));
        auto* titleItem = new QTableWidgetItem(t.title);
        auto* artItem = new QTableWidgetItem(t.artist);
        auto* albItem = new QTableWidgetItem(t.album);
        auto* durItem = new QTableWidgetItem(formatDurationMs(t.durationMs));

        if (i == currentIndex) {
            QFont bf = titleItem->font();
            bf.setBold(true);
            for (auto* it : {numItem, titleItem, artItem, albItem, durItem}) {
                it->setFont(bf);
                it->setForeground(QColor("#f5a623"));
            }
        }
        m_queueTable->setItem(i, 0, numItem);
        m_queueTable->setItem(i, 1, titleItem);
        m_queueTable->setItem(i, 2, artItem);
        m_queueTable->setItem(i, 3, albItem);
        m_queueTable->setItem(i, 4, durItem);
    }

    m_queueSummaryLabel->setText(
        QString("Queue: %1 track(s)  •  Total %2  •  Remaining %3")
            .arg(queue.size())
            .arg(formatDurationMs(totalMs), formatDurationMs(remainingMs)));
}

void NowPlayingPage::setBookletAvailable(bool available, int count) {
    if (!m_bookletBtn) return;
    m_bookletBtn->setVisible(available);
    if (available) {
        m_bookletBtn->setText(count > 1 ? QString("📖 Booklet / Notes (%1)").arg(count) : QStringLiteral("📖 Booklet / Liner Notes"));
    }
}

void NowPlayingPage::resetLyricsOffset() {
    m_lyricsOffsetMs = 0;
    if (m_lyricsOffsetLabel) m_lyricsOffsetLabel->setText("Sync: 0.0s");
}

void NowPlayingPage::adjustLyricsOffset(int64_t deltaMs) {
    m_lyricsOffsetMs += deltaMs;
    if (m_lyricsOffsetLabel) {
        const double sec = m_lyricsOffsetMs / 1000.0;
        m_lyricsOffsetLabel->setText(QString("Sync: %1%2s").arg(sec > 0 ? "+" : "").arg(sec, 0, 'f', 1));
    }
    emit lyricsOffsetChangedRequested(m_lyricsOffsetMs);
}

void NowPlayingPage::setLyrics(const LyricsData& lyrics, const QString& statusText) {
    m_lyricsList->clear();
    m_activeLyricLine = -1;
    m_lyricsStatus->setText(statusText);
    if (m_lyricsOffsetBar) m_lyricsOffsetBar->setVisible(lyrics.isSynced && !lyrics.lines.isEmpty());

    for (const auto& line : lyrics.lines) {
        auto* it = new QListWidgetItem(line.text.isEmpty() ? "♪" : line.text);
        if (lyrics.isSynced) it->setTextAlignment(Qt::AlignCenter);
        m_lyricsList->addItem(it);
    }
}

void NowPlayingPage::setActiveLyricLine(int lineIndex) {
    if (lineIndex == m_activeLyricLine) return;
    if (m_activeLyricLine >= 0 && m_activeLyricLine < m_lyricsList->count()) {
        auto* prev = m_lyricsList->item(m_activeLyricLine);
        QFont f = prev->font();
        f.setBold(false);
        prev->setFont(f);
        prev->setForeground(QBrush());
    }
    m_activeLyricLine = lineIndex;
    if (lineIndex >= 0 && lineIndex < m_lyricsList->count()) {
        auto* cur = m_lyricsList->item(lineIndex);
        QFont f = cur->font();
        f.setBold(true);
        cur->setFont(f);
        cur->setForeground(QColor("#f5a623"));
        m_lyricsList->scrollToItem(cur, QAbstractItemView::PositionAtCenter);
    }
}

void NowPlayingPage::setArtistBio(const QString& bioHtml, const QPixmap& artistPhoto) {
    m_bioTextLabel->setText(bioHtml);
    if (!artistPhoto.isNull()) {
        m_bioPhotoLabel->setPixmap(artistPhoto.scaled(220, 140, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        m_bioPhotoLabel->setVisible(true);
    } else {
        m_bioPhotoLabel->setVisible(false);
    }
}

void NowPlayingPage::runQuickSearch(const QString& text) {
    const QString q = text.trimmed();
    m_quickResultsList->clear();
    m_quickResults.clear();
    if (q.size() < 2 || !m_db) {
        m_quickResultsList->setVisible(false);
        return;
    }

    m_quickResults = m_db->queryTracks(RuleGroup{}, q, SortOrder::AlbumArtistYear, QString(), QString(), 25);
    for (const Track& t : m_quickResults) {
        m_quickResultsList->addItem(QString("%1 — %2  [%3]").arg(t.artist, t.title, t.album));
    }
    m_quickResultsList->setVisible(!m_quickResults.isEmpty());
    if (!m_quickResults.isEmpty()) m_quickResultsList->setCurrentRow(0);
}

} // namespace honeycomb
