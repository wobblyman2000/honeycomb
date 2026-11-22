#pragma once

#include <QTimer>
#include <QVector>
#include <QWidget>

namespace honeycomb {

class SpectrumWidget : public QWidget {
    Q_OBJECT
public:
    explicit SpectrumWidget(QWidget* parent = nullptr);

    void setPlaying(bool playing);
    void setPositionSeconds(double posSec);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void tick();

    static constexpr int kBarCount = 24;
    QTimer* m_timer = nullptr;
    bool m_playing = false;
    double m_phase = 0.0;
    QVector<double> m_levels;
    QVector<double> m_peaks;
};

} // namespace honeycomb
