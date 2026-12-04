#include "DynamicRangeDialog.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace honeycomb {

DynamicRangeDialog::DynamicRangeDialog(const QVector<Track>& tracks, QWidget* parent)
    : QDialog(parent), m_tracks(tracks) {
    setWindowTitle(QString("Dynamic Range & Loudness Analyzer (EBU R128) — %1 Track(s)").arg(tracks.size()));
    resize(820, 500);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(10);

    m_summaryLabel = new QLabel("Analyzing tracks with ffmpeg EBU R128...", this);
    m_summaryLabel->setStyleSheet("font-weight: 700; color: #f5a623; font-size: 13px;");
    m_summaryLabel->setWordWrap(true);
    root->addWidget(m_summaryLabel);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, qMax(1, tracks.size()));
    m_progress->setValue(0);
    root->addWidget(m_progress);

    m_table = new QTableWidget(tracks.size(), 6, this);
    m_table->setHorizontalHeaderLabels({"#", "Title", "Integrated (LUFS)", "Loudness Range (LU)", "True Peak (dBTP)", "Status"});
    m_table->verticalHeader()->setVisible(false);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);

    for (int i = 0; i < tracks.size(); ++i) {
        m_table->setItem(i, 0, new QTableWidgetItem(tracks[i].trackNumber > 0 ? QString::number(tracks[i].trackNumber) : QString::number(i + 1)));
        m_table->setItem(i, 1, new QTableWidgetItem(tracks[i].title));
        m_table->setItem(i, 2, new QTableWidgetItem("…"));
        m_table->setItem(i, 3, new QTableWidgetItem("…"));
        m_table->setItem(i, 4, new QTableWidgetItem("…"));
        m_table->setItem(i, 5, new QTableWidgetItem("Pending"));
    }
    root->addWidget(m_table, 1);

    auto* bottom = new QHBoxLayout();
    auto* legend = new QLabel("Higher Loudness Range (LU) = more dynamic master  •  True Peak > 0.0 dBTP = inter-sample clipping", this);
    legend->setStyleSheet("color: #8c92a4; font-size: 11px;");
    auto* closeBtn = new QPushButton("Close", this);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    bottom->addWidget(legend, 1);
    bottom->addWidget(closeBtn);
    root->addLayout(bottom);

    m_proc = new QProcess(this);
    connect(m_proc, &QProcess::readyReadStandardError, this, [this]() {
        m_stderrBuf.append(m_proc->readAllStandardError());
    });
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &DynamicRangeDialog::onProcessFinished);

    analyzeNext();
}

DynamicRangeDialog::~DynamicRangeDialog() {
    if (m_proc && m_proc->state() != QProcess::NotRunning) {
        m_proc->kill();
        m_proc->waitForFinished(1000);
    }
}

void DynamicRangeDialog::analyzeNext() {
    while (m_currentIndex < m_tracks.size()) {
        QString path = m_tracks[m_currentIndex].path;
        const int cuePos = path.indexOf("#cue=");
        if (cuePos > 0) path = path.left(cuePos);
        if (!path.isEmpty() && QFileInfo::exists(path)) {
            m_stderrBuf.clear();
            m_table->item(m_currentIndex, 5)->setText("Scanning...");
            m_proc->start("ffmpeg", {"-hide_banner", "-nostats", "-i", path, "-af", "ebur128=peak=true", "-f", "null", "-"});
            return;
        }
        m_table->item(m_currentIndex, 5)->setText("Skipped");
        ++m_currentIndex;
        m_progress->setValue(m_currentIndex);
    }

    if (m_measuredCount > 0) {
        const double avgLufs = m_sumLufs / m_measuredCount;
        const double avgLra = m_sumLra / m_measuredCount;
        m_summaryLabel->setText(
            QString("Album Summary (%1 tracks):   Avg Loudness: %2 LUFS   •   Avg Dynamic Range (LRA): %3 LU   •   Max True Peak: %4 dBTP")
                .arg(m_measuredCount)
                .arg(avgLufs, 0, 'f', 1)
                .arg(avgLra, 0, 'f', 1)
                .arg(m_maxTruePeak, 0, 'f', 1));
    } else {
        m_summaryLabel->setText("Analysis complete (ensure ffmpeg is installed to measure EBU R128 loudness).");
    }
}

void DynamicRangeDialog::onProcessFinished(int, QProcess::ExitStatus) {
    if (m_currentIndex >= m_tracks.size()) return;

    const QString out = QString::fromUtf8(m_stderrBuf);
    static const QRegularExpression lufsRe(R"(I:\s*([-\d.]+)\s*LUFS)");
    static const QRegularExpression lraRe(R"(LRA:\s*([-\d.]+)\s*LU)");
    static const QRegularExpression peakRe(R"(Peak:\s*([-\d.]+)\s*dBFS)");

    const auto mLufs = lufsRe.match(out);
    const auto mLra = lraRe.match(out);
    const auto mPeak = peakRe.match(out);

    if (mLufs.hasMatch()) {
        const double lufs = mLufs.captured(1).toDouble();
        const double lra = mLra.hasMatch() ? mLra.captured(1).toDouble() : 0.0;
        const double peak = mPeak.hasMatch() ? mPeak.captured(1).toDouble() : -99.0;

        m_sumLufs += lufs;
        m_sumLra += lra;
        if (peak > m_maxTruePeak) m_maxTruePeak = peak;
        ++m_measuredCount;

        m_table->item(m_currentIndex, 2)->setText(QString("%1 LUFS").arg(lufs, 0, 'f', 1));
        auto* lraItem = m_table->item(m_currentIndex, 3);
        lraItem->setText(QString("%1 LU").arg(lra, 0, 'f', 1));
        lraItem->setForeground(lra >= 7.0 ? QColor("#4ade80") : (lra >= 4.0 ? QColor("#f5a623") : QColor("#f87171")));

        auto* peakItem = m_table->item(m_currentIndex, 4);
        peakItem->setText(peak > -90.0 ? QString("%1 dBTP").arg(peak, 0, 'f', 1) : "-");
        if (peak > 0.0) peakItem->setForeground(QColor("#f87171"));
        else peakItem->setForeground(QColor("#4ade80"));

        m_table->item(m_currentIndex, 5)->setText(peak > 0.0 ? "Clipped" : "OK");
    } else {
        m_table->item(m_currentIndex, 5)->setText("N/A");
    }

    ++m_currentIndex;
    m_progress->setValue(m_currentIndex);
    analyzeNext();
}

} // namespace honeycomb
