#include "ui/TagCleanupDialog.h"

#include <QApplication>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QMessageBox>
#include <QVBoxLayout>
#include <algorithm>

#include <taglib/fileref.h>
#include <taglib/tag.h>
#include <taglib/tpropertymap.h>

namespace honeycomb {

QString TagCleanupDialog::normalizeKey(const QString& s) {
    QString k = s.trimmed().toLower();
    if (k.startsWith("the ")) {
        k = k.mid(4);
    } else if (k.endsWith(", the")) {
        k = k.left(k.size() - 5);
    }
    k.replace("&", "and");
    QString out;
    out.reserve(k.size());
    for (const QChar& ch : k) {
        if (ch.isLetterOrNumber()) out.append(ch);
    }
    return out;
}

TagCleanupDialog::TagCleanupDialog(Database* db, QWidget* parent)
    : QDialog(parent), m_db(db) {
    setWindowTitle("Genre, Artist & Album Artist Cleanup / Merge");
    resize(820, 620);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    auto* intro = new QLabel(
        "Standardize tag drift across your library (e.g. merge <b>Prog-Rock</b>, <b>prog rock</b>, and "
        "<b>Prog Rock</b> into one canonical name). Select 2 or more rows (or 1 row to rename), "
        "choose the target name below, and click <b>Merge Selected</b>.",
        this);
    intro->setWordWrap(true);
    intro->setStyleSheet("color: #c4c8d4; font-size: 12px;");
    root->addWidget(intro);

    // Top controls
    auto* topBar = new QHBoxLayout();
    m_fieldCombo = new QComboBox(this);
    m_fieldCombo->addItem("Genres", "genre");
    m_fieldCombo->addItem("Artists", "artist");
    m_fieldCombo->addItem("Album Artists", "album_artist");

    m_filterEdit = new QLineEdit(this);
    m_filterEdit->setPlaceholderText("Filter values...");
    m_filterEdit->setClearButtonEnabled(true);

    m_dupsOnlyCheck = new QCheckBox("Show Likely Duplicates Only", this);
    m_dupsOnlyCheck->setToolTip("Highlight values that match after ignoring case, punctuation, hyphens, '&'/'and', or leading 'The'");

    topBar->addWidget(new QLabel("Field:", this));
    topBar->addWidget(m_fieldCombo);
    topBar->addSpacing(8);
    topBar->addWidget(m_filterEdit, 1);
    topBar->addWidget(m_dupsOnlyCheck);
    root->addLayout(topBar);

    // Table
    m_table = new QTableWidget(0, 3, this);
    m_table->setHorizontalHeaderLabels({"Tag Value", "Tracks", "Duplicate Cluster"});
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->setShowGrid(false);
    m_table->setSortingEnabled(false);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    root->addWidget(m_table, 1);

    // Merge controls
    auto* mergeBox = new QHBoxLayout();
    m_targetEdit = new QLineEdit(this);
    m_targetEdit->setPlaceholderText("Canonical target name (select rows above)...");
    m_mergeBtn = new QPushButton("Merge / Rename Selected", this);
    m_mergeBtn->setEnabled(false);
    m_mergeBtn->setStyleSheet("padding: 6px 14px; font-weight: 600;");
    mergeBox->addWidget(new QLabel("Target Name:", this));
    mergeBox->addWidget(m_targetEdit, 1);
    mergeBox->addWidget(m_mergeBtn);
    root->addLayout(mergeBox);

    auto* optRow = new QHBoxLayout();
    m_writeFilesCheck = new QCheckBox("Also write updated tags to audio files on disk (TagLib)", this);
    m_writeFilesCheck->setChecked(true);
    optRow->addWidget(m_writeFilesCheck);
    optRow->addStretch();
    root->addLayout(optRow);

    auto* bottom = new QHBoxLayout();
    m_statusLabel = new QLabel(this);
    m_statusLabel->setStyleSheet("color: #8c92a4; font-size: 11px;");
    auto* closeBtn = new QPushButton("Close", this);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    bottom->addWidget(m_statusLabel, 1);
    bottom->addWidget(closeBtn);
    root->addLayout(bottom);

    connect(m_fieldCombo, &QComboBox::currentIndexChanged, this, [this](int) { reloadTable(); });
    connect(m_filterEdit, &QLineEdit::textChanged, this, [this](const QString&) { applyFilter(); });
    connect(m_dupsOnlyCheck, &QCheckBox::toggled, this, [this](bool) { applyFilter(); });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &TagCleanupDialog::updateTargetFromSelection);
    connect(m_targetEdit, &QLineEdit::textChanged, this, [this](const QString& txt) {
        m_mergeBtn->setEnabled(!txt.trimmed().isEmpty() && !m_table->selectionModel()->selectedRows().isEmpty());
    });
    connect(m_mergeBtn, &QPushButton::clicked, this, &TagCleanupDialog::mergeSelected);

