#include "StatsHistoryPage.h"

#include <QDateTime>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace honeycomb {

namespace {

QString formatHoursMins(int64_t ms) {
    const int64_t totalMins = ms / 60000;
    const int64_t hrs = totalMins / 60;
    const int64_t mins = totalMins % 60;
    if (hrs >= 24) {
        const int64_t days = hrs / 24;
        const int64_t remHrs = hrs % 24;
        return QString("%1d %2h %3m").arg(days).arg(remHrs).arg(mins);
    }
    if (hrs > 0) return QString("%1h %2m").arg(hrs).arg(mins);
    return QString("%1m").arg(mins);
}

QString formatTrackMs(int64_t ms) {
    const int64_t secs = ms / 1000;
    return QString("%1:%2").arg(secs / 60).arg(secs % 60, 2, 10, QChar('0'));
}

QWidget* makeKpiCard(const QString& title, QLabel*& valueOut, QWidget* parent) {
    auto* card = new QWidget(parent);
    card->setStyleSheet("background: #1a1c24; border: 1px solid #2b2f3f; border-radius: 6px;");
    auto* lay = new QVBoxLayout(card);
    lay->setContentsMargins(12, 10, 12, 10);
    lay->setSpacing(2);
    auto* lbl = new QLabel(title, card);
    lbl->setStyleSheet("color: #8c92a4; font-size: 11px; font-weight: 600; border: none;");
    valueOut = new QLabel("0", card);
    valueOut->setStyleSheet("color: #f5a623; font-size: 20px; font-weight: 700; border: none;");
    lay->addWidget(lbl);
    lay->addWidget(valueOut);
    return card;
}

QTableWidget* makeStatTable(const QStringList& headers, QWidget* parent) {
    auto* tbl = new QTableWidget(0, headers.size(), parent);
    tbl->setHorizontalHeaderLabels(headers);
    tbl->verticalHeader()->setVisible(false);
    tbl->setSelectionBehavior(QAbstractItemView::SelectRows);
    tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tbl->setShowGrid(false);
    tbl->setAlternatingRowColors(true);
    tbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    tbl->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    for (int i = 2; i < headers.size(); ++i) {
        tbl->horizontalHeader()->setSectionResizeMode(i, QHeaderView::ResizeToContents);
    }
    return tbl;
}

} // namespace

StatsHistoryPage::StatsHistoryPage(Database* db, QWidget* parent)
    : QWidget(parent), m_db(db) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    auto* hdr = new QHBoxLayout();
    auto* title = new QLabel("Listening History & Statistics", this);
    title->setStyleSheet("font-size: 18px; font-weight: 700;");
    m_periodCombo = new QComboBox(this);
    m_periodCombo->addItem("All Time", 0);
    m_periodCombo->addItem("Last 7 Days", 7);
    m_periodCombo->addItem("Last 30 Days", 30);
    m_periodCombo->addItem("Last Year", 365);
    auto* refreshBtn = new QPushButton("Refresh", this);
    hdr->addWidget(title);
    hdr->addStretch();
    hdr->addWidget(new QLabel("Period:", this));
    hdr->addWidget(m_periodCombo);
    hdr->addWidget(refreshBtn);
    root->addLayout(hdr);

    auto* kpiRow = new QHBoxLayout();
    kpiRow->setSpacing(8);
    kpiRow->addWidget(makeKpiCard("TOTAL PLAYS", m_playsVal, this), 1);
    kpiRow->addWidget(makeKpiCard("LISTENING TIME", m_listenVal, this), 1);
    kpiRow->addWidget(makeKpiCard("TRACKS", m_tracksVal, this), 1);
    kpiRow->addWidget(makeKpiCard("ALBUMS", m_albumsVal, this), 1);
    kpiRow->addWidget(makeKpiCard("ARTISTS", m_artistsVal, this), 1);
    root->addLayout(kpiRow);

    auto* tabs = new QTabWidget(this);

    // Tab 1: Top Charts (2x2 Grid)
    auto* chartsTab = new QWidget(tabs);
    auto* grid = new QGridLayout(chartsTab);
    grid->setContentsMargins(6, 8, 6, 6);
    grid->setSpacing(10);

    auto wrapBox = [&](const QString& label, QTableWidget* tbl) {
        auto* box = new QWidget(chartsTab);
        auto* v = new QVBoxLayout(box);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(4);
        auto* l = new QLabel(label, box);
        l->setStyleSheet("font-size: 13px; font-weight: 700; color: #c4c8d4;");
        v->addWidget(l);
        v->addWidget(tbl, 1);
        return box;
    };

    m_topArtistsTable = makeStatTable({"#", "Artist", "Plays", "Time"}, chartsTab);
    m_topAlbumsTable = makeStatTable({"#", "Album", "Artist", "Plays", "Time"}, chartsTab);
    m_topTracksTable = makeStatTable({"#", "Track", "Artist", "Plays", "Time"}, chartsTab);
    m_topGenresTable = makeStatTable({"#", "Genre", "Count", "Time"}, chartsTab);

    grid->addWidget(wrapBox("Top Artists", m_topArtistsTable), 0, 0);
    grid->addWidget(wrapBox("Top Albums", m_topAlbumsTable), 0, 1);
    grid->addWidget(wrapBox("Top Tracks", m_topTracksTable), 1, 0);
    grid->addWidget(wrapBox("Top Genres", m_topGenresTable), 1, 1);

    tabs->addTab(chartsTab, "Top Charts");

    // Tab 2: Play History Timeline
    auto* histTab = new QWidget(tabs);
    auto* histLay = new QVBoxLayout(histTab);
    histLay->setContentsMargins(6, 8, 6, 6);
    m_historyTable = new QTableWidget(0, 5, histTab);
    m_historyTable->setHorizontalHeaderLabels({"Played At", "Title", "Artist", "Album", "Time"});
    m_historyTable->verticalHeader()->setVisible(false);
    m_historyTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_historyTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_historyTable->setShowGrid(false);
    m_historyTable->setAlternatingRowColors(true);
    m_historyTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_historyTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_historyTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_historyTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_historyTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    histLay->addWidget(m_historyTable, 1);
    tabs->addTab(histTab, "Play History");

    root->addWidget(tabs, 1);

    connect(m_periodCombo, &QComboBox::currentIndexChanged, this, [this](int) { refresh(); });
    connect(refreshBtn, &QPushButton::clicked, this, &StatsHistoryPage::refresh);

    connect(m_topArtistsTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (auto* it = m_topArtistsTable->item(row, 1)) emit findArtistRequested(it->text());
    });
    connect(m_topAlbumsTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (auto* it = m_topAlbumsTable->item(row, 1)) emit findAlbumRequested(it->text());
    });
    connect(m_historyTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (row >= 0 && row < m_history.size()) {
            QVector<Track> queue;
            queue.reserve(m_history.size());
            for (const auto& e : m_history) queue.append(e.track);
            emit playTracksRequested(queue, row);
        }
    });
}

