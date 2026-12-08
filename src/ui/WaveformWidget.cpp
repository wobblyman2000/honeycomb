#include "ui/WaveformWidget.h"

#include <QContextMenuEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygon>
#include <QToolTip>
#include <QtMath>
#include <algorithm>

namespace honeycomb {

namespace {
constexpr int kBarCount = 120;

QString fmtTime(double sec) {
    const int s = qMax(0, static_cast<int>(sec));
    const int hrs = s / 3600;
    const int mins = (s % 3600) / 60;
    const int rem = s % 60;
    if (hrs > 0) {
        return QString("%1:%2:%3").arg(hrs).arg(mins, 2, 10, QChar('0')).arg(rem, 2, 10, QChar('0'));
    }
    return QString("%1:%2").arg(mins).arg(rem, 2, 10, QChar('0'));
}
}

WaveformWidget::WaveformWidget(QWidget* parent) : QWidget(parent) {
    setFixedHeight(44);
    setCursor(Qt::PointingHandCursor);
    setMouseTracking(true);
    setToolTip("Click or drag to seek · Right-click for Bookmarks & A–B Loop");
}

WaveformWidget::~WaveformWidget() {
    if (m_proc && m_proc->state() != QProcess::NotRunning) {
        m_proc->kill();
        m_proc->waitForFinished(300);
    }
}

void WaveformWidget::setTrack(const QString& filePath, double durationSec) {
    m_trackPath = filePath;
    m_durationSec = qMax(0.0, durationSec);
    m_positionSec = 0.0;

    if (filePath.isEmpty()) {
        m_peaks.clear();
        m_bookmarks.clear();
        update();
        return;
    }

    auto it = m_cache.constFind(filePath);
    if (it != m_cache.constEnd()) {
        m_peaks = it.value();
        update();
        return;
    }

    m_peaks.clear();
    update();
    startExtraction(filePath);
}

void WaveformWidget::setPositionSeconds(double seconds) {
    if (m_dragging) return;
    m_positionSec = qMax(0.0, seconds);
    update();
}

void WaveformWidget::setDurationSeconds(double durationSec) {
    m_durationSec = qMax(0.0, durationSec);
    update();
}

void WaveformWidget::setBookmarks(const QVector<WaveformBookmark>& bookmarks) {
    m_bookmarks = bookmarks;
    update();
}

void WaveformWidget::startExtraction(const QString& filePath) {
    if (m_proc) {
        m_proc->disconnect();
        if (m_proc->state() != QProcess::NotRunning) {
            m_proc->kill();
            m_proc->waitForFinished(200);
        }
        m_proc->deleteLater();
        m_proc = nullptr;
    }

    m_pcmBuffer.clear();
    m_extractingPath = filePath;

    m_proc = new QProcess(this);
    connect(m_proc, &QProcess::readyReadStandardOutput, this, [this]() {
        if (m_proc) m_pcmBuffer.append(m_proc->readAllStandardOutput());
    });
    connect(m_proc, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus status) {
        if (m_proc) {
            m_pcmBuffer.append(m_proc->readAllStandardOutput());
            m_proc->deleteLater();
            m_proc = nullptr;
        }
        if (status != QProcess::NormalExit || exitCode != 0 || m_pcmBuffer.size() < 2) {
            m_pcmBuffer.clear();
            return;
        }

        const int totalSamples = m_pcmBuffer.size() / 2;
        const auto* samples = reinterpret_cast<const qint16*>(m_pcmBuffer.constData());
        QVector<float> peaks(kBarCount, 0.08f);
        const int chunkSize = qMax(1, totalSamples / kBarCount);

        float globalMax = 1.0f;
        for (int b = 0; b < kBarCount; ++b) {
            const int start = b * chunkSize;
            const int end = (b == kBarCount - 1) ? totalSamples : qMin(totalSamples, start + chunkSize);
            int maxAbs = 0;
            for (int i = start; i < end; ++i) {
                const int v = qAbs(static_cast<int>(samples[i]));
                if (v > maxAbs) maxAbs = v;
            }
            peaks[b] = static_cast<float>(maxAbs);
            if (peaks[b] > globalMax) globalMax = peaks[b];
        }

        for (int b = 0; b < kBarCount; ++b) {
            peaks[b] = qBound(0.08f, peaks[b] / globalMax, 1.0f);
        }

        m_cache.insert(m_extractingPath, peaks);
        if (m_trackPath == m_extractingPath) {
            m_peaks = peaks;
            update();
        }
        m_pcmBuffer.clear();
    });
    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        m_pcmBuffer.clear();
        if (m_proc) {
            m_proc->deleteLater();
            m_proc = nullptr;
        }
    });

    m_proc->start("ffmpeg", {
        "-v", "error",
        "-i", filePath,
        "-vn",
        "-ac", "1",
        "-ar", "1000",
        "-f", "s16le",
        "-"
    });
}

