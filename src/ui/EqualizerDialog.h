#pragma once

#include "audio/AudioEngine.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QSlider>
#include <QVector>

namespace honeycomb {

class EqualizerDialog : public QDialog {
    Q_OBJECT
public:
    explicit EqualizerDialog(AudioEngine* audio, QWidget* parent = nullptr);

    static void applySavedEqualizer(AudioEngine* audio);
    static QString applyPresetForGenre(AudioEngine* audio, const QString& trackGenre);

private:
    void applyCurrentToEngine();
    void loadPreset(const QString& name);
    void saveCustomPreset();
    void saveSettings() const;

    AudioEngine* m_audio = nullptr;
    QCheckBox* m_enableCheck = nullptr;
    QCheckBox* m_autoGenreCheck = nullptr;
    QComboBox* m_presetCombo = nullptr;
    QSlider* m_preampSlider = nullptr;
    QLabel* m_preampLabel = nullptr;
    QVector<QSlider*> m_bandSliders;
    QVector<QLabel*> m_bandLabels;
};

} // namespace honeycomb
