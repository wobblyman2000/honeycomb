#include "ui/BpmAnalyzerDialog.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <cmath>
#include <cstring>

#include <taglib/fileref.h>
#include <taglib/tpropertymap.h>

namespace honeycomb {

BpmAnalyzerDialog::BpmAnalyzerDialog(Database* db,
                                     const QVector<Track>& tracks,
                                     QWidget* parent)
    : QDialog(parent), m_db(db), m_tracks(tracks) {
    setWindowTitle("BPM Analyzer & Auto-Tag");
    resize(760, 520);

    auto* root = new QVBoxLayout(this);

    auto* info = new QLabel(
        QString("Analyze tempo (BPM) for %1 track(s) using fast onset-envelope autocorrelation via ffmpeg.").arg(m_tracks.size()),
        this);
    info->setWordWrap(true);
    root->addWidget(info);

    auto* optRow = new QHBoxLayout();
    m_skipExistingCheck = new QCheckBox("Skip tracks that already have a BPM", this);
    m_skipExistingCheck->setChecked(true);
    m_writeTagCheck = new QCheckBox("Write BPM tag into audio files", this);
    m_writeTagCheck->setChecked(true);
    optRow->addWidget(m_skipExistingCheck);
    optRow->addWidget(m_writeTagCheck);
    optRow->addStretch();
    root->addLayout(optRow);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(5);
    m_table->setHorizontalHeaderLabels({"Title", "Artist", "Current BPM", "Detected BPM", "Status"});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setColumnWidth(0, 220);
    m_table->setColumnWidth(1, 160);
    m_table->setColumnWidth(2, 90);
    m_table->setColumnWidth(3, 95);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->setVisible(false);

    m_table->setRowCount(m_tracks.size());
    for (int i = 0; i < m_tracks.size(); ++i) {
        const Track& t = m_tracks[i];
        m_table->setItem(i, 0, new QTableWidgetItem(t.title));
        m_table->setItem(i, 1, new QTableWidgetItem(t.artist));
        m_table->setItem(i, 2, new QTableWidgetItem(t.bpm > 0 ? QString::number(t.bpm) : "-"));
        m_table->setItem(i, 3, new QTableWidgetItem("-"));
        m_table->setItem(i, 4, new QTableWidgetItem("Pending"));
    }
    root->addWidget(m_table, 1);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, qMax(1, static_cast<int>(m_tracks.size())));
    m_progress->setValue(0);
    m_statusLabel = new QLabel("Ready.", this);
    root->addWidget(m_progress);
    root->addWidget(m_statusLabel);

    auto* btnRow = new QHBoxLayout();
    m_startBtn = new QPushButton("Start BPM Analysis", this);
    m_startBtn->setStyleSheet("font-weight: 700; padding: 6px 14px;");
    m_cancelBtn = new QPushButton("Stop", this);
    m_cancelBtn->setEnabled(false);
    auto* closeBtn = new QPushButton("Close", this);
    btnRow->addWidget(m_startBtn);
    btnRow->addWidget(m_cancelBtn);
    btnRow->addStretch();
    btnRow->addWidget(closeBtn);
    root->addLayout(btnRow);

    connect(m_startBtn, &QPushButton::clicked, this, &BpmAnalyzerDialog::startAnalysis);
    connect(m_cancelBtn, &QPushButton::clicked, this, &BpmAnalyzerDialog::cancelAnalysis);
    connect(closeBtn, &QPushButton::clicked, this, [this]() {
        cancelAnalysis();
        accept();
    });
}

BpmAnalyzerDialog::~BpmAnalyzerDialog() {
    if (m_proc) {
        m_proc->kill();
        m_proc->waitForFinished(500);
    }
}

void BpmAnalyzerDialog::startAnalysis() {
    if (m_running || m_tracks.isEmpty()) return;
    if (QStandardPaths::findExecutable("ffmpeg").isEmpty()) {
        QMessageBox::warning(this, "Missing ffmpeg", "Please install 'ffmpeg' to run BPM analysis.");
        return;
    }

    m_running = true;
    m_cancelled = false;
    m_index = 0;
    m_updatedCount = 0;
    m_startBtn->setEnabled(false);
    m_cancelBtn->setEnabled(true);
    m_progress->setRange(0, m_tracks.size());
    m_progress->setValue(0);
    analyzeNext();
}

void BpmAnalyzerDialog::cancelAnalysis() {
    m_cancelled = true;
    if (m_proc && m_proc->state() != QProcess::NotRunning) {
        m_proc->kill();
    }
    m_running = false;
    m_startBtn->setEnabled(true);
    m_cancelBtn->setEnabled(false);
}

