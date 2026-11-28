#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QProcess>
#include <QString>
#include <QTimer>
#include <QVector>
#include <QWidget>

namespace honeycomb {

class SpectrumWidget : public QWidget {
    Q_OBJECT
public:
    explicit SpectrumWidget(QWidget* parent = nullptr);
    ~SpectrumWidget() override;

    void setTrack(const QString& filePath);
    void setPlaying(bool playing);
    void setPositionSeconds(double posSec);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void startDecode(const QString& filePath);
    void stopDecode();
    void tick();
    void computeRealSpectrum(double posSec, QVector<double>& outBands) const;

    static constexpr int kBarCount = 32;
    static constexpr int kSampleRate = 32000;
    static constexpr int kFftSize = 1024;

    QTimer* m_timer = nullptr;
    QProcess* m_proc = nullptr;
    QString m_trackPath;
    QByteArray m_pcmBytes; // mono s16le at kSampleRate Hz

    bool m_playing = false;
    double m_lastPosSec = 0.0;
    QElapsedTimer m_posTimer;
    bool m_hasPosTimer = false;

    QVector<double> m_hannWindow;
    QVector<int> m_bandStartBin;
    QVector<int> m_bandEndBin;
    QVector<double> m_levels;
    QVector<double> m_peaks;
};

} // namespace honeycomb
