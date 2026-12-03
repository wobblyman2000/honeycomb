#include "DuplicateFinderDialog.h"

#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>
#include <algorithm>

namespace honeycomb {

namespace {

bool isLosslessFormat(const QString& fmt) {
    const QString u = fmt.trimmed().toUpper();
    return u == "FLAC" || u == "WAV" || u == "ALAC" || u == "WV" || u == "APE" || u == "AIFF" || u == "DSF" || u == "DFF";
}

int computeQualityScore(const Track& t) {
    int score = isLosslessFormat(t.format) ? 10000 : 0;
    score += qMin(4000, t.bitrate);
    score += qMin(2000, t.sampleRate / 100);
    if (t.fileSize > 0) score += static_cast<int>(qMin<int64_t>(500, t.fileSize / (1024 * 1024)));
    return score;
}

QString normalizeKeyPart(const QString& s) {
    QString out = s.trimmed().toLower();
    out.remove(QRegularExpression("[^a-z0-9]+"));
    return out;
}

QString formatSizeMb(int64_t bytes) {
    if (bytes <= 0) return "-";
    return QString("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
}

QString formatDur(int64_t ms) {
    const int64_t s = ms / 1000;
    return QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
}

} // namespace

DuplicateFinderDialog::DuplicateFinderDialog(Database* db, QWidget* parent)
    : QDialog(parent), m_db(db) {
    setWindowTitle("Duplicate Track Finder & Audio Quality Comparator");
    resize(1120, 640);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(10);

    m_summaryLabel = new QLabel("Scanning library for duplicate tracks...", this);
    m_summaryLabel->setStyleSheet("font-weight: 700; color: #f5a623; font-size: 13px;");
    root->addWidget(m_summaryLabel);

    auto* toolbar = new QHBoxLayout();
    auto* autoSelBtn = new QPushButton("Auto-Select Lower Quality Copies", this);
    auto* uncheckBtn = new QPushButton("Uncheck All", this);
    auto* rescanBtn = new QPushButton("Rescan", this);
    toolbar->addWidget(autoSelBtn);
    toolbar->addWidget(uncheckBtn);
    toolbar->addWidget(rescanBtn);
    toolbar->addStretch();
    root->addLayout(toolbar);

    m_table = new QTableWidget(0, 9, this);
    m_table->setHorizontalHeaderLabels({
        "Remove", "Quality", "Artist", "Title", "Album", "Format", "Bitrate", "Size / Length", "File Path"
    });
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Interactive);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Interactive);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Interactive);
    m_table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(6, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(7, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(8, QHeaderView::Stretch);
    m_table->setColumnWidth(2, 160);
    m_table->setColumnWidth(3, 190);
    m_table->setColumnWidth(4, 170);
    root->addWidget(m_table, 1);

    auto* bottom = new QHBoxLayout();
    auto* trashBtn = new QPushButton("Move Checked to Trash", this);
    trashBtn->setStyleSheet("background: #8a2c2c; color: #ffffff; font-weight: 700; padding: 6px 14px;");
    auto* removeDbBtn = new QPushButton("Remove Checked from Library Only", this);
    auto* closeBtn = new QPushButton("Close", this);
    bottom->addWidget(trashBtn);
    bottom->addWidget(removeDbBtn);
    bottom->addStretch();
    bottom->addWidget(closeBtn);
    root->addLayout(bottom);

    connect(autoSelBtn, &QPushButton::clicked, this, &DuplicateFinderDialog::selectLowerQuality);
    connect(uncheckBtn, &QPushButton::clicked, this, &DuplicateFinderDialog::uncheckAll);
    connect(rescanBtn, &QPushButton::clicked, this, &DuplicateFinderDialog::scanDuplicates);
    connect(trashBtn, &QPushButton::clicked, this, [this]() { removeChecked(true); });
    connect(removeDbBtn, &QPushButton::clicked, this, [this]() { removeChecked(false); });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    scanDuplicates();
}

void DuplicateFinderDialog::scanDuplicates() {
    m_rows.clear();
    m_table->setRowCount(0);
    if (!m_db) return;

    const auto allTracks = m_db->queryTracks(RuleGroup{}, QString(), SortOrder::AlbumArtistYear);
    QHash<QString, QVector<Track>> groups;
    for (const Track& t : allTracks) {
        const QString kArt = normalizeKeyPart(t.artist.isEmpty() ? t.albumArtist : t.artist);
        const QString kTit = normalizeKeyPart(t.title);
        if (kArt.isEmpty() || kTit.isEmpty()) continue;
        groups[kArt + "|" + kTit].append(t);
    }

    int dupGroupCount = 0;
    for (auto it = groups.begin(); it != groups.end(); ++it) {
        if (it.value().size() < 2) continue;
        QVector<DupRow> gRows;
        for (const Track& t : it.value()) {
            DupRow r;
            r.track = t;
            r.groupIndex = dupGroupCount;
            r.qualityScore = computeQualityScore(t);
            gRows.append(r);
        }
        std::sort(gRows.begin(), gRows.end(), [](const DupRow& a, const DupRow& b) {
            return a.qualityScore > b.qualityScore;
        });
        gRows.first().isBest = true;
        for (const auto& r : gRows) m_rows.append(r);
        ++dupGroupCount;
    }

    m_table->setRowCount(m_rows.size());
    for (int i = 0; i < m_rows.size(); ++i) {
        const DupRow& r = m_rows[i];
        const Track& t = r.track;

        auto* chk = new QTableWidgetItem();
        chk->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        chk->setCheckState(r.isBest ? Qt::Unchecked : Qt::Checked);
        m_table->setItem(i, 0, chk);

        auto* qualItem = new QTableWidgetItem(r.isBest ? "★ Best" : "Duplicate");
        qualItem->setForeground(r.isBest ? QColor("#4ade80") : QColor("#f5a623"));
        if (r.isBest) {
            QFont f = qualItem->font();
            f.setBold(true);
            qualItem->setFont(f);
        }
        m_table->setItem(i, 1, qualItem);
        m_table->setItem(i, 2, new QTableWidgetItem(t.artist));
        m_table->setItem(i, 3, new QTableWidgetItem(t.title));
        m_table->setItem(i, 4, new QTableWidgetItem(t.album));
        m_table->setItem(i, 5, new QTableWidgetItem(t.format));
        m_table->setItem(i, 6, new QTableWidgetItem(t.bitrate > 0 ? QString("%1 kbps").arg(t.bitrate) : "-"));
        m_table->setItem(i, 7, new QTableWidgetItem(QString("%1  •  %2").arg(formatSizeMb(t.fileSize), formatDur(t.durationMs))));
        m_table->setItem(i, 8, new QTableWidgetItem(t.path));
    }

    if (dupGroupCount == 0) {
        m_summaryLabel->setText("No duplicate tracks found in your library!");
    } else {
        m_summaryLabel->setText(
            QString("Found %1 duplicate track groups (%2 files total). Lower-quality copies are pre-checked for review.")
                .arg(dupGroupCount)
                .arg(m_rows.size()));
    }
}

void DuplicateFinderDialog::selectLowerQuality() {
    for (int i = 0; i < m_rows.size() && i < m_table->rowCount(); ++i) {
        if (auto* it = m_table->item(i, 0)) {
            it->setCheckState(m_rows[i].isBest ? Qt::Unchecked : Qt::Checked);
        }
    }
}

void DuplicateFinderDialog::uncheckAll() {
    for (int i = 0; i < m_table->rowCount(); ++i) {
        if (auto* it = m_table->item(i, 0)) {
            it->setCheckState(Qt::Unchecked);
        }
    }
}

void DuplicateFinderDialog::removeChecked(bool moveToTrash) {
    QStringList paths;
    for (int i = 0; i < m_rows.size() && i < m_table->rowCount(); ++i) {
        if (auto* it = m_table->item(i, 0); it && it->checkState() == Qt::Checked) {
            paths.append(m_rows[i].track.path);
        }
    }
    if (paths.isEmpty()) {
        QMessageBox::information(this, "No Tracks Checked", "Please check one or more duplicate tracks first.");
        return;
    }

    const QString msg = moveToTrash
        ? QString("Move %1 checked duplicate file(s) to the system Trash and remove them from the library?").arg(paths.size())
        : QString("Remove %1 checked duplicate track(s) from the Honeycomb database? (Files on disk will not be deleted.)").arg(paths.size());
    if (QMessageBox::question(this, "Confirm Duplicate Removal", msg, QMessageBox::Yes | QMessageBox::Cancel) != QMessageBox::Yes) {
        return;
    }

    QStringList removedPaths;
    int trashFailed = 0;
    for (const QString& p : paths) {
        if (moveToTrash) {
            if (QFileInfo::exists(p)) {
                if (QFile::moveToTrash(p)) {
                    removedPaths.append(p);
                } else {
                    ++trashFailed;
                }
            } else {
                removedPaths.append(p);
            }
        } else {
            removedPaths.append(p);
        }
    }

    if (!removedPaths.isEmpty()) {
        m_db->removeTracksByPath(removedPaths);
        m_modified = true;
    }
    if (trashFailed > 0) {
        QMessageBox::warning(this, "Some Files Could Not Be Trashed",
                             QString("Removed %1 track(s), but %2 file(s) could not be moved to Trash.")
                                 .arg(removedPaths.size())
                                 .arg(trashFailed));
    }
    scanDuplicates();
}

} // namespace honeycomb