void WaveformWidget::setLoopRange(double aSec, double bSec) {
    m_loopASec = aSec;
    m_loopBSec = bSec;
    update();
}

void WaveformWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, false);

    const QRect r = rect();
    p.fillRect(r, QColor("#161820"));
    p.setPen(QColor("#282c3a"));
    p.drawRect(r.adjusted(0, 0, -1, -1));

    if (m_durationSec > 0.0 && m_loopASec >= 0.0) {
        const int xA = static_cast<int>(qBound(0.0, m_loopASec / m_durationSec, 1.0) * r.width());
        if (m_loopBSec > m_loopASec) {
            const int xB = static_cast<int>(qBound(0.0, m_loopBSec / m_durationSec, 1.0) * r.width());
            p.fillRect(QRect(xA, 1, qMax(2, xB - xA), r.height() - 2), QColor(245, 166, 35, 55));
            p.setPen(QColor("#fde68a"));
            p.drawLine(xB, 1, xB, r.height() - 2);
        }
        p.setPen(QColor("#f5a623"));
        p.drawLine(xA, 1, xA, r.height() - 2);
    }

    const double frac = (m_durationSec > 0.0) ? qBound(0.0, m_positionSec / m_durationSec, 1.0) : 0.0;
    const int playX = static_cast<int>(frac * r.width());

    if (m_peaks.isEmpty()) {
        const int cy = r.center().y();
        p.setPen(QColor("#383d4d"));
        p.drawLine(4, cy, r.width() - 5, cy);
        if (frac > 0.0) {
            p.setPen(QColor("#f5a623"));
            p.drawLine(4, cy, qMax(4, playX), cy);
        }
    } else {
        const int marginX = 4;
        const int availW = qMax(1, r.width() - 2 * marginX);
        const float step = static_cast<float>(availW) / m_peaks.size();
        const int barW = qMax(1, static_cast<int>(step * 0.68f));
        const int midY = r.center().y();
        const int maxHalfH = qMax(2, (r.height() - 10) / 2);

        for (int i = 0; i < m_peaks.size(); ++i) {
            const int x = marginX + static_cast<int>(i * step);
            const int halfH = qMax(2, static_cast<int>(m_peaks[i] * maxHalfH));
            const bool played = (x + barW / 2) <= playX;
            p.fillRect(x, midY - halfH, barW, halfH * 2,
                       played ? QColor("#f5a623") : QColor("#4d5366"));
        }
    }

    // Draw track bookmark pins
    if (m_durationSec > 0.0 && !m_bookmarks.isEmpty()) {
        p.setRenderHint(QPainter::Antialiasing, true);
        for (const auto& bm : m_bookmarks) {
            const int bx = qBound(2, static_cast<int>(qBound(0.0, bm.positionSec / m_durationSec, 1.0) * r.width()), r.width() - 3);
            p.setPen(QPen(QColor("#38bdf8"), 1));
            p.drawLine(bx, 6, bx, r.height() - 2);
            QPolygon flag;
            flag << QPoint(bx - 4, 1) << QPoint(bx + 4, 1) << QPoint(bx, 7);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#38bdf8"));
            p.drawPolygon(flag);
        }
        p.setRenderHint(QPainter::Antialiasing, false);
    }

    if (m_durationSec > 0.0) {
        p.setPen(QColor("#ffd27d"));
        p.drawLine(playX, 2, playX, r.height() - 3);
    }
}

