#include "AudioIntegrityDialog.h"

#include <QDesktopServices>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QMetaObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTextStream>
#include <QThread>
#include <QUrl>
#include <QVBoxLayout>
#include <thread>

namespace honeycomb {

AudioIntegrityDialog::AudioIntegrityDialog(const QVector<Track>& tracks, QWidget* parent)
    : QDialog(parent), m_tracks(tracks) {
    setWindowTitle("Audio File Integrity Verifier (FLAC / ffmpeg)");
    resize(880, 560);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(8);

    auto* info = new QLabel(
        QString("Verifies <b>%1</b> audio file(s) using <code>flac -t</code> (bit-exact MD5 check for FLAC) "
                "and <code>ffmpeg</code> stream decode verification for all other formats.")
            .arg(m_tracks.size()),
        this);
    info->setWordWrap(true);
    info->setStyleSheet("color: #b4bacb; font-size: 12px;");
    root->addWidget(info);

    auto* topRow = new QHBoxLayout();
    m_progress = new QProgressBar(this);
    m_progress->setRange(0, qMax(1, m_tracks.size()));
    m_progress->setValue(0);
    m_corruptOnlyCheck = new QCheckBox("Show Corrupted / Errors Only", this);
    connect(m_corruptOnlyCheck, &QCheckBox::toggled, this, &AudioIntegrityDialog::applyFilter);
    topRow->addWidget(m_progress, 1);
    topRow->addWidget(m_corruptOnlyCheck);
    root->addLayout(topRow);

    m_summaryLabel = new QLabel("Ready. Click Start Verification to scan.", this);
    m_summaryLabel->setStyleSheet("color: #f5a623; font-size: 12px; font-weight: 600;");
    root->addWidget(m_summaryLabel);

    m_table = new QTableWidget(0, 5, this);
    m_table->setHorizontalHeaderLabels({"Status", "Format", "Artist — Album", "Track / File", "Details"});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Interactive);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Interactive);
    m_table->setColumnWidth(2, 220);
    m_table->setColumnWidth(3, 220);
    root->addWidget(m_table, 1);

    auto* btnRow = new QHBoxLayout();
    m_startStopBtn = new QPushButton("▶ Start Verification", this);
    auto* revealBtn = new QPushButton("Open Containing Folder", this);
    m_exportBtn = new QPushButton("Export CSV Report...", this);
    m_exportBtn->setEnabled(false);
    auto* closeBtn = new QPushButton("Close", this);

    connect(m_startStopBtn, &QPushButton::clicked, this, [this]() {
        if (m_running) stopVerification();
        else startVerification();
    });
    connect(revealBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_table->currentRow();
        if (r < 0) return;
        const int idx = m_table->item(r, 0)->data(Qt::UserRole).toInt();
        if (idx >= 0 && idx < m_tracks.size()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_tracks[idx].path).absolutePath()));
        }
    });
    connect(m_exportBtn, &QPushButton::clicked, this, &AudioIntegrityDialog::exportCsv);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    btnRow->addWidget(m_startStopBtn);
    btnRow->addWidget(revealBtn);
    btnRow->addWidget(m_exportBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(closeBtn);
    root->addLayout(btnRow);
}

AudioIntegrityDialog::~AudioIntegrityDialog() {
    m_cancel.store(true);
}

