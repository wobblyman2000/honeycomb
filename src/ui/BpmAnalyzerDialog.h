#pragma once

#include "core/Track.h"
#include "db/Database.h"

#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QVector>

namespace honeycomb {

class BpmAnalyzerDialog : public QDialog {
    Q_OBJECT
public:
    explicit BpmAnalyzerDialog(Database* db,
                               const QVector<Track>& tracks,
                               QWidget* parent = nullptr);
    ~BpmAnalyzerDialog() override;

    bool hasChanges() const { return m_updatedCount > 0; }

private:
    void startAnalysis();
    void cancelAnalysis();
    void analyzeNext();
    static int estimateBpmFromFloatPcm(const QByteArray& rawFloatPcm, int sampleRate);
    static bool writeBpmTag(const QString& filePath, int bpm);

    Database* m_db = nullptr;
    QVector<Track> m_tracks;

    QCheckBox* m_skipExistingCheck = nullptr;
    QCheckBox* m_writeTagCheck = nullptr;
    QTableWidget* m_table = nullptr;
    QProgressBar* m_progress = nullptr;
    QLabel* m_statusLabel = nullptr;
    QPushButton* m_startBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;

    QProcess* m_proc = nullptr;
    QByteArray m_pcmBuffer;
    int m_index = 0;
    int m_updatedCount = 0;
    bool m_running = false;
    bool m_cancelled = false;
};

} // namespace honeycomb
