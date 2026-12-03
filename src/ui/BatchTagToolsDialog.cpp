#include "BatchTagToolsDialog.h"
#include "TagEditorDialog.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace honeycomb {

namespace {

QString toTitleCase(const QString& in) {
    QString out = in.toLower();
    bool newWord = true;
    for (int i = 0; i < out.size(); ++i) {
        if (out[i].isLetter()) {
            if (newWord) {
                out[i] = out[i].toUpper();
                newWord = false;
            }
        } else if (out[i] == ' ' || out[i] == '-' || out[i] == '(' || out[i] == '[' || out[i] == '/') {
            newWord = true;
        }
    }
    return out;
}

QString stripEditionSuffixes(QString s) {
    static const QRegularExpression re(
        R"(\s*[\(\[](?:[^)\]]*(?:remaster|deluxe|bonus|expanded|anniversary|edition|explicit|clean|version)[^)\]]*)[\)\]])",
        QRegularExpression::CaseInsensitiveOption);
    s.remove(re);
    return s.simplified();
}

} // namespace

BatchTagToolsDialog::BatchTagToolsDialog(const QVector<Track>& tracks, QWidget* parent)
    : QDialog(parent), m_original(tracks), m_updated(tracks) {
    setWindowTitle(QString("Batch Tag Tools — Find / Replace & Case (%1 tracks)").arg(tracks.size()));
    resize(840, 520);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto* row1 = new QHBoxLayout();
    m_modeCombo = new QComboBox(this);
    m_modeCombo->addItem("Find & Replace", "replace");
    m_modeCombo->addItem("Copy Field A → Field B", "copy");
    m_modeCombo->addItem("Swap Field A ↔ Field B", "swap_fields");
    m_modeCombo->addItem("Clear / Strip Field", "clear");
    m_modeCombo->addItem("Convert to Title Case", "titlecase");
    m_modeCombo->addItem("Convert to UPPERCASE", "upper");
    m_modeCombo->addItem("Convert to lowercase", "lower");
    m_modeCombo->addItem("Strip (Remastered) / [Deluxe] tags", "strip");
    m_modeCombo->addItem("Trim Extra Whitespace", "trim");

    auto populateFieldCombo = [](QComboBox* cb, bool includeAll) {
        cb->addItem("Title", "title");
        cb->addItem("Artist", "artist");
        cb->addItem("Album", "album");
        cb->addItem("Album Artist", "albumArtist");
        cb->addItem("Genre", "genre");
        cb->addItem("Composer", "composer");
        cb->addItem("Grouping", "grouping");
        cb->addItem("Comment", "comment");
        cb->addItem("Publisher", "publisher");
        cb->addItem("Disc Subtitle", "discSubtitle");
        if (includeAll) cb->addItem("All Text Fields", "all");
    };

    m_fieldCombo = new QComboBox(this);
    populateFieldCombo(m_fieldCombo, true);
    m_field2Combo = new QComboBox(this);
    populateFieldCombo(m_field2Combo, false);
    m_field2Combo->setCurrentIndex(1); // Artist by default

    row1->addWidget(new QLabel("Action:", this));
    row1->addWidget(m_modeCombo, 2);
    row1->addSpacing(6);
    row1->addWidget(new QLabel("Field A:", this));
    row1->addWidget(m_fieldCombo, 1);
    row1->addWidget(new QLabel("Field B:", this));
    row1->addWidget(m_field2Combo, 1);
    root->addLayout(row1);

    auto* row2 = new QHBoxLayout();
    m_findEdit = new QLineEdit(this);
    m_findEdit->setPlaceholderText("Find text or regex pattern...");
    m_replaceEdit = new QLineEdit(this);
    m_replaceEdit->setPlaceholderText("Replace with...");
    m_caseSensitiveCheck = new QCheckBox("Case sensitive", this);
    m_regexCheck = new QCheckBox("Regex", this);
    row2->addWidget(new QLabel("Find:", this));
    row2->addWidget(m_findEdit, 1);
    row2->addWidget(new QLabel("Replace:", this));
    row2->addWidget(m_replaceEdit, 1);
    row2->addWidget(m_caseSensitiveCheck);
    row2->addWidget(m_regexCheck);
    root->addLayout(row2);

    m_previewTable = new QTableWidget(0, 4, this);
    m_previewTable->setHorizontalHeaderLabels({"Before (Title)", "After (Title)", "Before (Artist / Album)", "After (Artist / Album)"});
    m_previewTable->verticalHeader()->setVisible(false);
    m_previewTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_previewTable->setShowGrid(false);
    m_previewTable->setAlternatingRowColors(true);
    for (int i = 0; i < 4; ++i) {
        m_previewTable->horizontalHeader()->setSectionResizeMode(i, QHeaderView::Stretch);
    }
    root->addWidget(m_previewTable, 1);

    auto* bottomRow = new QHBoxLayout();
    m_statusLabel = new QLabel("", this);
    m_statusLabel->setStyleSheet("color: #9aa0b0;");
    auto* applyBtn = new QPushButton("Apply & Write Tags", this);
    applyBtn->setDefault(true);
    auto* cancelBtn = new QPushButton("Cancel", this);
    bottomRow->addWidget(m_statusLabel, 1);
    bottomRow->addWidget(applyBtn);
    bottomRow->addWidget(cancelBtn);
    root->addLayout(bottomRow);

    auto syncControls = [this]() {
        const QString mode = m_modeCombo->currentData().toString();
        const bool isReplace = (mode == "replace");
        const bool needsField2 = (mode == "copy" || mode == "swap_fields");
        m_findEdit->setEnabled(isReplace);
        m_replaceEdit->setEnabled(isReplace);
        m_caseSensitiveCheck->setEnabled(isReplace);
        m_regexCheck->setEnabled(isReplace);
        m_field2Combo->setEnabled(needsField2);
        rebuildPreview();
    };

    connect(m_modeCombo, &QComboBox::currentIndexChanged, this, [syncControls](int) { syncControls(); });
    connect(m_fieldCombo, &QComboBox::currentIndexChanged, this, [this](int) { rebuildPreview(); });
    connect(m_field2Combo, &QComboBox::currentIndexChanged, this, [this](int) { rebuildPreview(); });
    connect(m_findEdit, &QLineEdit::textChanged, this, [this](const QString&) { rebuildPreview(); });
    connect(m_replaceEdit, &QLineEdit::textChanged, this, [this](const QString&) { rebuildPreview(); });
    connect(m_caseSensitiveCheck, &QCheckBox::toggled, this, [this](bool) { rebuildPreview(); });
    connect(m_regexCheck, &QCheckBox::toggled, this, [this](bool) { rebuildPreview(); });
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(applyBtn, &QPushButton::clicked, this, [this]() {
        for (Track& t : m_updated) {
            writeTrackTagsToFile(t);
        }
        accept();
    });

    syncControls();
}

