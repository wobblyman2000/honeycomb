#pragma once

#include "core/Track.h"

#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QVector>
#include <atomic>

namespace honeycomb {

class AudioIntegrityDialog : public QDialog {
    Q_OBJECT
public:
    explicit AudioIntegrityDialog(const QVector<Track>& tracks, QWidget* parent = nullptr);
    ~AudioIntegrityDialog() override;

private:
    struct CheckResult {
        int index = 0;
        bool ok = true;
        bool skipped = false;
        QString detail;
    };

    void startVerification();
    void stopVerification();
    void onResultReady(const CheckResult& res);
    void applyFilter();
    void exportCsv();

    QVector<Track> m_tracks;
    QVector<CheckResult> m_results;
    QProgressBar* m_progress = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QCheckBox* m_corruptOnlyCheck = nullptr;
    QTableWidget* m_table = nullptr;
    QPushButton* m_startStopBtn = nullptr;
    QPushButton* m_exportBtn = nullptr;

    std::atomic<bool> m_cancel{false};
    bool m_running = false;
    int m_doneCount = 0;
    int m_okCount = 0;
    int m_corruptCount = 0;
    int m_skippedCount = 0;
};

} // namespace honeycomb
