#include "ui/LyricsEditorDialog.h"

#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QShortcut>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextStream>
#include <QVBoxLayout>

#include <taglib/fileref.h>
#include <taglib/tpropertymap.h>

namespace honeycomb {

namespace {

QString formatLrcStamp(int64_t ms) {
    const int64_t clamped = qMax<int64_t>(0, ms);
    const int64_t mins = clamped / 60000;
    const int64_t secs = (clamped % 60000) / 1000;
    const int64_t cs = (clamped % 1000) / 10;
    return QString("[%1:%2.%3]")
        .arg(mins, 2, 10, QChar('0'))
        .arg(secs, 2, 10, QChar('0'))
        .arg(cs, 2, 10, QChar('0'));
}

} // namespace

LyricsEditorDialog::LyricsEditorDialog(const Track& track,
                                       const QString& initialLyricsText,
                                       std::function<double()> currentPosSecProvider,
                                       QWidget* parent)
    : QDialog(parent), m_track(track), m_posProvider(std::move(currentPosSecProvider)) {
    setWindowTitle("Synced Lyrics Editor — " + track.title);
    resize(700, 560);

    auto* root = new QVBoxLayout(this);

    auto* header = new QLabel(QString("<b>%1</b> — %2").arg(track.title.toHtmlEscaped(), track.artist.toHtmlEscaped()), this);
    root->addWidget(header);

    // ── Offset & Tap-to-Sync Toolbar ───────────────────────────────────────
    auto* syncBar = new QHBoxLayout();
    auto* shiftM500 = new QPushButton("-500ms", this);
    auto* shiftM100 = new QPushButton("-100ms", this);
    auto* shiftP100 = new QPushButton("+100ms", this);
    auto* shiftP500 = new QPushButton("+500ms", this);
    auto* stampBtn = new QPushButton("⏱ Stamp Line (F8)", this);
    stampBtn->setStyleSheet("font-weight: 700;");
    stampBtn->setToolTip("Stamp current playback position onto the cursor's line and advance to the next line");

    syncBar->addWidget(new QLabel("Shift LRC Timing:", this));
    syncBar->addWidget(shiftM500);
    syncBar->addWidget(shiftM100);
    syncBar->addWidget(shiftP100);
    syncBar->addWidget(shiftP500);
    syncBar->addStretch();
    syncBar->addWidget(stampBtn);
    root->addLayout(syncBar);

    m_editor = new QPlainTextEdit(this);
    m_editor->setPlainText(initialLyricsText);
    m_editor->setPlaceholderText("[00:12.40] Paste or type lyrics here...\nPress F8 while the song plays to timestamp each line!");
    root->addWidget(m_editor, 1);

    m_statusLabel = new QLabel("Tip: Use -100ms / +100ms to fix out-of-sync .lrc timing, or press F8 while playing to tap-sync lines.", this);
    m_statusLabel->setStyleSheet("color: #9aa0b0; font-size: 11px;");
    root->addWidget(m_statusLabel);

    auto* btnRow = new QHBoxLayout();
    auto* saveLrcBtn = new QPushButton("Save .lrc File", this);
    auto* saveTagBtn = new QPushButton("Embed in Audio Tag", this);
    auto* closeBtn = new QPushButton("Close", this);
    btnRow->addWidget(saveLrcBtn);
    btnRow->addWidget(saveTagBtn);
    btnRow->addStretch();
    btnRow->addWidget(closeBtn);
    root->addLayout(btnRow);

    connect(shiftM500, &QPushButton::clicked, this, [this]() { shiftTimestampsMs(-500); });
    connect(shiftM100, &QPushButton::clicked, this, [this]() { shiftTimestampsMs(-100); });
    connect(shiftP100, &QPushButton::clicked, this, [this]() { shiftTimestampsMs(100); });
    connect(shiftP500, &QPushButton::clicked, this, [this]() { shiftTimestampsMs(500); });
    connect(stampBtn, &QPushButton::clicked, this, &LyricsEditorDialog::stampCurrentLine);
    auto* f8 = new QShortcut(QKeySequence(Qt::Key_F8), this);
    connect(f8, &QShortcut::activated, this, &LyricsEditorDialog::stampCurrentLine);

    connect(saveLrcBtn, &QPushButton::clicked, this, &LyricsEditorDialog::saveToLrcFile);
    connect(saveTagBtn, &QPushButton::clicked, this, &LyricsEditorDialog::saveEmbeddedTag);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
}

void LyricsEditorDialog::shiftTimestampsMs(int deltaMs) {
    static const QRegularExpression lrcRx(R"(\[(\d{1,2}):(\d{2})(?:\.(\d{1,3}))?\])");
    const QString src = m_editor->toPlainText();
    QString out;
    out.reserve(src.size() + 32);

    int lastPos = 0;
    int shiftedCount = 0;
    auto it = lrcRx.globalMatch(src);
    while (it.hasNext()) {
        const auto m = it.next();
        out += src.mid(lastPos, m.capturedStart() - lastPos);
        const int64_t mins = m.captured(1).toLongLong();
        const int64_t secs = m.captured(2).toLongLong();
        QString frac = m.captured(3);
        int64_t msPart = 0;
        if (frac.size() == 1) msPart = frac.toLongLong() * 100;
        else if (frac.size() == 2) msPart = frac.toLongLong() * 10;
        else if (frac.size() == 3) msPart = frac.toLongLong();

        const int64_t totalMs = qMax<int64_t>(0, mins * 60000 + secs * 1000 + msPart + deltaMs);
        out += formatLrcStamp(totalMs);
        lastPos = m.capturedEnd();
        ++shiftedCount;
    }
    out += src.mid(lastPos);

    if (shiftedCount > 0) {
        m_editor->setPlainText(out);
        m_statusLabel->setText(QString("Shifted %1 timestamp(s) by %2%3 ms.").arg(shiftedCount).arg(deltaMs > 0 ? "+" : "").arg(deltaMs));
    } else {
        m_statusLabel->setText("No [mm:ss.xx] timestamps found to shift.");
    }
}

void LyricsEditorDialog::stampCurrentLine() {
    const double posSec = m_posProvider ? m_posProvider() : 0.0;
    const QString stamp = formatLrcStamp(static_cast<int64_t>(posSec * 1000.0));

    QTextCursor cur = m_editor->textCursor();
    cur.movePosition(QTextCursor::StartOfBlock);
    cur.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    QString lineText = cur.selectedText();
    // Strip any existing leading LRC timestamp on this line
    static const QRegularExpression leadRx(R"(^\s*(\[\d{1,2}:\d{2}(?:\.\d{1,3})?\]\s*)+)");
    lineText.remove(leadRx);
    cur.insertText(stamp + " " + lineText);

    // Advance to next line
    cur.movePosition(QTextCursor::NextBlock);
    m_editor->setTextCursor(cur);
    m_statusLabel->setText("Stamped " + stamp);
}

void LyricsEditorDialog::saveToLrcFile() {
    if (m_track.path.isEmpty() || m_track.path.startsWith("cue://")) {
        QMessageBox::warning(this, "Save .lrc", "Cannot save .lrc file for virtual/CUE tracks.");
        return;
    }
    const QFileInfo fi(m_track.path);
    const QString lrcPath = fi.absolutePath() + "/" + fi.completeBaseName() + ".lrc";
    QFile f(lrcPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Save .lrc", "Could not write:\n" + lrcPath);
        return;
    }
    QTextStream out(&f);
    out << m_editor->toPlainText();
    m_saved = true;
    m_statusLabel->setText("Saved synced lyrics to: " + lrcPath);
}

void LyricsEditorDialog::saveEmbeddedTag() {
    if (m_track.path.isEmpty() || m_track.path.startsWith("cue://")) {
        QMessageBox::warning(this, "Embed Lyrics", "Cannot embed lyrics in virtual/CUE tracks.");
        return;
    }
    TagLib::FileRef f(m_track.path.toUtf8().constData(), false);
    if (f.isNull() || !f.file()) {
        QMessageBox::warning(this, "Embed Lyrics", "TagLib could not open audio file.");
        return;
    }
    TagLib::PropertyMap props = f.properties();
    const QString text = m_editor->toPlainText();
    if (text.trimmed().isEmpty()) {
        props.erase("LYRICS");
    } else {
        props.replace("LYRICS", TagLib::String(text.toUtf8().constData(), TagLib::String::UTF8));
    }
    f.setProperties(props);
    if (!f.save()) {
        QMessageBox::warning(this, "Embed Lyrics", "Failed to save lyrics tag into audio file.");
        return;
    }
    m_saved = true;
    m_statusLabel->setText("Embedded lyrics into audio file tag.");
}

} // namespace honeycomb