QString BatchTagToolsDialog::transformString(const QString& in) const {
    const QString mode = m_modeCombo->currentData().toString();
    if (mode == "replace") {
        const QString find = m_findEdit->text();
        if (find.isEmpty()) return in;
        QString out = in;
        if (m_regexCheck && m_regexCheck->isChecked()) {
            const QRegularExpression re(
                find, m_caseSensitiveCheck->isChecked() ? QRegularExpression::NoPatternOption
                                                        : QRegularExpression::CaseInsensitiveOption);
            if (re.isValid()) out.replace(re, m_replaceEdit->text());
        } else {
            out.replace(find, m_replaceEdit->text(),
                        m_caseSensitiveCheck->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive);
        }
        return out;
    }
    if (mode == "clear") return QString();
    if (mode == "titlecase") return toTitleCase(in);
    if (mode == "upper") return in.toUpper();
    if (mode == "lower") return in.toLower();
    if (mode == "strip") return stripEditionSuffixes(in);
    if (mode == "trim") return in.simplified();
    return in;
}

void BatchTagToolsDialog::rebuildPreview() {
    const QString mode = m_modeCombo->currentData().toString();
    const QString field = m_fieldCombo->currentData().toString();
    const QString field2 = m_field2Combo->currentData().toString();

    auto fieldRef = [](Track& t, const QString& key) -> QString* {
        if (key == "title") return &t.title;
        if (key == "artist") return &t.artist;
        if (key == "album") return &t.album;
        if (key == "albumArtist") return &t.albumArtist;
        if (key == "genre") return &t.genre;
        if (key == "composer") return &t.composer;
        if (key == "grouping") return &t.grouping;
        if (key == "comment") return &t.comment;
        if (key == "publisher") return &t.publisher;
        if (key == "discSubtitle") return &t.discSubtitle;
        return nullptr;
    };

    m_updated.clear();
    m_updated.reserve(m_original.size());
    m_previewTable->setRowCount(0);

    int changedCount = 0;
    for (int i = 0; i < m_original.size(); ++i) {
        const Track& orig = m_original[i];
        Track t = orig;
        if (mode == "copy") {
            if (QString* a = fieldRef(t, field); a) {
                if (QString* b = fieldRef(t, field2); b) *b = *a;
            }
        } else if (mode == "swap_fields") {
            if (QString* a = fieldRef(t, field); a) {
                if (QString* b = fieldRef(t, field2); b) std::swap(*a, *b);
            }
        } else if (field == "all") {
            t.title = transformString(t.title);
            t.artist = transformString(t.artist);
            t.album = transformString(t.album);
            t.albumArtist = transformString(t.albumArtist);
            t.genre = transformString(t.genre);
            t.composer = transformString(t.composer);
            t.grouping = transformString(t.grouping);
            t.comment = transformString(t.comment);
            t.publisher = transformString(t.publisher);
            t.discSubtitle = transformString(t.discSubtitle);
        } else if (QString* target = fieldRef(t, field)) {
            *target = transformString(*target);
        }

        const bool changed = (t.title != orig.title || t.artist != orig.artist ||
                              t.album != orig.album || t.albumArtist != orig.albumArtist ||
                              t.genre != orig.genre || t.composer != orig.composer ||
                              t.grouping != orig.grouping || t.comment != orig.comment ||
                              t.publisher != orig.publisher || t.discSubtitle != orig.discSubtitle);
        if (changed) ++changedCount;
        m_updated.append(t);

        m_previewTable->insertRow(i);
        m_previewTable->setItem(i, 0, new QTableWidgetItem(orig.title));
        auto* afterTitle = new QTableWidgetItem(t.title);
        if (t.title != orig.title) afterTitle->setForeground(QColor("#f5a623"));
        m_previewTable->setItem(i, 1, afterTitle);

        const QString beforeSub = QString("%1 — %2").arg(orig.artist, orig.album);
        const QString afterSub = QString("%1 — %2").arg(t.artist, t.album);
        m_previewTable->setItem(i, 2, new QTableWidgetItem(beforeSub));
        auto* afterSubItem = new QTableWidgetItem(afterSub);
        if (afterSub != beforeSub) afterSubItem->setForeground(QColor("#f5a623"));
        m_previewTable->setItem(i, 3, afterSubItem);
    }

    m_statusLabel->setText(QString("%1 of %2 track(s) will be modified.").arg(changedCount).arg(m_original.size()));
}

} // namespace honeycomb
