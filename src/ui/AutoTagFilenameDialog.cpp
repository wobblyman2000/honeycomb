#include "AutoTagFilenameDialog.h"
#include "TagEditorDialog.h"

#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace honeycomb {

AutoTagFilenameDialog::AutoTagFilenameDialog(const QVector<Track>& tracks, QWidget* parent)
    : QDialog(parent), m_original(tracks), m_updated(tracks) {
    setWindowTitle("Auto-Tag from Filename");
    resize(840, 520);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto* helpLbl = new QLabel(
        "Tokens: <b>%track%</b>, <b>%disc%</b>, <b>%title%</b>, <b>%artist%</b>, "
        "<b>%album%</b>, <b>%albumartist%</b>, <b>%year%</b>, <b>%genre%</b>, <b>%skip%</b>. "
        "Include <b>/</b> to match parent folder names.",
        this);
    helpLbl->setWordWrap(true);
    helpLbl->setStyleSheet("color: #9aa0b0; font-size: 12px;");
    root->addWidget(helpLbl);

    auto* patRow = new QHBoxLayout();
    m_patternCombo = new QComboBox(this);
    m_patternCombo->setEditable(true);
    m_patternCombo->addItems({
        "%track% - %artist% - %title%",
        "%track% - %title%",
        "%artist% - %title%",
        "%track%. %title%",
        "%track%. %artist% - %title%",
        "%albumartist%/%album%/%track% - %title%",
        "%album%/%track% - %artist% - %title%",
        "%artist% - %album% - %track% - %title%"
    });
    m_onlyEmptyCheck = new QCheckBox("Only fill empty tags", this);

    patRow->addWidget(new QLabel("Pattern:", this));
    patRow->addWidget(m_patternCombo, 1);
    patRow->addWidget(m_onlyEmptyCheck);
    root->addLayout(patRow);

    m_previewTable = new QTableWidget(0, 6, this);
    m_previewTable->setHorizontalHeaderLabels({"Filename", "#", "Title", "Artist", "Album", "Year"});
    m_previewTable->verticalHeader()->setVisible(false);
    m_previewTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_previewTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_previewTable->setShowGrid(false);
    m_previewTable->setAlternatingRowColors(true);
    m_previewTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_previewTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_previewTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_previewTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_previewTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    m_previewTable->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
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

    connect(m_patternCombo, &QComboBox::currentTextChanged, this, [this](const QString&) { rebuildPreview(); });
    connect(m_onlyEmptyCheck, &QCheckBox::toggled, this, [this](bool) { rebuildPreview(); });
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(applyBtn, &QPushButton::clicked, this, [this]() {
        for (Track& t : m_updated) {
            writeTrackTagsToFile(t);
        }
        accept();
    });

    rebuildPreview();
}

Track AutoTagFilenameDialog::parseTrackWithPattern(const Track& orig, const QString& pattern, bool onlyEmpty) const {
    Track out = orig;
    if (pattern.trimmed().isEmpty()) return out;

    const QFileInfo fi(orig.path);
    const int slashCount = pattern.count('/');
    QString subject;
    if (slashCount > 0) {
        QStringList parts;
        parts.prepend(fi.completeBaseName());
        QDir dir = fi.dir();
        for (int i = 0; i < slashCount; ++i) {
            parts.prepend(dir.dirName());
            dir.cdUp();
        }
        subject = parts.join('/');
    } else {
        subject = fi.completeBaseName();
    }

    // Build regex from pattern tokens
    static const QRegularExpression tokenRe("%([a-zA-Z]+)%");
    QString rxStr = "^";
    QStringList tokens;
    int lastPos = 0;
    auto it = tokenRe.globalMatch(pattern);
    while (it.hasNext()) {
        const auto m = it.next();
        rxStr += QRegularExpression::escape(pattern.mid(lastPos, m.capturedStart() - lastPos));
        const QString tok = m.captured(1).toLower();
        tokens.append(tok);
        if (tok == "track" || tok == "disc") {
            rxStr += "(\\d+)";
        } else if (tok == "year") {
            rxStr += "(\\d{4})";
        } else {
            rxStr += "([^/]+?)";
        }
        lastPos = m.capturedEnd();
    }
    rxStr += QRegularExpression::escape(pattern.mid(lastPos));
    rxStr += "$";

    const QRegularExpression fullRe(rxStr, QRegularExpression::CaseInsensitiveOption);
    const auto match = fullRe.match(subject);
    if (!match.hasMatch()) return out;

    for (int i = 0; i < tokens.size(); ++i) {
        const QString tok = tokens[i];
        const QString val = match.captured(i + 1).trimmed();
        if (val.isEmpty()) continue;

        if (tok == "track") {
            if (!onlyEmpty || out.trackNumber <= 0) out.trackNumber = val.toInt();
        } else if (tok == "disc") {
            if (!onlyEmpty || out.discNumber <= 0) out.discNumber = val.toInt();
        } else if (tok == "year") {
            if (!onlyEmpty || out.year <= 0) out.year = val.toInt();
        } else if (tok == "title") {
            if (!onlyEmpty || out.title.isEmpty()) out.title = val;
        } else if (tok == "artist") {
            if (!onlyEmpty || out.artist.isEmpty()) out.artist = val;
        } else if (tok == "album") {
            if (!onlyEmpty || out.album.isEmpty()) out.album = val;
        } else if (tok == "albumartist") {
            if (!onlyEmpty || out.albumArtist.isEmpty()) out.albumArtist = val;
        } else if (tok == "genre") {
            if (!onlyEmpty || out.genre.isEmpty()) out.genre = val;
        }
    }
    return out;
}

void AutoTagFilenameDialog::rebuildPreview() {
    const QString pat = m_patternCombo->currentText();
    const bool onlyEmpty = m_onlyEmptyCheck->isChecked();

    m_updated.clear();
    m_updated.reserve(m_original.size());
    m_previewTable->setRowCount(0);

    int matched = 0;
    for (int i = 0; i < m_original.size(); ++i) {
        const Track& orig = m_original[i];
        const Track parsed = parseTrackWithPattern(orig, pat, onlyEmpty);
        const bool changed = (parsed.trackNumber != orig.trackNumber ||
                              parsed.title != orig.title ||
                              parsed.artist != orig.artist ||
                              parsed.album != orig.album ||
                              parsed.albumArtist != orig.albumArtist ||
                              parsed.year != orig.year ||
                              parsed.genre != orig.genre);
        if (changed) ++matched;
        m_updated.append(parsed);

        m_previewTable->insertRow(i);
        m_previewTable->setItem(i, 0, new QTableWidgetItem(QFileInfo(orig.path).fileName()));
        m_previewTable->setItem(i, 1, new QTableWidgetItem(parsed.trackNumber > 0 ? QString::number(parsed.trackNumber) : ""));
        m_previewTable->setItem(i, 2, new QTableWidgetItem(parsed.title));
        m_previewTable->setItem(i, 3, new QTableWidgetItem(parsed.artist));
        m_previewTable->setItem(i, 4, new QTableWidgetItem(parsed.album));
        m_previewTable->setItem(i, 5, new QTableWidgetItem(parsed.year > 0 ? QString::number(parsed.year) : ""));
    }
    m_statusLabel->setText(QString("%1 of %2 track(s) will be updated.").arg(matched).arg(m_original.size()));
}

} // namespace honeycomb
