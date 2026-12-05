#pragma once

#include "ui/ThemeManager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFontComboBox>
#include <QPushButton>
#include <QSpinBox>

namespace honeycomb {

class AppearanceDialog : public QDialog {
    Q_OBJECT
public:
    explicit AppearanceDialog(QWidget* parent = nullptr);

    UiPreferences currentPreferences() const;

signals:
    void preferencesApplied(const UiPreferences& prefs);

private:
    void applyLive();
    void loadIntoWidgets(const UiPreferences& p);

    UiPreferences m_original;
    QString m_accentHex;

    QComboBox* m_themeCombo = nullptr;
    QPushButton* m_accentBtn = nullptr;
    QCheckBox* m_useSystemFontCheck = nullptr;
    QFontComboBox* m_fontCombo = nullptr;
    QSpinBox* m_baseFontSpin = nullptr;
    QSpinBox* m_sidebarFontSpin = nullptr;
    QSpinBox* m_tableFontSpin = nullptr;
    QComboBox* m_densityCombo = nullptr;
    QCheckBox* m_compactButtonsCheck = nullptr;
    QCheckBox* m_showMenuBarCheck = nullptr;
    QComboBox* m_thumbOrientCombo = nullptr;
    QComboBox* m_artistShapeCombo = nullptr;
    QCheckBox* m_squareCoversCheck = nullptr;
    QComboBox* m_drawerArtSideCombo = nullptr;
    QCheckBox* m_showQueueArtCheck = nullptr;
    QCheckBox* m_adaptiveTintCheck = nullptr;
    QCheckBox* m_autoTheaterCheck = nullptr;
    QSpinBox* m_autoTheaterSecSpin = nullptr;
    QCheckBox* m_autoWatchCheck = nullptr;
};

} // namespace honeycomb
