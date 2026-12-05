#include "ui/AppearanceDialog.h"

#include <QApplication>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSettings>
#include <QVBoxLayout>

namespace honeycomb {

AppearanceDialog::AppearanceDialog(QWidget* parent)
    : QDialog(parent), m_original(ThemeManager::loadPreferences()) {
    setWindowTitle("UI & Font Preferences");
    resize(480, 430);

    auto* root = new QVBoxLayout(this);

    // ── Theme & Accent ─────────────────────────────────────────────────────
    auto* themeGroup = new QGroupBox("Theme & Colors", this);
    auto* themeForm = new QFormLayout(themeGroup);

    m_themeCombo = new QComboBox(this);
    m_themeCombo->addItem("Honeycomb Dark", "honeycomb_dark");
    m_themeCombo->addItem("OLED Black", "oled_black");
    m_themeCombo->addItem("Midnight Blue", "midnight_blue");
    m_themeCombo->addItem("Clean Light", "clean_light");
    themeForm->addRow("Color Theme:", m_themeCombo);

    m_accentBtn = new QPushButton("Choose Accent Color...", this);
    themeForm->addRow("Accent Color:", m_accentBtn);
    root->addWidget(themeGroup);

    // ── Fonts & Typography ─────────────────────────────────────────────────
    auto* fontGroup = new QGroupBox("Fonts & Sizing (Live Preview)", this);
    auto* fontForm = new QFormLayout(fontGroup);

    m_useSystemFontCheck = new QCheckBox("Use System Default Font", this);
    fontForm->addRow("", m_useSystemFontCheck);

    m_fontCombo = new QFontComboBox(this);
    fontForm->addRow("Font Family:", m_fontCombo);

    m_baseFontSpin = new QSpinBox(this);
    m_baseFontSpin->setRange(7, 18);
    m_baseFontSpin->setSuffix(" pt");
    fontForm->addRow("Base UI Font Size:", m_baseFontSpin);

    m_sidebarFontSpin = new QSpinBox(this);
    m_sidebarFontSpin->setRange(7, 18);
    m_sidebarFontSpin->setSuffix(" pt");
    fontForm->addRow("Sidebar Font Size:", m_sidebarFontSpin);

    m_tableFontSpin = new QSpinBox(this);
    m_tableFontSpin->setRange(7, 18);
    m_tableFontSpin->setSuffix(" pt");
    fontForm->addRow("Track List Font Size:", m_tableFontSpin);

    root->addWidget(fontGroup);

    // ── Spacing & Density ──────────────────────────────────────────────────
    auto* densGroup = new QGroupBox("Layout Density", this);
    auto* densForm = new QFormLayout(densGroup);

    m_densityCombo = new QComboBox(this);
    m_densityCombo->addItem("Compact (24 px rows)", 24);
    m_densityCombo->addItem("Comfortable (28 px rows)", 28);
    m_densityCombo->addItem("Spacious (34 px rows)", 34);
    densForm->addRow("Track List Row Height:", m_densityCombo);

    m_compactButtonsCheck = new QCheckBox("Compact buttons & controls (prevents label clipping)", this);
    densForm->addRow("", m_compactButtonsCheck);
    root->addWidget(densGroup);

    // ── Layout & Artwork Style (MusicBee-style) ───────────────────────────
    auto* styleGroup = new QGroupBox("Layout & Artwork Style", this);
    auto* styleForm = new QFormLayout(styleGroup);

    m_showMenuBarCheck = new QCheckBox("Show Top Menu Bar (File / Edit / View / Controls / Tools / Help)", this);
    styleForm->addRow("", m_showMenuBarCheck);

    m_thumbOrientCombo = new QComboBox(this);
    m_thumbOrientCombo->addItem("Vertical (Left Panel)", true);
    m_thumbOrientCombo->addItem("Horizontal (Top Strip)", false);
    styleForm->addRow("Thumbnail Browser:", m_thumbOrientCombo);

    m_artistShapeCombo = new QComboBox(this);
    m_artistShapeCombo->addItem("Square (Classic Media)", true);
    m_artistShapeCombo->addItem("Round (Circular Portrait)", false);
    styleForm->addRow("Artist Pictures:", m_artistShapeCombo);

    m_squareCoversCheck = new QCheckBox("Square Album Covers (no rounded corners, like real CDs/vinyl)", this);
    styleForm->addRow("", m_squareCoversCheck);

    m_drawerArtSideCombo = new QComboBox(this);
    m_drawerArtSideCombo->addItem("Left Side (MusicBee Style)", "left");
    m_drawerArtSideCombo->addItem("Right Side", "right");
    styleForm->addRow("Album Drawer Artwork:", m_drawerArtSideCombo);

    m_showQueueArtCheck = new QCheckBox("Show album artwork before each track in the Queue", this);
    styleForm->addRow("", m_showQueueArtCheck);

    m_adaptiveTintCheck = new QCheckBox("Adaptive panel colors (tint Album Drawer & Now Playing from album cover)", this);
    styleForm->addRow("", m_adaptiveTintCheck);

    auto* theaterRow = new QHBoxLayout();
    m_autoTheaterCheck = new QCheckBox("Auto-start Theater Mode after", this);
    m_autoTheaterSecSpin = new QSpinBox(this);
    m_autoTheaterSecSpin->setRange(5, 300);
    m_autoTheaterSecSpin->setSuffix(" sec of playback");
    theaterRow->addWidget(m_autoTheaterCheck);
    theaterRow->addWidget(m_autoTheaterSecSpin);
    theaterRow->addStretch();
    styleForm->addRow("", theaterRow);

    m_autoWatchCheck = new QCheckBox("Auto-watch library folders for new or changed audio files", this);
    m_autoWatchCheck->setChecked(QSettings("Honeycomb", "Honeycomb").value("library/autoWatch", true).toBool());
    styleForm->addRow("", m_autoWatchCheck);

    root->addWidget(styleGroup);

    // ── Buttons ────────────────────────────────────────────────────────────
    auto* bottomRow = new QHBoxLayout();
    auto* resetBtn = new QPushButton("Reset Defaults", this);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    bottomRow->addWidget(resetBtn);
    bottomRow->addStretch();
    bottomRow->addWidget(buttons);
    root->addLayout(bottomRow);

    loadIntoWidgets(m_original);

    connect(m_accentBtn, &QPushButton::clicked, this, [this]() {
        const QColor picked = QColorDialog::getColor(QColor(m_accentHex), this, "Choose Accent Color");
        if (picked.isValid()) {
            m_accentHex = picked.name();
            m_accentBtn->setText("Accent: " + m_accentHex);
            applyLive();
        }
    });
    connect(m_themeCombo, &QComboBox::currentIndexChanged, this, [this]() { applyLive(); });
    connect(m_useSystemFontCheck, &QCheckBox::toggled, this, [this](bool sys) {
        m_fontCombo->setEnabled(!sys);
        applyLive();
    });
    connect(m_fontCombo, &QFontComboBox::currentFontChanged, this, [this]() { applyLive(); });
    connect(m_baseFontSpin, &QSpinBox::valueChanged, this, [this]() { applyLive(); });
    connect(m_sidebarFontSpin, &QSpinBox::valueChanged, this, [this]() { applyLive(); });
    connect(m_tableFontSpin, &QSpinBox::valueChanged, this, [this]() { applyLive(); });
    connect(m_densityCombo, &QComboBox::currentIndexChanged, this, [this]() { applyLive(); });
    connect(m_compactButtonsCheck, &QCheckBox::toggled, this, [this]() { applyLive(); });
    connect(m_showMenuBarCheck, &QCheckBox::toggled, this, [this]() { applyLive(); });
    connect(m_thumbOrientCombo, &QComboBox::currentIndexChanged, this, [this]() { applyLive(); });
    connect(m_artistShapeCombo, &QComboBox::currentIndexChanged, this, [this]() { applyLive(); });
    connect(m_squareCoversCheck, &QCheckBox::toggled, this, [this]() { applyLive(); });
    connect(m_drawerArtSideCombo, &QComboBox::currentIndexChanged, this, [this]() { applyLive(); });
    connect(m_showQueueArtCheck, &QCheckBox::toggled, this, [this]() { applyLive(); });
    connect(m_adaptiveTintCheck, &QCheckBox::toggled, this, [this]() { applyLive(); });
    connect(m_autoTheaterCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_autoTheaterSecSpin->setEnabled(on);
        applyLive();
    });
    connect(m_autoTheaterSecSpin, &QSpinBox::valueChanged, this, [this]() { applyLive(); });

