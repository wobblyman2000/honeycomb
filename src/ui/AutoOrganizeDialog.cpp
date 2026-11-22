#include "AutoOrganizeDialog.h"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace honeycomb {

namespace {

QString sanitizeComponent(QString s) {
    s = s.trimmed();
    static const QRegularExpression badRe("[\\\\/:*?\"<>|]");
    s.replace(badRe, "_");
    while (s.endsWith('.')) s.chop(1);
    return s.trimmed();
}

} // namespace

AutoOrganizeDialog::AutoOrganizeDialog(const QVector<Track>& tracks,
                                       Database* db,
                                       const QString& defaultDestRoot,
                                       QWidget* parent)
    : QDialog(parent), m_tracks(tracks), m_db(db) {
    setWindowTitle("Auto-Organize Files (Rename / Move from Tags)");
    resize(900, 540);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto* helpLbl = new QLabel(
        "Tokens: <b>&lt;Album Artist&gt;</b>, <b>&lt;Artist&gt;</b>, <b>&lt;Album&gt;</b>, "
        "<b>&lt;Year&gt;</b>, <b>&lt;Genre&gt;</b>, <b>&lt;Track#&gt;</b>, "
        "<b>&lt;Disc#&gt;</b>, <b>&lt;Title&gt;</b>, <b>&lt;Album Type&gt;</b>.",
        this);
    helpLbl->setWordWrap(true);
    helpLbl->setStyleSheet("color: #9aa0b0; font-size: 12px;");
    root->addWidget(helpLbl);

    auto* destRow = new QHBoxLayout();
    m_destRootEdit = new QLineEdit(defaultDestRoot, this);
    auto* browseBtn = new QPushButton("Browse...", this);
    destRow->addWidget(new QLabel("Destination Root:", this));
    destRow->addWidget(m_destRootEdit, 1);
    destRow->addWidget(browseBtn);
    root->addLayout(destRow);

    auto* tmplRow = new QHBoxLayout();
    m_templateCombo = new QComboBox(this);
    m_templateCombo->setEditable(true);
    m_templateCombo->addItems({
        "<Album Artist>/<Year> - <Album>/<Track#> - <Title>",
        "<Album Artist>/<Album>/<Track#> - <Title>",
        "<Genre>/<Album Artist>/<Album>/<Track#> - <Title>",
        "<Album Artist>/<Album>/<Disc#>-<Track#> - <Title>",
        "<Album>/<Track#> - <Artist> - <Title>"
    });
    tmplRow->addWidget(new QLabel("Folder/Filename Template:", this));
    tmplRow->addWidget(m_templateCombo, 1);
    root->addLayout(tmplRow);

    auto* optsRow = new QHBoxLayout();
    m_copyInsteadCheck = new QCheckBox("Copy files instead of moving (keep originals)", this);
    m_cleanEmptyDirsCheck = new QCheckBox("Remove empty source folders after moving", this);
    m_cleanEmptyDirsCheck->setChecked(true);
    optsRow->addWidget(m_copyInsteadCheck);
    optsRow->addSpacing(16);
    optsRow->addWidget(m_cleanEmptyDirsCheck);
    optsRow->addStretch();
    root->addLayout(optsRow);

    m_previewTable = new QTableWidget(0, 2, this);
    m_previewTable->setHorizontalHeaderLabels({"Current Path", "New Path (Preview)"});
    m_previewTable->verticalHeader()->setVisible(false);
    m_previewTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_previewTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_previewTable->setShowGrid(false);
    m_previewTable->setAlternatingRowColors(true);
    m_previewTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_previewTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    root->addWidget(m_previewTable, 1);

    auto* bottomRow = new QHBoxLayout();
    m_statusLabel = new QLabel("", this);
    m_statusLabel->setStyleSheet("color: #9aa0b0;");
    auto* runBtn = new QPushButton("Organize Files", this);
    runBtn->setDefault(true);
    auto* cancelBtn = new QPushButton("Cancel", this);
    bottomRow->addWidget(m_statusLabel, 1);
    bottomRow->addWidget(runBtn);
    bottomRow->addWidget(cancelBtn);
    root->addLayout(bottomRow);

    connect(browseBtn, &QPushButton::clicked, this, [this]() {
        const QString dir = QFileDialog::getExistingDirectory(this, "Select Destination Root", m_destRootEdit->text());
        if (!dir.isEmpty()) m_destRootEdit->setText(dir);
    });
    connect(m_destRootEdit, &QLineEdit::textChanged, this, [this](const QString&) { rebuildPreview(); });
    connect(m_templateCombo, &QComboBox::currentTextChanged, this, [this](const QString&) { rebuildPreview(); });
    connect(runBtn, &QPushButton::clicked, this, &AutoOrganizeDialog::executeOrganize);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    rebuildPreview();
}

