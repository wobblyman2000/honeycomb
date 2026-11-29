#include "SpectrumWidget.h"

#include <QContextMenuEvent>
#include <QFileInfo>
#include <QLinearGradient>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>
#include <cmath>
#include <complex>
#include <cstdint>

namespace honeycomb {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr qint64 kMaxPcmBytes = 20LL * 60 * 32000 * 2;

void fftInPlace(QVector<std::complex<double>>& a) {
    const int n = a.size();
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (int len = 2; len <= n; len <<= 1) {
        const double ang = -2.0 * kPi / double(len);
        const std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (int i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            const int half = len >> 1;
            for (int j = 0; j < half; ++j) {
                const std::complex<double> u = a[i + j];
                const std::complex<double> v = a[i + j + half] * w;
                a[i + j] = u + v;
                a[i + j + half] = u - v;
                w *= wlen;
            }
        }
    }
}

} // namespace

SpectrumWidget::SpectrumWidget(QWidget* parent)
    : QWidget(parent),
      m_hannWindow(kFftSize, 0.0),
      m_bandStartBin(kBarCount, 1),
      m_bandEndBin(kBarCount, 1),
      m_levels(kBarCount, 0.0),
      m_peaks(kBarCount, 0.0),
      m_waveSamples(kWavePoints, 0.0) {
    setFixedHeight(58);
    setToolTip("Real-time FFT Audio Visualizer (right-click to switch style: Bars / LED / Mirrored / Oscilloscope)");

    QSettings s("Honeycomb", "Honeycomb");
    m_style = static_cast<Style>(qBound(0, s.value("ui/spectrumStyle", 0).toInt(), 3));
    m_matchAlbumColor = s.value("ui/spectrumMatchAlbumColor", true).toBool();

    for (int i = 0; i < kFftSize; ++i) {
        m_hannWindow[i] = 0.5 * (1.0 - std::cos((2.0 * kPi * i) / double(kFftSize - 1)));
    }

    const double minFreq = 32.0;
    const double maxFreq = 15000.0;
    const double binHz = double(kSampleRate) / double(kFftSize);
    const int maxBin = (kFftSize / 2) - 1;

    for (int b = 0; b < kBarCount; ++b) {
        const double f0 = minFreq * std::pow(maxFreq / minFreq, double(b) / double(kBarCount));
        const double f1 = minFreq * std::pow(maxFreq / minFreq, double(b + 1) / double(kBarCount));
        int sBin = qBound(1, static_cast<int>(std::floor(f0 / binHz)), maxBin);
        int eBin = qBound(sBin, static_cast<int>(std::ceil(f1 / binHz)), maxBin);
        m_bandStartBin[b] = sBin;
        m_bandEndBin[b] = eBin;
    }

    m_timer = new QTimer(this);
    m_timer->setInterval(16); // ~60 fps
    connect(m_timer, &QTimer::timeout, this, &SpectrumWidget::tick);
}

SpectrumWidget::~SpectrumWidget() {
    stopDecode();
}

void SpectrumWidget::setAccentColor(const QColor& color) {
    if (color.isValid()) {
        m_albumColor = color;
        update();
    }
}

void SpectrumWidget::setVisualizerStyle(Style style) {
    m_style = style;
    QSettings("Honeycomb", "Honeycomb").setValue("ui/spectrumStyle", static_cast<int>(style));
    update();
}

void SpectrumWidget::contextMenuEvent(QContextMenuEvent* event) {
    QMenu menu(this);
    auto addStyleAct = [&](const QString& label, Style st) {
        QAction* act = menu.addAction(label);
        act->setCheckable(true);
        act->setChecked(m_style == st);
        connect(act, &QAction::triggered, this, [this, st]() { setVisualizerStyle(st); });
    };
    addStyleAct("Classic Bars (FFT)", Style::ClassicBars);
    addStyleAct("LED Segmented Meter (FFT)", Style::LedSegmented);
    addStyleAct("Mirrored Bars (FFT)", Style::MirroredBars);
    addStyleAct("Live Oscilloscope (Waveform)", Style::Oscilloscope);
    menu.addSeparator();
    QAction* colorAct = menu.addAction("Match Album Cover Color");
    colorAct->setCheckable(true);
    colorAct->setChecked(m_matchAlbumColor);
    connect(colorAct, &QAction::toggled, this, [this](bool on) {
        m_matchAlbumColor = on;
        QSettings("Honeycomb", "Honeycomb").setValue("ui/spectrumMatchAlbumColor", on);
        update();
    });
    menu.exec(event->globalPos());
}

void SpectrumWidget::stopDecode() {
    if (m_proc) {
        m_proc->disconnect();
        if (m_proc->state() != QProcess::NotRunning) {
            m_proc->kill();
            m_proc->waitForFinished(250);
        }
        m_proc->deleteLater();
        m_proc = nullptr;
    }
}