void AudioIntegrityDialog::startVerification() {
    if (m_tracks.isEmpty()) return;
    m_cancel.store(false);
    m_running = true;
    m_doneCount = 0;
    m_okCount = 0;
    m_corruptCount = 0;
    m_skippedCount = 0;
    m_results.clear();
    m_results.reserve(m_tracks.size());
    m_table->setRowCount(0);
    m_progress->setRange(0, m_tracks.size());
    m_progress->setValue(0);
    m_startStopBtn->setText("⏹ Stop");
    m_exportBtn->setEnabled(false);
    m_summaryLabel->setText("Verifying files...");

    const bool hasFlacBin = !QStandardPaths::findExecutable("flac").isEmpty();
    const bool hasFfmpegBin = !QStandardPaths::findExecutable("ffmpeg").isEmpty();
    if (!hasFlacBin && !hasFfmpegBin) {
        m_running = false;
        m_startStopBtn->setText("▶ Start Verification");
        QMessageBox::warning(this, "Missing Tools",
                             "Neither 'flac' nor 'ffmpeg' was found in PATH. Please install flac or ffmpeg.");
        return;
    }

    const QVector<Track> tracksCopy = m_tracks;
    std::thread([this, tracksCopy, hasFlacBin, hasFfmpegBin]() {
        const int n = tracksCopy.size();
        const int workers = qBound(1, static_cast<int>(std::thread::hardware_concurrency() / 2), 4);
        std::atomic<int> nextIdx{0};

        auto workerFn = [&]() {
            while (!m_cancel.load()) {
                const int idx = nextIdx.fetch_add(1);
                if (idx >= n) break;

                const Track& t = tracksCopy[idx];
                CheckResult res;
                res.index = idx;

                if (t.path.startsWith("cue://") || t.path.contains("#cue=")) {
                    res.skipped = true;
                    res.detail = "Virtual CUE track (skipped)";
                } else if (!QFileInfo::exists(t.path)) {
                    res.ok = false;
                    res.detail = "File missing on disk";
                } else {
                    const QString ext = QFileInfo(t.path).suffix().toLower();
                    QProcess proc;
                    if (ext == "flac" && hasFlacBin) {
                        proc.start("flac", {"-t", "--totally-silent", t.path});
                    } else if (hasFfmpegBin) {
                        proc.start("ffmpeg", {"-v", "error", "-nostdin", "-i", t.path, "-f", "null", "-"});
                    } else {
                        res.skipped = true;
                        res.detail = "ffmpeg not installed for non-FLAC check";
                    }

                    if (!res.skipped) {
                        if (!proc.waitForFinished(120000)) {
                            proc.kill();
                            res.ok = false;
                            res.detail = "Verification timed out";
                        } else {
                            const QString errText = QString::fromUtf8(proc.readAllStandardError()).trimmed();
                            if (proc.exitCode() == 0 && errText.isEmpty()) {
                                res.ok = true;
                                res.detail = (ext == "flac" && hasFlacBin) ? "FLAC MD5 & frames OK" : "Stream decode OK";
                            } else {
                                res.ok = false;
                                res.detail = errText.isEmpty()
                                    ? QString("Exit code %1 (corrupt/truncated stream)").arg(proc.exitCode())
                                    : errText.left(260).replace('\n', ' ');
                            }
                        }
                    }
                }

                QMetaObject::invokeMethod(this, [this, res]() {
                    onResultReady(res);
                }, Qt::QueuedConnection);
            }
        };

        std::vector<std::thread> pool;
        pool.reserve(workers);
        for (int w = 0; w < workers; ++w) pool.emplace_back(workerFn);
        for (auto& th : pool) th.join();

        QMetaObject::invokeMethod(this, [this]() {
            m_running = false;
            m_startStopBtn->setText("▶ Re-Run Verification");
            m_exportBtn->setEnabled(!m_results.isEmpty());
            m_summaryLabel->setText(
                QString("Finished: %1 OK  •  %2 Corrupted/Error  •  %3 Skipped")
                    .arg(m_okCount).arg(m_corruptCount).arg(m_skippedCount));
        }, Qt::QueuedConnection);
    }).detach();
}

void AudioIntegrityDialog::stopVerification() {
    m_cancel.store(true);
    m_summaryLabel->setText("Stopping verification...");
}

