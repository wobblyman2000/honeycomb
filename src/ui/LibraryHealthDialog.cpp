#include "ui/LibraryHealthDialog.h"

#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>
#include <algorithm>

namespace honeycomb {

namespace {

QString normalizeKey(const QString& s) {
    QString out = s.trimmed().toLower();
    out.remove(QRegularExpression(R"([^a-z0-9\s])"));
    out.replace(QRegularExpression(R"(\s+)"), " ");
    return out.trimmed();
}

int qualityScore(const Track& t) {
    const QString fmt = t.format.toUpper();
    int losslessBonus = 0;
    if (fmt == "FLAC" || fmt == "ALAC" || fmt == "WAV" || fmt == "WV" || fmt == "APE" || fmt == "DSF" || fmt == "DFF") {
        losslessBonus = 100000;
    } else if (fmt == "OPUS" || fmt == "AAC" || fmt == "M4A" || fmt == "OGG") {
        losslessBonus = 200;
    }
    const qint64 fileSize = QFileInfo(t.path).size();
    return losslessBonus + t.bitrate * 10 + (t.sampleRate / 1000) + static_cast<int>(qMin<qint64>(fileSize / (1024 * 1024), 500));
}

QString backingFilePath(const QString& trackPath) {
    if (trackPath.startsWith("cue://")) {
        const QString rest = trackPath.mid(6);
        const int pipe = rest.indexOf('|');
        return pipe > 0 ? rest.left(pipe) : rest;
    }
    return trackPath;
}

QString formatFileSize(qint64 bytes) {
    if (bytes <= 0) return "-";
    if (bytes < 1024 * 1024) return QString("%1 KB").arg(bytes / 1024);
    return QString("%1 MB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 1);
}

} // namespace

LibraryHealthDialog::LibraryHealthDialog(Database* db, QWidget* parent)
    : QDialog(parent), m_db(db) {
    setWindowTitle("Library Health & Duplicate Finder");
    resize(980, 620);

    auto* root = new QVBoxLayout(this);

    auto* topBar = new QHBoxLayout();
    m_summaryLabel = new QLabel("Scanning library...", this);
    m_summaryLabel->setStyleSheet("font-weight: 600; font-size: 13px;");
    auto* rescanBtn = new QPushButton("Rescan Health", this);
    topBar->addWidget(m_summaryLabel, 1);
    topBar->addWidget(rescanBtn);
    root->addLayout(topBar);

    m_tabs = new QTabWidget(this);
    root->addWidget(m_tabs, 1);

    // ── Tab 1: Duplicates ──────────────────────────────────────────────────
    auto* dupPage = new QWidget(this);
    auto* dupLayout = new QVBoxLayout(dupPage);

    auto* dupControls = new QHBoxLayout();
    dupControls->addWidget(new QLabel("Match mode:", this));
    m_dupModeCombo = new QComboBox(this);
    m_dupModeCombo->addItem("Artist + Title (Recommended)", 0);
    m_dupModeCombo->addItem("Strict (Artist + Album + Title)", 1);
    m_dupModeCombo->addItem("Fuzzy (Title + Duration ±2s)", 2);
    dupControls->addWidget(m_dupModeCombo);
    dupControls->addStretch();

    auto* selLowerBtn = new QPushButton("Select Lower-Quality Copies", this);
    auto* removeLibBtn = new QPushButton("Remove Selected from Library", this);
    auto* trashBtn = new QPushButton("Move Selected to Trash", this);
    trashBtn->setStyleSheet("color: #ff7a7a;");
    dupControls->addWidget(selLowerBtn);
    dupControls->addWidget(removeLibBtn);
    dupControls->addWidget(trashBtn);
    dupLayout->addLayout(dupControls);

    m_dupTable = new QTableWidget(this);
    m_dupTable->setColumnCount(8);
    m_dupTable->setHorizontalHeaderLabels({"Select", "Group", "Title", "Artist", "Album", "Quality", "Size", "Path"});
    m_dupTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_dupTable->horizontalHeader()->setStretchLastSection(true);
    m_dupTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_dupTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_dupTable->verticalHeader()->setVisible(false);
    m_dupTable->setColumnWidth(0, 56);
    m_dupTable->setColumnWidth(1, 70);
    m_dupTable->setColumnWidth(2, 180);
    m_dupTable->setColumnWidth(3, 140);
    m_dupTable->setColumnWidth(4, 140);
    m_dupTable->setColumnWidth(5, 130);
    m_dupTable->setColumnWidth(6, 72);
    dupLayout->addWidget(m_dupTable, 1);
    m_tabs->addTab(dupPage, "Duplicates");

    // ── Tab 2: Missing Files ───────────────────────────────────────────────
    auto* missPage = new QWidget(this);
    auto* missLayout = new QVBoxLayout(missPage);
    auto* missTop = new QHBoxLayout();
    missTop->addWidget(new QLabel("Tracks whose files no longer exist on disk:", this));
    missTop->addStretch();
    auto* pruneBtn = new QPushButton("Prune All Missing from Library", this);
    missTop->addWidget(pruneBtn);
    missLayout->addLayout(missTop);

    m_missingTable = new QTableWidget(this);
    m_missingTable->setColumnCount(4);
    m_missingTable->setHorizontalHeaderLabels({"Title", "Artist", "Album", "Missing Path"});
    m_missingTable->horizontalHeader()->setStretchLastSection(true);
    m_missingTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_missingTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_missingTable->verticalHeader()->setVisible(false);
    missLayout->addWidget(m_missingTable, 1);
    m_tabs->addTab(missPage, "Missing Files");

    // ── Tab 3: Untagged Tracks ─────────────────────────────────────────────
    auto* untagPage = new QWidget(this);
    auto* untagLayout = new QVBoxLayout(untagPage);
    auto* untagTop = new QHBoxLayout();
    untagTop->addWidget(new QLabel("Tracks missing Artist, Album, or Title metadata:", this));
    untagTop->addStretch();
    auto* editTagsBtn = new QPushButton("Edit Selected Tags...", this);
    untagTop->addWidget(editTagsBtn);
    untagLayout->addLayout(untagTop);

    m_untaggedTable = new QTableWidget(this);
    m_untaggedTable->setColumnCount(5);
    m_untaggedTable->setHorizontalHeaderLabels({"Missing Fields", "Title", "Artist", "Album", "Path"});
    m_untaggedTable->horizontalHeader()->setStretchLastSection(true);
    m_untaggedTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_untaggedTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_untaggedTable->verticalHeader()->setVisible(false);
    untagLayout->addWidget(m_untaggedTable, 1);
    m_tabs->addTab(untagPage, "Untagged Tracks");

    // ── Tab 4: Missing Cover Art ───────────────────────────────────────────
    auto* artPage = new QWidget(this);
    auto* artLayout = new QVBoxLayout(artPage);
    auto* artTop = new QHBoxLayout();
    artTop->addWidget(new QLabel("Albums without embedded or cached cover artwork:", this));
    artTop->addStretch();
    auto* findArtBtn = new QPushButton("Find Cover Art for Selected...", this);
    artTop->addWidget(findArtBtn);
    artLayout->addLayout(artTop);

    m_missingArtTable = new QTableWidget(this);
    m_missingArtTable->setColumnCount(4);
    m_missingArtTable->setHorizontalHeaderLabels({"Album", "Album Artist", "Year", "Tracks"});
    m_missingArtTable->horizontalHeader()->setStretchLastSection(true);
    m_missingArtTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_missingArtTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_missingArtTable->verticalHeader()->setVisible(false);
    artLayout->addWidget(m_missingArtTable, 1);
    m_tabs->addTab(artPage, "Missing Cover Art");

    // ── Tab 5: Missing Album Tracks (Track Number Gaps) ───────────────────
    auto* gapsPage = new QWidget(this);
    auto* gapsLayout = new QVBoxLayout(gapsPage);
    gapsLayout->addWidget(new QLabel("Albums with missing track numbers (e.g. Track 4 missing between 3 and 5):", this));
    m_missingTrackGapsTable = new QTableWidget(this);
    m_missingTrackGapsTable->setColumnCount(5);
    m_missingTrackGapsTable->setHorizontalHeaderLabels({"Album", "Album Artist", "Disc", "Have", "Missing Track #(s)"});
    m_missingTrackGapsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_missingTrackGapsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_missingTrackGapsTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_missingTrackGapsTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_missingTrackGapsTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    m_missingTrackGapsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_missingTrackGapsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_missingTrackGapsTable->verticalHeader()->setVisible(false);
    gapsLayout->addWidget(m_missingTrackGapsTable, 1);
    m_tabs->addTab(gapsPage, "Missing Album Tracks");

    auto* bottomBar = new QHBoxLayout();
    bottomBar->addStretch();
    auto* closeBtn = new QPushButton("Close", this);
    bottomBar->addWidget(closeBtn);
    root->addLayout(bottomBar);

    connect(rescanBtn, &QPushButton::clicked, this, &LibraryHealthDialog::runScan);
    connect(m_dupModeCombo, &QComboBox::currentIndexChanged, this, &LibraryHealthDialog::populateDuplicates);
    connect(selLowerBtn, &QPushButton::clicked, this, &LibraryHealthDialog::selectLowerQualityDuplicates);
    connect(removeLibBtn, &QPushButton::clicked, this, [this]() { removeSelectedDuplicates(false); });
    connect(trashBtn, &QPushButton::clicked, this, [this]() { removeSelectedDuplicates(true); });
    connect(pruneBtn, &QPushButton::clicked, this, &LibraryHealthDialog::pruneAllMissingFiles);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    connect(editTagsBtn, &QPushButton::clicked, this, [this]() {
        QVector<Track> selected;
        const auto rows = m_untaggedTable->selectionModel()->selectedRows();
        for (const QModelIndex& idx : rows) {
            if (idx.row() >= 0 && idx.row() < m_untaggedTracks.size()) {
                selected.append(m_untaggedTracks[idx.row()]);
            }
        }
        if (selected.isEmpty()) {
            QMessageBox::information(this, "No Selection", "Select one or more untagged tracks first.");
            return;
        }
        emit editTagsRequested(selected);
    });

    connect(findArtBtn, &QPushButton::clicked, this, [this]() {
        const int row = m_missingArtTable->currentRow();
        if (row < 0 || row >= m_missingArtAlbums.size()) {
            QMessageBox::information(this, "No Selection", "Select an album first.");
            return;
        }
        emit findCoverArtRequested(m_missingArtAlbums[row]);
    });

    runScan();
}

void LibraryHealthDialog::runScan() {
    if (!m_db) return;
    m_allTracks = m_db->queryTracks(RuleGroup{}, QString(), SortOrder::AlbumArtistYear);
    populateDuplicates();
    populateMissingFiles();
    populateUntagged();
    populateMissingArt();
    populateMissingAlbumTracks();

    m_summaryLabel->setText(
        QString("Scanned %1 tracks  •  %2 duplicate rows  •  %3 missing files  •  %4 untagged  •  %5 no art  •  %6 incomplete albums")
            .arg(m_allTracks.size())
            .arg(m_dupRows.size())
            .arg(m_missingPaths.size())
            .arg(m_untaggedTracks.size())
            .arg(m_missingArtAlbums.size())
            .arg(m_missingTrackGapsTable ? m_missingTrackGapsTable->rowCount() : 0));
}

void LibraryHealthDialog::populateDuplicates() {
    m_dupTable->setRowCount(0);
    m_dupRows.clear();
    m_dupIsBest.clear();

    const int mode = m_dupModeCombo ? m_dupModeCombo->currentData().toInt() : 0;
    QHash<QString, QVector<Track>> groups;
    for (const Track& t : m_allTracks) {
        const QString titleKey = normalizeKey(t.title);
        if (titleKey.isEmpty()) continue;
        QString key;
        if (mode == 0) {
            key = normalizeKey(t.artist) + "|" + titleKey;
        } else if (mode == 1) {
            key = normalizeKey(t.artist) + "|" + normalizeKey(t.album) + "|" + titleKey;
        } else {
            const int bucket = static_cast<int>((t.durationMs / 1000) / 3);
            key = titleKey + "|" + QString::number(bucket);
        }
        groups[key].append(t);
    }

    int groupNum = 0;
    for (auto it = groups.begin(); it != groups.end(); ++it) {
        if (it.value().size() < 2) continue;
        ++groupNum;
        QVector<Track> items = it.value();
        std::sort(items.begin(), items.end(), [](const Track& a, const Track& b) {
            return qualityScore(a) > qualityScore(b);
        });

        for (int i = 0; i < items.size(); ++i) {
            const Track& t = items[i];
            const bool isBest = (i == 0);
            const int row = m_dupTable->rowCount();
            m_dupTable->insertRow(row);
            m_dupRows.append(t);
            m_dupIsBest.append(isBest);

            auto* chkItem = new QTableWidgetItem();
            chkItem->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            chkItem->setCheckState(Qt::Unchecked);
            m_dupTable->setItem(row, 0, chkItem);

            m_dupTable->setItem(row, 1, new QTableWidgetItem(QString("#%1%2").arg(groupNum).arg(isBest ? " ★" : "")));
            m_dupTable->setItem(row, 2, new QTableWidgetItem(t.title));
            m_dupTable->setItem(row, 3, new QTableWidgetItem(t.artist));
            m_dupTable->setItem(row, 4, new QTableWidgetItem(t.album));

            const QString qual = QString("%1 %2k%3")
                                     .arg(t.format.isEmpty() ? "?" : t.format.toUpper())
                                     .arg(t.bitrate)
                                     .arg(isBest ? " (Best)" : "");
            m_dupTable->setItem(row, 5, new QTableWidgetItem(qual));
            m_dupTable->setItem(row, 6, new QTableWidgetItem(formatFileSize(QFileInfo(backingFilePath(t.path)).size())));
            m_dupTable->setItem(row, 7, new QTableWidgetItem(t.path));
        }
    }

    m_tabs->setTabText(0, QString("Duplicates (%1)").arg(m_dupRows.size()));
}

void LibraryHealthDialog::populateMissingFiles() {
    m_missingTable->setRowCount(0);
    m_missingPaths.clear();

    for (const Track& t : m_allTracks) {
        const QString file = backingFilePath(t.path);
        if (!QFileInfo::exists(file)) {
            const int row = m_missingTable->rowCount();
            m_missingTable->insertRow(row);
            m_missingPaths.append(t.path);
            m_missingTable->setItem(row, 0, new QTableWidgetItem(t.title));
            m_missingTable->setItem(row, 1, new QTableWidgetItem(t.artist));
            m_missingTable->setItem(row, 2, new QTableWidgetItem(t.album));
            m_missingTable->setItem(row, 3, new QTableWidgetItem(t.path));
        }
    }
    m_tabs->setTabText(1, QString("Missing Files (%1)").arg(m_missingPaths.size()));
}

void LibraryHealthDialog::populateUntagged() {
    m_untaggedTable->setRowCount(0);
    m_untaggedTracks.clear();

    for (const Track& t : m_allTracks) {
        QStringList missing;
        if (t.title.trimmed().isEmpty()) missing << "Title";
        if (t.artist.trimmed().isEmpty() || t.artist.compare("Unknown Artist", Qt::CaseInsensitive) == 0) missing << "Artist";
        if (t.album.trimmed().isEmpty() || t.album.compare("Unknown Album", Qt::CaseInsensitive) == 0) missing << "Album";
        if (missing.isEmpty()) continue;

        const int row = m_untaggedTable->rowCount();
        m_untaggedTable->insertRow(row);
        m_untaggedTracks.append(t);
        m_untaggedTable->setItem(row, 0, new QTableWidgetItem(missing.join(", ")));
        m_untaggedTable->setItem(row, 1, new QTableWidgetItem(t.title));
        m_untaggedTable->setItem(row, 2, new QTableWidgetItem(t.artist));
        m_untaggedTable->setItem(row, 3, new QTableWidgetItem(t.album));
        m_untaggedTable->setItem(row, 4, new QTableWidgetItem(t.path));
    }
    m_tabs->setTabText(2, QString("Untagged (%1)").arg(m_untaggedTracks.size()));
}

void LibraryHealthDialog::populateMissingArt() {
    m_missingArtTable->setRowCount(0);
    m_missingArtAlbums.clear();

    const QVector<Album> albums = m_db->queryAlbums(RuleGroup{}, QString(), SortOrder::AlbumArtistYear);
    for (const Album& a : albums) {
        if (!a.artHash.isEmpty()) continue;
        const int row = m_missingArtTable->rowCount();
        m_missingArtTable->insertRow(row);
        m_missingArtAlbums.append(a);
        m_missingArtTable->setItem(row, 0, new QTableWidgetItem(a.album));
        m_missingArtTable->setItem(row, 1, new QTableWidgetItem(a.albumArtist));
        m_missingArtTable->setItem(row, 2, new QTableWidgetItem(a.year > 0 ? QString::number(a.year) : ""));
        m_missingArtTable->setItem(row, 3, new QTableWidgetItem(QString::number(a.trackCount)));
    }
    m_tabs->setTabText(3, QString("Missing Art (%1)").arg(m_missingArtAlbums.size()));
}

void LibraryHealthDialog::selectLowerQualityDuplicates() {
    for (int row = 0; row < m_dupTable->rowCount() && row < m_dupIsBest.size(); ++row) {
        if (auto* item = m_dupTable->item(row, 0)) {
            item->setCheckState(m_dupIsBest[row] ? Qt::Unchecked : Qt::Checked);
        }
    }
}

void LibraryHealthDialog::removeSelectedDuplicates(bool moveFilesToTrash) {
    QStringList paths;
    for (int row = 0; row < m_dupTable->rowCount() && row < m_dupRows.size(); ++row) {
        auto* item = m_dupTable->item(row, 0);
        if (item && item->checkState() == Qt::Checked) {
            paths.append(m_dupRows[row].path);
        }
    }
    if (paths.isEmpty()) {
        QMessageBox::information(this, "No Duplicates Checked", "Check one or more duplicate rows first (or click 'Select Lower-Quality Copies').");
        return;
    }

    const QString msg = moveFilesToTrash
                            ? QString("Move %1 checked audio file(s) to the system Trash and remove them from the library?").arg(paths.size())
                            : QString("Remove %1 checked track(s) from the Honeycomb library database? (Files on disk will be kept.)").arg(paths.size());
    if (QMessageBox::question(this, "Confirm Removal", msg) != QMessageBox::Yes) return;

    int trashed = 0;
    if (moveFilesToTrash) {
        for (const QString& p : paths) {
            if (!p.startsWith("cue://") && QFileInfo::exists(p)) {
                if (QFile::moveToTrash(p)) ++trashed;
            }
        }
    }

    m_db->removeTracksByPath(paths);
    emit libraryModified();
    runScan();

    if (moveFilesToTrash) {
        QMessageBox::information(this, "Duplicates Cleaned", QString("Removed %1 track(s) from library (%2 file(s) moved to Trash).").arg(paths.size()).arg(trashed));
    }
}

void LibraryHealthDialog::pruneAllMissingFiles() {
    if (m_missingPaths.isEmpty()) {
        QMessageBox::information(this, "All Clean", "No missing files to prune.");
        return;
    }
    if (QMessageBox::question(this, "Prune Missing Files",
                              QString("Remove %1 dead/missing track entries from the library database?").arg(m_missingPaths.size())) != QMessageBox::Yes) {
        return;
    }
    m_db->removeTracksByPath(m_missingPaths);
    emit libraryModified();
    runScan();
}

void LibraryHealthDialog::populateMissingAlbumTracks() {
    if (!m_missingTrackGapsTable) return;
    m_missingTrackGapsTable->setRowCount(0);

    struct AlbumDiscGroup {
        QString album;
        QString albumArtist;
        int disc = 1;
        QSet<int> trackNums;
        int maxTrackNum = 0;
    };

    QHash<QString, AlbumDiscGroup> groups;
    for (const Track& t : m_allTracks) {
        if (t.album.trimmed().isEmpty() || t.trackNumber <= 0) continue;
        const int disc = t.discNumber > 0 ? t.discNumber : 1;
        const QString artistKey = t.albumArtist.trimmed().isEmpty() ? t.artist.trimmed() : t.albumArtist.trimmed();
        const QString key = t.album.trimmed().toLower() + "|" + artistKey.toLower() + "|" + QString::number(disc);
        auto& g = groups[key];
        if (g.album.isEmpty()) {
            g.album = t.album.trimmed();
            g.albumArtist = artistKey;
            g.disc = disc;
        }
        g.trackNums.insert(t.trackNumber);
        if (t.trackNumber > g.maxTrackNum) g.maxTrackNum = t.trackNumber;
    }

    QVector<AlbumDiscGroup> incomplete;
    for (const auto& g : groups) {
        if (g.maxTrackNum >= 2 && g.trackNums.size() < g.maxTrackNum) {
            incomplete.append(g);
        }
    }

    std::sort(incomplete.begin(), incomplete.end(), [](const AlbumDiscGroup& a, const AlbumDiscGroup& b) {
        const int c = QString::compare(a.albumArtist, b.albumArtist, Qt::CaseInsensitive);
        if (c != 0) return c < 0;
        const int c2 = QString::compare(a.album, b.album, Qt::CaseInsensitive);
        if (c2 != 0) return c2 < 0;
        return a.disc < b.disc;
    });

    for (const auto& g : incomplete) {
        QStringList missing;
        for (int n = 1; n <= g.maxTrackNum; ++n) {
            if (!g.trackNums.contains(n)) {
                missing << QString("%1").arg(n, 2, 10, QChar('0'));
            }
        }
        if (missing.isEmpty()) continue;

        const int row = m_missingTrackGapsTable->rowCount();
        m_missingTrackGapsTable->insertRow(row);
        m_missingTrackGapsTable->setItem(row, 0, new QTableWidgetItem(g.album));
        m_missingTrackGapsTable->setItem(row, 1, new QTableWidgetItem(g.albumArtist));
        m_missingTrackGapsTable->setItem(row, 2, new QTableWidgetItem(QString::number(g.disc)));
        m_missingTrackGapsTable->setItem(row, 3, new QTableWidgetItem(QString("%1 / %2").arg(g.trackNums.size()).arg(g.maxTrackNum)));
        m_missingTrackGapsTable->setItem(row, 4, new QTableWidgetItem(missing.join(", ")));
    }

    if (m_tabs->count() > 4) {
        m_tabs->setTabText(4, QString("Missing Album Tracks (%1)").arg(m_missingTrackGapsTable->rowCount()));
    }
}

} // namespace honeycomb