void SpectrumWidget::setTrack(const QString& filePath) {
    QString actualPath = filePath;
    const int cueIdx = actualPath.indexOf("::cue::");
    if (cueIdx > 0) actualPath = actualPath.left(cueIdx);

    if (actualPath == m_trackPath && !m_pcmBytes.isEmpty()) {
        return;
    }

    stopDecode();
    m_trackPath = actualPath;
    m_pcmBytes.clear();
    m_lastPosSec = 0.0;
    m_hasPosTimer = false;
    m_levels.fill(0.0);
    m_peaks.fill(0.0);
    m_waveSamples.fill(0.0);
    update();

    if (actualPath.isEmpty() || actualPath.startsWith("http", Qt::CaseInsensitive) ||
        !QFileInfo::exists(actualPath)) {
        return;
    }
    startDecode(actualPath);
}

void SpectrumWidget::startDecode(const QString& filePath) {
    m_proc = new QProcess(this);
    connect(m_proc, &QProcess::readyReadStandardOutput, this, [this]() {
        if (!m_proc) return;
        const QByteArray chunk = m_proc->readAllStandardOutput();
        if (m_pcmBytes.size() < kMaxPcmBytes) {
            const qint64 room = kMaxPcmBytes - m_pcmBytes.size();
            m_pcmBytes.append(chunk.left(static_cast<int>(room)));
        } else {
            stopDecode();
        }
    });
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int, QProcess::ExitStatus) {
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
        "-ar", QString::number(kSampleRate),
        "-f", "s16le",
        "pipe:1"
    });
}

void SpectrumWidget::setPlaying(bool playing) {
    m_playing = playing;
    if (playing) {
        m_posTimer.start();
        m_hasPosTimer = true;
        if (!m_timer->isActive()) m_timer->start();
    } else if (!m_timer->isActive()) {
        m_timer->start();
    }
}

void SpectrumWidget::setPositionSeconds(double posSec) {
    m_lastPosSec = qMax(0.0, posSec);
    m_posTimer.start();
    m_hasPosTimer = true;
}

void SpectrumWidget::computeRealSpectrum(double posSec, QVector<double>& outBands, QVector<double>& outWave) const {
    outBands.fill(0.0);
    outWave.fill(0.0);
    const qint64 totalSamples = m_pcmBytes.size() / 2;
    if (totalSamples < kFftSize) return;

    qint64 startSample = static_cast<qint64>(posSec * double(kSampleRate)) - (kFftSize / 2);
    if (startSample < 0) startSample = 0;
    if (startSample + kFftSize > totalSamples) return;

    const auto* pcm = reinterpret_cast<const int16_t*>(m_pcmBytes.constData());
    QVector<std::complex<double>> buf(kFftSize);
    constexpr double invScale = 1.0 / 32768.0;
    for (int i = 0; i < kFftSize; ++i) {
        const double sample = double(pcm[startSample + i]) * invScale;
        buf[i] = std::complex<double>(sample * m_hannWindow[i], 0.0);
    }

    // Subsample time-domain waveform for Oscilloscope mode
    const int waveStride = kFftSize / kWavePoints;
    for (int i = 0; i < kWavePoints; ++i) {
        outWave[i] = double(pcm[startSample + i * waveStride]) * invScale;
    }

    fftInPlace(buf);

    const double normFactor = 2.0 / double(kFftSize);
    for (int b = 0; b < kBarCount; ++b) {
        const int sBin = m_bandStartBin[b];
        const int eBin = m_bandEndBin[b];
        double sumSq = 0.0;
        const int count = qMax(1, eBin - sBin + 1);
        for (int k = sBin; k <= eBin; ++k) {
            const double mag = std::abs(buf[k]) * normFactor;
            sumSq += mag * mag;
        }
        const double rms = std::sqrt(sumSq / double(count));
        if (rms <= 1e-7) {
            outBands[b] = 0.0;
            continue;
        }
        const double tiltDb = (double(b) / double(kBarCount - 1)) * 12.0;
        const double db = 20.0 * std::log10(rms) + tiltDb;
        outBands[b] = qBound(0.0, (db + 58.0) / 54.0, 1.0);
    }
}

