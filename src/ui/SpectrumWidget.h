#pragma once

#include <QByteArray>
#include <QColor>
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
    enum class Style {
        ClassicBars = 0,
        LedSegmented = 1,
        MirroredBars = 2,
        Oscilloscope = 3
    };

    explicit SpectrumWidget(QWidget* parent = nullptr);
    ~SpectrumWidget() override;

    void setTrack(const QString& filePath);
    void setPlaying(bool playing);
    void setPositionSeconds(double posSec);
    void setAccentColor(const QColor& color);
    void setVisualizerStyle(Style style);
    Style visualizerStyle() const { return m_style; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    void startDecode(const QString& filePath);
    void stopDecode();
    void tick();
    void computeRealSpectrum(double posSec, QVector<double>& outBands, QVector<double>& outWave) const;

    static constexpr int kBarCount = 32;
    static constexpr int kSampleRate = 32000;
    static constexpr int kFftSize = 1024;
    static constexpr int kWavePoints = 128;

    QTimer* m_timer = nullptr;
    QProcess* m_proc = nullptr;
    QString m_trackPath;
    QByteArray m_pcmBytes; // mono s16le at kSampleRate Hz

    bool m_playing = false;
    double m_lastPosSec = 0.0;
    QElapsedTimer m_posTimer;
    bool m_hasPosTimer = false;

    Style m_style = Style::ClassicBars;
    bool m_matchAlbumColor = true;
    QColor m_albumColor = QColor("#f5a623");

    QVector<double> m_hannWindow;
    QVector<int> m_bandStartBin;
    QVector<int> m_bandEndBin;
    QVector<double> m_levels;
    QVector<double> m_peaks;
    QVector<double> m_waveSamples;
};

} // namespace honeycomb