    reloadTable();
}

void TagCleanupDialog::reloadTable() {
    m_entries.clear();
    if (!m_db) return;

    const QString col = m_fieldCombo->currentData().toString();
    const auto raw = m_db->queryDistinctFieldCounts(col);

    QHash<QString, int> normCounts;
    for (const auto& pair : raw) {
        const QString nk = normalizeKey(pair.first);
        if (!nk.isEmpty()) ++normCounts[nk];
    }

    m_entries.reserve(raw.size());
    for (const auto& pair : raw) {
        const QString nk = normalizeKey(pair.first);
        RowEntry e;
        e.value = pair.first;
        e.count = pair.second;
        e.normKey = nk;
        e.clusterSize = nk.isEmpty() ? 1 : normCounts.value(nk, 1);
        m_entries.append(e);
    }

    applyFilter();
}

void TagCleanupDialog::applyFilter() {
    const QString needle = m_filterEdit->text().trimmed();
    const bool dupsOnly = m_dupsOnlyCheck->isChecked();

    QVector<RowEntry> visible;
    int dupClusters = 0;
    QSet<QString> seenDupKeys;
    for (const auto& e : m_entries) {
        if (e.clusterSize > 1) seenDupKeys.insert(e.normKey);
        if (dupsOnly && e.clusterSize <= 1) continue;
        if (!needle.isEmpty() && !e.value.contains(needle, Qt::CaseInsensitive)) continue;
        visible.append(e);
    }
    dupClusters = seenDupKeys.size();

    if (dupsOnly) {
        // Group duplicate clusters together so variants sit side-by-side
        std::sort(visible.begin(), visible.end(), [](const RowEntry& a, const RowEntry& b) {
            if (a.normKey != b.normKey) return a.normKey < b.normKey;
            return a.count > b.count;
        });
    }

    m_table->setRowCount(0);
    m_table->setRowCount(visible.size());
    for (int i = 0; i < visible.size(); ++i) {
        const auto& e = visible[i];
        auto* valItem = new QTableWidgetItem(e.value);
        auto* cntItem = new QTableWidgetItem(QString::number(e.count));
        cntItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        auto* dupItem = new QTableWidgetItem(
            e.clusterSize > 1 ? QString("⚠ %1 variants").arg(e.clusterSize) : QString());
        if (e.clusterSize > 1) {
            dupItem->setForeground(QColor("#f5a623"));
        }
        m_table->setItem(i, 0, valItem);
        m_table->setItem(i, 1, cntItem);
        m_table->setItem(i, 2, dupItem);
    }

    m_statusLabel->setText(QString("%1 distinct values shown (%2 total)  •  %3 potential duplicate cluster(s) detected")
                               .arg(visible.size())
                               .arg(m_entries.size())
                               .arg(dupClusters));
    updateTargetFromSelection();
}