QString AutoOrganizeDialog::expandTemplate(const Track& t, const QString& tmpl) const {
    const QString albArtist = !t.albumArtist.isEmpty() ? t.albumArtist
                            : (!t.artist.isEmpty() ? t.artist : "Unknown Artist");
    const QString artist = !t.artist.isEmpty() ? t.artist : albArtist;
    const QString album = !t.album.isEmpty() ? t.album : "Unknown Album";
    const QString title = !t.title.isEmpty() ? t.title : QFileInfo(t.path).completeBaseName();
    const QString genre = !t.genre.isEmpty() ? t.genre : "Unknown Genre";
    const QString year = t.year > 0 ? QString::number(t.year) : "0000";
    const QString trackNum = t.trackNumber > 0 ? QString("%1").arg(t.trackNumber, 2, 10, QChar('0')) : "00";
    const QString discNum = QString::number(qMax(1, t.discNumber));
    const QString albType = !t.albumType.isEmpty() ? t.albumType : "Studio";

    QString out = tmpl;
    out.replace("<Album Artist>", sanitizeComponent(albArtist), Qt::CaseInsensitive);
    out.replace("<Artist>", sanitizeComponent(artist), Qt::CaseInsensitive);
    out.replace("<Album>", sanitizeComponent(album), Qt::CaseInsensitive);
    out.replace("<Title>", sanitizeComponent(title), Qt::CaseInsensitive);
    out.replace("<Genre>", sanitizeComponent(genre), Qt::CaseInsensitive);
    out.replace("<Year>", sanitizeComponent(year), Qt::CaseInsensitive);
    out.replace("<Track#>", trackNum, Qt::CaseInsensitive);
    out.replace("<Disc#>", discNum, Qt::CaseInsensitive);
    out.replace("<Album Type>", sanitizeComponent(albType), Qt::CaseInsensitive);
    return out;
}

void AutoOrganizeDialog::rebuildPreview() {
    m_plans.clear();
    m_previewTable->setRowCount(0);

    const QString rootDir = QDir::cleanPath(m_destRootEdit->text().trimmed());
    const QString tmpl = m_templateCombo->currentText().trimmed();
    if (rootDir.isEmpty() || tmpl.isEmpty()) {
        m_statusLabel->setText("Choose a destination root and template.");
        return;
    }

    int changes = 0;
    for (const Track& t : m_tracks) {
        if (t.path.isEmpty() || t.path.contains("#cue=") || t.path.startsWith("http", Qt::CaseInsensitive)) {
            continue;
        }
        const QFileInfo fi(t.path);
        const QString rel = expandTemplate(t, tmpl);
        const QString newPath = QDir::cleanPath(rootDir + "/" + rel + "." + fi.suffix());
        const bool same = (QDir::cleanPath(t.path) == newPath);
        if (!same) ++changes;

        m_plans.append({t, t.path, newPath});
        const int row = m_previewTable->rowCount();
        m_previewTable->insertRow(row);
        m_previewTable->setItem(row, 0, new QTableWidgetItem(t.path));
        auto* newItem = new QTableWidgetItem(same ? "(unchanged)" : newPath);
        if (!same) newItem->setForeground(QColor("#f5a623"));
        m_previewTable->setItem(row, 1, newItem);
    }

    m_statusLabel->setText(QString("%1 of %2 file(s) will be reorganized.").arg(changes).arg(m_plans.size()));
}

void AutoOrganizeDialog::executeOrganize() {
    if (m_plans.isEmpty()) return;
    const bool copyOnly = m_copyInsteadCheck->isChecked();
    const bool cleanEmpty = !copyOnly && m_cleanEmptyDirsCheck->isChecked();

    const auto ans = QMessageBox::question(
        this,
        "Confirm Auto-Organize",
        QString("%1 %2 file(s) according to the preview?").arg(copyOnly ? "Copy" : "Move").arg(m_plans.size()),
        QMessageBox::Yes | QMessageBox::Cancel,
        QMessageBox::Yes);
    if (ans != QMessageBox::Yes) return;

    int okCount = 0;
    int errCount = 0;
    for (const auto& p : m_plans) {
        if (QDir::cleanPath(p.oldPath) == QDir::cleanPath(p.newPath)) continue;
        const QFileInfo destFi(p.newPath);
        QDir().mkpath(destFi.absolutePath());

        bool ok = false;
        if (copyOnly) {
            if (!QFile::exists(p.newPath)) ok = QFile::copy(p.oldPath, p.newPath);
        } else {
            ok = QFile::rename(p.oldPath, p.newPath);
            if (!ok && !QFile::exists(p.newPath)) {
                // Cross-filesystem move fallback: copy then remove
                if (QFile::copy(p.oldPath, p.newPath)) {
                    QFile::remove(p.oldPath);
                    ok = true;
                }
            }
            if (ok && m_db) {
                m_db->updateTrackPath(p.oldPath, p.newPath);
            }
            if (ok && cleanEmpty) {
                QDir oldDir = QFileInfo(p.oldPath).dir();
                if (oldDir.entryList(QDir::NoDotAndDotDot | QDir::AllEntries).isEmpty()) {
                    oldDir.rmdir(oldDir.absolutePath());
                }
            }
        }
        if (ok) ++okCount;
        else ++errCount;
    }

    m_movedCount = okCount;
    QMessageBox::information(
        this, "Auto-Organize Complete",
        QString("Processed %1 file(s) successfully (%2 skipped/errors).").arg(okCount).arg(errCount));
    accept();
}

} // namespace honeycomb