void StatsHistoryPage::populateStatTable(QTableWidget* table,
                                         const QVector<Database::StatItem>& items,
                                         bool showSub) {
    table->setRowCount(0);
    for (int i = 0; i < items.size(); ++i) {
        const auto& it = items[i];
        table->insertRow(i);
        table->setItem(i, 0, new QTableWidgetItem(QString::number(i + 1)));
        table->setItem(i, 1, new QTableWidgetItem(it.name));
        int col = 2;
        if (showSub) {
            table->setItem(i, col++, new QTableWidgetItem(it.sub));
        }
        table->setItem(i, col++, new QTableWidgetItem(QString::number(it.playCount)));
        table->setItem(i, col, new QTableWidgetItem(formatHoursMins(it.totalMs)));
    }
}

void StatsHistoryPage::refresh() {
    if (!m_db) return;
    const int days = m_periodCombo->currentData().toInt();
    const int64_t since = days > 0 ? (QDateTime::currentSecsSinceEpoch() - int64_t(days) * 86400) : 0;

    const auto st = m_db->queryLibraryStats(since);
    m_playsVal->setText(QString::number(st.totalPlays));
    m_listenVal->setText(formatHoursMins(st.totalListenMs));
    m_tracksVal->setText(QString::number(st.totalTracks));
    m_albumsVal->setText(QString::number(st.totalAlbums));
    m_artistsVal->setText(QString::number(st.totalArtists));

    populateStatTable(m_topArtistsTable, m_db->queryTopArtists(since, 25), false);
    populateStatTable(m_topAlbumsTable, m_db->queryTopAlbums(since, 25), true);
    populateStatTable(m_topTracksTable, m_db->queryTopTracks(since, 30), true);
    populateStatTable(m_topGenresTable, m_db->queryTopGenres(since, 20), false);

    m_history = m_db->queryPlayHistory(250);
    m_historyTable->setRowCount(0);
    for (int i = 0; i < m_history.size(); ++i) {
        const auto& e = m_history[i];
        m_historyTable->insertRow(i);
        m_historyTable->setItem(i, 0, new QTableWidgetItem(
            QDateTime::fromSecsSinceEpoch(e.playedAt).toString("yyyy-MM-dd HH:mm")));
        m_historyTable->setItem(i, 1, new QTableWidgetItem(e.track.title));
        m_historyTable->setItem(i, 2, new QTableWidgetItem(e.track.artist));
        m_historyTable->setItem(i, 3, new QTableWidgetItem(e.track.album));
        m_historyTable->setItem(i, 4, new QTableWidgetItem(formatTrackMs(e.track.durationMs)));
    }
}

} // namespace honeycomb
