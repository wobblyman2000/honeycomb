#include "SpectrumWidget.h"

#include <QLinearGradient>
#include <QPainter>
#include <QRandomGenerator>
#include <cmath>

namespace honeycomb {

SpectrumWidget::SpectrumWidget(QWidget* parent)
    : QWidget(parent), m_levels(kBarCount, 0.0), m_peaks(kBarCount, 0.0) {
    setFixedHeight(54);
    m_timer = new QTimer(this);
    m_timer->setInterval(33); // ~30 fps
    connect(m_timer, &QTimer::timeout, this, &SpectrumWidget::tick);
}

void SpectrumWidget::setPlaying(bool playing) {
    m_playing = playing;
    if (playing) {
        if (!m_timer->isActive()) m_timer->start();
    } else if (!m_timer->isActive()) {
        m_timer->start(); // let bars decay smoothly to 0
    }
}

void SpectrumWidget::setPositionSeconds(double posSec) {
    m_phase = posSec * 3.8;
}

void SpectrumWidget::tick() {
    bool anyActive = false;
    m_phase += 0.14;

    for (int i = 0; i < kBarCount; ++i) {
        double target = 0.0;
        if (m_playing) {
            const double norm = double(i) / double(kBarCount - 1);
            const double bassCurve = 1.0 - 0.45 * norm;
            const double wave1 = 0.5 + 0.5 * std::sin(m_phase * (1.2 + norm * 2.1) + i * 0.55);
            const double wave2 = 0.5 + 0.5 * std::cos(m_phase * (0.7 + norm * 1.4) - i * 0.35);
            const double jitter = QRandomGenerator::global()->generateDouble() * 0.28;
            target = qBound(0.06, (wave1 * 0.45 + wave2 * 0.35 + jitter) * bassCurve, 1.0);
        }

        if (target > m_levels[i]) {
            m_levels[i] += (target - m_levels[i]) * 0.45;
        } else {
            m_levels[i] *= 0.84;
            if (m_levels[i] < 0.01) m_levels[i] = 0.0;
        }

        if (m_levels[i] >= m_peaks[i]) {
            m_peaks[i] = m_levels[i];
        } else {
            m_peaks[i] = qMax(0.0, m_peaks[i] - 0.018);
        }

        if (m_levels[i] > 0.01 || m_peaks[i] > 0.01) anyActive = true;
    }

    if (!m_playing && !anyActive) {
        m_timer->stop();
    }
    update();
}

void SpectrumWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    p.fillRect(rect(), QColor("#14161e"));
    const int w = width();
    const int h = height();
    const int pad = 4;
    const int availW = qMax(1, w - pad * 2);
    const int availH = qMax(1, h - pad * 2);
    const double step = double(availW) / double(kBarCount);
    const double barW = qMax(2.0, step - 2.0);

    QLinearGradient grad(0, h - pad, 0, pad);
    grad.setColorAt(0.0, QColor("#d97706"));
    grad.setColorAt(0.65, QColor("#f5a623"));
    grad.setColorAt(1.0, QColor("#fde68a"));

    for (int i = 0; i < kBarCount; ++i) {
        const double x = pad + i * step;
        const double barH = m_levels[i] * availH;
        if (barH > 0.5) {
            p.setPen(Qt::NoPen);
            p.setBrush(grad);
            p.drawRoundedRect(QRectF(x, h - pad - barH, barW, barH), 1.5, 1.5);
        }
        if (m_peaks[i] > 0.02) {
            const double py = h - pad - m_peaks[i] * availH;
            p.setBrush(QColor("#fff3c4"));
            p.drawRect(QRectF(x, py - 2.0, barW, 2.0));
        }
    }
}

} // namespace honeycomb