void BpmAnalyzerDialog::analyzeNext() {
    if (m_cancelled || m_index >= m_tracks.size()) {
        m_running = false;
        m_startBtn->setEnabled(true);
        m_cancelBtn->setEnabled(false);
        m_statusLabel->setText(m_cancelled
                                   ? QString("Stopped. Updated %1 track(s).").arg(m_updatedCount)
                                   : QString("Complete! Analyzed and updated %1 track(s).").arg(m_updatedCount));
        return;
    }

    const Track& t = m_tracks[m_index];
    if (t.path.startsWith("cue://") || (m_skipExistingCheck->isChecked() && t.bpm > 0)) {
        m_table->item(m_index, 4)->setText(t.bpm > 0 ? "Skipped (has BPM)" : "Skipped (CUE)");
        ++m_index;
        m_progress->setValue(m_index);
        analyzeNext();
        return;
    }

    m_table->item(m_index, 4)->setText("Analyzing...");
    m_table->scrollToItem(m_table->item(m_index, 0));
    m_statusLabel->setText(QString("Analyzing %1 of %2: %3").arg(m_index + 1).arg(m_tracks.size()).arg(t.title));

    m_pcmBuffer.clear();
    if (m_proc) {
        m_proc->deleteLater();
        m_proc = nullptr;
    }

    // Decode up to 75 seconds (starting at 15s if track is long enough) to 11025 Hz mono float32 PCM
    const int startSec = (t.durationMs > 90000) ? 15 : 0;
    m_proc = new QProcess(this);
    connect(m_proc, &QProcess::readyReadStandardOutput, this, [this]() {
        m_pcmBuffer.append(m_proc->readAllStandardOutput());
    });
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus status) {
                if (m_cancelled) return;
                const Track& cur = m_tracks[m_index];
                if (status == QProcess::NormalExit && exitCode == 0 && !m_pcmBuffer.isEmpty()) {
                    const int bpm = estimateBpmFromFloatPcm(m_pcmBuffer, 11025);
                    if (bpm > 0) {
                        m_table->item(m_index, 3)->setText(QString::number(bpm));
                        if (m_db) m_db->setTrackBpm(cur.path, bpm);
                        if (m_writeTagCheck->isChecked()) {
                            writeBpmTag(cur.path, bpm);
                        }
                        m_table->item(m_index, 4)->setText("Saved");
                        ++m_updatedCount;
                    } else {
                        m_table->item(m_index, 4)->setText("Uncertain");
                    }
                } else {
                    m_table->item(m_index, 4)->setText("Decode failed");
                }
                m_pcmBuffer.clear();
                ++m_index;
                m_progress->setValue(m_index);
                analyzeNext();
            });

    QStringList args = {"-v", "quiet"};
    if (startSec > 0) args << "-ss" << QString::number(startSec);
    args << "-t" << "75" << "-i" << t.path << "-ac" << "1" << "-ar" << "11025" << "-f" << "f32le" << "pipe:1";
    m_proc->start("ffmpeg", args);
}

int BpmAnalyzerDialog::estimateBpmFromFloatPcm(const QByteArray& rawFloatPcm, int sampleRate) {
    const int totalSamples = rawFloatPcm.size() / static_cast<int>(sizeof(float));
    if (totalSamples < sampleRate * 5) return 0;

    // 1. Compute short-window RMS energy envelope (hop = 256 samples ≈ 23.2ms @ 11025Hz)
    constexpr int hop = 256;
    const int numFrames = totalSamples / hop;
    if (numFrames < 64) return 0;

    QVector<float> energy(numFrames, 0.0f);
    const char* rawPtr = rawFloatPcm.constData();
    for (int f = 0; f < numFrames; ++f) {
        double sumSq = 0.0;
        const int base = f * hop;
        for (int i = 0; i < hop; ++i) {
            float s = 0.0f;
            std::memcpy(&s, rawPtr + (base + i) * sizeof(float), sizeof(float));
            sumSq += static_cast<double>(s) * static_cast<double>(s);
        }
        energy[f] = static_cast<float>(std::sqrt(sumSq / hop));
    }

    // 2. Positive first-order difference (onset strength envelope)
    QVector<float> onset(numFrames, 0.0f);
    double meanOnset = 0.0;
    for (int f = 1; f < numFrames; ++f) {
        const float d = energy[f] - energy[f - 1];
        onset[f] = (d > 0.0f) ? d : 0.0f;
        meanOnset += onset[f];
    }
    meanOnset /= numFrames;
    for (int f = 0; f < numFrames; ++f) {
        onset[f] = qMax(0.0f, onset[f] - static_cast<float>(meanOnset));
    }

    // 3. Autocorrelation over BPM range [65..185]
    const double frameRate = static_cast<double>(sampleRate) / hop;
    const int minLag = qMax(2, static_cast<int>(std::floor((60.0 / 185.0) * frameRate)));
    const int maxLag = qMin(numFrames / 3, static_cast<int>(std::ceil((60.0 / 65.0) * frameRate)));
    if (minLag >= maxLag) return 0;

    double bestScore = -1.0;
    int bestLag = minLag;
    for (int lag = minLag; lag <= maxLag; ++lag) {
        double corr = 0.0;
        const int limit = numFrames - lag;
        for (int i = 0; i < limit; ++i) {
            corr += static_cast<double>(onset[i]) * static_cast<double>(onset[i + lag]);
        }
        corr /= limit;
        // Gentle perceptual prior favoring 90–145 BPM to reduce half/double-time errors
        const double bpm = (60.0 * frameRate) / lag;
        const double prior = 1.0 + 0.15 * std::exp(-std::pow((bpm - 118.0) / 36.0, 2.0));
        const double score = corr * prior;
        if (score > bestScore) {
            bestScore = score;
            bestLag = lag;
        }
    }

    if (bestScore <= 1e-9) return 0;
    int detected = static_cast<int>(std::lround((60.0 * frameRate) / bestLag));
    while (detected > 0 && detected < 70) detected *= 2;
    while (detected > 190) detected /= 2;
    return detected;
}

bool BpmAnalyzerDialog::writeBpmTag(const QString& filePath, int bpm) {
    TagLib::FileRef f(filePath.toUtf8().constData(), false);
    if (f.isNull() || !f.file()) return false;
    TagLib::PropertyMap props = f.properties();
    props.replace("BPM", TagLib::String(QString::number(bpm).toUtf8().constData(), TagLib::String::UTF8));
    f.setProperties(props);
    return f.save();
}

} // namespace honeycomb
