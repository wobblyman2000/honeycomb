#include "QueueStyleDialog.h"

#include <QColorDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QSettings>
#include <QVBoxLayout>

namespace honeycomb {

namespace {

QString fmtDuration(int64_t ms) {
    const int64_t totalSec = qMax<int64_t>(0, ms / 1000);
    const int64_t m = totalSec / 60;
    const int64_t s = totalSec % 60;
    return QString("%1:%2").arg(m).arg(s, 2, 10, QChar('0'));
}

QPixmap makeSampleCover(const QColor& c1, const QColor& c2, const QString& txt) {
    QPixmap pm(48, 48);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QLinearGradient g(0, 0, 48, 48);
    g.setColorAt(0.0, c1);
    g.setColorAt(1.0, c2);
    p.setBrush(g);
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(0, 0, 48, 48, 6, 6);
    p.setPen(QColor(255, 255, 255, 220));
    QFont f = p.font();
    f.setBold(true);
    f.setPointSize(11);
    p.setFont(f);
    p.drawText(pm.rect(), Qt::AlignCenter, txt);
    return pm;
}

} // namespace

QueueDisplayConfig QueueDisplayConfig::load() {
    QueueDisplayConfig c;
    QSettings s("Honeycomb", "Honeycomb");
    s.beginGroup("queueStyle");
    c.line1Template = s.value("line1Template", c.line1Template).toString();
    c.line2Template = s.value("line2Template", c.line2Template).toString();
    c.line3Template = s.value("line3Template", c.line3Template).toString();
    c.rightTemplate = s.value("rightTemplate", c.rightTemplate).toString();
    c.line1Color = s.value("line1Color", c.line1Color).toString();
    c.line2Color = s.value("line2Color", c.line2Color).toString();
    c.line3Color = s.value("line3Color", c.line3Color).toString();
    c.rightColor = s.value("rightColor", c.rightColor).toString();
    c.playingColor = s.value("playingColor", c.playingColor).toString();
    c.line1FontPt = qBound(7, s.value("line1FontPt", c.line1FontPt).toInt(), 18);
    c.line2FontPt = qBound(7, s.value("line2FontPt", c.line2FontPt).toInt(), 16);
    c.line3FontPt = qBound(7, s.value("line3FontPt", c.line3FontPt).toInt(), 15);
    c.line1Bold = s.value("line1Bold", c.line1Bold).toBool();
    c.line2Bold = s.value("line2Bold", c.line2Bold).toBool();
    c.line2Italic = s.value("line2Italic", c.line2Italic).toBool();
    c.showArtwork = s.value("showArtwork", c.showArtwork).toBool();
    c.artworkSizePx = qBound(24, s.value("artworkSizePx", c.artworkSizePx).toInt(), 56);
    c.rowPaddingPx = qBound(2, s.value("rowPaddingPx", c.rowPaddingPx).toInt(), 14);
    c.showPlayingBadge = s.value("showPlayingBadge", c.showPlayingBadge).toBool();
    c.alternatingRows = s.value("alternatingRows", c.alternatingRows).toBool();
    s.endGroup();
    return c;
}

void QueueDisplayConfig::save() const {
    QSettings s("Honeycomb", "Honeycomb");
    s.beginGroup("queueStyle");
    s.setValue("line1Template", line1Template);
    s.setValue("line2Template", line2Template);
    s.setValue("line3Template", line3Template);
    s.setValue("rightTemplate", rightTemplate);
    s.setValue("line1Color", line1Color);
    s.setValue("line2Color", line2Color);
    s.setValue("line3Color", line3Color);
    s.setValue("rightColor", rightColor);
    s.setValue("playingColor", playingColor);
    s.setValue("line1FontPt", line1FontPt);
    s.setValue("line2FontPt", line2FontPt);
    s.setValue("line3FontPt", line3FontPt);
    s.setValue("line1Bold", line1Bold);
    s.setValue("line2Bold", line2Bold);
    s.setValue("line2Italic", line2Italic);
    s.setValue("showArtwork", showArtwork);
    s.setValue("artworkSizePx", artworkSizePx);
    s.setValue("rowPaddingPx", rowPaddingPx);
    s.setValue("showPlayingBadge", showPlayingBadge);
    s.setValue("alternatingRows", alternatingRows);
    s.endGroup();
}

QString QueueDisplayConfig::formatTemplate(const QString& tpl, const Track& t, int queueIdx) {
    if (tpl.trimmed().isEmpty()) return {};
    QString out = tpl;

    const QString trackStr = t.trackNumber > 0
        ? QString("%1").arg(t.trackNumber, 2, 10, QChar('0'))
        : QString("%1").arg(queueIdx + 1, 2, 10, QChar('0'));
    const QString discStr = QString::number(qMax(1, t.discNumber));
    const QString yearStr = t.year > 0 ? QString::number(t.year) : QString();
    const QString durStr = fmtDuration(t.durationMs);
    const QString bitrateStr = t.bitrate > 0 ? QString::number(t.bitrate) : QString();
    const QString srStr = t.sampleRate > 0 ? QString("%1 kHz").arg(t.sampleRate / 1000.0, 0, 'f', 1) : QString();
    const QString bpmStr = t.bpm > 0 ? QString("%1 BPM").arg(t.bpm) : QString();
    const QString ratingStr = t.rating > 0 ? formatStarRating(t.rating) : QString();
    const QString lovedStr = t.isLoved ? QStringLiteral("❤️") : QString();
    const QString playCountStr = QString::number(t.playCount);

    auto rep = [&](const QString& tok, const QString& val) {
        out.replace(tok, val, Qt::CaseInsensitive);
    };

    rep("%title%", t.title);
    rep("%artist%", t.artist);
    rep("%albumartist%", !t.albumArtist.isEmpty() ? t.albumArtist : t.artist);
    rep("%album%", t.album);
    rep("%track%", trackStr);
    rep("%disc%", discStr);
    rep("%subtitle%", t.discSubtitle.trimmed());
    rep("%discsubtitle%", t.discSubtitle.trimmed());
    rep("%year%", yearStr);
    rep("%genre%", t.genre);
    rep("%duration%", durStr);
    rep("%format%", t.format);
    rep("%bitrate%", bitrateStr);
    rep("%samplerate%", srStr);
    rep("%bpm%", bpmStr);
    rep("%rating%", ratingStr);
    rep("%loved%", lovedStr);
    rep("%playcount%", playCountStr);
    rep("%composer%", t.composer);
    rep("%publisher%", t.publisher);
    rep("%grouping%", t.grouping);
    rep("%mood%", t.mood);
    rep("%albumtype%", t.albumType);
    rep("%queueindex%", QString::number(queueIdx + 1));

    // Clean up empty parentheses or dangling separators when an optional tag is blank
    out.replace(QRegularExpression(R"(\(\s*\))"), "");
    out.replace(QRegularExpression(R"(\[\s*\])"), "");
    out.replace(QRegularExpression(R"(\s*[•—-]\s*(?=[•—-]|$))"), "");
    out.replace(QRegularExpression(R"(^\s*[•—-]\s*)"), "");
    out.replace(QRegularExpression(R"(\s{2,})"), " ");
    return out.trimmed();
}

// ---------------------------------------------------------------------------
// QueueItemDelegate
// ---------------------------------------------------------------------------

QueueItemDelegate::QueueItemDelegate(const QueueDisplayConfig* cfg, QObject* parent)
    : QStyledItemDelegate(parent), m_cfg(cfg) {}

QSize QueueItemDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const {
    const QueueDisplayConfig fallback;
    const QueueDisplayConfig& c = m_cfg ? *m_cfg : fallback;

    const QString l1 = index.data(QueueLine1Role).toString();
    const QString l2 = index.data(QueueLine2Role).toString();
    const QString l3 = index.data(QueueLine3Role).toString();

    QFont f1 = option.font;
    f1.setPointSize(c.line1FontPt);
    f1.setBold(c.line1Bold);
    QFont f2 = option.font;
    f2.setPointSize(c.line2FontPt);
    f2.setBold(c.line2Bold);
    f2.setItalic(c.line2Italic);
    QFont f3 = option.font;
    f3.setPointSize(c.line3FontPt);

    int textH = QFontMetrics(f1).height();
    if (!l2.isEmpty()) textH += 2 + QFontMetrics(f2).height();
    if (!l3.isEmpty()) textH += 2 + QFontMetrics(f3).height();

    const int artH = c.showArtwork ? c.artworkSizePx : 0;
    const int contentH = qMax(textH, artH);
    const int totalH = contentH + c.rowPaddingPx * 2 + 1;
    return QSize(option.rect.width(), qMax(26, totalH));
}

void QueueItemDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const {
    const QueueDisplayConfig fallback;
    const QueueDisplayConfig& c = m_cfg ? *m_cfg : fallback;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QRect r = option.rect;
    const bool isPlaying = index.data(QueueIsPlayingRole).toBool();
    const bool isSelected = (option.state & QStyle::State_Selected);
    const bool isHover = (option.state & QStyle::State_MouseOver);

    const QColor playingAccent(c.playingColor);

    // Row background
    if (isSelected) {
        painter->fillRect(r, QColor(playingAccent.red(), playingAccent.green(), playingAccent.blue(), 48));
    } else if (isPlaying) {
        painter->fillRect(r, QColor(playingAccent.red(), playingAccent.green(), playingAccent.blue(), 28));
    } else if (isHover) {
        painter->fillRect(r, QColor(255, 255, 255, 14));
    } else if (c.alternatingRows && (index.row() % 2 == 1)) {
        painter->fillRect(r, QColor(255, 255, 255, 7));
    }

    // Left accent stripe for currently playing track
    if (isPlaying) {
        painter->fillRect(QRect(r.left(), r.top() + 2, 3, r.height() - 4), playingAccent);
    }

    // Subtle bottom divider
    painter->setPen(QColor(255, 255, 255, 14));
    painter->drawLine(r.left() + 6, r.bottom(), r.right() - 6, r.bottom());

    int leftX = r.left() + 8;
    const int rightEdge = r.right() - 8;

    // Optional Album Artwork thumbnail
    if (c.showArtwork) {
        const QIcon ic = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
        const int sz = c.artworkSizePx;
        const int artY = r.top() + (r.height() - sz) / 2;
        const QRect artRect(leftX, artY, sz, sz);
        if (!ic.isNull()) {
            const QPixmap pm = ic.pixmap(sz, sz);
            if (!pm.isNull()) {
                QPainterPath clip;
                clip.addRoundedRect(artRect, 4, 4);
                painter->save();
                painter->setClipPath(clip);
                painter->drawPixmap(artRect, pm);
                painter->restore();
            }
        } else {
            painter->setBrush(QColor("#1e2230"));
            painter->setPen(QColor("#2c3144"));
            painter->drawRoundedRect(artRect, 4, 4);
        }
        leftX += sz + 9;
    }

    // Right-aligned duration / badge text
    const QString rightTxt = index.data(QueueRightRole).toString();
    int textRightEdge = rightEdge;
    if (!rightTxt.isEmpty()) {
        QFont rf = option.font;
        rf.setPointSize(qMax(8, c.line2FontPt));
        const QFontMetrics rfm(rf);
        const int rw = rfm.horizontalAdvance(rightTxt) + 6;
        const QRect rightRect(rightEdge - rw, r.top() + c.rowPaddingPx, rw, r.height() - c.rowPaddingPx * 2);
        painter->setFont(rf);
        painter->setPen(isPlaying ? playingAccent : QColor(c.rightColor));
        painter->drawText(rightRect, Qt::AlignRight | Qt::AlignVCenter, rightTxt);
        textRightEdge = rightRect.left() - 6;
    }

    const int availW = qMax(20, textRightEdge - leftX);

    QString l1 = index.data(QueueLine1Role).toString();
    if (l1.isEmpty()) l1 = index.data(Qt::DisplayRole).toString();
    if (isPlaying && c.showPlayingBadge && !l1.startsWith("▶ ")) {
        l1.prepend("▶ ");
    }
    const QString l2 = index.data(QueueLine2Role).toString();
    const QString l3 = index.data(QueueLine3Role).toString();

    QFont f1 = option.font;
    f1.setPointSize(c.line1FontPt);
    f1.setBold(c.line1Bold || isPlaying);

    QFont f2 = option.font;
    f2.setPointSize(c.line2FontPt);
    f2.setBold(c.line2Bold);
    f2.setItalic(c.line2Italic);

    QFont f3 = option.font;
    f3.setPointSize(c.line3FontPt);

    const QFontMetrics fm1(f1);
    const QFontMetrics fm2(f2);
    const QFontMetrics fm3(f3);

    int totalTextH = fm1.height();
    if (!l2.isEmpty()) totalTextH += 2 + fm2.height();
    if (!l3.isEmpty()) totalTextH += 2 + fm3.height();

    int curY = r.top() + (r.height() - totalTextH) / 2;

    // Line 1
    painter->setFont(f1);
    painter->setPen(isPlaying ? playingAccent : QColor(c.line1Color));
    painter->drawText(QRect(leftX, curY, availW, fm1.height()),
                      Qt::AlignLeft | Qt::AlignVCenter,
                      fm1.elidedText(l1, Qt::ElideRight, availW));
    curY += fm1.height() + 2;

    // Line 2
    if (!l2.isEmpty()) {
        painter->setFont(f2);
        painter->setPen(QColor(c.line2Color));
        painter->drawText(QRect(leftX, curY, availW, fm2.height()),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          fm2.elidedText(l2, Qt::ElideRight, availW));
        curY += fm2.height() + 2;
    }

    // Line 3
    if (!l3.isEmpty()) {
        painter->setFont(f3);
        painter->setPen(QColor(c.line3Color));
        painter->drawText(QRect(leftX, curY, availW, fm3.height()),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          fm3.elidedText(l3, Qt::ElideRight, availW));
    }

    painter->restore();
}

// ---------------------------------------------------------------------------
// QueueStyleDialog
// ---------------------------------------------------------------------------

QueueStyleDialog::QueueStyleDialog(const QueueDisplayConfig& current, QWidget* parent)
    : QDialog(parent), m_cfg(current), m_original(current) {
    setWindowTitle("Customize Play Queue Appearance");
    resize(680, 680);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(10);

    // Preset bar
    auto* presetRow = new QHBoxLayout();
    presetRow->addWidget(new QLabel("Preset Layout:", this));
    m_presetCombo = new QComboBox(this);
    m_presetCombo->addItems({
        "Custom / Current",
        "MusicBee Classic (2-Line: Track+Title / Artist — Album)",
        "Clean Minimal (2-Line: Title / Artist)",
        "Audiophile Detail (3-Line: + Disc, Format, Bitrate, Rating)",
        "Multi-Disc / Box Set (3-Line: [D#] + Disc Subtitle)",
        "Compact Single-Line"
    });
    presetRow->addWidget(m_presetCombo, 1);
    root->addLayout(presetRow);

    // Live Preview
    auto* prevBox = new QGroupBox("Live Preview", this);
    auto* prevLay = new QVBoxLayout(prevBox);
    prevLay->setContentsMargins(6, 6, 6, 6);
    m_previewList = new QListWidget(prevBox);
    m_previewDelegate = new QueueItemDelegate(&m_cfg, m_previewList);
    m_previewList->setItemDelegate(m_previewDelegate);
    m_previewList->setFixedHeight(175);
    m_previewList->setSelectionMode(QAbstractItemView::SingleSelection);
    prevLay->addWidget(m_previewList);
    root->addWidget(prevBox);

    // Templates & Token Chips
    auto* tplBox = new QGroupBox("Lines & Tags (leave Line 2 or Line 3 blank to hide)", this);
    auto* tplLay = new QVBoxLayout(tplBox);

    auto* form = new QFormLayout();
    m_line1Edit = new QLineEdit(this);
    m_line2Edit = new QLineEdit(this);
    m_line3Edit = new QLineEdit(this);
    m_rightEdit = new QLineEdit(this);
    m_lastFocusedEdit = m_line1Edit;

    form->addRow("Line 1 (Top):", m_line1Edit);
    form->addRow("Line 2 (Middle):", m_line2Edit);
    form->addRow("Line 3 (Bottom):", m_line3Edit);
    form->addRow("Right Column:", m_rightEdit);
    tplLay->addLayout(form);

    // Clickable tag chips
    auto* chipLbl = new QLabel("Click any tag below to insert into the focused line:", this);
    chipLbl->setStyleSheet("color: #8c92a4; font-size: 11px;");
    tplLay->addWidget(chipLbl);

    const QStringList tokens = {
        "%track%", "%title%", "%artist%", "%albumartist%", "%album%", "%year%", "%disc%", "%subtitle%",
        "%duration%", "%format%", "%bitrate%", "%samplerate%", "%rating%", "%genre%", "%bpm%", "%loved%",
        "%composer%", "%publisher%", "%grouping%", "%mood%", "%albumtype%", "%playcount%", "%queueindex%"
    };
    auto* chipRow1 = new QHBoxLayout();
    auto* chipRow2 = new QHBoxLayout();
    auto* chipRow3 = new QHBoxLayout();
    chipRow1->setSpacing(4);
    chipRow2->setSpacing(4);
    chipRow3->setSpacing(4);
    for (int i = 0; i < tokens.size(); ++i) {
        const QString tok = tokens[i];
        auto* btn = new QPushButton(tok, this);
        btn->setFocusPolicy(Qt::NoFocus);
        btn->setStyleSheet("QPushButton { padding: 2px 6px; font-size: 10px; font-family: monospace; border-radius: 4px; }");
        connect(btn, &QPushButton::clicked, this, [this, tok]() {
            QLineEdit* target = qobject_cast<QLineEdit*>(focusWidget());
            if (target != m_line1Edit && target != m_line2Edit &&
                target != m_line3Edit && target != m_rightEdit) {
                target = m_lastFocusedEdit ? m_lastFocusedEdit : m_line1Edit;
            }
            target->insert(tok);
            target->setFocus();
        });
        if (i < 8) chipRow1->addWidget(btn);
        else if (i < 16) chipRow2->addWidget(btn);
        else chipRow3->addWidget(btn);
    }
    chipRow1->addStretch(1);
    chipRow2->addStretch(1);
    chipRow3->addStretch(1);
    tplLay->addLayout(chipRow1);
    tplLay->addLayout(chipRow2);
    tplLay->addLayout(chipRow3);
    root->addWidget(tplBox);

    // Track focused QLineEdit reliably via FocusIn / MouseButtonPress eventFilter
    for (QLineEdit* ed : {m_line1Edit, m_line2Edit, m_line3Edit, m_rightEdit}) {
        ed->installEventFilter(this);
        connect(ed, &QLineEdit::textChanged, this, [this]() {
            if (!m_loading) { readFromWidgets(); refreshPreview(); emit configChangedLive(m_cfg); }
        });
    }

    // Colors & Typography
    auto* styleBox = new QGroupBox("Colors, Fonts & Artwork", this);
    auto* styleLay = new QVBoxLayout(styleBox);

    auto makeColorRow = [&](const QString& label, QPushButton*& btn, QString QueueDisplayConfig::*field,
                            QSpinBox*& ptSpin, QCheckBox*& boldChk, QCheckBox* italicChk = nullptr) {
        auto* row = new QHBoxLayout();
        row->addWidget(new QLabel(label, this));
        btn = new QPushButton(this);
        btn->setFixedWidth(92);
        connect(btn, &QPushButton::clicked, this, [this, btn, field]() {
            const QColor picked = QColorDialog::getColor(QColor(m_cfg.*field), this, "Choose Text Color");
            if (picked.isValid()) {
                m_cfg.*field = picked.name();
                updateColorButton(btn, picked.name());
                refreshPreview();
                emit configChangedLive(m_cfg);
            }
        });
        row->addWidget(btn);
        if (ptSpin) {
            row->addWidget(new QLabel("Size:", this));
            ptSpin->setRange(7, 16);
            ptSpin->setSuffix(" pt");
            row->addWidget(ptSpin);
        }
        if (boldChk) row->addWidget(boldChk);
        if (italicChk) row->addWidget(italicChk);
        row->addStretch(1);
        styleLay->addLayout(row);
    };

    m_line1PtSpin = new QSpinBox(this);
    m_line1BoldChk = new QCheckBox("Bold", this);
    makeColorRow("Line 1:", m_line1ColorBtn, &QueueDisplayConfig::line1Color, m_line1PtSpin, m_line1BoldChk);

    m_line2PtSpin = new QSpinBox(this);
    m_line2BoldChk = new QCheckBox("Bold", this);
    m_line2ItalicChk = new QCheckBox("Italic", this);
    makeColorRow("Line 2:", m_line2ColorBtn, &QueueDisplayConfig::line2Color, m_line2PtSpin, m_line2BoldChk, m_line2ItalicChk);

    m_line3PtSpin = new QSpinBox(this);
    QCheckBox* noBold3 = nullptr;
    makeColorRow("Line 3:", m_line3ColorBtn, &QueueDisplayConfig::line3Color, m_line3PtSpin, noBold3);

    auto* extraColorRow = new QHBoxLayout();
    extraColorRow->addWidget(new QLabel("Right Column:", this));
    m_rightColorBtn = new QPushButton(this);
    m_rightColorBtn->setFixedWidth(92);
    connect(m_rightColorBtn, &QPushButton::clicked, this, [this]() {
        const QColor picked = QColorDialog::getColor(QColor(m_cfg.rightColor), this, "Right Column Color");
        if (picked.isValid()) {
            m_cfg.rightColor = picked.name();
            updateColorButton(m_rightColorBtn, picked.name());
            refreshPreview();
            emit configChangedLive(m_cfg);
        }
    });
    extraColorRow->addWidget(m_rightColorBtn);
    extraColorRow->addSpacing(14);
    extraColorRow->addWidget(new QLabel("Playing Highlight:", this));
    m_playingColorBtn = new QPushButton(this);
    m_playingColorBtn->setFixedWidth(92);
    connect(m_playingColorBtn, &QPushButton::clicked, this, [this]() {
        const QColor picked = QColorDialog::getColor(QColor(m_cfg.playingColor), this, "Now Playing Highlight Color");
        if (picked.isValid()) {
            m_cfg.playingColor = picked.name();
            updateColorButton(m_playingColorBtn, picked.name());
            refreshPreview();
            emit configChangedLive(m_cfg);
        }
    });
    extraColorRow->addWidget(m_playingColorBtn);
    extraColorRow->addStretch(1);
    styleLay->addLayout(extraColorRow);

    auto* artRow = new QHBoxLayout();
    m_showArtChk = new QCheckBox("Show Album Art", this);
    m_artSizeSlider = new QSlider(Qt::Horizontal, this);
    m_artSizeSlider->setRange(24, 56);
    m_artSizeSlider->setFixedWidth(95);
    m_padSlider = new QSlider(Qt::Horizontal, this);
    m_padSlider->setRange(2, 12);
    m_padSlider->setFixedWidth(80);
    artRow->addWidget(m_showArtChk);
    artRow->addWidget(new QLabel("Art Size:", this));
    artRow->addWidget(m_artSizeSlider);
    artRow->addSpacing(10);
    artRow->addWidget(new QLabel("Spacing:", this));
    artRow->addWidget(m_padSlider);
    artRow->addStretch(1);
    styleLay->addLayout(artRow);

    auto* miscRow = new QHBoxLayout();
    m_playingBadgeChk = new QCheckBox("Show ▶ indicator on playing track", this);
    m_altRowsChk = new QCheckBox("Alternating row shading", this);
    miscRow->addWidget(m_playingBadgeChk);
    miscRow->addSpacing(14);
    miscRow->addWidget(m_altRowsChk);
    miscRow->addStretch(1);
    styleLay->addLayout(miscRow);

    root->addWidget(styleBox);

    // Bottom buttons
    auto* bottomRow = new QHBoxLayout();
    auto* resetBtn = new QPushButton("Reset Defaults", this);
    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    bottomRow->addWidget(resetBtn);
    bottomRow->addStretch(1);
    bottomRow->addWidget(btns);
    root->addLayout(bottomRow);

    loadIntoWidgets(m_cfg);
    refreshPreview();

    auto onChanged = [this]() {
        if (!m_loading) {
            readFromWidgets();
            refreshPreview();
            emit configChangedLive(m_cfg);
        }
    };
    connect(m_presetCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, &QueueStyleDialog::applyPreset);
    connect(m_line1PtSpin, qOverload<int>(&QSpinBox::valueChanged), this, onChanged);
    connect(m_line2PtSpin, qOverload<int>(&QSpinBox::valueChanged), this, onChanged);
    connect(m_line3PtSpin, qOverload<int>(&QSpinBox::valueChanged), this, onChanged);
    connect(m_line1BoldChk, &QCheckBox::toggled, this, onChanged);
    connect(m_line2BoldChk, &QCheckBox::toggled, this, onChanged);
    connect(m_line2ItalicChk, &QCheckBox::toggled, this, onChanged);
    connect(m_showArtChk, &QCheckBox::toggled, this, onChanged);
    connect(m_artSizeSlider, &QSlider::valueChanged, this, onChanged);
    connect(m_padSlider, &QSlider::valueChanged, this, onChanged);
    connect(m_playingBadgeChk, &QCheckBox::toggled, this, onChanged);
    connect(m_altRowsChk, &QCheckBox::toggled, this, onChanged);

    connect(resetBtn, &QPushButton::clicked, this, [this]() {
        QueueDisplayConfig def;
        m_cfg = def;
        loadIntoWidgets(def);
        refreshPreview();
        emit configChangedLive(m_cfg);
    });
    connect(btns, &QDialogButtonBox::accepted, this, [this]() {
        readFromWidgets();
        m_cfg.save();
        emit configChangedLive(m_cfg);
        accept();
    });
    connect(btns, &QDialogButtonBox::rejected, this, [this]() {
        m_cfg = m_original;
        emit configChangedLive(m_original);
        reject();
    });
}

void QueueStyleDialog::updateColorButton(QPushButton* btn, const QString& hex) {
    const QColor c(hex);
    const bool light = (0.299 * c.red() + 0.587 * c.green() + 0.114 * c.blue()) > 150.0;
    btn->setText(hex);
    btn->setStyleSheet(QString("QPushButton { background: %1; color: %2; border: 1px solid #3a3f54; border-radius: 4px; padding: 3px 6px; font-family: monospace; font-size: 11px; }")
                           .arg(hex, light ? "#12141c" : "#ffffff"));
}

void QueueStyleDialog::loadIntoWidgets(const QueueDisplayConfig& c) {
    m_loading = true;
    m_line1Edit->setText(c.line1Template);
    m_line2Edit->setText(c.line2Template);
    m_line3Edit->setText(c.line3Template);
    m_rightEdit->setText(c.rightTemplate);

    updateColorButton(m_line1ColorBtn, c.line1Color);
    updateColorButton(m_line2ColorBtn, c.line2Color);
    updateColorButton(m_line3ColorBtn, c.line3Color);
    updateColorButton(m_rightColorBtn, c.rightColor);
    updateColorButton(m_playingColorBtn, c.playingColor);

    m_line1PtSpin->setValue(c.line1FontPt);
    m_line2PtSpin->setValue(c.line2FontPt);
    m_line3PtSpin->setValue(c.line3FontPt);
    m_line1BoldChk->setChecked(c.line1Bold);
    m_line2BoldChk->setChecked(c.line2Bold);
    m_line2ItalicChk->setChecked(c.line2Italic);

    m_showArtChk->setChecked(c.showArtwork);
    m_artSizeSlider->setValue(c.artworkSizePx);
    m_padSlider->setValue(c.rowPaddingPx);
    m_playingBadgeChk->setChecked(c.showPlayingBadge);
    m_altRowsChk->setChecked(c.alternatingRows);
    m_loading = false;
}

void QueueStyleDialog::readFromWidgets() {
    m_cfg.line1Template = m_line1Edit->text();
    m_cfg.line2Template = m_line2Edit->text();
    m_cfg.line3Template = m_line3Edit->text();
    m_cfg.rightTemplate = m_rightEdit->text();

    m_cfg.line1FontPt = m_line1PtSpin->value();
    m_cfg.line2FontPt = m_line2PtSpin->value();
    m_cfg.line3FontPt = m_line3PtSpin->value();
    m_cfg.line1Bold = m_line1BoldChk->isChecked();
    m_cfg.line2Bold = m_line2BoldChk->isChecked();
    m_cfg.line2Italic = m_line2ItalicChk->isChecked();

    m_cfg.showArtwork = m_showArtChk->isChecked();
    m_cfg.artworkSizePx = m_artSizeSlider->value();
    m_cfg.rowPaddingPx = m_padSlider->value();
    m_cfg.showPlayingBadge = m_playingBadgeChk->isChecked();
    m_cfg.alternatingRows = m_altRowsChk->isChecked();
}

void QueueStyleDialog::applyPreset(int presetIdx) {
    if (presetIdx <= 0) return;
    QueueDisplayConfig c = m_cfg;
    if (presetIdx == 1) { // MusicBee Classic 2-Line
        c.line1Template = "%track%. %title%";
        c.line2Template = "%artist% — %album%";
        c.line3Template = "";
        c.rightTemplate = "%duration%";
        c.line1Color = "#eef1fa";
        c.line2Color = "#f5a623";
        c.line1FontPt = 10;
        c.line2FontPt = 9;
        c.line1Bold = true;
        c.line2Italic = false;
        c.showArtwork = true;
        c.artworkSizePx = 40;
    } else if (presetIdx == 2) { // Clean Minimal 2-Line
        c.line1Template = "%title%";
        c.line2Template = "%artist%";
        c.line3Template = "";
        c.rightTemplate = "%duration%";
        c.line1Color = "#ffffff";
        c.line2Color = "#8ecae6";
        c.line1FontPt = 10;
        c.line2FontPt = 9;
        c.line1Bold = true;
        c.line2Italic = false;
        c.showArtwork = true;
        c.artworkSizePx = 36;
    } else if (presetIdx == 3) { // Audiophile 3-Line
        c.line1Template = "%track%. %title%";
        c.line2Template = "%artist% — %album% (%year%)";
        c.line3Template = "Disc %disc% • %format% • %bitrate% kbps • %rating%";
        c.rightTemplate = "%duration%";
        c.line1Color = "#eef1fa";
        c.line2Color = "#ffd07a";
        c.line3Color = "#8c92a4";
        c.line1FontPt = 10;
        c.line2FontPt = 9;
        c.line3FontPt = 8;
        c.line1Bold = true;
        c.showArtwork = true;
        c.artworkSizePx = 48;
    } else if (presetIdx == 4) { // Multi-Disc / Box Set
        c.line1Template = "[D%disc%] %track%. %title%";
        c.line2Template = "%artist% • %album%";
        c.line3Template = "%discsubtitle%";
        c.rightTemplate = "%duration%";
        c.line1Color = "#eef1fa";
        c.line2Color = "#f5a623";
        c.line3Color = "#9ec5fe";
        c.showArtwork = true;
        c.artworkSizePx = 44;
    } else if (presetIdx == 5) { // Compact Single-Line
        c.line1Template = "%track%. %title% — %artist%";
        c.line2Template = "";
        c.line3Template = "";
        c.rightTemplate = "%duration%";
        c.line1Color = "#eef1fa";
        c.line1FontPt = 9;
        c.line1Bold = false;
        c.showArtwork = false;
        c.rowPaddingPx = 4;
    }
    m_cfg = c;
    loadIntoWidgets(c);
    refreshPreview();
    emit configChangedLive(m_cfg);
}

void QueueStyleDialog::refreshPreview() {
    m_previewList->clear();

    struct Sample {
        Track t;
        QPixmap art;
        bool playing = false;
    };
    QVector<Sample> samples;
    {
        Sample s;
        s.t.title = "Dancing Queen";
        s.t.artist = "ABBA";
        s.t.album = "Arrival";
        s.t.year = 1976;
        s.t.trackNumber = 2;
        s.t.discNumber = 1;
        s.t.discSubtitle = "Original Studio Album";
        s.t.durationMs = 231000;
        s.t.format = "FLAC";
        s.t.bitrate = 980;
        s.t.sampleRate = 44100;
        s.t.rating = 10;
        s.t.isLoved = true;
        s.art = makeSampleCover(QColor("#2c5364"), QColor("#0f2027"), "AB");
        s.playing = true;
        samples.append(s);
    }
    {
        Sample s;
        s.t.title = "Missing You";
        s.t.artist = "John Waite";
        s.t.album = "No Brakes";
        s.t.year = 1984;
        s.t.trackNumber = 1;
        s.t.discNumber = 1;
        s.t.durationMs = 272000;
        s.t.format = "FLAC";
        s.t.bitrate = 1040;
        s.t.sampleRate = 44100;
        s.t.rating = 8;
        s.art = makeSampleCover(QColor("#8e2de2"), QColor("#4a00e0"), "JW");
        samples.append(s);
    }
    {
        Sample s;
        s.t.title = "Time";
        s.t.artist = "Pink Floyd";
        s.t.album = "The Dark Side of the Moon";
        s.t.year = 1973;
        s.t.trackNumber = 4;
        s.t.discNumber = 2;
        s.t.discSubtitle = "Live at Wembley 1974";
        s.t.durationMs = 413000;
        s.t.format = "FLAC";
        s.t.bitrate = 2750;
        s.t.sampleRate = 96000;
        s.t.rating = 10;
        s.art = makeSampleCover(QColor("#1a1c28"), QColor("#f5a623"), "PF");
        samples.append(s);
    }

    for (int i = 0; i < samples.size(); ++i) {
        const auto& s = samples[i];
        auto* item = new QListWidgetItem();
        item->setData(QueueLine1Role, QueueDisplayConfig::formatTemplate(m_cfg.line1Template, s.t, i));
        item->setData(QueueLine2Role, QueueDisplayConfig::formatTemplate(m_cfg.line2Template, s.t, i));
        item->setData(QueueLine3Role, QueueDisplayConfig::formatTemplate(m_cfg.line3Template, s.t, i));
        item->setData(QueueRightRole, QueueDisplayConfig::formatTemplate(m_cfg.rightTemplate, s.t, i));
        item->setData(QueueIsPlayingRole, s.playing);
        item->setIcon(QIcon(s.art));
        m_previewList->addItem(item);
    }
    m_previewList->doItemsLayout();
}

bool QueueStyleDialog::eventFilter(QObject* obj, QEvent* event) {
    if (event->type() == QEvent::FocusIn || event->type() == QEvent::MouseButtonPress) {
        if (auto* ed = qobject_cast<QLineEdit*>(obj)) {
            if (ed == m_line1Edit || ed == m_line2Edit || ed == m_line3Edit || ed == m_rightEdit) {
                m_lastFocusedEdit = ed;
            }
        }
    }
    return QDialog::eventFilter(obj, event);
}

} // namespace honeycomb
