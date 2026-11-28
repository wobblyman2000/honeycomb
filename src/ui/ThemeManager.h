#pragma once

#include <QApplication>
#include <QColor>
#include <QString>

namespace honeycomb {

struct UiPreferences {
    QString themeId = "honeycomb_dark";
    QString accentHex = "#f5a623";
    QString fontFamily; // empty = System Default
    int baseFontSizePt = 10;
    int sidebarFontSizePt = 10;
    int tableFontSizePt = 10;
    int tableRowHeightPx = 28; // 24 = Compact, 28 = Comfortable, 34 = Spacious
    bool compactButtons = false;
    bool showMenuBar = true;
    bool thumbBrowserVertical = true;
    bool squareArtistPictures = true;
    bool squareAlbumCovers = true;
    QString drawerArtSide = "left"; // "left" or "right"
    bool showQueueArtwork = true;
    bool autoTheaterMode = false;
    int autoTheaterSeconds = 30;
    bool adaptivePanelTint = true;
};

class ThemeManager {
public:
    static QString currentThemeId();
    static QString currentAccentHex();

    static UiPreferences loadPreferences();
    static void savePreferences(const UiPreferences& prefs);
    static void applyPreferences(QApplication* app, const UiPreferences& prefs);

    static void applyTheme(QApplication* app, const QString& themeId, const QString& accentHex);
    static void applySavedTheme(QApplication* app);
};

} // namespace honeycomb
