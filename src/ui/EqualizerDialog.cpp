#include "EqualizerDialog.h"

#include <QHBoxLayout>
#include <QInputDialog>
#include <QMap>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

namespace honeycomb {

namespace {

const QMap<QString, QVector<double>>& builtInPresets() {
    static const QMap<QString, QVector<double>> presets = {
        {"Flat",       { 0,  0,  0,  0,  0,  0,  0,  0,  0,  0}},
        {"Bass Boost", { 6,  5,  4,  2,  0,  0,  0,  0,  1,  1}},
        {"Rock",       { 4,  3,  1, -1, -1,  1,  3,  4,  4,  3}},
        {"Pop",        {-1,  1,  3,  4,  3,  0, -1, -1,  1,  2}},
        {"Jazz",       { 3,  2,  1,  2, -1, -1,  0,  1,  2,  3}},
        {"Classical",  { 4,  3,  2,  1, -1, -1,  0,  2,  3,  4}},
        {"Vocal",      {-2, -2, -1,  2,  4,  4,  3,  1,  0, -1}},
        {"Acoustic",   { 3,  2,  1,  1,  2,  1,  2,  3,  2,  1}},
        {"Electronic", { 5,  4,  1,  0, -2,  1,  2,  3,  4,  5}},
        {"Loudness",   { 5,  3,  0, -1, -2, -1,  0,  2,  4,  5}}
    };
    return presets;
}

} // namespace

EqualizerDialog::EqualizerDialog(AudioEngine* audio, QWidget* parent)
    : QDialog(parent), m_audio(audio) {
    setWindowTitle("10-Band Equalizer");
    resize(660, 340);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto* topRow = new QHBoxLayout();
    m_enableCheck = new QCheckBox("Enable Equalizer", this);
    m_enableCheck->setChecked(m_audio ? m_audio->equalizerEnabled() : false);

    m_presetCombo = new QComboBox(this);
    for (auto it = builtInPresets().begin(); it != builtInPresets().end(); ++it) {
        m_presetCombo->addItem(it.key());
    }
    QSettings s("Honeycomb", "Honeycomb");
    s.beginGroup("eq/customPresets");
    for (const QString& key : s.childKeys()) {
        if (m_presetCombo->findText(key) < 0) m_presetCombo->addItem(key);
    }
    s.endGroup();

    auto* savePresetBtn = new QPushButton("Save Preset...", this);
    auto* resetBtn = new QPushButton("Flat", this);

    topRow->addWidget(m_enableCheck);
    topRow->addSpacing(12);
    topRow->addWidget(new QLabel("Preset:", this));
    topRow->addWidget(m_presetCombo, 1);
    topRow->addWidget(savePresetBtn);
    topRow->addWidget(resetBtn);
    root->addLayout(topRow);

    m_autoGenreCheck = new QCheckBox("Auto-load matching EQ preset by Track Genre (e.g. Rock, Jazz, Classical, Electronic, Pop, Acoustic, or custom genre preset)", this);
    m_autoGenreCheck->setChecked(s.value("eq/autoByGenre", false).toBool());
    connect(m_autoGenreCheck, &QCheckBox::toggled, this, [](bool on) {
        QSettings("Honeycomb", "Honeycomb").setValue("eq/autoByGenre", on);
    });
    root->addWidget(m_autoGenreCheck);

    auto* slidersRow = new QHBoxLayout();
    slidersRow->setSpacing(8);

    auto addBandCol = [&](const QString& label, double initDb, QSlider*& outSlider, QLabel*& outVal) {
        auto* col = new QVBoxLayout();
        outVal = new QLabel(QString("%1 dB").arg(initDb, 0, 'f', 1), this);
        outVal->setAlignment(Qt::AlignCenter);
        outVal->setStyleSheet("color: #f5a623; font-size: 11px;");

        outSlider = new QSlider(Qt::Vertical, this);
        outSlider->setRange(-120, 120); // tenths of dB
        outSlider->setValue(static_cast<int>(initDb * 10.0));
        outSlider->setTickPosition(QSlider::TicksBothSides);
        outSlider->setTickInterval(60);

        auto* freqLbl = new QLabel(label, this);
        freqLbl->setAlignment(Qt::AlignCenter);
        freqLbl->setStyleSheet("color: #c4c8d4; font-size: 11px; font-weight: 600;");

        col->addWidget(outVal);
        col->addWidget(outSlider, 1, Qt::AlignHCenter);
        col->addWidget(freqLbl);
        slidersRow->addLayout(col, 1);
    };

    const double curPre = m_audio ? m_audio->equalizerPreamp() : 0.0;
    addBandCol("Preamp", curPre, m_preampSlider, m_preampLabel);
    slidersRow->addSpacing(12);

    static const char* freqLabels[10] = {"31", "62", "125", "250", "500", "1k", "2k", "4k", "8k", "16k"};
    const QVector<double> curBands = m_audio ? m_audio->equalizerBands() : QVector<double>(10, 0.0);
    for (int i = 0; i < 10; ++i) {
        QSlider* sl = nullptr;
        QLabel* lbl = nullptr;
        addBandCol(freqLabels[i], i < curBands.size() ? curBands[i] : 0.0, sl, lbl);
        m_bandSliders.append(sl);
        m_bandLabels.append(lbl);
        connect(sl, &QSlider::valueChanged, this, [this, lbl](int val) {
            lbl->setText(QString("%1 dB").arg(val / 10.0, 0, 'f', 1));
            applyCurrentToEngine();
        });
    }

    root->addLayout(slidersRow, 1);

    auto* bottomRow = new QHBoxLayout();
    auto* closeBtn = new QPushButton("Close", this);
    bottomRow->addStretch();
    bottomRow->addWidget(closeBtn);
    root->addLayout(bottomRow);

    connect(m_preampSlider, &QSlider::valueChanged, this, [this](int val) {
        m_preampLabel->setText(QString("%1 dB").arg(val / 10.0, 0, 'f', 1));
        applyCurrentToEngine();
    });
    connect(m_enableCheck, &QCheckBox::toggled, this, [this](bool) { applyCurrentToEngine(); });
    connect(m_presetCombo, &QComboBox::textActivated, this, &EqualizerDialog::loadPreset);
    connect(savePresetBtn, &QPushButton::clicked, this, &EqualizerDialog::saveCustomPreset);
    connect(resetBtn, &QPushButton::clicked, this, [this]() { loadPreset("Flat"); });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
}

void EqualizerDialog::applyCurrentToEngine() {
    if (!m_audio) return;
    QVector<double> bands;
    bands.reserve(10);
    for (QSlider* sl : m_bandSliders) bands.append(sl->value() / 10.0);
    m_audio->setEqualizer(m_enableCheck->isChecked(), m_preampSlider->value() / 10.0, bands);
    saveSettings();
}

void EqualizerDialog::loadPreset(const QString& name) {
    QVector<double> vals;
    if (builtInPresets().contains(name)) {
        vals = builtInPresets().value(name);
    } else {
        QSettings s("Honeycomb", "Honeycomb");
        const QStringList parts = s.value("eq/customPresets/" + name).toStringList();
        for (const QString& p : parts) vals.append(p.toDouble());
    }
    if (vals.size() != 10) return;

    for (int i = 0; i < 10; ++i) {
        m_bandSliders[i]->blockSignals(true);
        m_bandSliders[i]->setValue(static_cast<int>(vals[i] * 10.0));
        m_bandLabels[i]->setText(QString("%1 dB").arg(vals[i], 0, 'f', 1));
        m_bandSliders[i]->blockSignals(false);
    }
    applyCurrentToEngine();
}

void EqualizerDialog::saveCustomPreset() {
    bool ok = false;
    const QString name = QInputDialog::getText(this, "Save EQ Preset", "Preset name:", QLineEdit::Normal, "", &ok).trimmed();
    if (!ok || name.isEmpty()) return;

    QStringList vals;
    for (QSlider* sl : m_bandSliders) vals.append(QString::number(sl->value() / 10.0, 'f', 1));
    QSettings s("Honeycomb", "Honeycomb");
    s.setValue("eq/customPresets/" + name, vals);
    if (m_presetCombo->findText(name) < 0) m_presetCombo->addItem(name);
    m_presetCombo->setCurrentText(name);
}

void EqualizerDialog::saveSettings() const {
    QSettings s("Honeycomb", "Honeycomb");
    s.setValue("eq/enabled", m_enableCheck->isChecked());
    s.setValue("eq/preamp", m_preampSlider->value() / 10.0);
    QStringList vals;
    for (QSlider* sl : m_bandSliders) vals.append(QString::number(sl->value() / 10.0, 'f', 1));
    s.setValue("eq/bands", vals);
}

void EqualizerDialog::applySavedEqualizer(AudioEngine* audio) {
    if (!audio) return;
    QSettings s("Honeycomb", "Honeycomb");
    const bool enabled = s.value("eq/enabled", false).toBool();
    const double preamp = s.value("eq/preamp", 0.0).toDouble();
    const QStringList parts = s.value("eq/bands").toStringList();
    QVector<double> bands(10, 0.0);
    for (int i = 0; i < 10 && i < parts.size(); ++i) {
        bands[i] = parts[i].toDouble();
    }
    audio->setEqualizer(enabled, preamp, bands);
}

QString EqualizerDialog::applyPresetForGenre(AudioEngine* audio, const QString& trackGenre) {
    if (!audio || trackGenre.trimmed().isEmpty()) return {};
    QSettings s("Honeycomb", "Honeycomb");
    if (!s.value("eq/autoByGenre", false).toBool()) return {};

    // Split multi-value genres ("Rock; Classic Rock")
    QStringList genres;
    for (const QString& part : trackGenre.split(';', Qt::SkipEmptyParts)) {
        const QString g = part.trimmed();
        if (!g.isEmpty()) genres.append(g);
    }
    if (genres.isEmpty()) return {};

    const double preamp = s.value("eq/preamp", 0.0).toDouble();

    // 1. Check custom user presets first (exact or substring match)
    s.beginGroup("eq/customPresets");
    const QStringList customKeys = s.childKeys();
    for (const QString& g : genres) {
        for (const QString& key : customKeys) {
            if (g.compare(key, Qt::CaseInsensitive) == 0 || g.contains(key, Qt::CaseInsensitive)) {
                const QStringList parts = s.value(key).toStringList();
                QVector<double> bands(10, 0.0);
                for (int i = 0; i < 10 && i < parts.size(); ++i) bands[i] = parts[i].toDouble();
                s.endGroup();
                audio->setEqualizer(true, preamp, bands);
                return key;
            }
        }
    }
    s.endGroup();

    // 2. Check built-in presets (handles e.g. "Hard Rock" -> "Rock", "Smooth Jazz" -> "Jazz", "Synthpop" -> "Pop")
    const auto& presets = builtInPresets();
    for (const QString& g : genres) {
        const QString gl = g.toLower();
        for (auto it = presets.begin(); it != presets.end(); ++it) {
            if (it.key() == "Flat" || it.key() == "Loudness" || it.key() == "Bass Boost") continue;
            if (gl.contains(it.key().toLower())) {
                audio->setEqualizer(true, preamp, it.value());
                return it.key();
            }
        }
        if (gl.contains("hip-hop") || gl.contains("hip hop") || gl.contains("rap") || gl.contains("edm") || gl.contains("dance") || gl.contains("house")) {
            audio->setEqualizer(true, preamp, presets.value("Bass Boost"));
            return "Bass Boost";
        }
        if (gl.contains("metal") || gl.contains("punk") || gl.contains("grunge") || gl.contains("alt")) {
            audio->setEqualizer(true, preamp, presets.value("Rock"));
            return "Rock";
        }
        if (gl.contains("folk") || gl.contains("country") || gl.contains("unplugged")) {
            audio->setEqualizer(true, preamp, presets.value("Acoustic"));
            return "Acoustic";
        }
    }
    return {};
}

} // namespace honeycomb
