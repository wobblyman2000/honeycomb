#pragma once

#include "core/Track.h"

#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QVector>

namespace honeycomb {

class ConvertDialog : public QDialog {
    Q_OBJECT
public:
    explicit ConvertDialog(const QVector<Track>& tracks, QWidget* parent = nullptr);
    ~ConvertDialog() override;

private:
    void startConversion();
    void convertNext();

    QVector<Track> m_tracks;
    int m_index = 0;
    int m_succeeded = 0;
    int m_failed = 0;
    QProcess* m_proc = nullptr;

    QComboBox* m_formatCombo = nullptr;
    QComboBox* m_bitrateCombo = nullptr;
    QLineEdit* m_destDirEdit = nullptr;
    QProgressBar* m_progress = nullptr;
    QLabel* m_statusLabel = nullptr;
    QPushButton* m_startBtn = nullptr;
    QPushButton* m_closeBtn = nullptr;
};

} // namespace honeycomb