    connect(resetBtn, &QPushButton::clicked, this, [this]() {
        UiPreferences def;
        loadIntoWidgets(def);
        if (m_autoWatchCheck) m_autoWatchCheck->setChecked(true);
        applyLive();
    });

    connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
        if (m_autoWatchCheck) {
            QSettings("Honeycomb", "Honeycomb").setValue("library/autoWatch", m_autoWatchCheck->isChecked());
        }
        const UiPreferences p = currentPreferences();
        ThemeManager::savePreferences(p);
        ThemeManager::applyPreferences(qApp, p);
        emit preferencesApplied(p);
        accept();
    });

    connect(buttons, &QDialogButtonBox::rejected, this, [this]() {
        ThemeManager::applyPreferences(qApp, m_original);
        emit preferencesApplied(m_original);
        reject();
    });
}

void AppearanceDialog::loadIntoWidgets(const UiPreferences& p) {
    m_accentHex = p.accentHex.isEmpty() ? "#f5a623" : p.accentHex;
    m_accentBtn->setText("Accent: " + m_accentHex);

    const int themeIdx = m_themeCombo->findData(p.themeId);
    m_themeCombo->setCurrentIndex(themeIdx >= 0 ? themeIdx : 0);

    const bool useSys = p.fontFamily.trimmed().isEmpty();
    m_useSystemFontCheck->setChecked(useSys);
    m_fontCombo->setEnabled(!useSys);
    if (!useSys) {
        m_fontCombo->setCurrentFont(QFont(p.fontFamily));
    }

    m_baseFontSpin->setValue(p.baseFontSizePt);
    m_sidebarFontSpin->setValue(p.sidebarFontSizePt);
    m_tableFontSpin->setValue(p.tableFontSizePt);

    int densIdx = m_densityCombo->findData(p.tableRowHeightPx);
    if (densIdx < 0) densIdx = 1;
    m_densityCombo->setCurrentIndex(densIdx);

    m_compactButtonsCheck->setChecked(p.compactButtons);
    m_showMenuBarCheck->setChecked(p.showMenuBar);
    m_thumbOrientCombo->setCurrentIndex(p.thumbBrowserVertical ? 0 : 1);
    m_artistShapeCombo->setCurrentIndex(p.squareArtistPictures ? 0 : 1);
    m_squareCoversCheck->setChecked(p.squareAlbumCovers);
    m_drawerArtSideCombo->setCurrentIndex(p.drawerArtSide == "right" ? 1 : 0);
    m_showQueueArtCheck->setChecked(p.showQueueArtwork);
    m_adaptiveTintCheck->setChecked(p.adaptivePanelTint);
    m_autoTheaterCheck->setChecked(p.autoTheaterMode);
    m_autoTheaterSecSpin->setValue(p.autoTheaterSeconds);
    m_autoTheaterSecSpin->setEnabled(p.autoTheaterMode);
}

