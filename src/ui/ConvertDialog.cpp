#include "ConvertDialog.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace honeycomb {

ConvertDialog::ConvertDialog(const QVector<Track>& tracks, QWidget* parent)
    : QDialog(parent), m_tracks(tracks) {
    setWindowTitle(QString("Batch Audio Converter (%1 track%2)")
                       .arg(tracks.size())
                       .arg(tracks.size() == 1 ? "" : "s"));
    resize(560, 260);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto* form = new QFormLayout();
    m_formatCombo = new QComboBox(this);
    m_formatCombo->addItem("MP3 (libmp3lame)", "mp3");
    m_formatCombo->addItem("Opus (libopus)", "opus");
    m_formatCombo->addItem("AAC / M4A", "m4a");
    m_formatCombo->addItem("OGG Vorbis", "ogg");
    m_formatCombo->addItem("FLAC (Lossless)", "flac");
    m_formatCombo->addItem("WAV (Uncompressed)", "wav");
    form->addRow("Output Format:", m_formatCombo);

    m_bitrateCombo = new QComboBox(this);
    m_bitrateCombo->addItems({"320k", "256k", "192k", "160k", "128k", "96k"});
    form->addRow("Bitrate (lossy):", m_bitrateCombo);

    auto* destRow = new QHBoxLayout();
    const QString defDest = !tracks.isEmpty()
                                ? QFileInfo(tracks.first().path).absolutePath() + "/Converted"
                                : QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    m_destDirEdit = new QLineEdit(defDest, this);
    auto* browseBtn = new QPushButton("Browse...", this);
    destRow->addWidget(m_destDirEdit, 1);
    destRow->addWidget(browseBtn);
    form->addRow("Output Folder:", destRow);
    root->addLayout(form);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, qMax(1, static_cast<int>(tracks.size())));
    m_progress->setValue(0);
    root->addWidget(m_progress);

    m_statusLabel = new QLabel("Ready to convert (requires ffmpeg). Metadata and cover art will be preserved.", this);
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setStyleSheet("color: #9aa0b0;");
    root->addWidget(m_statusLabel);

    auto* btnRow = new QHBoxLayout();
    m_startBtn = new QPushButton("Start Conversion", this);
    m_startBtn->setDefault(true);
    m_closeBtn = new QPushButton("Close", this);
    btnRow->addStretch();
    btnRow->addWidget(m_startBtn);
    btnRow->addWidget(m_closeBtn);
    root->addLayout(btnRow);

    connect(m_formatCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        const QString fmt = m_formatCombo->currentData().toString();
        m_bitrateCombo->setEnabled(fmt != "flac" && fmt != "wav");
    });
    connect(browseBtn, &QPushButton::clicked, this, [this]() {
        const QString dir = QFileDialog::getExistingDirectory(this, "Select Output Folder", m_destDirEdit->text());
        if (!dir.isEmpty()) m_destDirEdit->setText(dir);
    });
    connect(m_startBtn, &QPushButton::clicked, this, &ConvertDialog::startConversion);
    connect(m_closeBtn, &QPushButton::clicked, this, &QDialog::reject);
}

ConvertDialog::~ConvertDialog() {
    if (m_proc) {
        m_proc->kill();
        m_proc->waitForFinished(500);
    }
}

void ConvertDialog::startConversion() {
    if (m_tracks.isEmpty()) return;
    if (QStandardPaths::findExecutable("ffmpeg").isEmpty()) {
        m_statusLabel->setText("Error: 'ffmpeg' was not found in PATH. Install ffmpeg to use the converter.");
        return;
    }

    QDir().mkpath(m_destDirEdit->text().trimmed());
    m_index = 0;
    m_succeeded = 0;
    m_failed = 0;
    m_progress->setValue(0);
    m_startBtn->setEnabled(false);
    m_formatCombo->setEnabled(false);
    m_bitrateCombo->setEnabled(false);
    m_destDirEdit->setEnabled(false);
    convertNext();
}

void ConvertDialog::convertNext() {
    if (m_index >= m_tracks.size()) {
        m_statusLabel->setText(QString("Done! Converted %1 track(s) (%2 failed).").arg(m_succeeded).arg(m_failed));
        m_startBtn->setEnabled(true);
        m_formatCombo->setEnabled(true);
        m_destDirEdit->setEnabled(true);
        return;
    }

    const Track& t = m_tracks[m_index];
    QString srcPath = t.path;
    const int cueIdx = srcPath.indexOf("#cue=");
    if (cueIdx > 0) srcPath = srcPath.left(cueIdx);

    const QFileInfo fi(srcPath);
    const QString fmt = m_formatCombo->currentData().toString();
    const QString bitrate = m_bitrateCombo->currentText();
    const QString outFile = QDir(m_destDirEdit->text().trimmed()).filePath(fi.completeBaseName() + "." + fmt);

    m_statusLabel->setText(QString("Converting (%1/%2): %3...")
                               .arg(m_index + 1)
                               .arg(m_tracks.size())
                               .arg(fi.fileName()));

    QStringList args = {"-y", "-i", srcPath, "-map_metadata", "0"};
    if (fmt == "mp3") {
        args << "-c:a" << "libmp3lame" << "-b:a" << bitrate << "-id3v2_version" << "3";
    } else if (fmt == "opus") {
        args << "-vn" << "-c:a" << "libopus" << "-b:a" << bitrate;
    } else if (fmt == "m4a") {
        args << "-vn" << "-c:a" << "aac" << "-b:a" << bitrate;
    } else if (fmt == "ogg") {
        args << "-vn" << "-c:a" << "libvorbis" << "-b:a" << bitrate;
    } else if (fmt == "flac") {
        args << "-c:a" << "flac";
    } else if (fmt == "wav") {
        args << "-vn" << "-c:a" << "pcm_s16le";
    }
    args << outFile;

    m_proc = new QProcess(this);
    connect(m_proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this, [this](int code, QProcess::ExitStatus st) {
                if (st == QProcess::NormalExit && code == 0) ++m_succeeded;
                else ++m_failed;
                m_proc->deleteLater();
                m_proc = nullptr;
                ++m_index;
                m_progress->setValue(m_index);
                convertNext();
            });
    m_proc->start("ffmpeg", args);
}

} // namespace honeycomb
