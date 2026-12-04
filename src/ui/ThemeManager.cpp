#include "ui/ThemeManager.h"

#include <QFont>
#include <QPalette>
#include <QSettings>

namespace honeycomb {

QString ThemeManager::currentThemeId() {
    return QSettings("Honeycomb", "Honeycomb").value("ui/themeId", "honeycomb_dark").toString();
}

QString ThemeManager::currentAccentHex() {
    return QSettings("Honeycomb", "Honeycomb").value("ui/accentHex", "#f5a623").toString();
}

UiPreferences ThemeManager::loadPreferences() {
    QSettings s("Honeycomb", "Honeycomb");
    UiPreferences p;
    p.themeId = s.value("ui/themeId", "honeycomb_dark").toString();
    p.accentHex = s.value("ui/accentHex", "#f5a623").toString();
    p.fontFamily = s.value("ui/fontFamily", "").toString();
    p.baseFontSizePt = qBound(7, s.value("ui/baseFontSizePt", 10).toInt(), 18);
    p.sidebarFontSizePt = qBound(7, s.value("ui/sidebarFontSizePt", 10).toInt(), 18);
    p.tableFontSizePt = qBound(7, s.value("ui/tableFontSizePt", 10).toInt(), 18);
    p.tableRowHeightPx = qBound(20, s.value("ui/tableRowHeightPx", 28).toInt(), 44);
    p.compactButtons = s.value("ui/compactButtons", false).toBool();
    p.showMenuBar = s.value("ui/showMenuBar", true).toBool();
    p.thumbBrowserVertical = s.value("ui/thumbBrowserVertical", true).toBool();
    p.squareArtistPictures = s.value("ui/squareArtistPictures", true).toBool();
    p.squareAlbumCovers = s.value("ui/squareAlbumCovers", true).toBool();
    p.drawerArtSide = s.value("ui/drawerArtSide", "left").toString();
    p.showQueueArtwork = s.value("ui/showQueueArtwork", true).toBool();
    p.autoTheaterMode = s.value("ui/autoTheaterMode", false).toBool();
    p.autoTheaterSeconds = qBound(5, s.value("ui/autoTheaterSeconds", 30).toInt(), 300);
    p.adaptivePanelTint = s.value("ui/adaptivePanelTint", true).toBool();
    return p;
}

void ThemeManager::savePreferences(const UiPreferences& p) {
    QSettings s("Honeycomb", "Honeycomb");
    s.setValue("ui/themeId", p.themeId);
    s.setValue("ui/accentHex", p.accentHex);
    s.setValue("ui/fontFamily", p.fontFamily);
    s.setValue("ui/baseFontSizePt", p.baseFontSizePt);
    s.setValue("ui/sidebarFontSizePt", p.sidebarFontSizePt);
    s.setValue("ui/tableFontSizePt", p.tableFontSizePt);
    s.setValue("ui/tableRowHeightPx", p.tableRowHeightPx);
    s.setValue("ui/compactButtons", p.compactButtons);
    s.setValue("ui/showMenuBar", p.showMenuBar);
    s.setValue("ui/thumbBrowserVertical", p.thumbBrowserVertical);
    s.setValue("ui/squareArtistPictures", p.squareArtistPictures);
    s.setValue("ui/squareAlbumCovers", p.squareAlbumCovers);
    s.setValue("ui/drawerArtSide", p.drawerArtSide);
    s.setValue("ui/showQueueArtwork", p.showQueueArtwork);
    s.setValue("ui/autoTheaterMode", p.autoTheaterMode);
    s.setValue("ui/autoTheaterSeconds", p.autoTheaterSeconds);
    s.setValue("ui/adaptivePanelTint", p.adaptivePanelTint);
}

void ThemeManager::applySavedTheme(QApplication* app) {
    applyPreferences(app, loadPreferences());
}

void ThemeManager::applyTheme(QApplication* app, const QString& themeId, const QString& accentHex) {
    UiPreferences p = loadPreferences();
    p.themeId = themeId;
    p.accentHex = accentHex;
    savePreferences(p);
    applyPreferences(app, p);
}

void ThemeManager::applyPreferences(QApplication* app, const UiPreferences& prefs) {
    if (!app) return;

    QFont appFont = app->font();
    if (!prefs.fontFamily.trimmed().isEmpty()) {
        appFont.setFamily(prefs.fontFamily.trimmed());
    }
    appFont.setPointSize(qBound(7, prefs.baseFontSizePt, 18));
    app->setFont(appFont);
    app->setFont(appFont, "QMenu");
    app->setFont(appFont, "QComboMenuItem");
    app->setFont(appFont, "QComboBox");
    app->setFont(appFont, "QAbstractItemView");

    const QColor accent(prefs.accentHex.isEmpty() ? "#f5a623" : prefs.accentHex);
    const QString acc = accent.name();

    QColor win("#14151a"), text("#e8eaf0"), base("#181920"), altBase("#1e2028"),
        btn("#22242e"), border("#2e3140"), hover("#2b2e3b"), hiText("#111111");

    if (prefs.themeId == "oled_black") {
        win = QColor("#050507");
        text = QColor("#eceef4");
        base = QColor("#090a0d");
        altBase = QColor("#101218");
        btn = QColor("#14161e");
        border = QColor("#232634");
        hover = QColor("#1d202b");
    } else if (prefs.themeId == "midnight_blue") {
        win = QColor("#0f1524");
        text = QColor("#e6ecf8");
        base = QColor("#131b2e");
        altBase = QColor("#19233b");
        btn = QColor("#1e2a46");
        border = QColor("#2c3c60");
        hover = QColor("#273759");
    } else if (prefs.themeId == "clean_light") {
        win = QColor("#f2f4f8");
        text = QColor("#1b1e26");
        base = QColor("#ffffff");
        altBase = QColor("#f6f8fb");
        btn = QColor("#e6eaf1");
        border = QColor("#cfd6e2");
        hover = QColor("#dce2ec");
        hiText = QColor("#ffffff");
    }

    QPalette pal;
    pal.setColor(QPalette::Window, win);
    pal.setColor(QPalette::WindowText, text);
    pal.setColor(QPalette::Base, base);
    pal.setColor(QPalette::AlternateBase, altBase);
    pal.setColor(QPalette::ToolTipBase, altBase);
    pal.setColor(QPalette::ToolTipText, text);
    pal.setColor(QPalette::Text, text);
    pal.setColor(QPalette::Button, btn);
    pal.setColor(QPalette::ButtonText, text);
    pal.setColor(QPalette::Highlight, accent);
    pal.setColor(QPalette::HighlightedText, hiText);
    app->setPalette(pal);

    const QString btnPad = prefs.compactButtons ? "3px 6px" : "4px 8px";
    const QString inpPad = prefs.compactButtons ? "3px 6px" : "4px 8px";
    const QString fontFamilyRule = prefs.fontFamily.trimmed().isEmpty()
                                       ? QString()
                                       : QString("font-family: \"%1\";").arg(prefs.fontFamily.trimmed());

    const QString css = QString(R"(
        QWidget {
            %7
            font-size: %8pt;
        }
        QListWidget, QTableView, QTreeView {
            border: none;
            outline: none;
        }
        QListWidget#honeycombSidebar {
            font-size: %9pt;
        }
        QTableView, QTableWidget, QTreeView {
            font-size: %10pt;
        }
        QHeaderView::section {
            font-size: %10pt;
        }
        QLineEdit, QComboBox, QSpinBox {
            background: %1;
            border: 1px solid %2;
            border-radius: 5px;
            padding: %11;
            color: %3;
            font-size: %8pt;
        }
        QComboBox {
            combobox-popup: 0;
        }
        QComboBox QAbstractItemView {
            background: %1;
            border: 1px solid %2;
            color: %3;
            selection-background-color: %5;
            selection-color: %6;
            font-size: %8pt;
            outline: none;
        }
        QComboBox QAbstractItemView::item {
            font-size: %8pt;
            padding: 4px 8px;
            min-height: 20px;
        }
        QMenu {
            font-size: %8pt;
        }
        QPushButton {
            background: %4;
            border: 1px solid %2;
            border-radius: 5px;
            padding: %12;
            color: %3;
        }
        QPushButton:hover {
            background: %5;
            border-color: %6;
        }
        QPushButton:checked {
            background: %5;
            border-color: %6;
            color: %6;
        }
        QTabBar::tab {
            background: %4;
            color: %3;
            padding: 4px 10px;
            border: 1px solid %2;
            border-bottom: none;
            border-top-left-radius: 5px;
            border-top-right-radius: 5px;
            margin-right: 2px;
        }
        QTabBar::tab:selected {
            background: %1;
            border-color: %6;
            color: %6;
            font-weight: bold;
        }
    )")
        .arg(altBase.name(), border.name(), text.name(), btn.name(), hover.name(), acc)
        .arg(fontFamilyRule)
        .arg(prefs.baseFontSizePt)
        .arg(prefs.sidebarFontSizePt)
        .arg(prefs.tableFontSizePt)
        .arg(inpPad, btnPad);

    app->setStyleSheet(css);
}

} // namespace honeycomb