void AudioIntegrityDialog::onResultReady(const CheckResult& res) {
    m_results.append(res);
    ++m_doneCount;
    if (res.skipped) ++m_skippedCount;
    else if (res.ok) ++m_okCount;
    else ++m_corruptCount;

    m_progress->setValue(m_doneCount);
    m_summaryLabel->setText(
        QString("Checked %1 / %2  —  %3 OK  •  %4 Corrupted  •  %5 Skipped")
            .arg(m_doneCount).arg(m_tracks.size()).arg(m_okCount).arg(m_corruptCount).arg(m_skippedCount));

    if (m_corruptOnlyCheck->isChecked() && (res.ok || res.skipped)) return;

    const Track& t = m_tracks[res.index];
    const int row = m_table->rowCount();
    m_table->insertRow(row);

    auto* stItem = new QTableWidgetItem(res.skipped ? "⏭ Skip" : (res.ok ? "✅ OK" : "❌ CORRUPT"));
    stItem->setData(Qt::UserRole, res.index);
    if (!res.ok && !res.skipped) stItem->setForeground(QColor("#ff6b6b"));
    else if (res.ok && !res.skipped) stItem->setForeground(QColor("#52d681"));
    else stItem->setForeground(QColor("#8c92a4"));

    m_table->setItem(row, 0, stItem);
    m_table->setItem(row, 1, new QTableWidgetItem(t.format));
    m_table->setItem(row, 2, new QTableWidgetItem(QString("%1 — %2").arg(t.artist, t.album)));
    m_table->setItem(row, 3, new QTableWidgetItem(QFileInfo(t.path).fileName()));
    m_table->setItem(row, 4, new QTableWidgetItem(res.detail));
}

void AudioIntegrityDialog::applyFilter() {
    const bool corruptOnly = m_corruptOnlyCheck->isChecked();
    m_table->setRowCount(0);
    for (const auto& res : m_results) {
        if (corruptOnly && (res.ok || res.skipped)) continue;
        const Track& t = m_tracks[res.index];
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        auto* stItem = new QTableWidgetItem(res.skipped ? "⏭ Skip" : (res.ok ? "✅ OK" : "❌ CORRUPT"));
        stItem->setData(Qt::UserRole, res.index);
        if (!res.ok && !res.skipped) stItem->setForeground(QColor("#ff6b6b"));
        else if (res.ok && !res.skipped) stItem->setForeground(QColor("#52d681"));
        else stItem->setForeground(QColor("#8c92a4"));

        m_table->setItem(row, 0, stItem);
        m_table->setItem(row, 1, new QTableWidgetItem(t.format));
        m_table->setItem(row, 2, new QTableWidgetItem(QString("%1 — %2").arg(t.artist, t.album)));
        m_table->setItem(row, 3, new QTableWidgetItem(QFileInfo(t.path).fileName()));
        m_table->setItem(row, 4, new QTableWidgetItem(res.detail));
    }
}

void AudioIntegrityDialog::exportCsv() {
    const QString outPath = QFileDialog::getSaveFileName(
        this, "Export Integrity Report", "honeycomb_integrity_report.csv", "CSV Files (*.csv)");
    if (outPath.isEmpty()) return;

    QFile f(outPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QMessageBox::warning(this, "Export Failed", "Could not write CSV report.");
        return;
    }
    QTextStream ts(&f);
    ts << "Status,Format,Artist,Album,Path,Detail\n";
    auto csvEsc = [](QString s) {
        s.replace('"', "\"\"");
        return "\"" + s + "\"";
    };
    for (const auto& res : m_results) {
        const Track& t = m_tracks[res.index];
        const QString status = res.skipped ? "SKIPPED" : (res.ok ? "OK" : "CORRUPT");
        ts << csvEsc(status) << "," << csvEsc(t.format) << "," << csvEsc(t.artist) << ","
           << csvEsc(t.album) << "," << csvEsc(t.path) << "," << csvEsc(res.detail) << "\n";
    }
    QMessageBox::information(this, "Export Complete", QString("Saved report to:\n%1").arg(outPath));
}

} // namespace honeycomb
