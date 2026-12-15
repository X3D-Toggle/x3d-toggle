#pragma once

#include <QApplication>
#include <QColor>
#include <QFont>
#include <QPalette>
#include <QString>
#include <QStringList>

class QComboBox;
class QWidget;

struct ButtonTextColors {
    QColor normal;
    QColor checked;
    QColor popup;
    QColor muted;
    QColor danger;
    QColor accent;
};

struct ThemePreferences {
    int themeIndex{0};
    int colorIndex{0};
    int fontIndex{0};
    int fontSizePt{11};
    int updateIntervalMs{500};
    int cardColumns{2};
    bool cardReposition{true};
};

ThemePreferences loadThemePreferences();
ThemePreferences currentThemePreferences();
bool saveThemePreferences(const ThemePreferences &preferences);
QString loadCardOrder(const QString &pageKey);
bool saveCardOrder(const QString &pageKey, const QString &layoutSpec);
void applyThemePreferences(ThemePreferences preferences);
QString themeStyleSheet(const ThemePreferences &preferences);
QString userPopoverStyleSheet(const ThemePreferences &preferences);
QPalette appPaletteFor(const ThemePreferences &preferences);
QFont appFontFor(const ThemePreferences &preferences);
void applyAppThemeToWidget(QWidget *widget);
void styleComboBoxPopup(QComboBox *combo);
ButtonTextColors currentButtonTextColors();