double WaveformWidget::secondsAtX(int x) const {
    if (m_durationSec <= 0.0 || width() <= 0) return 0.0;
    const double frac = qBound(0.0, static_cast<double>(x) / width(), 1.0);
    return frac * m_durationSec;
}

int WaveformWidget::bookmarkIndexNearX(int x, int tolerancePx) const {
    if (m_durationSec <= 0.0 || width() <= 0 || m_bookmarks.isEmpty()) return -1;
    int bestIdx = -1;
    int bestDist = tolerancePx + 1;
    for (int i = 0; i < m_bookmarks.size(); ++i) {
        const int bx = static_cast<int>(qBound(0.0, m_bookmarks[i].positionSec / m_durationSec, 1.0) * width());
        const int d = qAbs(bx - x);
        if (d < bestDist) {
            bestDist = d;
            bestIdx = i;
        }
    }
    return bestIdx;
}

void WaveformWidget::emitSeekAtX(int x) {
    if (m_durationSec <= 0.0 || width() <= 0) return;
    m_positionSec = secondsAtX(x);
    update();
    emit seekRequested(m_positionSec);
}

void WaveformWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && m_durationSec > 0.0) {
        const int bmIdx = bookmarkIndexNearX(event->pos().x(), 6);
        if (bmIdx >= 0) {
            m_positionSec = m_bookmarks[bmIdx].positionSec;
            update();
            emit seekRequested(m_positionSec);
            return;
        }
        m_dragging = true;
        emitSeekAtX(event->pos().x());
    }
}

void WaveformWidget::mouseMoveEvent(QMouseEvent* event) {
    if (m_dragging) {
        emitSeekAtX(event->pos().x());
        return;
    }
    if (m_durationSec > 0.0) {
        const int bmIdx = bookmarkIndexNearX(event->pos().x(), 7);
        if (bmIdx >= 0) {
            const auto& bm = m_bookmarks[bmIdx];
            setToolTip(QString("📌 %1 (%2) — Click to jump").arg(bm.label, fmtTime(bm.positionSec)));
        } else {
            const double sec = secondsAtX(event->pos().x());
            setToolTip(QString("%1 — Click to seek · Right-click for Bookmarks & A–B Loop").arg(fmtTime(sec)));
        }
    }
}

void WaveformWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (m_dragging && event->button() == Qt::LeftButton) {
        m_dragging = false;
        emitSeekAtX(event->pos().x());
    }
}

void WaveformWidget::contextMenuEvent(QContextMenuEvent* event) {
    if (m_durationSec <= 0.0) return;
    const double sec = secondsAtX(event->pos().x());
    const int bmIdx = bookmarkIndexNearX(event->pos().x(), 8);

    QMenu menu(this);
    QAction* addBm = menu.addAction(QString("📌 Add Bookmark at %1...").arg(fmtTime(sec)));
    connect(addBm, &QAction::triggered, this, [this, sec]() { emit addBookmarkAtRequested(sec); });

    if (bmIdx >= 0) {
        const auto bm = m_bookmarks[bmIdx];
        QAction* jumpBm = menu.addAction(QString("Jump to \"%1\" (%2)").arg(bm.label, fmtTime(bm.positionSec)));
        connect(jumpBm, &QAction::triggered, this, [this, bm]() { emit seekRequested(bm.positionSec); });
        QAction* delBm = menu.addAction(QString("🗑 Delete Bookmark \"%1\"").arg(bm.label));
        connect(delBm, &QAction::triggered, this, [this, bm]() { emit deleteBookmarkRequested(bm.id); });
    }

    menu.addSeparator();
    QAction* setA = menu.addAction(QString("Set Loop A at %1").arg(fmtTime(sec)));
    connect(setA, &QAction::triggered, this, [this, sec]() { emit setLoopARequested(sec); });
    QAction* setB = menu.addAction(QString("Set Loop B at %1").arg(fmtTime(sec)));
    connect(setB, &QAction::triggered, this, [this, sec]() { emit setLoopBRequested(sec); });
    if (m_loopASec >= 0.0 || m_loopBSec >= 0.0) {
        QAction* clr = menu.addAction("Clear A–B Loop");
        connect(clr, &QAction::triggered, this, [this]() { emit clearLoopRequested(); });
    }

    menu.exec(event->globalPos());
}

} // namespace honeycomb
