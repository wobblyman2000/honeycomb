#include "StatsHistoryPage.h"

#include <QDateTime>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QPainter>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace honeycomb {

namespace {

class BarChartWidget : public QWidget {
public:
    explicit BarChartWidget(const QString& title, const QColor& barColor, QWidget* parent = nullptr, int maxRows = 9)
        : QWidget(parent), m_title(title), m_barColor(barColor), m_maxRows(maxRows) {
        setMinimumHeight(maxRows > 9 ? 280 : 200);
    }

    void setItems(const QVector<QPair<QString, int>>& items, int totalCount) {
        m_items = items;
        m_total = qMax(1, totalCount);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.fillRect(rect(), QColor("#181a22"));
        p.setPen(QColor("#2b2f3f"));
        p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 6, 6);

        p.setPen(QColor("#e8ebf4"));
        QFont tf = font();
        tf.setBold(true);
        tf.setPointSize(11);
        p.setFont(tf);
        p.drawText(QRect(12, 8, width() - 24, 22), Qt::AlignLeft | Qt::AlignVCenter, m_title);

        if (m_items.isEmpty()) {
            p.setPen(QColor("#8c92a4"));
            QFont ef = font();
            ef.setPointSize(10);
            p.setFont(ef);
            p.drawText(rect(), Qt::AlignCenter, "No data yet");
            return;
        }

        int maxVal = 1;
        for (const auto& it : m_items) maxVal = qMax(maxVal, it.second);

        const int rows = qMin(m_items.size(), m_maxRows);
        const int topY = 36;
        const int rowH = qMax(18, (height() - topY - 10) / qMax(1, rows));
        const int labelW = 115;
        const int valW = 86;
        const int barX = 12 + labelW + 6;
        const int barMaxW = qMax(40, width() - barX - valW - 14);

        QFont rf = font();
        rf.setPointSize(9);
        p.setFont(rf);

