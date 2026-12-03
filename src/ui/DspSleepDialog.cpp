#include "ui/DspSleepDialog.h"

#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>
#include <cmath>

namespace honeycomb {

DspSleepDialog::DspSleepDialog(AudioEngine* audio,
                               const SleepTimerConfig& currentSleep,
                               const QString& sleepStatusText,
                               QWidget* parent)
    : QDialog(parent), m_audio(audio) {
    setWindowTitle("Playback DSP & Sleep Timer");
    resize(480, 420);

    auto* root = new QVBoxLayout(this);
    auto* tabs = new QTabWidget(this);
    root->addWidget(tabs, 1);

    // ── Tab 1: Playback DSP ────────────────────────────────────────────────
    auto* dspPage = new QWidget(this);
    auto* dspLayout = new QVBoxLayout(dspPage);
    auto* form = new QFormLayout();
    form->setSpacing(10);

    // Crossfade
    auto* cfRow = new QHBoxLayout();
    m_crossfadeSlider = new QSlider(Qt::Horizontal, this);
    m_crossfadeSlider->setRange(0, 12);
    m_crossfadeSlider->setValue(m_audio ? m_audio->crossfadeSeconds() : 0);
    m_crossfadeLabel = new QLabel(this);
    m_crossfadeLabel->setMinimumWidth(52);
    cfRow->addWidget(m_crossfadeSlider, 1);
    cfRow->addWidget(m_crossfadeLabel);
    form->addRow("Crossfade:", cfRow);

    // Playback Speed
    auto* spdRow = new QHBoxLayout();
    m_speedSlider = new QSlider(Qt::Horizontal, this);
    m_speedSlider->setRange(50, 200);
    m_speedSlider->setValue(m_audio ? static_cast<int>(std::lround(m_audio->speed() * 100.0)) : 100);
    m_speedLabel = new QLabel(this);
    m_speedLabel->setMinimumWidth(52);
    spdRow->addWidget(m_speedSlider, 1);
    spdRow->addWidget(m_speedLabel);
    form->addRow("Playback Speed:", spdRow);

    m_pitchCheck = new QCheckBox("Preserve Pitch (Time-Stretch)", this);
    m_pitchCheck->setChecked(m_audio ? m_audio->pitchCorrection() : true);
    form->addRow("", m_pitchCheck);

    // Stereo Balance
    auto* balRow = new QHBoxLayout();
    m_balanceSlider = new QSlider(Qt::Horizontal, this);
    m_balanceSlider->setRange(-100, 100);
    m_balanceSlider->setValue(m_audio ? static_cast<int>(std::lround(m_audio->stereoBalance() * 100.0)) : 0);
    m_balanceLabel = new QLabel(this);
    m_balanceLabel->setMinimumWidth(52);
    balRow->addWidget(m_balanceSlider, 1);
    balRow->addWidget(m_balanceLabel);
    form->addRow("Stereo Balance:", balRow);

    m_monoCheck = new QCheckBox("Mono Downmix (combine L+R channels)", this);
    m_monoCheck->setChecked(m_audio ? m_audio->monoDownmix() : false);
    form->addRow("", m_monoCheck);

    m_skipSilenceCheck = new QCheckBox("Skip Leading / Trailing Silence", this);
    m_skipSilenceCheck->setChecked(m_audio ? m_audio->skipSilence() : false);
    form->addRow("", m_skipSilenceCheck);

    m_replayGainCombo = new QComboBox(this);
    m_replayGainCombo->addItem("Off", 0);
    m_replayGainCombo->addItem("Track Gain", 1);
    m_replayGainCombo->addItem("Album Gain", 2);
    m_replayGainCombo->addItem("Smart Gain (Album for Albums, Track for Shuffle/Mix)", 3);
    if (m_audio) {
        m_replayGainCombo->setCurrentIndex(static_cast<int>(m_audio->replayGain()));
    }
    form->addRow("ReplayGain:", m_replayGainCombo);

    dspLayout->addLayout(form);
    dspLayout->addStretch();

    auto* dspResetRow = new QHBoxLayout();
    auto* resetDspBtn = new QPushButton("Reset DSP Defaults", this);
    dspResetRow->addWidget(resetDspBtn);
    dspResetRow->addStretch();
    dspLayout->addLayout(dspResetRow);

    tabs->addTab(dspPage, "Playback DSP");

    // ── Tab 2: Sleep Timer ─────────────────────────────────────────────────
    auto* sleepPage = new QWidget(this);
    auto* sleepLayout = new QVBoxLayout(sleepPage);

    m_sleepStatusLabel = new QLabel(sleepStatusText.isEmpty() ? "Sleep Timer is currently off." : sleepStatusText, this);
    m_sleepStatusLabel->setStyleSheet("font-weight: 600; padding: 6px 8px; border-radius: 6px; background: rgba(255,255,255,0.06);");
    sleepLayout->addWidget(m_sleepStatusLabel);

    auto* triggerGroup = new QGroupBox("Stop Trigger", this);
    auto* trigLayout = new QVBoxLayout(triggerGroup);

    auto* minRow = new QHBoxLayout();
    m_minutesRadio = new QRadioButton("After", this);
    m_minutesSpin = new QSpinBox(this);
    m_minutesSpin->setRange(1, 480);
    m_minutesSpin->setValue(qMax(1, currentSleep.minutes));
    m_minutesSpin->setSuffix(" minutes");
    minRow->addWidget(m_minutesRadio);
    minRow->addWidget(m_minutesSpin);
    minRow->addStretch();
    trigLayout->addLayout(minRow);

    auto* trkRow = new QHBoxLayout();
    m_tracksRadio = new QRadioButton("After", this);
    m_tracksSpin = new QSpinBox(this);
    m_tracksSpin->setRange(1, 50);
    m_tracksSpin->setValue(qMax(1, currentSleep.trackCount));
    m_tracksSpin->setSuffix(" track(s)");
    trkRow->addWidget(m_tracksRadio);
    trkRow->addWidget(m_tracksSpin);
    trkRow->addStretch();
    trigLayout->addLayout(trkRow);

    if (currentSleep.afterTracksMode) m_tracksRadio->setChecked(true);
    else m_minutesRadio->setChecked(true);

    sleepLayout->addWidget(triggerGroup);

    auto* optGroup = new QGroupBox("When Timer Expires", this);
    auto* optForm = new QFormLayout(optGroup);
    m_fadeOutCheck = new QCheckBox("Smooth 10-second volume fade-out before stopping", this);
    m_fadeOutCheck->setChecked(currentSleep.fadeOut);
    optForm->addRow(m_fadeOutCheck);

    m_postActionCombo = new QComboBox(this);
    m_postActionCombo->addItem("Pause Playback", 0);
    m_postActionCombo->addItem("Stop Playback", 1);
    m_postActionCombo->addItem("Quit Honeycomb", 2);
    m_postActionCombo->setCurrentIndex(qBound(0, currentSleep.postAction, 2));
    optForm->addRow("Action:", m_postActionCombo);
    sleepLayout->addWidget(optGroup);

    auto* sleepBtns = new QHBoxLayout();
    auto* startSleepBtn = new QPushButton("Start Sleep Timer", this);
    auto* cancelSleepBtn = new QPushButton("Cancel Timer", this);
    sleepBtns->addWidget(startSleepBtn);
    sleepBtns->addWidget(cancelSleepBtn);
    sleepBtns->addStretch();
    sleepLayout->addLayout(sleepBtns);
    sleepLayout->addStretch();

    tabs->addTab(sleepPage, "Sleep Timer");

    // Bottom close button
    auto* bottom = new QHBoxLayout();
    bottom->addStretch();
    auto* closeBtn = new QPushButton("Close", this);
    bottom->addWidget(closeBtn);
    root->addLayout(bottom);

    syncLabels();

    connect(m_crossfadeSlider, &QSlider::valueChanged, this, [this](int val) {
        if (m_audio) m_audio->setCrossfadeSeconds(val);
        syncLabels();
        emit dspChanged();
    });
    connect(m_speedSlider, &QSlider::valueChanged, this, [this](int val) {
        if (m_audio) m_audio->setSpeed(val / 100.0);
        syncLabels();
        emit dspChanged();
    });
    connect(m_pitchCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_audio) m_audio->setPitchCorrection(on);
        emit dspChanged();
    });
    connect(m_balanceSlider, &QSlider::valueChanged, this, [this](int val) {
        if (m_audio) m_audio->setStereoBalance(val / 100.0);
        syncLabels();
        emit dspChanged();
    });
    connect(m_monoCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_audio) m_audio->setMonoDownmix(on);
        m_balanceSlider->setEnabled(!on);
        emit dspChanged();
    });
    connect(m_skipSilenceCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_audio) m_audio->setSkipSilence(on);
        emit dspChanged();
    });
    connect(m_replayGainCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (m_audio) m_audio->setReplayGain(static_cast<AudioEngine::ReplayGainMode>(idx));
        emit dspChanged();
    });
    connect(resetDspBtn, &QPushButton::clicked, this, &DspSleepDialog::resetAllDsp);

    connect(startSleepBtn, &QPushButton::clicked, this, [this]() {
        SleepTimerConfig cfg = sleepConfig();
        cfg.enabled = true;
        emit sleepTimerConfigured(cfg);
        m_sleepStatusLabel->setText(cfg.afterTracksMode
                                        ? QString("Active: Sleep after %1 track(s)%2").arg(cfg.trackCount).arg(cfg.fadeOut ? " (with fade-out)" : "")
                                        : QString("Active: Sleep in %1 minute(s)%2").arg(cfg.minutes).arg(cfg.fadeOut ? " (with fade-out)" : ""));
    });
    connect(cancelSleepBtn, &QPushButton::clicked, this, [this]() {
        emit sleepTimerCancelled();
        m_sleepStatusLabel->setText("Sleep Timer is currently off.");
    });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
}

