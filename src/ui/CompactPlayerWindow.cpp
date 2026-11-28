#include "CompactPlayerWindow.h"

#include <QHBoxLayout>
#include <QMouseEvent>
#include <QVBoxLayout>

namespace honeycomb {

namespace {
QString fmtSec(double s) {
    if (s < 0.0) s = 0.0;
    const int sec = static_cast<int>(s);
    return QString("%1:%2").arg(sec / 60).arg(sec % 60, 2, 10, QChar('0'));
}
} // namespace

CompactPlayerWindow::CompactPlayerWindow(ArtCache* artCache, QWidget* parent)
    : QWidget(parent, Qt::Window | Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint),
      m_artCache(artCache) {
    setWindowTitle("Honeycomb Compact Player");
    setFixedHeight(62);
    resize(740, 62);
    setMinimumWidth(520);
    setObjectName("compactPlayer");
    setStyleSheet(
        "#compactPlayer { background: #141720; border: 1px solid #353a4f; border-radius: 8px; }"
        "QPushButton { background: #222636; color: #e8ebf4; border: 1px solid #32374c; border-radius: 4px; padding: 4px 8px; }"
        "QPushButton:hover { background: #2d3247; border-color: #f5a623; }"
        "QLabel { background: transparent; border: none; }");

    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(10, 6, 10, 6);
    row->setSpacing(10);

    m_artLabel = new QLabel(this);
    m_artLabel->setFixedSize(46, 46);
    m_artLabel->setAlignment(Qt::AlignCenter);
    m_artLabel->setStyleSheet("background: #1d202d; border-radius: 4px; color: #666;");
    m_artLabel->setText("♪");
    row->addWidget(m_artLabel);

    auto* textCol = new QVBoxLayout();
    textCol->setContentsMargins(0, 0, 0, 0);
    textCol->setSpacing(1);
    m_titleLabel = new QLabel("Not Playing", this);
    m_titleLabel->setStyleSheet("color: #f2f4fa; font-size: 13px; font-weight: 700;");
    m_titleLabel->setMinimumWidth(140);
    m_subLabel = new QLabel("Honeycomb Compact Player", this);
    m_subLabel->setStyleSheet("color: #9399ad; font-size: 11px;");
    m_subLabel->setMinimumWidth(140);
    textCol->addWidget(m_titleLabel);
    textCol->addWidget(m_subLabel);
    row->addLayout(textCol, 2);

    auto* prevBtn = new QPushButton("⏮", this);
    prevBtn->setFixedSize(30, 30);
    m_playBtn = new QPushButton("▶", this);
    m_playBtn->setFixedSize(34, 30);
    auto* nextBtn = new QPushButton("⏭", this);
    nextBtn->setFixedSize(30, 30);
    row->addWidget(prevBtn);
    row->addWidget(m_playBtn);
    row->addWidget(nextBtn);

    m_seekSlider = new QSlider(Qt::Horizontal, this);
    m_seekSlider->setRange(0, 1000);
    m_seekSlider->setMinimumWidth(120);
    row->addWidget(m_seekSlider, 2);

    m_timeLabel = new QLabel("0:00 / 0:00", this);
    m_timeLabel->setStyleSheet("color: #9399ad; font-size: 11px;");
    m_timeLabel->setFixedWidth(74);
    m_timeLabel->setAlignment(Qt::AlignCenter);
    row->addWidget(m_timeLabel);

    auto* volIcon = new QLabel("🔊", this);
    m_volSlider = new QSlider(Qt::Horizontal, this);
    m_volSlider->setRange(0, 100);
    m_volSlider->setValue(80);
    m_volSlider->setFixedWidth(72);
    row->addWidget(volIcon);
    row->addWidget(m_volSlider);

    auto* restoreBtn = new QPushButton("↗", this);
    restoreBtn->setFixedSize(30, 30);
    restoreBtn->setToolTip("Restore Full Honeycomb Window");
    row->addWidget(restoreBtn);

    connect(prevBtn, &QPushButton::clicked, this, &CompactPlayerWindow::prevClicked);
    connect(m_playBtn, &QPushButton::clicked, this, &CompactPlayerWindow::playPauseClicked);
    connect(nextBtn, &QPushButton::clicked, this, &CompactPlayerWindow::nextClicked);
    connect(restoreBtn, &QPushButton::clicked, this, &CompactPlayerWindow::restoreMainRequested);

    connect(m_seekSlider, &QSlider::sliderPressed, this, [this]() { m_userSeeking = true; });
    connect(m_seekSlider, &QSlider::sliderReleased, this, [this]() {
        m_userSeeking = false;
        if (m_durationSec > 0.0) {
            emit seekRequested((m_seekSlider->value() / 1000.0) * m_durationSec);
        }
    });
    connect(m_volSlider, &QSlider::valueChanged, this, &CompactPlayerWindow::volumeChanged);
}

void CompactPlayerWindow::setTrack(const Track& track) {
    m_titleLabel->setText(track.title.isEmpty() ? "Unknown Title" : track.title);
    const QString sub = track.album.isEmpty()
                            ? track.artist
                            : QString("%1 — %2").arg(track.artist, track.album);
    m_subLabel->setText(sub);
    if (m_artCache && !track.artHash.isEmpty()) {
        QPixmap px = m_artCache->getFullArtwork(track.artHash, 46);
        if (!px.isNull()) {
            m_artLabel->setPixmap(px.scaled(46, 46, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
            return;
        }
    }
    m_artLabel->setPixmap(QPixmap());
    m_artLabel->setText("♪");
}

void CompactPlayerWindow::setPlaying(bool playing) {
    m_playBtn->setText(playing ? "⏸" : "▶");
}

void CompactPlayerWindow::setPosition(double posSec, double durSec) {
    m_durationSec = durSec;
    m_timeLabel->setText(QString("%1 / %2").arg(fmtSec(posSec), fmtSec(durSec)));
    if (!m_userSeeking && durSec > 0.0) {
        m_seekSlider->blockSignals(true);
        m_seekSlider->setValue(qBound(0, static_cast<int>((posSec / durSec) * 1000.0), 1000));
        m_seekSlider->blockSignals(false);
    }
}

void CompactPlayerWindow::setVolume(int vol) {
    m_volSlider->blockSignals(true);
    m_volSlider->setValue(qBound(0, vol, 100));
    m_volSlider->blockSignals(false);
}

void CompactPlayerWindow::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
    }
    QWidget::mousePressEvent(event);
}

void CompactPlayerWindow::mouseMoveEvent(QMouseEvent* event) {
    if (event->buttons() & Qt::LeftButton) {
        move(event->globalPosition().toPoint() - m_dragOffset);
    }
    QWidget::mouseMoveEvent(event);
}

void CompactPlayerWindow::mouseDoubleClickEvent(QMouseEvent* event) {
    emit restoreMainRequested();
    QWidget::mouseDoubleClickEvent(event);
}

} // namespace honeycomb