        for (int i = 0; i < rows; ++i) {
            const int y = topY + i * rowH;
            const auto& it = m_items[i];

            p.setPen(QColor("#c4c8d4"));
            p.drawText(QRect(12, y, labelW, rowH), Qt::AlignRight | Qt::AlignVCenter,
                       p.fontMetrics().elidedText(it.first, Qt::ElideRight, labelW));

            const int bh = qMax(10, rowH - 8);
            const int by = y + (rowH - bh) / 2;
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#232634"));
            p.drawRoundedRect(barX, by, barMaxW, bh, 4, 4);

            const int bw = qMax(4, static_cast<int>((static_cast<double>(it.second) / maxVal) * barMaxW));
            p.setBrush(m_barColor);
            p.drawRoundedRect(barX, by, bw, bh, 4, 4);

            const double pct = (100.0 * it.second) / m_total;
            p.setPen(QColor("#9aa0b4"));
            p.drawText(QRect(barX + barMaxW + 6, y, valW, rowH), Qt::AlignLeft | Qt::AlignVCenter,
                       QString("%1 (%2%)").arg(it.second).arg(pct, 0, 'f', 0));
        }
    }

public:
    void setTitle(const QString& title) { m_title = title; update(); }

private:
    QString m_title;
    QColor m_barColor;
    int m_maxRows = 9;
    QVector<QPair<QString, int>> m_items;
    int m_total = 1;
};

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

    // Tab 3: Visual Library Breakdown Charts
    auto* vizTab = new QWidget(tabs);
    auto* vizGrid = new QGridLayout(vizTab);
    vizGrid->setContentsMargins(6, 8, 6, 6);
    vizGrid->setSpacing(10);
    m_formatChart = new BarChartWidget("Audio Formats", QColor("#4dd0e1"), vizTab);
    m_bitrateChart = new BarChartWidget("Audio Quality / Bitrate", QColor("#81c784"), vizTab);
    m_decadeChart = new BarChartWidget("Decades", QColor("#f5a623"), vizTab);
    m_genreChart = new BarChartWidget("Top Genres (Tracks)", QColor("#c792ea"), vizTab);
    vizGrid->addWidget(m_formatChart, 0, 0);
    vizGrid->addWidget(m_bitrateChart, 0, 1);
    vizGrid->addWidget(m_decadeChart, 1, 0);
    vizGrid->addWidget(m_genreChart, 1, 1);
    tabs->addTab(vizTab, "Library Charts");

    // Tab 4: Forgotten Gems (4★-5★ tracks not played in 6+ months)
    auto* gemsTab = new QWidget(tabs);
    auto* gemsLay = new QVBoxLayout(gemsTab);
    gemsLay->setContentsMargins(6, 8, 6, 6);
    gemsLay->setSpacing(6);
    auto* gemsHdr = new QHBoxLayout();
    auto* gemsInfo = new QLabel("High-rated tracks (4★–5★) you haven't played in 6+ months:", gemsTab);
    gemsInfo->setStyleSheet("color: #9aa0b4; font-size: 12px;");
    auto* playGemsBtn = new QPushButton("▶ Play Forgotten Gems", gemsTab);
    gemsHdr->addWidget(gemsInfo, 1);
    gemsHdr->addWidget(playGemsBtn);
    gemsLay->addLayout(gemsHdr);

    m_forgottenTable = new QTableWidget(0, 5, gemsTab);
    m_forgottenTable->setHorizontalHeaderLabels({"Title", "Artist", "Album", "Rating", "Last Played"});
    m_forgottenTable->verticalHeader()->setVisible(false);
    m_forgottenTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_forgottenTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_forgottenTable->setShowGrid(false);
    m_forgottenTable->setAlternatingRowColors(true);
    m_forgottenTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_forgottenTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_forgottenTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_forgottenTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_forgottenTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    gemsLay->addWidget(m_forgottenTable, 1);
    tabs->addTab(gemsTab, "Forgotten Gems");

    // Tab 5: Year in Review (12-month listening activity & yearly summary)
    auto* yearTab = new QWidget(tabs);
    auto* yearLay = new QVBoxLayout(yearTab);
    yearLay->setContentsMargins(6, 8, 6, 6);
    yearLay->setSpacing(10);
    m_yearSummaryLabel = new QLabel("Listening Year in Review", yearTab);
    m_yearSummaryLabel->setWordWrap(true);
    m_yearSummaryLabel->setStyleSheet(
        "background: #1a1c24; border: 1px solid #2b2f3f; border-radius: 6px; "
        "padding: 12px; color: #e8ebf4; font-size: 13px;");
    m_monthlyChart = new BarChartWidget("Monthly Listening Activity (Last 12 Months)", QColor("#f5a623"), yearTab, 12);
    yearLay->addWidget(m_yearSummaryLabel);
    yearLay->addWidget(m_monthlyChart, 1);
    tabs->addTab(yearTab, "Year in Review");

    root->addWidget(tabs, 1);

    connect(m_periodCombo, &QComboBox::currentIndexChanged, this, [this](int) { refresh(); });
    connect(refreshBtn, &QPushButton::clicked, this, &StatsHistoryPage::refresh);
    connect(playGemsBtn, &QPushButton::clicked, this, [this]() {
        if (!m_forgottenGems.isEmpty()) emit playTracksRequested(m_forgottenGems, 0);
    });
    connect(m_forgottenTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (row >= 0 && row < m_forgottenGems.size()) {
            emit playTracksRequested(m_forgottenGems, row);
        }
    });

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

    // Populate distinct calendar years from play_history without losing selection
    {
        const int prevData = m_periodCombo->currentData().toInt();
        const QVector<int> years = m_db->queryPlayHistoryYears();
        const int curYear = QDate::currentDate().year();
        QVector<int> allYears = years;
        if (!allYears.contains(curYear)) allYears.prepend(curYear);

        const QSignalBlocker blocker(m_periodCombo);
        while (m_periodCombo->count() > 4) {
            m_periodCombo->removeItem(m_periodCombo->count() - 1);
        }
        for (int y : allYears) {
            m_periodCombo->addItem(QString("Year %1").arg(y), 10000 + y);
        }
        const int idx = m_periodCombo->findData(prevData);
        if (idx >= 0) m_periodCombo->setCurrentIndex(idx);
    }

    const int periodCode = m_periodCombo->currentData().toInt();
    int64_t since = 0;
    int64_t until = 0;
    int selectedYear = 0;
    if (periodCode >= 10000) {
        selectedYear = periodCode - 10000;
        since = QDateTime(QDate(selectedYear, 1, 1), QTime(0, 0, 0)).toSecsSinceEpoch();
        until = QDateTime(QDate(selectedYear + 1, 1, 1), QTime(0, 0, 0)).toSecsSinceEpoch();
    } else if (periodCode > 0) {
        since = QDateTime::currentSecsSinceEpoch() - int64_t(periodCode) * 86400;
    }

    const auto st = m_db->queryLibraryStats(since, until);
    m_playsVal->setText(QString::number(st.totalPlays));
    m_listenVal->setText(formatHoursMins(st.totalListenMs));
    m_tracksVal->setText(QString::number(st.totalTracks));
    m_albumsVal->setText(QString::number(st.totalAlbums));
    m_artistsVal->setText(QString::number(st.totalArtists));

    populateStatTable(m_topArtistsTable, m_db->queryTopArtists(since, 25, until), false);
    populateStatTable(m_topAlbumsTable, m_db->queryTopAlbums(since, 25, until), true);
    populateStatTable(m_topTracksTable, m_db->queryTopTracks(since, 30, until), true);
    populateStatTable(m_topGenresTable, m_db->queryTopGenres(since, 20, until), false);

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

    // Visual breakdown charts & Forgotten Gems
    const QVector<Track> allTracks = m_db->queryTracks(RuleGroup{}, QString(), SortOrder::AlbumArtistYear);
    QHash<QString, int> fmtCounts, brCounts, decCounts, genCounts;
    m_forgottenGems.clear();
    const int64_t sixMonthsAgo = QDateTime::currentSecsSinceEpoch() - int64_t(180) * 86400;

    for (const Track& t : allTracks) {
        const QString fmt = t.format.isEmpty() ? "Unknown" : t.format.toUpper();
        ++fmtCounts[fmt];

        if (fmt == "FLAC" || fmt == "WAV" || fmt == "ALAC" || fmt == "APE" || fmt == "WV") {
            ++brCounts["Lossless"];
        } else if (t.bitrate >= 300) {
            ++brCounts["320 kbps"];
        } else if (t.bitrate >= 192) {
            ++brCounts["192–256 kbps"];
        } else if (t.bitrate > 0) {
            ++brCounts["< 192 kbps"];
        } else {
            ++brCounts["Unknown"];
        }

        if (t.year >= 1900 && t.year <= 2099) {
            ++decCounts[QString("%1s").arg((t.year / 10) * 10)];
        } else {
            ++decCounts["Unknown"];
        }

        for (const QString& part : t.genre.split(';', Qt::SkipEmptyParts)) {
            const QString g = part.trimmed();
            if (!g.isEmpty()) ++genCounts[g];
        }

        if ((t.rating >= 8 || t.isLoved) && (t.lastPlayed == 0 || t.lastPlayed < sixMonthsAgo)) {
            m_forgottenGems.append(t);
        }
    }

    auto toSortedPairs = [](const QHash<QString, int>& map) {
        QVector<QPair<QString, int>> out;
        out.reserve(map.size());
        for (auto it = map.begin(); it != map.end(); ++it) out.append({it.key(), it.value()});
        std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        return out;
    };

    const int n = qMax(1, allTracks.size());
    if (auto* c = static_cast<BarChartWidget*>(m_formatChart)) c->setItems(toSortedPairs(fmtCounts), n);
    if (auto* c = static_cast<BarChartWidget*>(m_bitrateChart)) c->setItems(toSortedPairs(brCounts), n);
    if (auto* c = static_cast<BarChartWidget*>(m_decadeChart)) c->setItems(toSortedPairs(decCounts), n);
    if (auto* c = static_cast<BarChartWidget*>(m_genreChart)) c->setItems(toSortedPairs(genCounts), n);

    // Year in Review: aggregate either selected calendar year (Jan–Dec) or rolling last 12 months
    {
        const QDate today = QDate::currentDate();
        QVector<QPair<QString, int>> monthBuckets;
        QHash<QString, int> monthIndex;
        if (selectedYear > 0) {
            for (int m = 1; m <= 12; ++m) {
                const QDate d(selectedYear, m, 1);
                const QString key = d.toString("yyyy-MM");
                monthIndex.insert(key, monthBuckets.size());
                monthBuckets.append({d.toString("MMM yyyy"), 0});
            }
        } else {
            for (int m = 11; m >= 0; --m) {
                const QDate d = today.addMonths(-m);
                const QString key = d.toString("yyyy-MM");
                monthIndex.insert(key, monthBuckets.size());
                monthBuckets.append({d.toString("MMM yyyy"), 0});
            }
        }
        const auto yearHist = m_db->queryPlayHistory(20000);
        int yearPlays = 0;
        int64_t yearMs = 0;
        QHash<QString, int> yearArtistPlays;
        QHash<QString, int> yearAlbumPlays;
        for (const auto& e : yearHist) {
            const QDate d = QDateTime::fromSecsSinceEpoch(e.playedAt).date();
            const QString key = d.toString("yyyy-MM");
            auto it = monthIndex.constFind(key);
            if (it != monthIndex.constEnd()) {
                monthBuckets[it.value()].second++;
                ++yearPlays;
                yearMs += e.track.durationMs;
                if (!e.track.artist.isEmpty()) ++yearArtistPlays[e.track.artist];
                if (!e.track.album.isEmpty()) ++yearAlbumPlays[e.track.album];
            }
        }
        QString topArt = "—";
        int topArtCnt = 0;
        for (auto it = yearArtistPlays.begin(); it != yearArtistPlays.end(); ++it) {
            if (it.value() > topArtCnt) { topArtCnt = it.value(); topArt = it.key(); }
        }
        QString topAlb = "—";
        int topAlbCnt = 0;
        for (auto it = yearAlbumPlays.begin(); it != yearAlbumPlays.end(); ++it) {
            if (it.value() > topAlbCnt) { topAlbCnt = it.value(); topAlb = it.key(); }
        }
        const QString heading = (selectedYear > 0)
            ? QString("%1 Year in Review").arg(selectedYear)
            : QStringLiteral("Last 12 Months Summary");
        if (m_yearSummaryLabel) {
            m_yearSummaryLabel->setText(
                QString("<b>%1:</b>  %2 plays  •  %3 listened  •  "
                        "Top Artist: <span style='color:#f5a623'>%4</span> (%5)  •  "
                        "Top Album: <span style='color:#f5a623'>%6</span> (%7)")
                    .arg(heading)
                    .arg(yearPlays)
                    .arg(formatHoursMins(yearMs))
                    .arg(topArt.toHtmlEscaped())
                    .arg(topArtCnt)
                    .arg(topAlb.toHtmlEscaped())
                    .arg(topAlbCnt));
        }
        if (auto* c = static_cast<BarChartWidget*>(m_monthlyChart)) {
            c->setTitle(selectedYear > 0
                ? QString("Monthly Listening Activity (%1)").arg(selectedYear)
                : QStringLiteral("Monthly Listening Activity (Last 12 Months)"));
            c->setItems(monthBuckets, qMax(1, yearPlays));
        }
    }

    std::sort(m_forgottenGems.begin(), m_forgottenGems.end(), [](const Track& a, const Track& b) {
        if (a.isLoved != b.isLoved) return a.isLoved;
        if (a.rating != b.rating) return a.rating > b.rating;
        return a.lastPlayed < b.lastPlayed;
    });
    if (m_forgottenGems.size() > 150) m_forgottenGems.resize(150);

    m_forgottenTable->setRowCount(0);
    for (int i = 0; i < m_forgottenGems.size(); ++i) {
        const Track& t = m_forgottenGems[i];
        m_forgottenTable->insertRow(i);
        m_forgottenTable->setItem(i, 0, new QTableWidgetItem(t.title));
        m_forgottenTable->setItem(i, 1, new QTableWidgetItem(t.artist));
        m_forgottenTable->setItem(i, 2, new QTableWidgetItem(t.album));
        m_forgottenTable->setItem(i, 3, new QTableWidgetItem(
            (t.isLoved ? QString("❤ ") : QString()) + formatStarRating(t.rating)));
        m_forgottenTable->setItem(i, 4, new QTableWidgetItem(
            t.lastPlayed > 0 ? QDateTime::fromSecsSinceEpoch(t.lastPlayed).toString("yyyy-MM-dd") : "Never"));
    }
}

} // namespace honeycomb
