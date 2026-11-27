#include "ui/TagInspectorDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QVBoxLayout>

#include <taglib/audioproperties.h>
#include <taglib/fileref.h>
#include <taglib/tpropertymap.h>
#include <taglib/tstring.h>
#include <taglib/tstringlist.h>

namespace honeycomb {

namespace {

QString formatDuration(int seconds) {
    const int m = seconds / 60;
    const int s = seconds % 60;
    return QString("%1:%2").arg(m).arg(s, 2, 10, QChar('0'));
}

} // namespace

TagInspectorDialog::TagInspectorDialog(const QString& filePath, QWidget* parent)
    : QDialog(parent), m_filePath(filePath) {
    setWindowTitle("Tag Inspector — " + QFileInfo(filePath).fileName());
    resize(780, 540);

    auto* root = new QVBoxLayout(this);

    m_fileInfoLabel = new QLabel(this);
    m_fileInfoLabel->setWordWrap(true);
    m_fileInfoLabel->setStyleSheet("font-weight: 600; padding: 6px 8px; border-radius: 5px; background: rgba(255,255,255,0.06);");
    root->addWidget(m_fileInfoLabel);

    auto* toolbar = new QHBoxLayout();
    auto* addBtn = new QPushButton("+ Add Tag Frame", this);
    auto* delBtn = new QPushButton("Delete Selected", this);
    auto* stripBtn = new QPushButton("Strip Junk Tags", this);
    stripBtn->setToolTip("Remove common bloat tags (ITUNNORM, ITUNSMPB, ENCODEDBY, TOOL, URL comments, etc.)");
    auto* reloadBtn = new QPushButton("Reload", this);
    toolbar->addWidget(addBtn);
    toolbar->addWidget(delBtn);
    toolbar->addWidget(stripBtn);
    toolbar->addStretch();
    toolbar->addWidget(reloadBtn);
    root->addLayout(toolbar);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(2);
    m_table->setHorizontalHeaderLabels({"Tag Key (Raw Frame)", "Value (Double-click to edit)"});
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setColumnWidth(0, 230);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->verticalHeader()->setVisible(false);
    m_table->setAlternatingRowColors(true);
    root->addWidget(m_table, 1);

    m_unsupportedLabel = new QLabel(this);
    m_unsupportedLabel->setWordWrap(true);
    m_unsupportedLabel->setStyleSheet("color: #9aa0b0; font-size: 11px;");
    root->addWidget(m_unsupportedLabel);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    root->addWidget(buttons);

    connect(addBtn, &QPushButton::clicked, this, &TagInspectorDialog::onAddTag);
    connect(delBtn, &QPushButton::clicked, this, &TagInspectorDialog::onDeleteSelected);
    connect(stripBtn, &QPushButton::clicked, this, &TagInspectorDialog::onStripJunk);
    connect(reloadBtn, &QPushButton::clicked, this, &TagInspectorDialog::loadTags);
    connect(buttons, &QDialogButtonBox::accepted, this, &TagInspectorDialog::onSave);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    loadTags();
}

void TagInspectorDialog::loadTags() {
    m_table->setRowCount(0);
    m_unsupportedLabel->clear();

    const QFileInfo fi(m_filePath);
    if (!fi.exists() || m_filePath.startsWith("cue://")) {
        m_fileInfoLabel->setText("Cannot inspect virtual or missing file: " + m_filePath);
        return;
    }

    TagLib::FileRef f(m_filePath.toUtf8().constData(), true);
    if (f.isNull() || !f.file()) {
        m_fileInfoLabel->setText("TagLib could not open file: " + m_filePath);
        return;
    }

    QString propsSummary = fi.fileName();
    if (const auto* ap = f.audioProperties()) {
        propsSummary += QString("  •  %1  •  %2 kbps  •  %3 Hz  •  %4 ch  •  %5  •  %6 MB")
                            .arg(fi.suffix().toUpper())
                            .arg(ap->bitrate())
                            .arg(ap->sampleRate())
                            .arg(ap->channels())
                            .arg(formatDuration(ap->lengthInSeconds()))
                            .arg(static_cast<double>(fi.size()) / (1024.0 * 1024.0), 0, 'f', 2);
    }
    m_fileInfoLabel->setText(propsSummary);

    const TagLib::PropertyMap props = f.properties();
    for (auto it = props.begin(); it != props.end(); ++it) {
        const QString key = QString::fromUtf8(it->first.toCString(true));
        for (const TagLib::String& val : it->second) {
            const int row = m_table->rowCount();
            m_table->insertRow(row);
            auto* keyItem = new QTableWidgetItem(key);
            QFont boldFont = keyItem->font();
            boldFont.setBold(true);
            keyItem->setFont(boldFont);
            auto* valItem = new QTableWidgetItem(QString::fromUtf8(val.toCString(true)));
            m_table->setItem(row, 0, keyItem);
            m_table->setItem(row, 1, valItem);
        }
    }

    const TagLib::StringList& unsupported = props.unsupportedData();
    if (!unsupported.isEmpty()) {
        QStringList names;
        for (const TagLib::String& s : unsupported) {
            names.append(QString::fromUtf8(s.toCString(true)));
        }
        m_unsupportedLabel->setText(
            QString("Binary / non-text frames preserved by file (%1): %2")
                .arg(names.size())
                .arg(names.join(", ")));
    } else {
        m_unsupportedLabel->setText(QString("%1 raw metadata tag(s) loaded.").arg(m_table->rowCount()));
    }
}

void TagInspectorDialog::onAddTag() {
    QDialog dlg(this);
    dlg.setWindowTitle("Add Raw Tag Frame");
    dlg.resize(420, 150);
    auto* lay = new QVBoxLayout(&dlg);

    auto* keyCombo = new QComboBox(&dlg);
    keyCombo->setEditable(true);
    keyCombo->addItems({
        "PUBLISHER", "CATALOGNUMBER", "COMPOSER", "CONDUCTOR", "MOOD", "BPM",
        "COMMENT", "LYRICS", "DISCSUBTITLE", "RELEASETYPE", "LABEL",
        "BARCODE", "ISRC", "COPYRIGHT", "WEBSITE", "RATING"
    });
    keyCombo->setCurrentText("");
    keyCombo->lineEdit()->setPlaceholderText("Tag key (e.g. PUBLISHER, BPM, MOOD)");

    auto* valEdit = new QLineEdit(&dlg);
    valEdit->setPlaceholderText("Tag value...");

    lay->addWidget(new QLabel("Tag Key:", &dlg));
    lay->addWidget(keyCombo);
    lay->addWidget(new QLabel("Value:", &dlg));
    lay->addWidget(valEdit);

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(bb);

    if (dlg.exec() != QDialog::Accepted) return;
    const QString key = keyCombo->currentText().trimmed().toUpper();
    const QString val = valEdit->text();
    if (key.isEmpty()) return;

    const int row = m_table->rowCount();
    m_table->insertRow(row);
    auto* keyItem = new QTableWidgetItem(key);
    QFont bf = keyItem->font();
    bf.setBold(true);
    keyItem->setFont(bf);
    m_table->setItem(row, 0, keyItem);
    m_table->setItem(row, 1, new QTableWidgetItem(val));
    m_table->scrollToBottom();
}

void TagInspectorDialog::onDeleteSelected() {
    const auto rows = m_table->selectionModel()->selectedRows();
    if (rows.isEmpty()) return;
    QList<int> sorted;
    for (const QModelIndex& idx : rows) sorted.append(idx.row());
    std::sort(sorted.begin(), sorted.end(), std::greater<int>());
    for (int r : sorted) {
        m_table->removeRow(r);
    }
}

void TagInspectorDialog::onStripJunk() {
    static const QSet<QString> junkKeys = {
        "ITUNNORM", "ITUNSMPB", "ITUNPGAP", "ITUNES_CDDB_1", "ITUNES_CDDB_IDS",
        "ENCODEDBY", "ENCODER", "ENCODING", "TOOL", "TAGGINGTIME", "PURCHASE_DATE"
    };
    int removed = 0;
    for (int r = m_table->rowCount() - 1; r >= 0; --r) {
        const QString key = m_table->item(r, 0) ? m_table->item(r, 0)->text().trimmed().toUpper() : QString();
        const QString val = m_table->item(r, 1) ? m_table->item(r, 1)->text().trimmed().toLower() : QString();
        const bool isUrlComment = (key == "COMMENT" && (val.contains("http://") || val.contains("https://") || val.contains("www.")));
        if (junkKeys.contains(key) || isUrlComment) {
            m_table->removeRow(r);
            ++removed;
        }
    }
    if (removed == 0) {
        QMessageBox::information(this, "Strip Junk Tags", "No common junk/bloat tags were found in this file.");
    } else {
        m_unsupportedLabel->setText(QString("Removed %1 junk tag(s). Click Save to write changes to the file.").arg(removed));
    }
}

void TagInspectorDialog::onSave() {
    TagLib::FileRef f(m_filePath.toUtf8().constData(), false);
    if (f.isNull() || !f.file()) {
        QMessageBox::warning(this, "Save Failed", "Could not open audio file for writing.");
        return;
    }

    TagLib::PropertyMap props;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        const QString key = m_table->item(r, 0) ? m_table->item(r, 0)->text().trimmed().toUpper() : QString();
        const QString val = m_table->item(r, 1) ? m_table->item(r, 1)->text() : QString();
        if (key.isEmpty()) continue;
        props.insert(TagLib::String(key.toUtf8().constData(), TagLib::String::UTF8),
                     TagLib::String(val.toUtf8().constData(), TagLib::String::UTF8));
    }

    f.setProperties(props);
    if (!f.save()) {
        QMessageBox::warning(this, "Save Failed", "TagLib failed to save metadata to:\n" + m_filePath);
        return;
    }

    m_saved = true;
    accept();
}

} // namespace honeycomb