void SpectrumWidget::tick() {
    QVector<double> targets(kBarCount, 0.0);
    QVector<double> wave(kWavePoints, 0.0);
    if (m_playing && !m_pcmBytes.isEmpty()) {
        double exactPos = m_lastPosSec;
        if (m_hasPosTimer) {
            exactPos += qMin(0.25, double(m_posTimer.elapsed()) / 1000.0);
        }
        computeRealSpectrum(exactPos, targets, wave);
    }
    m_waveSamples = wave;

    bool anyActive = false;
    for (int i = 0; i < kBarCount; ++i) {
        const double target = targets[i];
        if (target > m_levels[i]) {
            m_levels[i] += (target - m_levels[i]) * 0.65;
        } else {
            m_levels[i] += (target - m_levels[i]) * 0.22;
            if (m_levels[i] < 0.008) m_levels[i] = 0.0;
        }

        if (m_levels[i] >= m_peaks[i]) {
            m_peaks[i] = m_levels[i];
        } else {
            m_peaks[i] = qMax(0.0, m_peaks[i] - 0.012);
        }

        if (m_levels[i] > 0.008 || m_peaks[i] > 0.008) anyActive = true;
    }

    if (!m_playing && !anyActive) {
        m_timer->stop();
    }
    update();
}

void SpectrumWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), QColor("#12141b"));

    const int w = width();
    const int h = height();
    const int pad = 4;
    const int availW = qMax(1, w - pad * 2);
    const int availH = qMax(1, h - pad * 2);

    const QColor baseAccent = (m_matchAlbumColor && m_albumColor.isValid()) ? m_albumColor : QColor("#f5a623");
    const QColor darkAccent = baseAccent.darker(155);
    const QColor brightAccent = baseAccent.lighter(145);

    if (m_style == Style::Oscilloscope) {
        p.setRenderHint(QPainter::Antialiasing, true);
        const double midY = h * 0.5;
        p.setPen(QPen(QColor(255, 255, 255, 24), 1));
        p.drawLine(pad, static_cast<int>(midY), w - pad, static_cast<int>(midY));

        QPainterPath path;
        for (int i = 0; i < m_waveSamples.size(); ++i) {
            const double x = pad + (double(i) / double(m_waveSamples.size() - 1)) * availW;
            const double y = midY - m_waveSamples[i] * (availH * 0.48);
            if (i == 0) path.moveTo(x, y);
            else path.lineTo(x, y);
        }
        p.setPen(QPen(brightAccent, 1.8));
        p.drawPath(path);
        return;
    }

    p.setRenderHint(QPainter::Antialiasing, false);
    const double step = double(availW) / double(kBarCount);
    const double barW = qMax(2.0, step - 1.5);

    QLinearGradient grad(0, h - pad, 0, pad);
    grad.setColorAt(0.0, darkAccent);
    grad.setColorAt(0.65, baseAccent);
    grad.setColorAt(1.0, brightAccent);

    if (m_style == Style::MirroredBars) {
        const double midY = h * 0.5;
        for (int i = 0; i < kBarCount; ++i) {
            const double x = pad + i * step;
            const double halfH = m_levels[i] * (availH * 0.48);
            if (halfH > 0.5) {
                p.setPen(Qt::NoPen);
                p.setBrush(baseAccent);
                p.drawRect(QRectF(x, midY - halfH, barW, halfH * 2.0));
            }
        }
        return;
    }

    if (m_style == Style::LedSegmented) {
        static constexpr int kSegments = 10;
        const double segStep = double(availH) / double(kSegments);
        const double segH = qMax(1.5, segStep - 1.5);
        for (int i = 0; i < kBarCount; ++i) {
            const double x = pad + i * step;
            const int lit = static_cast<int>(std::round(m_levels[i] * kSegments));
            for (int s = 0; s < lit; ++s) {
                const double y = h - pad - (s + 1) * segStep;
                QColor segCol = (s >= 8) ? QColor("#ef4444") : ((s >= 6) ? brightAccent : baseAccent);
                p.setPen(Qt::NoPen);
                p.setBrush(segCol);
                p.drawRect(QRectF(x, y, barW, segH));
            }
            const int peakSeg = qBound(0, static_cast<int>(std::round(m_peaks[i] * kSegments)) - 1, kSegments - 1);
            if (m_peaks[i] > 0.05) {
                const double py = h - pad - (peakSeg + 1) * segStep;
                p.setPen(Qt::NoPen);
                p.setBrush(QColor("#ffffff"));
                p.drawRect(QRectF(x, py, barW, 1.8));
            }
        }
        return;
    }

    // Classic Bars
    for (int i = 0; i < kBarCount; ++i) {
        const double x = pad + i * step;
        const double barH = m_levels[i] * availH;
        if (barH > 0.5) {
            p.setPen(Qt::NoPen);
            p.setBrush(grad);
            p.drawRect(QRectF(x, h - pad - barH, barW, barH));
        }
        if (m_peaks[i] > 0.015) {
            const double py = h - pad - m_peaks[i] * availH;
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#fff7d6"));
            p.drawRect(QRectF(x, py - 2.0, barW, 2.0));
        }
    }
}

} // namespace honeycomb
