#include "AutoRateDialog.h"

#include <QDateTime>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace honeycomb {

AutoRateDialog::AutoRateDialog(Database* db, QWidget* parent)
    : QDialog(parent), m_db(db) {
    setWindowTitle("Auto-Rate Tracks (Play & Skip Intelligence)");
    resize(860, 540);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(8);

    auto* desc = new QLabel(
        "Calculates suggested star ratings from each track's <b>Play Count</b>, <b>Skip Count</b>, "
        "<b>❤️ Loved</b> status, and listening recency — just like MusicBee's Auto-Rate.",
        this);
    desc->setWordWrap(true);
    root->addWidget(desc);

    auto* opts = new QHBoxLayout();
    m_onlyUnratedCheck = new QCheckBox("Only rate currently unrated tracks (protect manual ratings)", this);
    m_onlyUnratedCheck->setChecked(true);
    m_lovedFiveStarCheck = new QCheckBox("Rate ❤️ Loved tracks as 5★", this);
    m_lovedFiveStarCheck->setChecked(true);
    opts->addWidget(m_onlyUnratedCheck);
    opts->addSpacing(16);
    opts->addWidget(m_lovedFiveStarCheck);
    opts->addStretch();
    root->addLayout(opts);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setStyleSheet("color: #f5a623; font-weight: 600;");
    root->addWidget(m_summaryLabel);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(7);
    m_table->setHorizontalHeaderLabels({"Apply", "Title", "Artist", "Plays", "Skips", "Current", "Suggested"});
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(6, QHeaderView::ResizeToContents);
    root->addWidget(m_table, 1);

    auto* btns = new QHBoxLayout();
    auto* selAllBtn = new QPushButton("Check All", this);
    auto* selNoneBtn = new QPushButton("Uncheck All", this);
    m_applyBtn = new QPushButton("Apply Checked Ratings", this);
    auto* closeBtn = new QPushButton("Close", this);
    btns->addWidget(selAllBtn);
    btns->addWidget(selNoneBtn);
    btns->addStretch(1);
    btns->addWidget(m_applyBtn);
    btns->addWidget(closeBtn);
    root->addLayout(btns);

    if (m_db) {
        m_allTracks = m_db->queryTracks(RuleGroup{}, QString(), SortOrder::AlbumArtistYear);
    }

    connect(m_onlyUnratedCheck, &QCheckBox::toggled, this, &AutoRateDialog::recompute);
    connect(m_lovedFiveStarCheck, &QCheckBox::toggled, this, &AutoRateDialog::recompute);
    connect(selAllBtn, &QPushButton::clicked, this, [this]() {
        for (int i = 0; i < m_table->rowCount(); ++i) {
            if (auto* it = m_table->item(i, 0)) it->setCheckState(Qt::Checked);
        }
    });
    connect(selNoneBtn, &QPushButton::clicked, this, [this]() {
        for (int i = 0; i < m_table->rowCount(); ++i) {
            if (auto* it = m_table->item(i, 0)) it->setCheckState(Qt::Unchecked);
        }
    });
    connect(m_applyBtn, &QPushButton::clicked, this, &AutoRateDialog::applyChecked);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    recompute();
}

void AutoRateDialog::recompute() {
    m_candidates.clear();
    const bool onlyUnrated = m_onlyUnratedCheck->isChecked();
    const bool lovedFive = m_lovedFiveStarCheck->isChecked();
    const int64_t now = QDateTime::currentSecsSinceEpoch();

    for (const Track& t : m_allTracks) {
        if (onlyUnrated && t.rating > 0) continue;
        if (t.playCount <= 0 && t.skipCount <= 0 && !t.isLoved) continue;

        int suggested = 0;
        if (lovedFive && t.isLoved) {
            suggested = 10; // 5.0★
        } else {
            // Affinity score from plays, skips, and recency
            double stars = 2.5;
            stars += std::log2(1.0 + double(t.playCount)) * 0.75;
            stars -= double(t.skipCount) * 0.45;
            if (t.lastPlayed > 0 && (now - t.lastPlayed) <= 30LL * 86400) {
                stars += 0.35;
            }
            if (t.isLoved) stars = qMax(stars, 4.5);
            suggested = qBound(2, static_cast<int>(std::lround(stars * 2.0)), 10);
        }

        if (suggested != t.rating) {
            m_candidates.append({t, suggested});
        }
    }

    std::sort(m_candidates.begin(), m_candidates.end(), [](const Candidate& a, const Candidate& b) {
        if (a.suggestedRating != b.suggestedRating) return a.suggestedRating > b.suggestedRating;
        return a.track.playCount > b.track.playCount;
    });

    m_table->setRowCount(m_candidates.size());
    for (int i = 0; i < m_candidates.size(); ++i) {
        const auto& c = m_candidates[i];
        auto* chk = new QTableWidgetItem();
        chk->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
        chk->setCheckState(Qt::Checked);
        m_table->setItem(i, 0, chk);
        m_table->setItem(i, 1, new QTableWidgetItem((c.track.isLoved ? "❤️ " : "") + c.track.title));
        m_table->setItem(i, 2, new QTableWidgetItem(c.track.artist));
        m_table->setItem(i, 3, new QTableWidgetItem(QString::number(c.track.playCount)));
        m_table->setItem(i, 4, new QTableWidgetItem(QString::number(c.track.skipCount)));
        m_table->setItem(i, 5, new QTableWidgetItem(formatStarRating(c.track.rating)));
        auto* sugItem = new QTableWidgetItem(formatStarRating(c.suggestedRating));
        sugItem->setForeground(QColor("#f5a623"));
        m_table->setItem(i, 6, sugItem);
    }

    m_summaryLabel->setText(
        m_candidates.isEmpty()
            ? "No tracks need auto-rating right now (play or ❤️ love more tracks first)."
            : QString("Found %1 track(s) ready for auto-rating.").arg(m_candidates.size()));
    m_applyBtn->setEnabled(!m_candidates.isEmpty());
}

void AutoRateDialog::applyChecked() {
    if (!m_db) return;
    int applied = 0;
    for (int i = 0; i < m_candidates.size(); ++i) {
        if (m_table->item(i, 0)->checkState() != Qt::Checked) continue;
        m_db->setTrackRating(m_candidates[i].track.id, m_candidates[i].suggestedRating);
        ++applied;
    }
    m_appliedCount += applied;
    QMessageBox::information(this, "Auto-Rate Applied",
                             QString("Updated star ratings for %1 track(s).").arg(applied));
    accept();
}

} // namespace honeycomb