SleepTimerConfig DspSleepDialog::sleepConfig() const {
    SleepTimerConfig cfg;
    cfg.afterTracksMode = m_tracksRadio->isChecked();
    cfg.minutes = m_minutesSpin->value();
    cfg.trackCount = m_tracksSpin->value();
    cfg.fadeOut = m_fadeOutCheck->isChecked();
    cfg.postAction = m_postActionCombo->currentData().toInt();
    return cfg;
}

void DspSleepDialog::syncLabels() {
    const int cf = m_crossfadeSlider->value();
    m_crossfadeLabel->setText(cf == 0 ? "Off" : QString("%1s").arg(cf));

    m_speedLabel->setText(QString("%1x").arg(m_speedSlider->value() / 100.0, 0, 'f', 2));

    const int bal = m_balanceSlider->value();
    if (bal == 0) m_balanceLabel->setText("Center");
    else if (bal < 0) m_balanceLabel->setText(QString("L %1%").arg(-bal));
    else m_balanceLabel->setText(QString("R %1%").arg(bal));
    m_balanceSlider->setEnabled(!m_monoCheck->isChecked());
}

void DspSleepDialog::resetAllDsp() {
    m_crossfadeSlider->setValue(0);
    m_speedSlider->setValue(100);
    m_pitchCheck->setChecked(true);
    m_balanceSlider->setValue(0);
    m_monoCheck->setChecked(false);
    m_skipSilenceCheck->setChecked(false);
    m_replayGainCombo->setCurrentIndex(2);
    syncLabels();
    emit dspChanged();
}

} // namespace honeycomb
