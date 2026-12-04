#pragma once

#include "core/Track.h"

#include <QDialog>
#include <QLabel>
#include <QProcess>
#include <QProgressBar>
#include <QTableWidget>
#include <QVector>

namespace honeycomb {

class DynamicRangeDialog : public QDialog {
    Q_OBJECT
public:
    explicit DynamicRangeDialog(const QVector<Track>& tracks, QWidget* parent = nullptr);
    ~DynamicRangeDialog() override;

private:
    void analyzeNext();
    void onProcessFinished(int exitCode, QProcess::ExitStatus status);

    QVector<Track> m_tracks;
    int m_currentIndex = 0;
    QProcess* m_proc = nullptr;
    QByteArray m_stderrBuf;

    QLabel* m_summaryLabel = nullptr;
    QProgressBar* m_progress = nullptr;
    QTableWidget* m_table = nullptr;

    double m_sumLufs = 0.0;
    double m_sumLra = 0.0;
    double m_maxTruePeak = -99.0;
    int m_measuredCount = 0;
};

} // namespace honeycomb
