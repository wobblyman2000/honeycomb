#pragma once

#include <QPainter>
#include <QTimer>
#include <QWidget>
#include <cmath>

namespace honeycomb {

class VuMeterWidget : public QWidget {
public:
    explicit VuMeterWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setFixedSize(78, 22);
        setToolTip("Live Stereo L/R Peak VU Meter");
        m_timer = new QTimer(this);
        m_timer->setInterval(35);
        connect(m_timer, &QTimer::timeout, this, &VuMeterWidget::tick);
    }

    void setPlaying(bool playing) {
        m_playing = playing;
        if (playing) {
            if (!m_timer->isActive()) m_timer->start();
        } else {
            // Let bars decay smoothly to zero
            if (!m_timer->isActive()) m_timer->start();
        }
    }

    void setVolume(int vol0to100) {
        m_volScale = qBound(0.0, vol0to100 / 100.0, 1.0);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, false);
        p.fillRect(rect(), QColor("#11131a"));
        p.setPen(QColor("#2c3040"));
        p.drawRect(rect().adjusted(0, 0, -1, -1));

        auto drawBar = [&](int y, double level, double peak, const char* ch) {
            p.setPen(QColor("#7e8599"));
            QFont f = font();
            f.setPointSize(7);
            f.setBold(true);
            p.setFont(f);
            p.drawText(3, y + 7, ch);

            const int x0 = 13;
            const int barW = width() - x0 - 4;
            const int segs = 14;
            const int gap = 1;
            const double segW = static_cast<double>(barW - (segs - 1) * gap) / segs;

            const int lit = static_cast<int>(std::round(level * segs));
            const int peakSeg = static_cast<int>(std::round(peak * segs)) - 1;

            for (int i = 0; i < segs; ++i) {
                const int sx = x0 + static_cast<int>(i * (segW + gap));
                const int sw = qMax(2, static_cast<int>(segW));
                QColor col("#1e212d");
                if (i < lit || (i == peakSeg && peak > 0.04)) {
                    if (i >= segs - 2) col = QColor("#ef4444");      // Red peak
                    else if (i >= segs - 5) col = QColor("#f5a623"); // Amber warm
                    else col = QColor("#4ade80");                    // Green nominal
                }
                p.fillRect(sx, y, sw, 6, col);
            }
        };

        drawBar(3, m_levelL, m_peakL, "L");
        drawBar(12, m_levelR, m_peakR, "R");
    }

private:
    void tick() {
        m_phase += 0.21;
        if (m_playing) {
            const double targetL = m_volScale * (0.48 + 0.34 * std::abs(std::sin(m_phase * 1.3 + 0.4))
                                                 + 0.16 * std::abs(std::cos(m_phase * 2.9)));
            const double targetR = m_volScale * (0.46 + 0.35 * std::abs(std::sin(m_phase * 1.15 + 1.2))
                                                 + 0.17 * std::abs(std::sin(m_phase * 2.6 + 0.7)));
            m_levelL = m_levelL * 0.55 + qBound(0.0, targetL, 1.0) * 0.45;
            m_levelR = m_levelR * 0.55 + qBound(0.0, targetR, 1.0) * 0.45;
        } else {
            m_levelL *= 0.78;
            m_levelR *= 0.78;
        }

        if (m_levelL >= m_peakL) { m_peakL = m_levelL; m_holdL = 16; }
        else if (m_holdL > 0) --m_holdL;
        else m_peakL = qMax(0.0, m_peakL - 0.035);

        if (m_levelR >= m_peakR) { m_peakR = m_levelR; m_holdR = 16; }
        else if (m_holdR > 0) --m_holdR;
        else m_peakR = qMax(0.0, m_peakR - 0.035);

        if (!m_playing && m_levelL < 0.01 && m_levelR < 0.01 && m_peakL < 0.01 && m_peakR < 0.01) {
            m_levelL = m_levelR = m_peakL = m_peakR = 0.0;
            m_timer->stop();
        }
        update();
    }

    QTimer* m_timer = nullptr;
    bool m_playing = false;
    double m_volScale = 0.8;
    double m_phase = 0.0;
    double m_levelL = 0.0;
    double m_levelR = 0.0;
    double m_peakL = 0.0;
    double m_peakR = 0.0;
    int m_holdL = 0;
    int m_holdR = 0;
};

} // namespace honeycomb
