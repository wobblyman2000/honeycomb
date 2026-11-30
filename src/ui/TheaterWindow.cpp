#include "TheaterWindow.h"
#include "AlbumGridView.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace honeycomb {

namespace {

QString formatSec(double secs) {
    if (secs < 0) secs = 0;
    const int s = static_cast<int>(secs);
    return QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
}

QString sanitizeArtistFileName(const QString& artist) {
    QString primary = artist.split(';', Qt::SkipEmptyParts).value(0).trimmed().toLower();
    primary.replace(QRegularExpression("[^a-z0-9]+"), "_");
    primary.remove(QRegularExpression("^_+|_+$"));
    return primary.isEmpty() ? QStringLiteral("unknown") : primary;
}

QPixmap makeBlurredBackdrop(const QPixmap& src) {
    if (src.isNull()) return {};
    const QImage small = src.toImage().scaled(48, 48, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    return QPixmap::fromImage(small.scaled(640, 640, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
}

QPixmap styleTheaterCover(const QPixmap& src, int size) {
    QPixmap out(size, size);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    if (AlbumGridView::squareCovers()) {
        p.drawPixmap(0, 0, size, size, src);
        p.setPen(QPen(QColor(255, 255, 255, 36), 1));
        p.drawRect(0, 0, size - 1, size - 1);
    } else {
        QPainterPath path;
        path.addRoundedRect(0, 0, size, size, 16, 16);
        p.setClipPath(path);
        p.drawPixmap(0, 0, size, size, src);
    }
    p.end();
    return out;
}

} // namespace

QString TheaterWindow::artistLogosDir() {
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString dir = base + "/artist_logos";
    QDir().mkpath(dir);
    return dir;
}

QPixmap TheaterWindow::findArtistLogo(const QString& artistName, const QString& sampleTrackPath) {
    const QStringList exts = {"png", "webp", "jpg", "jpeg"};
    // 1. Check dedicated Honeycomb artist_logos cache
    if (!artistName.trimmed().isEmpty()) {
        const QString safe = sanitizeArtistFileName(artistName);
        const QString dir = artistLogosDir();
        for (const QString& ext : exts) {
            const QString p = dir + "/" + safe + "." + ext;
            if (QFileInfo::exists(p)) {
                QPixmap pm(p);
                if (!pm.isNull()) return pm;
            }
        }
    }
    // 2. Check album folder and parent artist folder for logo.* / artist_logo.*
    if (!sampleTrackPath.isEmpty() && !sampleTrackPath.startsWith("cue://")) {
        QDir albumDir = QFileInfo(sampleTrackPath).absoluteDir();
        QList<QDir> dirs = {albumDir};
        QDir parentDir = albumDir;
        if (parentDir.cdUp()) dirs.append(parentDir);

        const QStringList names = {"logo", "artist_logo", "band_logo", "clearlogo"};
        for (const QDir& d : dirs) {
            for (const QString& base : names) {
                for (const QString& ext : exts) {
                    const QString p = d.filePath(base + "." + ext);
                    if (QFileInfo::exists(p)) {
                        QPixmap pm(p);
                        if (!pm.isNull()) return pm;
                    }
                }
            }
        }
    }
    return {};
}

bool TheaterWindow::saveArtistLogo(const QString& artistName, const QString& srcImagePath) {
    if (artistName.trimmed().isEmpty() || srcImagePath.isEmpty()) return false;
    QImage img(srcImagePath);
    if (img.isNull()) return false;
    const QString safe = sanitizeArtistFileName(artistName);
    const QString dir = artistLogosDir();
    for (const char* ext : {"png", "webp", "jpg", "jpeg"}) {
        QFile::remove(dir + "/" + safe + "." + ext);
    }
    return img.save(dir + "/" + safe + ".png", "PNG");
}

TheaterWindow::TheaterWindow(ArtCache* artCache, QWidget* parent)
    : QWidget(parent, Qt::Window), m_artCache(artCache) {
    setWindowTitle("Honeycomb — Theater Mode");
    resize(1280, 760);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(42, 28, 42, 28);
    root->setSpacing(16);

    // Top bar
    auto* topBar = new QHBoxLayout();
    auto* badge = new QLabel("THEATER MODE", this);
    badge->setStyleSheet("font-size: 11px; font-weight: 800; letter-spacing: 2px; color: #f5a623;");
    m_slideshowBtn = new QPushButton("", this);
    m_slideshowBtn->setVisible(false);
    m_slideshowBtn->setToolTip("Click to advance to the next slideshow picture");
    m_slideshowBtn->setStyleSheet("background: rgba(24,25,32,0.72); border: 1px solid #3c3f52; color: #d6dae6; padding: 5px 12px; font-size: 11px;");
    connect(m_slideshowBtn, &QPushButton::clicked, this, &TheaterWindow::advanceSlideshow);

    auto* exitBtn = new QPushButton("Exit Theater (Esc)", this);
    exitBtn->setStyleSheet("background: rgba(24,25,32,0.75); border: 1px solid #3c3f52; padding: 6px 14px;");
    topBar->addWidget(badge);
    topBar->addStretch();
    topBar->addWidget(m_slideshowBtn);
    topBar->addWidget(exitBtn);
    root->addLayout(topBar);

    // Center content: Left (Art + Track Info) | Right (Lyrics)
    auto* center = new QHBoxLayout();
    center->setSpacing(48);

    auto* leftCol = new QVBoxLayout();
    leftCol->addStretch();

    m_logoLabel = new QLabel(this);
    m_logoLabel->setVisible(false);
    m_logoLabel->setMaximumSize(380, 72);
    m_logoLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_artLabel = new QLabel(this);
    m_artLabel->setFixedSize(400, 400);
    m_artLabel->setAlignment(Qt::AlignCenter);
    m_artLabel->setPixmap(styleTheaterCover(m_artCache->getFullArtwork("", 400), 400));

    m_titleLabel = new QLabel("Not Playing", this);
    m_titleLabel->setStyleSheet("font-size: 26px; font-weight: 800; color: #ffffff;");
    m_titleLabel->setWordWrap(true);
    m_titleLabel->setMaximumWidth(420);

    m_artistLabel = new QLabel("", this);
    m_artistLabel->setStyleSheet("font-size: 18px; color: #d6dae6;");
    m_artistLabel->setWordWrap(true);

    m_albumLabel = new QLabel("", this);
    m_albumLabel->setStyleSheet("font-size: 14px; color: #9aa0b0;");

    m_formatLabel = new QLabel("", this);
    m_formatLabel->setStyleSheet("font-size: 12px; font-weight: 700; color: #f5a623;");

    leftCol->addWidget(m_logoLabel, 0, Qt::AlignLeft);
    leftCol->addWidget(m_artLabel, 0, Qt::AlignLeft);
    leftCol->addSpacing(18);
    leftCol->addWidget(m_titleLabel);
    leftCol->addWidget(m_artistLabel);
    leftCol->addWidget(m_albumLabel);
    leftCol->addWidget(m_formatLabel);
    leftCol->addStretch();
    center->addLayout(leftCol, 0);

    m_lyricsList = new QListWidget(this);
    m_lyricsList->setStyleSheet(
        "QListWidget { background: rgba(16, 17, 22, 0.45); border: 1px solid rgba(255,255,255,0.08); "
        "border-radius: 12px; padding: 18px; font-size: 17px; } "
        "QListWidget::item { padding: 6px 8px; }");
    m_lyricsList->setWordWrap(true);
    m_lyricsList->setSelectionMode(QAbstractItemView::NoSelection);
    m_lyricsList->setFocusPolicy(Qt::NoFocus);
    center->addWidget(m_lyricsList, 1);

    root->addLayout(center, 1);

    // Real-time FFT Spectrum Analyzer strip
    m_spectrum = new SpectrumWidget(this);
    m_spectrum->setFixedHeight(52);
    root->addWidget(m_spectrum);

    // Bottom transport bar
    auto* bottom = new QHBoxLayout();
    bottom->setSpacing(12);
    auto* prevBtn = new QPushButton("⏮", this);
    m_playPauseBtn = new QPushButton("▶", this);
    m_playPauseBtn->setFlat(true);
    m_playPauseBtn->setFixedSize(44, 40);
    m_playPauseBtn->setStyleSheet("QPushButton { background: transparent; border: none; color: #f5a623; font-size: 24px; font-weight: bold; } QPushButton:hover { color: #ffd27d; }");
    auto* nextBtn = new QPushButton("⏭", this);

    m_seekSlider = new QSlider(Qt::Horizontal, this);
    m_seekSlider->setRange(0, 1000);
    m_timeLabel = new QLabel("0:00 / 0:00", this);
    m_timeLabel->setMinimumWidth(95);

    bottom->addWidget(prevBtn);
    bottom->addWidget(m_playPauseBtn);
    bottom->addWidget(nextBtn);
    bottom->addWidget(m_seekSlider, 1);
    bottom->addWidget(m_timeLabel);
    root->addLayout(bottom);

    m_slideshowTimer = new QTimer(this);
    m_slideshowTimer->setInterval(10000); // Rotate every 10 seconds
    connect(m_slideshowTimer, &QTimer::timeout, this, &TheaterWindow::advanceSlideshow);

    connect(exitBtn, &QPushButton::clicked, this, &TheaterWindow::exitRequested);
    connect(m_playPauseBtn, &QPushButton::clicked, this, &TheaterWindow::playPauseRequested);
    connect(prevBtn, &QPushButton::clicked, this, &TheaterWindow::prevRequested);
    connect(nextBtn, &QPushButton::clicked, this, &TheaterWindow::nextRequested);
    connect(m_seekSlider, &QSlider::sliderPressed, this, [this]() { m_userSeeking = true; });
    connect(m_seekSlider, &QSlider::sliderReleased, this, [this]() {
        m_userSeeking = false;
        if (m_durationSec > 0.0) {
            emit seekRequested((m_seekSlider->value() / 1000.0) * m_durationSec);
        }
    });
}

void TheaterWindow::loadSlideshowForTrack(const Track& track) {
    m_slideshowPaths.clear();
    m_slideshowIdx = 0;
    m_slideshowBg = QPixmap();
    if (m_slideshowTimer) m_slideshowTimer->stop();
    if (m_slideshowBtn) m_slideshowBtn->setVisible(false);

    if (track.path.isEmpty() || track.path.startsWith("cue://")) return;

    const QDir albumDir = QFileInfo(track.path).absoluteDir();
    const QStringList subNames = {"Pictures", "pictures", "Images", "images", "Photos", "photos",
                                  "Artwork", "artwork", "Backdrops", "backdrops", "Fanart", "fanart"};
    const QStringList imgFilters = {"*.jpg", "*.jpeg", "*.png", "*.webp"};
    QSet<QString> seen;

    auto collectDir = [&](const QDir& d) {
        if (!d.exists()) return;
        for (const QFileInfo& fi : d.entryInfoList(imgFilters, QDir::Files, QDir::Name)) {
            const QString bn = fi.baseName().toLower();
            if (bn == "logo" || bn == "artist_logo" || bn == "band_logo" || bn == "clearlogo") continue;
            const QString canon = fi.absoluteFilePath();
            if (!seen.contains(canon)) {
                seen.insert(canon);
                m_slideshowPaths.append(canon);
            }
        }
    };

    for (const QString& sub : subNames) {
        collectDir(QDir(albumDir.filePath(sub)));
    }
    QDir parentDir = albumDir;
    if (parentDir.cdUp()) {
        for (const QString& sub : subNames) {
            collectDir(QDir(parentDir.filePath(sub)));
        }
    }

    if (!m_slideshowPaths.isEmpty()) {
        QPixmap first(m_slideshowPaths.first());
        if (!first.isNull()) m_slideshowBg = first;
        if (m_slideshowBtn) {
            m_slideshowBtn->setText(QString("🖼 Slideshow (1/%1)").arg(m_slideshowPaths.size()));
            m_slideshowBtn->setVisible(true);
        }
        if (m_slideshowPaths.size() > 1 && m_slideshowTimer) {
            m_slideshowTimer->start();
        }
    }
}

void TheaterWindow::advanceSlideshow() {
    if (m_slideshowPaths.isEmpty()) return;
    m_slideshowIdx = (m_slideshowIdx + 1) % m_slideshowPaths.size();
    QPixmap next(m_slideshowPaths[m_slideshowIdx]);
    if (!next.isNull()) {
        m_slideshowBg = next;
    }
    if (m_slideshowBtn) {
        m_slideshowBtn->setText(QString("🖼 Slideshow (%1/%2)").arg(m_slideshowIdx + 1).arg(m_slideshowPaths.size()));
    }
    update();
}

void TheaterWindow::setTrack(const Track& track, const LyricsData& lyrics) {
    const QPixmap full = m_artCache->getFullArtwork(track.artHash, 400);
    m_artLabel->setPixmap(styleTheaterCover(full, 400));
    m_blurredBg = track.artHash.isEmpty() ? QPixmap() : makeBlurredBackdrop(full);
    if (m_spectrum) m_spectrum->setTrack(track.path);

    // Load band/artist logo if available
    const QString logoArtist = !track.albumArtist.trimmed().isEmpty() &&
                                       track.albumArtist.compare("Various Artists", Qt::CaseInsensitive) != 0
                                   ? track.albumArtist
                                   : track.artist;
    const QPixmap logo = findArtistLogo(logoArtist, track.path);
    if (!logo.isNull()) {
        m_logoLabel->setPixmap(logo.scaled(360, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        m_logoLabel->setVisible(true);
    } else {
        m_logoLabel->clear();
        m_logoLabel->setVisible(false);
    }

    loadSlideshowForTrack(track);

    m_titleLabel->setText(track.title);
    m_artistLabel->setText(track.artist);
    m_albumLabel->setText(track.year > 0 ? QString("%1 (%2)").arg(track.album).arg(track.year) : track.album);
    m_formatLabel->setText(QString("%1  •  %2 kbps").arg(track.format).arg(track.bitrate));

    m_lyrics = lyrics;
    m_activeLyricRow = -1;
    m_lyricsList->clear();

    if (m_lyrics.lines.isEmpty()) {
        auto* item = new QListWidgetItem("No lyrics found for this track.\n\nTip: Place a .lrc file next to the audio file or embed a LYRICS tag.");
        item->setForeground(QColor("#8c92a4"));
        item->setTextAlignment(Qt::AlignCenter);
        m_lyricsList->addItem(item);
    } else {
        for (const auto& l : m_lyrics.lines) {
            auto* item = new QListWidgetItem(l.text.isEmpty() ? " " : l.text);
            item->setForeground(m_lyrics.isSynced ? QColor("#8c92a4") : QColor("#e8eaf0"));
            item->setTextAlignment(Qt::AlignCenter);
            m_lyricsList->addItem(item);
        }
    }
    update();
}

void TheaterWindow::setFanartBackdrop(const QPixmap& fanart) {
    if (fanart.isNull()) return;
    m_blurredBg = makeBlurredBackdrop(fanart);
    update();
}

void TheaterWindow::setPlaybackState(AudioEngine::State state) {
    m_playPauseBtn->setText(state == AudioEngine::State::Playing ? "⏸" : "▶");
    if (m_spectrum) m_spectrum->setPlaying(state == AudioEngine::State::Playing);
}

void TheaterWindow::setPositionSeconds(double posSec, double durSec) {
    m_durationSec = durSec;
    if (!m_userSeeking && durSec > 0.0) {
        m_seekSlider->blockSignals(true);
        m_seekSlider->setValue(static_cast<int>((posSec / durSec) * 1000.0));
        m_seekSlider->blockSignals(false);
    }
    m_timeLabel->setText(QString("%1 / %2").arg(formatSec(posSec), formatSec(durSec)));
    if (m_spectrum) m_spectrum->setPositionSeconds(posSec);
    updateActiveLyric(static_cast<int64_t>(posSec * 1000.0));
}

void TheaterWindow::updateActiveLyric(int64_t posMs) {
    if (!m_lyrics.isSynced || m_lyrics.lines.isEmpty()) return;

    int active = -1;
    for (int i = 0; i < m_lyrics.lines.size(); ++i) {
        if (m_lyrics.lines[i].timeMs <= posMs) active = i;
        else break;
    }
    if (active == m_activeLyricRow) return;

    if (m_activeLyricRow >= 0 && m_activeLyricRow < m_lyricsList->count()) {
        auto* prev = m_lyricsList->item(m_activeLyricRow);
        prev->setForeground(QColor("#8c92a4"));
        QFont f = prev->font();
        f.setBold(false);
        prev->setFont(f);
    }
    m_activeLyricRow = active;
    if (m_activeLyricRow >= 0 && m_activeLyricRow < m_lyricsList->count()) {
        auto* cur = m_lyricsList->item(m_activeLyricRow);
        cur->setForeground(QColor("#f5a623"));
        QFont f = cur->font();
        f.setBold(true);
        cur->setFont(f);
        m_lyricsList->scrollToItem(cur, QAbstractItemView::PositionAtCenter);
    }
}

void TheaterWindow::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), QColor("#101116"));
    if (!m_slideshowBg.isNull()) {
        // Aspect-fill crisp slideshow photo with atmospheric dark scrim
        const QPixmap scaled = m_slideshowBg.scaled(size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        const int x = (width() - scaled.width()) / 2;
        const int y = (height() - scaled.height()) / 2;
        p.drawPixmap(x, y, scaled);
        p.fillRect(rect(), QColor(10, 11, 16, 150));
    } else if (!m_blurredBg.isNull()) {
        p.drawPixmap(rect(), m_blurredBg);
        p.fillRect(rect(), QColor(12, 13, 18, 188));
    }
}

void TheaterWindow::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        emit exitRequested();
        return;
    }
    if (event->key() == Qt::Key_Space) {
        emit playPauseRequested();
        return;
    }
    QWidget::keyPressEvent(event);
}

} // namespace honeycomb