UiPreferences AppearanceDialog::currentPreferences() const {
    UiPreferences p;
    p.themeId = m_themeCombo->currentData().toString();
    p.accentHex = m_accentHex;
    p.fontFamily = m_useSystemFontCheck->isChecked() ? QString() : m_fontCombo->currentFont().family();
    p.baseFontSizePt = m_baseFontSpin->value();
    p.sidebarFontSizePt = m_sidebarFontSpin->value();
    p.tableFontSizePt = m_tableFontSpin->value();
    p.tableRowHeightPx = m_densityCombo->currentData().toInt();
    p.compactButtons = m_compactButtonsCheck->isChecked();
    p.showMenuBar = m_showMenuBarCheck->isChecked();
    p.thumbBrowserVertical = m_thumbOrientCombo->currentData().toBool();
    p.squareArtistPictures = m_artistShapeCombo->currentData().toBool();
    p.squareAlbumCovers = m_squareCoversCheck->isChecked();
    p.drawerArtSide = m_drawerArtSideCombo->currentData().toString();
    p.showQueueArtwork = m_showQueueArtCheck->isChecked();
    p.adaptivePanelTint = m_adaptiveTintCheck->isChecked();
    p.autoTheaterMode = m_autoTheaterCheck->isChecked();
    p.autoTheaterSeconds = m_autoTheaterSecSpin->value();
    return p;
}

void AppearanceDialog::applyLive() {
    const UiPreferences p = currentPreferences();
    ThemeManager::applyPreferences(qApp, p);
    emit preferencesApplied(p);
}

} // namespace honeycomb