void TagCleanupDialog::updateTargetFromSelection() {
    const auto rows = m_table->selectionModel()->selectedRows();
    if (rows.isEmpty()) {
        m_mergeBtn->setEnabled(false);
        return;
    }
    // Suggest the variant with the highest track count as the canonical target
    QString bestVal;
    int bestCnt = -1;
    for (const QModelIndex& idx : rows) {
        const QString v = m_table->item(idx.row(), 0)->text();
        const int c = m_table->item(idx.row(), 1)->text().toInt();
        if (c > bestCnt) {
            bestCnt = c;
            bestVal = v;
        }
    }
    m_targetEdit->setText(bestVal);
    m_mergeBtn->setEnabled(!bestVal.trimmed().isEmpty());
}

void TagCleanupDialog::mergeSelected() {
    const auto rows = m_table->selectionModel()->selectedRows();
    const QString target = m_targetEdit->text().trimmed();
    if (rows.isEmpty() || target.isEmpty() || !m_db) return;

    QStringList fromValues;
    int estimatedTracks = 0;
    for (const QModelIndex& idx : rows) {
        const QString v = m_table->item(idx.row(), 0)->text();
        if (v != target) {
            fromValues.append(v);
            estimatedTracks += m_table->item(idx.row(), 1)->text().toInt();
        }
    }
    if (fromValues.isEmpty()) {
        QMessageBox::information(this, "Nothing to Merge",
                                 "All selected values already match the target name.");
        return;
    }

    const QString fieldLabel = m_fieldCombo->currentText();
    const QString col = m_fieldCombo->currentData().toString();
    const auto ans = QMessageBox::question(
        this, "Confirm Tag Merge",
        QString("Merge %1 value(s) (~%2 track(s)) in %3 into:\n\n  \"%4\"\n\n%5\nContinue?")
            .arg(fromValues.size())
            .arg(estimatedTracks)
            .arg(fieldLabel, target,
                 m_writeFilesCheck->isChecked()
                     ? QStringLiteral("This will update both the Honeycomb database and the audio file tags on disk.")
                     : QStringLiteral("This will update the Honeycomb database only.")),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Yes);
    if (ans != QMessageBox::Yes) return;

    QApplication::setOverrideCursor(Qt::WaitCursor);
    QStringList affectedPaths;
    const int dbUpdated = m_db->mergeFieldValues(col, fromValues, target, &affectedPaths);

    int filesWritten = 0;
    int filesSkipped = 0;
    if (m_writeFilesCheck->isChecked()) {
        const TagLib::String tVal(target.toUtf8().constData(), TagLib::String::UTF8);
        for (const QString& path : affectedPaths) {
            if (path.isEmpty() || path.startsWith("cue://") || path.contains("#cue=") ||
                path.startsWith("http", Qt::CaseInsensitive) || !QFileInfo::exists(path)) {
                ++filesSkipped;
                continue;
            }
            TagLib::FileRef ref(path.toUtf8().constData());
            if (ref.isNull() || !ref.tag()) {
                ++filesSkipped;
                continue;
            }
            if (col == "genre") {
                ref.tag()->setGenre(tVal);
            } else if (col == "artist") {
                ref.tag()->setArtist(tVal);
            } else if (col == "album_artist") {
                TagLib::PropertyMap props = ref.file()->properties();
                props.replace("ALBUMARTIST", TagLib::StringList(tVal));
                ref.file()->setProperties(props);
            }
            if (ref.save()) {
                ++filesWritten;
            } else {
                ++filesSkipped;
            }
        }
    }
    QApplication::restoreOverrideCursor();

    if (dbUpdated > 0) m_modified = true;
    reloadTable();

    m_statusLabel->setText(
        m_writeFilesCheck->isChecked()
            ? QString("Merged %1 track(s) into \"%2\" (%3 file tag(s) written, %4 skipped).")
                  .arg(dbUpdated).arg(target).arg(filesWritten).arg(filesSkipped)
            : QString("Merged %1 track(s) into \"%2\" in database.").arg(dbUpdated).arg(target));
}

} // namespace honeycomb
