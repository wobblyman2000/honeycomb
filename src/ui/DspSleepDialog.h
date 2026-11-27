#pragma once

#include "audio/AudioEngine.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QRadioButton>
#include <QSlider>
#include <QSpinBox>

namespace honeycomb {

struct SleepTimerConfig {
    bool enabled = false;
    bool afterTracksMode = false;
    int minutes = 30;
    int trackCount = 1;
    bool fadeOut = true;
    int postAction = 0; // 0 = Pause, 1 = Stop, 2 = Quit Honeycomb
};

class DspSleepDialog : public QDialog {
    Q_OBJECT
public:
    explicit DspSleepDialog(AudioEngine* audio,
                            const SleepTimerConfig& currentSleep,
                            const QString& sleepStatusText,
                            QWidget* parent = nullptr);

    SleepTimerConfig sleepConfig() const;

signals:
    void sleepTimerConfigured(const SleepTimerConfig& cfg);
    void sleepTimerCancelled();
    void dspChanged();

private:
    void syncLabels();
    void resetAllDsp();

    AudioEngine* m_audio = nullptr;

    // DSP widgets
    QSlider* m_crossfadeSlider = nullptr;
    QLabel* m_crossfadeLabel = nullptr;
    QSlider* m_speedSlider = nullptr;
    QLabel* m_speedLabel = nullptr;
    QCheckBox* m_pitchCheck = nullptr;
    QCheckBox* m_skipSilenceCheck = nullptr;
    QComboBox* m_replayGainCombo = nullptr;
    QSlider* m_balanceSlider = nullptr;
    QLabel* m_balanceLabel = nullptr;
    QCheckBox* m_monoCheck = nullptr;

    // Sleep Timer widgets
    QLabel* m_sleepStatusLabel = nullptr;
    QRadioButton* m_minutesRadio = nullptr;
    QSpinBox* m_minutesSpin = nullptr;
    QRadioButton* m_tracksRadio = nullptr;
    QSpinBox* m_tracksSpin = nullptr;
    QCheckBox* m_fadeOutCheck = nullptr;
    QComboBox* m_postActionCombo = nullptr;
};

} // namespace honeycomb
