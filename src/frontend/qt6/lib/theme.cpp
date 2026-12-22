#include "theme.hpp"
#include "libc.h"

#include <QAbstractItemView>
#include <QColor>
#include <QComboBox>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QListView>
#include <QMenu>
#include <QPalette>
#include <QSaveFile>
#include <QStyle>
#include <QTextStream>
#include <QWidget>

#include <algorithm>

namespace {

ButtonTextColors g_buttonColors{
    QColor(QStringLiteral("#F3F4F6")),
    QColor(QStringLiteral("#111111")),
    QColor(QStringLiteral("#7DD3FC")),
    QColor(QStringLiteral("#9CA3AF")),
    QColor(QStringLiteral("#FFFFFF")),
    QColor(QStringLiteral("#E8611A")),
};

struct Palette {
    QString window;
    QString sidebar;
    QString headerTop;
    QString headerBottom;
    QString headerBorder;
    QString headerTitleColor;
    QString pageTitleColor;
    QString cardTitleColor;
    QString panel;
    QString panelEnd;
    QString cardBorderTop;
    QString text;
    QString muted;
    QString accent;
    QString accentDark;
    QString border;
    QString selection;
    QString sidebarSelectedBg;
    QString sidebarSelectedBorder;
    QString value;
    QString valueAlt;
    QString btnBg;
    QString btnBorder;
    QString dropdownBg;
    QString dropdownSelBg;
    QString bannerBg;
    QString bannerBorder;
    QString toggleCheckedStart;
    QString toggleCheckedEnd;
    QString toggleCheckedBorder;
    QString toggleCheckedText;
    QString popupTop;
    QString popupBottom;
    QString popupBorder;
    QString popupAccent;
    QString popupText;
    QString sliderFill;
    QString sliderHandleBorder;
    QString applyDisabledBg;
    bool imperial{false};
    bool isLight{false};
    int radius{12};
};

struct PopupThemeColors {
    QColor bg{QStringLiteral("#1B1B1D")};
    QColor fg{QStringLiteral("#F0F0F0")};
    QColor selBg{QStringLiteral("#3A1F12")};
    QColor selFg{QStringLiteral("#E8611A")};
};

PopupThemeColors &currentPopupColors()
{
    static PopupThemeColors colors;
    return colors;
}

void enforceOpaqueWidget(QWidget *w, const PopupThemeColors &c)
{
    if (!w)
        return;
    w->setAttribute(Qt::WA_TranslucentBackground, false);
    w->setAutoFillBackground(true);
    QPalette pal = w->palette();
    pal.setColor(QPalette::Window, c.bg);
    pal.setColor(QPalette::Base, c.bg);
    pal.setColor(QPalette::AlternateBase, c.bg);
    pal.setColor(QPalette::Button, c.bg);
    pal.setColor(QPalette::Text, c.fg);
    pal.setColor(QPalette::WindowText, c.fg);
    pal.setColor(QPalette::ButtonText, c.fg);
    pal.setColor(QPalette::Highlight, c.selBg);
    pal.setColor(QPalette::HighlightedText, c.selFg);
    w->setPalette(pal);
}

bool isUserThemedWidget(const QWidget *w)
{
    for (const QWidget *p = w; p != nullptr; p = p->parentWidget()) {
        if (p->property("x3dAppThemed").toBool())
            return true;
        if (p->property("themeMode").toString() == QLatin1String("user"))
            return true;
    }
    return false;
}

ThemePreferences &storedThemePreferences()
{
    static ThemePreferences prefs;
    return prefs;
}

class OpaquePopupEventFilter final : public QObject {
public:
    explicit OpaquePopupEventFilter(QObject *parent = nullptr)
        : QObject(parent)
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Show || event->type() == QEvent::Polish) {
            if (auto *w = qobject_cast<QWidget *>(watched)) {
                if (!isUserThemedWidget(w))
                    return QObject::eventFilter(watched, event);
                const bool isPopup =
                    (w->windowFlags() & Qt::Popup) == Qt::Popup;
                const char *cls = w->metaObject()->className();
                const bool isComboPopup =
                    strcmp(cls, "QComboBoxPrivateContainer") == 0 ||
                    strcmp(cls, "QComboBoxListView") == 0;
                if (isComboPopup || (isPopup && !qobject_cast<QComboBox *>(w))) {
                    const PopupThemeColors &c = currentPopupColors();
                    enforceOpaqueWidget(w, c);
                    for (QAbstractItemView *view :
                         w->findChildren<QAbstractItemView *>()) {
                        enforceOpaqueWidget(view, c);
                        enforceOpaqueWidget(view->viewport(), c);
                    }
                }
            }
        }
        return QObject::eventFilter(watched, event);
    }
};

QString configDirectory()
{
    QString base = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (base.isEmpty()) {
        const QString home = qEnvironmentVariable("HOME");
        if (home.isEmpty())
            return {};
        base = home + QStringLiteral("/.config");
    }
    return QDir(base).filePath(QStringLiteral("x3d-toggle"));
}

QString preferencesPath()
{
    const QString directory = configDirectory();
    if (directory.isEmpty())
        return {};
    const QString guiPath = QDir(directory).filePath(QStringLiteral("gui.conf"));
    if (QFileInfo::exists(guiPath) && !QFileInfo(guiPath).isSymLink())
        return guiPath;
    return QDir(directory).filePath(QStringLiteral("gtk.conf"));
}

QString themeValue(int index)
{
    static const QStringList values = {
        QStringLiteral("obsidian"),
        QStringLiteral("imperial"),
        QStringLiteral("lact"),
        QStringLiteral("light"),
        QStringLiteral("dark"),
        QStringLiteral("system"),
    };
    return values.value(index, values.first());
}

bool writePreferencesFile(const QString &path,
                          const ThemePreferences &preferences)
{
    if (path.isEmpty() || QFileInfo(path).isSymLink())
        return false;
    QSaveFile file(path);
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;

    QTextStream stream(&file);
    stream << "THEME=" << themeValue(preferences.themeIndex) << '\n'
           << "COLOR_IDX=" << std::clamp(preferences.colorIndex, 0, 5) << '\n'
           << "FONT_IDX=" << std::clamp(preferences.fontIndex, 0, 4) << '\n'
           << "FONT_SIZE=" << std::clamp(preferences.fontSizePt, 9, 18) << '\n'
           << "UPDATE_INTERVAL_MS="
           << std::clamp(preferences.updateIntervalMs, 250, 5000) << '\n'
           << "CARD_COLUMNS="
           << std::clamp(preferences.cardColumns, 1, 4) << '\n'
           << "CARD_REPOSITION="
           << (preferences.cardReposition ? 1 : 0) << '\n';
    return file.commit();
}

int boundedInteger(const QString &value, int fallback, int minimum,
                   int maximum)
{
    bool valid = false;
    const int parsed = value.toInt(&valid);
    return valid && parsed >= minimum && parsed <= maximum ? parsed
                                                            : fallback;
}

QString rgbaString(const QColor &c, double alpha)
{
    return QStringLiteral("rgba(%1, %2, %3, %4)")
        .arg(c.red())
        .arg(c.green())
        .arg(c.blue())
        .arg(static_cast<int>(std::clamp(alpha, 0.0, 1.0) * 255.0 + 0.5));
}

void applyAccentOverride(Palette &palette, int colorIndex, bool isLight)
{
    if (colorIndex <= 0)
        return;
    /* Exact GTK4 api_common.c accent hex palette */
    static const QStringList accentColors = {
        QStringLiteral("#E8611A"), // 0: Theme Default (unused here)
        QStringLiteral("#E8611A"), // 1: Ryzen Ember
        QStringLiteral("#C0A36A"), // 2: Imperial Gold
        QStringLiteral("#3DAEE9"), // 3: Plasma Blue
        QStringLiteral("#4DD0E1"), // 4: Cyber Cyan
        QStringLiteral("#4ADE80"), // 5: Terminal Emerald
    };
    const QString hex = accentColors.value(
        std::clamp(colorIndex, 1, static_cast<int>(accentColors.size() - 1)));
    const QColor base(hex);
    palette.accent = hex;
    palette.accentDark = base.darker(isLight ? 125 : 155).name();
    palette.headerTitleColor = hex;
    palette.selection = isLight ? rgbaString(base, 0.22)
                                : rgbaString(base, 0.16);
    palette.dropdownSelBg = isLight ? base.lighter(170).name()
                                    : base.darker(320).name();
    palette.sidebarSelectedBg = isLight ? rgbaString(base, 0.24)
                                        : rgbaString(base, 0.18);
    palette.sidebarSelectedBorder = isLight ? palette.accentDark : hex;
    palette.toggleCheckedStart = hex;
    palette.toggleCheckedEnd = hex;
    palette.toggleCheckedBorder = hex;
    palette.toggleCheckedText = QStringLiteral("#0A0A0A");
    if (isLight) {
        palette.popupTop = rgbaString(base, 0.14);
        palette.popupBottom = rgbaString(base, 0.22);
        palette.popupBorder = rgbaString(base, 0.56);
        palette.popupAccent = palette.accentDark;
        palette.popupText = base.darker(160).name();
    } else {
        palette.popupTop = rgbaString(base, 0.24);
        palette.popupBottom = rgbaString(base, 0.14);
        palette.popupBorder = rgbaString(base, 0.54);
        palette.popupAccent = hex;
        palette.popupText = base.lighter(135).name();
    }
    palette.sliderFill = hex;
    palette.sliderHandleBorder = hex;
    palette.applyDisabledBg = rgbaString(base, 0.22);
}

Palette paletteFor(int themeIndex, int colorIndex)
{
    Palette p;
    bool isLight = false;

    if (themeIndex == 1) {
        // 1: Imperial (Shiar Dark & Gold — exact theme-imperial.css)
        p.imperial = true;
        p.window = QStringLiteral("#0B0D0A");
        p.sidebar = QStringLiteral("#0B0D0A");
        p.headerTop = QStringLiteral("#142410");
        p.headerBottom = QStringLiteral("#0B0D0A");
        p.headerBorder = QStringLiteral("#906824");
        p.headerTitleColor = QStringLiteral("#C0A36A");
        p.pageTitleColor = QStringLiteral("#C0A36A");
        p.cardTitleColor = QStringLiteral("#C0A36A");
        p.panel = QStringLiteral("#121E10");
        p.panelEnd = QStringLiteral("#0B0D0A");
        p.cardBorderTop = QStringLiteral("3px solid #C0A36A");
        p.text = QStringLiteral("#D8D5CA");
        p.muted = QStringLiteral("#BEB5A0");
        p.accent = QStringLiteral("#C0A36A");
        p.accentDark = QStringLiteral("#906824");
        p.border = QStringLiteral("rgba(144, 104, 36, 140)");
        p.selection = QStringLiteral("rgba(144, 104, 36, 56)");
        p.sidebarSelectedBg = QStringLiteral(
            "qlineargradient(x1:0, y1:0, x2:1, y2:0, "
            "stop:0 rgba(20, 36, 16, 235), stop:1 rgba(144, 104, 36, 52))");
        p.sidebarSelectedBorder = QStringLiteral("#C0A36A");
        p.value = QStringLiteral("#4ADE80");
        p.valueAlt = QStringLiteral("#00D084");
        p.btnBg = QStringLiteral("#11190F");
        p.btnBorder = QStringLiteral("rgba(144, 104, 36, 140)");
        p.dropdownBg = QStringLiteral("#121E10");
        p.dropdownSelBg = QStringLiteral("#233D1D");
        p.bannerBg = QStringLiteral("#0E1610");
        p.bannerBorder = QStringLiteral("rgba(74, 222, 128, 102)");
        p.toggleCheckedStart = QStringLiteral("#906824");
        p.toggleCheckedEnd = QStringLiteral("#C0A36A");
        p.toggleCheckedBorder = QStringLiteral("#4ADE80");
        p.toggleCheckedText = QStringLiteral("#0B0D0A");
        p.popupTop = QStringLiteral("#261F10");
        p.popupBottom = QStringLiteral("#19150B");
        p.popupBorder = QStringLiteral("rgba(192, 163, 106, 138)");
        p.popupAccent = QStringLiteral("#C0A36A");
        p.popupText = QStringLiteral("#E2CA96");
        p.sliderFill = QStringLiteral("#C0A36A");
        p.sliderHandleBorder = QStringLiteral("#C0A36A");
        p.applyDisabledBg = QStringLiteral("rgba(144, 104, 36, 48)");
        p.radius = 6;
    } else if (themeIndex == 2) {
        // 2: Breeze Slate & Blue (exact theme-lact.css)
        p.window = QStringLiteral("#202326");
        p.sidebar = QStringLiteral("#141618");
        p.headerTop = QStringLiteral("#2D3237");
        p.headerBottom = QStringLiteral("#23272B");
        p.headerBorder = QStringLiteral("#3B4045");
        p.headerTitleColor = QStringLiteral("#FCFCFC");
        p.pageTitleColor = QStringLiteral("#FCFCFC");
        p.cardTitleColor = QStringLiteral("#A6AEB6");
        p.panel = QStringLiteral("#262A2E");
        p.panelEnd = QStringLiteral("#262A2E");
        p.cardBorderTop = QStringLiteral("1px solid #3B4045");
        p.text = QStringLiteral("#FCFCFC");
        p.muted = QStringLiteral("#C2CAD2");
        p.accent = QStringLiteral("#3DAEE9");
        p.accentDark = QStringLiteral("#2E6F93");
        p.border = QStringLiteral("#3B4045");
        p.selection = QStringLiteral("rgba(61, 174, 233, 52)");
        p.sidebarSelectedBg = QStringLiteral("rgba(61, 174, 233, 52)");
        p.sidebarSelectedBorder = QStringLiteral("#3DAEE9");
        p.value = QStringLiteral("#7DD3FC");
        p.valueAlt = QStringLiteral("#64D2FF");
        p.btnBg = QStringLiteral("#2C3136");
        p.btnBorder = QStringLiteral("#3B4045");
        p.dropdownBg = QStringLiteral("#262A2E");
        p.dropdownSelBg = QStringLiteral("#253745");
        p.bannerBg = QStringLiteral("#1B242B");
        p.bannerBorder = QStringLiteral("#2F4858");
        p.toggleCheckedStart = QStringLiteral("#3DAEE9");
        p.toggleCheckedEnd = QStringLiteral("#2B8CC4");
        p.toggleCheckedBorder = QStringLiteral("#3DAEE9");
        p.toggleCheckedText = QStringLiteral("#0B0D0F");
        p.popupTop = QStringLiteral("#1E303B");
        p.popupBottom = QStringLiteral("#17252E");
        p.popupBorder = QStringLiteral("rgba(61, 174, 233, 128)");
        p.popupAccent = QStringLiteral("#3DAEE9");
        p.popupText = QStringLiteral("#7DD3FC");
        p.sliderFill = QStringLiteral("#3DAEE9");
        p.sliderHandleBorder = QStringLiteral("#3DAEE9");
        p.applyDisabledBg = QStringLiteral("rgba(61, 174, 233, 46)");
        p.radius = 8;
    } else if (themeIndex == 3) {
        // 3: Light (Adwaita Light — matching GTK4 Light screenshot)
        isLight = true;
        p.window = QStringLiteral("#FAFAFA");
        p.sidebar = QStringLiteral("#EBEBEB");
        p.headerTop = QStringLiteral("#F6F6F6");
        p.headerBottom = QStringLiteral("#EFEFEF");
        p.headerBorder = QStringLiteral("#D5D7DB");
        p.headerTitleColor = QStringLiteral("#1C71D8");
        p.pageTitleColor = QStringLiteral("#1E1E1E");
        p.cardTitleColor = QStringLiteral("#6E737A");
        p.panel = QStringLiteral("#FFFFFF");
        p.panelEnd = QStringLiteral("#FFFFFF");
        p.cardBorderTop = QStringLiteral("1px solid #DCDEE2");
        p.text = QStringLiteral("#1E1E1E");
        p.muted = QStringLiteral("#686E75");
        p.accent = QStringLiteral("#3584E4");
        p.accentDark = QStringLiteral("#1C71D8");
        p.border = QStringLiteral("#DCDEE2");
        p.selection = QStringLiteral("rgba(53, 132, 228, 36)");
        p.sidebarSelectedBg = QStringLiteral("rgba(53, 132, 228, 46)");
        p.sidebarSelectedBorder = QStringLiteral("#1C71D8");
        p.value = QStringLiteral("#1C71D8");
        p.valueAlt = QStringLiteral("#087F8C");
        p.btnBg = QStringLiteral("#F0F1F3");
        p.btnBorder = QStringLiteral("#D0D3D8");
        p.dropdownBg = QStringLiteral("#FFFFFF");
        p.dropdownSelBg = QStringLiteral("#E0ECF9");
        p.bannerBg = QStringLiteral("#F2F7FD");
        p.bannerBorder = QStringLiteral("#BDD6F2");
        p.toggleCheckedStart = QStringLiteral("#3584E4");
        p.toggleCheckedEnd = QStringLiteral("#3584E4");
        p.toggleCheckedBorder = QStringLiteral("#1C71D8");
        p.toggleCheckedText = QStringLiteral("#FFFFFF");
        p.popupTop = QStringLiteral("#EBF3FC");
        p.popupBottom = QStringLiteral("#DFECFA");
        p.popupBorder = QStringLiteral("rgba(53, 132, 228, 128)");
        p.popupAccent = QStringLiteral("#3584E4");
        p.popupText = QStringLiteral("#1C71D8");
        p.sliderFill = QStringLiteral("#3584E4");
        p.sliderHandleBorder = QStringLiteral("#1C71D8");
        p.applyDisabledBg = QStringLiteral("rgba(53, 132, 228, 36)");
        p.radius = 12;
    } else if (themeIndex == 4) {
        // 4: Dark (Adwaita Dark — matching GTK4 CPU dark screenshot)
        p.window = QStringLiteral("#242424");
        p.sidebar = QStringLiteral("#303030");
        p.headerTop = QStringLiteral("#303030");
        p.headerBottom = QStringLiteral("#2A2A2A");
        p.headerBorder = QStringLiteral("#3E3E40");
        p.headerTitleColor = QStringLiteral("#FFFFFF");
        p.pageTitleColor = QStringLiteral("#FFFFFF");
        p.cardTitleColor = QStringLiteral("#B8B8C0");
        p.panel = QStringLiteral("#2E2E30");
        p.panelEnd = QStringLiteral("#2E2E30");
        p.cardBorderTop = QStringLiteral("1px solid #3F3F42");
        p.text = QStringLiteral("#F2F2F4");
        p.muted = QStringLiteral("#C0C0C8");
        p.accent = QStringLiteral("#3584E4");
        p.accentDark = QStringLiteral("#1C71D8");
        p.border = QStringLiteral("#3F3F42");
        p.selection = QStringLiteral("rgba(255, 255, 255, 22)");
        p.sidebarSelectedBg = QStringLiteral("rgba(53, 132, 228, 42)");
        p.sidebarSelectedBorder = QStringLiteral("#62A0EA");
        p.value = QStringLiteral("#78AEED");
        p.valueAlt = QStringLiteral("#4DD0E1");
        p.btnBg = QStringLiteral("#3A3A3D");
        p.btnBorder = QStringLiteral("#4C4C50");
        p.dropdownBg = QStringLiteral("#2E2E30");
        p.dropdownSelBg = QStringLiteral("#3C4654");
        p.bannerBg = QStringLiteral("#242C35");
        p.bannerBorder = QStringLiteral("#384D63");
        p.toggleCheckedStart = QStringLiteral("#3584E4");
        p.toggleCheckedEnd = QStringLiteral("#3584E4");
        p.toggleCheckedBorder = QStringLiteral("#62A0EA");
        p.toggleCheckedText = QStringLiteral("#FFFFFF");
        p.popupTop = QStringLiteral("#213448");
        p.popupBottom = QStringLiteral("#1A293A");
        p.popupBorder = QStringLiteral("rgba(98, 160, 234, 128)");
        p.popupAccent = QStringLiteral("#62A0EA");
        p.popupText = QStringLiteral("#99C1F1");
        p.sliderFill = QStringLiteral("#3584E4");
        p.sliderHandleBorder = QStringLiteral("#62A0EA");
        p.applyDisabledBg = QStringLiteral("rgba(53, 132, 228, 42)");
        p.radius = 12;
    } else if (themeIndex == 5) {
        // 5: System (derived from desktop QPalette)
        const QPalette sys = QApplication::style()
                                 ? QApplication::style()->standardPalette()
                                 : QApplication::palette();
        const QColor win = sys.color(QPalette::Window);
        const QColor base = sys.color(QPalette::Base);
        const QColor text = sys.color(QPalette::WindowText);
        const QColor accent = sys.color(QPalette::Highlight);
        isLight = win.lightness() > 128;
        p.window = win.name();
        p.sidebar = isLight ? win.darker(106).name() : win.darker(118).name();
        p.headerTop = isLight ? base.name() : win.lighter(115).name();
        p.headerBottom = win.name();
        p.headerBorder = sys.color(QPalette::Mid).name();
        p.headerTitleColor = text.name();
        p.pageTitleColor = text.name();
        p.cardTitleColor = sys.color(QPalette::PlaceholderText).name();
        p.panel = base.name();
        p.panelEnd = base.name();
        p.cardBorderTop = QStringLiteral("1px solid %1").arg(p.headerBorder);
        p.text = text.name();
        p.muted = sys.color(QPalette::PlaceholderText).name();
        p.accent = accent.name();
        p.accentDark = accent.darker(140).name();
        p.border = sys.color(QPalette::Mid).name();
        p.selection = rgbaString(accent, 0.20);
        p.sidebarSelectedBg = rgbaString(accent, 0.18);
        p.sidebarSelectedBorder = QStringLiteral("transparent");
        p.value = isLight ? QStringLiteral("#1C71D8") : QStringLiteral("#78AEED");
        p.valueAlt = isLight ? QStringLiteral("#087F8C") : QStringLiteral("#4DD0E1");
        p.btnBg = isLight ? win.darker(104).name() : win.lighter(122).name();
        p.btnBorder = p.border;
        p.dropdownBg = base.name();
        p.dropdownSelBg = isLight ? accent.lighter(175).name()
                                  : accent.darker(260).name();
        p.bannerBg = base.name();
        p.bannerBorder = p.border;
        p.toggleCheckedStart = accent.name();
        p.toggleCheckedEnd = accent.name();
        p.toggleCheckedBorder = accent.name();
        p.toggleCheckedText = isLight ? QStringLiteral("#FFFFFF")
                                      : QStringLiteral("#0A0A0A");
        p.popupTop = rgbaString(accent, 0.22);
        p.popupBottom = rgbaString(accent, 0.14);
        p.popupBorder = rgbaString(accent, 0.45);
        p.popupAccent = accent.name();
        p.popupText = accent.name();
        p.sliderFill = accent.name();
        p.sliderHandleBorder = accent.name();
        p.applyDisabledBg = rgbaString(accent, 0.20);
        p.radius = 12;
    } else {
        // 0: Obsidian (Default — exact theme.css)
        p.window = QStringLiteral("#0A0A0A");
        p.sidebar = QStringLiteral("#0E0E0E");
        p.headerTop = QStringLiteral("#161616");
        p.headerBottom = QStringLiteral("#0E0E0E");
        p.headerBorder = QStringLiteral("#2A2A2A");
        p.headerTitleColor = QStringLiteral("#F0F0F0");
        p.pageTitleColor = QStringLiteral("#F0F0F0");
        p.cardTitleColor = QStringLiteral("#B6B6B6");
        p.panel = QStringLiteral("#161616");
        p.panelEnd = QStringLiteral("#161616");
        p.cardBorderTop = QStringLiteral("1px solid #2A2A2A");
        p.text = QStringLiteral("#F0F0F0");
        p.muted = QStringLiteral("#B0B0B0");
        p.accent = QStringLiteral("#E8611A");
        p.accentDark = QStringLiteral("#8A3A17");
        p.border = QStringLiteral("#2A2A2A");
        p.selection = QStringLiteral("rgba(232, 97, 26, 41)");
        p.sidebarSelectedBg = QStringLiteral("rgba(232, 97, 26, 44)");
        p.sidebarSelectedBorder = QStringLiteral("#E8611A");
        p.value = QStringLiteral("#4DD0E1");
        p.valueAlt = QStringLiteral("#00BFA5");
        p.btnBg = QStringLiteral("#1F1F1F");
        p.btnBorder = QStringLiteral("#333333");
        p.dropdownBg = QStringLiteral("#1B1B1D");
        p.dropdownSelBg = QStringLiteral("#3A1F12");
        p.bannerBg = QStringLiteral("#13181B");
        p.bannerBorder = QStringLiteral("#24363D");
        p.toggleCheckedStart = QStringLiteral("#E8611A");
        p.toggleCheckedEnd = QStringLiteral("#F59E0B");
        p.toggleCheckedBorder = QStringLiteral("#F59E0B");
        p.toggleCheckedText = QStringLiteral("#0A0A0A");
        p.popupTop = QStringLiteral("#2B1A12");
        p.popupBottom = QStringLiteral("#1E130D");
        p.popupBorder = QStringLiteral("rgba(232, 97, 26, 128)");
        p.popupAccent = QStringLiteral("#E8611A");
        p.popupText = QStringLiteral("#F5B076");
        p.sliderFill = QStringLiteral("#E8611A");
        p.sliderHandleBorder = QStringLiteral("#E8611A");
        p.applyDisabledBg = QStringLiteral("rgba(232, 97, 26, 42)");
        p.radius = 12;
    }

    p.isLight = isLight;
    applyAccentOverride(p, colorIndex, isLight);
    return p;
}

QString fontFamily(int fontIndex)
{
    switch (fontIndex) {
    case 1:
        return QStringLiteral("Inter, sans-serif");
    case 2:
        return QStringLiteral("sans-serif");
    case 3:
        return QStringLiteral("\"Share Tech Mono\", \"DejaVu Sans Mono\", monospace");
    case 4:
        return QStringLiteral("Cinzel, serif");
    default:
        return QStringLiteral("Inter, sans-serif");
    }
}

QString headingFamily(int themeIndex, int fontIndex)
{
    if (themeIndex == 1 || fontIndex == 4)
        return QStringLiteral("Cinzel, \"DejaVu Serif\", serif");
    return fontFamily(fontIndex);
}

} // namespace

ThemePreferences loadThemePreferences()
{
    ThemePreferences preferences;
    const QString path = preferencesPath();
    QFile file(path);
    if (!QFileInfo(path).isSymLink() && file.open(QIODevice::ReadOnly)) {
        QTextStream stream(&file);
        while (!stream.atEnd()) {
            const QString line = stream.readLine().trimmed();
            const qsizetype separator = line.indexOf(QLatin1Char('='));
            if (separator <= 0)
                continue;
            const QString key = line.left(separator);
            const QString value = line.mid(separator + 1);
            if (key == QStringLiteral("THEME")) {
                static const QStringList themes = {
                    QStringLiteral("obsidian"), QStringLiteral("imperial"),
                    QStringLiteral("lact"), QStringLiteral("light"),
                    QStringLiteral("dark"), QStringLiteral("system"),
                };
                const qsizetype index = themes.indexOf(value.toLower());
                if (index >= 0)
                    preferences.themeIndex = static_cast<int>(index);
            } else if (key == QStringLiteral("COLOR_IDX")) {
                preferences.colorIndex = boundedInteger(value, 0, 0, 5);
            } else if (key == QStringLiteral("FONT_IDX")) {
                preferences.fontIndex = boundedInteger(value, 0, 0, 4);
            } else if (key == QStringLiteral("FONT_SIZE")) {
                preferences.fontSizePt = boundedInteger(value, 11, 9, 18);
            } else if (key == QStringLiteral("UPDATE_INTERVAL_MS")) {
                preferences.updateIntervalMs =
                    boundedInteger(value, 500, 250, 5000);
            } else if (key == QStringLiteral("CARD_COLUMNS")) {
                preferences.cardColumns =
                    boundedInteger(value, 2, 1, 4);
            } else if (key == QStringLiteral("CARD_REPOSITION")) {
                preferences.cardReposition =
                    boundedInteger(value, 1, 0, 1) != 0;
            }
        }
    }
    preferences.themeIndex =
        std::clamp(preferences.themeIndex, 0, 5);
    preferences.colorIndex =
        std::clamp(preferences.colorIndex, 0, 5);
    preferences.fontIndex =
        std::clamp(preferences.fontIndex, 0, 4);
    preferences.fontSizePt =
        std::clamp(preferences.fontSizePt, 9, 18);
    preferences.updateIntervalMs =
        std::clamp(preferences.updateIntervalMs, 250, 5000);
    preferences.cardColumns =
        std::clamp(preferences.cardColumns, 1, 4);
    return preferences;
}

bool saveThemePreferences(const ThemePreferences &preferences)
{
    const QString directory = configDirectory();
    if (directory.isEmpty() || !QDir().mkpath(directory))
        return false;

    const bool guiOk = writePreferencesFile(
        QDir(directory).filePath(QStringLiteral("gui.conf")), preferences);
    const bool legacyOk = writePreferencesFile(
        QDir(directory).filePath(QStringLiteral("gtk.conf")), preferences);
    return guiOk && legacyOk;
}

QString loadCardOrder(const QString &pageKey)
{
    const QString directory = configDirectory();
    if (directory.isEmpty() || pageKey.isEmpty())
        return {};
    const QString path =
        QDir(directory).filePath(QStringLiteral("card-layout.conf"));
    QFile file(path);
    if (QFileInfo(path).isSymLink() || !file.open(QIODevice::ReadOnly))
        return {};
    QTextStream stream(&file);
    while (!stream.atEnd()) {
        const QString line = stream.readLine().trimmed();
        const qsizetype sep = line.indexOf(QLatin1Char('='));
        if (sep <= 0)
            continue;
        if (line.left(sep) == pageKey)
            return line.mid(sep + 1).trimmed();
    }
    return {};
}

bool saveCardOrder(const QString &pageKey, const QString &layoutSpec)
{
    const QString directory = configDirectory();
    if (directory.isEmpty() || pageKey.isEmpty() || layoutSpec.isEmpty() ||
        !QDir().mkpath(directory))
        return false;
    const QString path =
        QDir(directory).filePath(QStringLiteral("card-layout.conf"));
    if (QFileInfo(path).isSymLink())
        return false;

    QStringList lines;
    bool replaced = false;
    QFile existing(path);
    if (existing.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream in(&existing);
        while (!in.atEnd()) {
            const QString line = in.readLine().trimmed();
            if (line.isEmpty())
                continue;
            const qsizetype sep = line.indexOf(QLatin1Char('='));
            if (sep > 0 && line.left(sep) == pageKey) {
                if (!replaced) {
                    lines.push_back(pageKey + QLatin1Char('=') + layoutSpec);
                    replaced = true;
                }
            } else {
                lines.push_back(line);
            }
        }
    }
    if (!replaced)
        lines.push_back(pageKey + QLatin1Char('=') + layoutSpec);

    QSaveFile out(path);
    out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    QTextStream stream(&out);
    for (const QString &line : lines)
        stream << line << '\n';
    return out.commit();
}

QString themeStyleSheet(const ThemePreferences &preferences)
{
    const Palette palette =
        paletteFor(preferences.themeIndex, preferences.colorIndex);
    const int fontSize = std::clamp(preferences.fontSizePt, 9, 18);
    const QString font = fontFamily(preferences.fontIndex);
    const QString heading =
        headingFamily(preferences.themeIndex, preferences.fontIndex);
    const QString mono = QStringLiteral(
        "\"Share Tech Mono\", \"DejaVu Sans Mono\", monospace");
    const QString sidebarText =
        (preferences.themeIndex == 3 || preferences.themeIndex == 4)
            ? palette.text
            : QStringLiteral("#CCCCCC");

    QString style = QStringLiteral(R"QSS(
QMainWindow, QDialog, SniStandaloneWindow {
    background: @window@;
    color: @text@;
}
QWidget {
    color: @text@;
    font-family: @font@;
    font-size: @size@pt;
}
QLabel, QCheckBox {
    background-color: transparent;
}
QWidget#appHeader {
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
        stop:0 @headerTop@, stop:1 @headerBottom@);
    border-bottom: @headerBorderWidth@ solid @headerBorder@;
}
QLabel#headerTitle {
    color: @headerTitleColor@;
    font-family: @heading@;
    font-size: @headerTitleSize@pt;
    font-weight: 700;
    letter-spacing: @headerLetterSpacing@;
}
QToolButton#toolsButton {
    min-width: 28px;
    min-height: 28px;
    border: 1px solid transparent;
    border-radius: 6px;
    color: @accent@;
    font-size: 14pt;
}
QToolButton#toolsButton:hover,
QToolButton#toolsButton:checked {
    background: @selection@;
    border-color: @accentDark@;
}
QWidget#sidebarPane {
    background: @sidebar@;
    border-right: 1px solid @border@;
}
QListWidget#pageSidebar {
    background: @sidebar@;
    border: none;
    outline: none;
    padding: 6px 0 0 0;
}
QListWidget#pageSidebar::item {
    min-height: 30px;
    padding: 5px 12px;
    margin: 1px 6px;
    border-left: 3px solid transparent;
    border-radius: @controlRadius@px;
    color: @sidebarText@;
    font-weight: 500;
}
QListWidget#pageSidebar::item:selected {
    background: @sidebarSelectedBg@;
    border-left: 3px solid @sidebarSelectedBorder@;
    color: @sidebarSelectedText@;
    font-weight: 700;
}
QListWidget#pageSidebar::item:hover:!selected {
    background: rgba(128, 128, 128, 18);
    color: @text@;
}
QStackedWidget {
    background: @window@;
}
QWidget#pageRoot, QWidget#pageScrollHost, QFrame#cardPresenter, QScrollArea {
    background: @window@;
}
QScrollArea {
    border: none;
}
QScrollBar:vertical {
    background: transparent;
    width: 8px;
    margin: 4px 2px;
}
QScrollBar::handle:vertical {
    background: @border@;
    border-radius: 4px;
    min-height: 28px;
}
QScrollBar::handle:vertical:hover {
    background: @accent@;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical,
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal,
QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
    background: transparent;
    height: 0px;
    width: 0px;
}
QScrollBar:horizontal {
    background: transparent;
    height: 8px;
    margin: 2px 4px;
}
QScrollBar::handle:horizontal {
    background: @border@;
    border-radius: 4px;
    min-width: 28px;
}
QScrollBar::handle:horizontal:hover {
    background: @accent@;
}
QLabel[pageTitle="true"] {
    color: @pageTitleColor@;
    font-family: @heading@;
    font-size: 16pt;
    font-weight: 800;
    letter-spacing: @pageTitleSpacing@;
    padding: 2px 0 4px 0;
}
QFrame#pageHero {
    min-height: 158px;
    max-height: 174px;
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
        stop:0 #000000, stop:0.45 #0A0808, stop:1 @heroBottom@);
    border: 1px solid @border@;
    border-top: @cardBorderTop@;
    border-bottom: 2px solid @accent@;
    border-radius: @radius@px;
}
QLabel#heroArtwork {
    background: transparent;
}
QGroupBox {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
        stop:0 @panel@, stop:1 @panelEnd@);
    border: 1px solid @border@;
    border-top: @cardBorderTop@;
    border-radius: @radius@px;
    margin-top: 0px;
    padding: 34px 16px 14px 16px;
}
QGroupBox::title {
    subcontrol-origin: padding;
    subcontrol-position: top left;
    left: 16px;
    top: 12px;
    padding: 0px;
    color: @cardTitleColor@;
    font-family: @heading@;
    font-size: @titleSize@pt;
    font-weight: 700;
    letter-spacing: 1px;
    text-transform: uppercase;
}
QGroupBox[dashboardCard="true"] {
    min-height: 158px;
}
QGroupBox[dashboardCard="true"]:hover,
QGroupBox[clickable="true"]:hover {
    border-color: @accent@;
}
QGroupBox[cardMode="banner"] {
    background: @bannerBg@;
    border: 1px solid @bannerBorder@;
    border-left: 3px solid @value@;
    border-radius: @radius@px;
}
QGroupBox[cardMode="danger"] {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
        stop:0 #1F0C0C, stop:1 #140808);
    border: 2px solid #EF4444;
    border-top: 2px solid #EF4444;
}
QGroupBox[cardMode="danger"]::title {
    color: #F87171;
}
QGroupBox[cardMode="warning"] {
    background: rgba(245, 158, 11, 24);
    border: 1px solid rgba(245, 158, 11, 140);
    border-left: 4px solid #F59E0B;
}
QGroupBox[cardMode="warning"]::title {
    color: #F59E0B;
}
QGroupBox[titleless="true"] {
    padding: 10px 16px 10px 16px;
}
QLabel[warningBadge="true"] {
    background: rgba(245, 158, 11, 32);
    border: 1px solid rgba(245, 158, 11, 128);
    border-left: 3px solid #F59E0B;
    border-radius: 6px;
    padding: 6px 10px;
    color: #FBBF24;
    font-weight: 600;
}
QLabel[infoBadge="true"] {
    background: rgba(77, 208, 225, 28);
    border: 1px solid rgba(77, 208, 225, 118);
    border-left: 3px solid #4DD0E1;
    border-radius: 6px;
    padding: 6px 10px;
    color: #4DD0E1;
    font-weight: 600;
}
QGroupBox[dropTarget="true"] {
    border: 2px dashed @value@;
}
QFrame#cardDropZone {
    background: transparent;
    border: 2px dashed transparent;
    border-radius: @radius@px;
    min-height: 24px;
}
QFrame#cardDropZone[dragActive="true"] {
    min-height: 76px;
    border: 2px dashed @border@;
    background: rgba(148, 163, 184, 14);
}
QFrame#cardDropZone[dropTarget="true"] {
    min-height: 76px;
    border: 2px dashed @value@;
    background: @selection@;
}
QWidget#cardItem {
    min-height: 32px;
    border-bottom: 1px solid @divider@;
}
QWidget#cardItem[compactRow="true"] {
    min-height: 20px;
    border-bottom: none;
}
QWidget#cardItem[pillCell="true"] {
    min-height: 36px;
    border-bottom: none;
}
QWidget#cardItem[dirty="true"] {
    background: @selection@;
    border-radius: 6px;
}
QWidget#cardItem QLabel[rowTitle="true"] {
    color: @text@;
    font-weight: 600;
}
QLabel[rowSubtitle="true"] {
    color: @muted@;
    font-size: @subSize@pt;
    font-weight: 400;
}
QLabel[summaryLabel="true"] {
    color: @value@;
    font-family: @mono@;
    font-weight: 700;
}
QLabel[telemetryValue="true"],
QLabel[summaryValue="true"] {
    color: @value@;
    font-family: @mono@;
    font-weight: 600;
}
QLabel[muted="true"] {
    color: @muted@;
}
QLabel[subsectionTitle="true"] {
    color: @accent@;
    font-size: @titleSize@pt;
    font-weight: 700;
    letter-spacing: 0.6px;
    padding: 8px 0 2px 0;
}
QLabel[statusBadge="true"] {
    padding: 4px 10px;
    border-radius: @controlRadius@px;
    border: 1px solid @border@;
    background: @btnBg@;
    color: @value@;
    font-family: @mono@;
    font-weight: 700;
}
QLabel[statusBadge="true"][statusKind="running"] {
    border-color: @accent@;
    background: @selection@;
    color: @accent@;
}
QLabel[statusBadge="true"][statusKind="pass"] {
    border-color: #22C55E;
    background: rgba(34, 197, 94, 30);
    color: #4ADE80;
}
QLabel[statusBadge="true"][statusKind="fail"] {
    border-color: #EF4444;
    background: rgba(239, 68, 68, 34);
    color: #F87171;
}
QFrame[metricTile="true"] {
    background: @window@;
    border: 1px solid @border@;
    border-radius: @controlRadius@px;
}
QLabel[metricLabel="true"] {
    color: @muted@;
    font-size: @subSize@pt;
    font-weight: 700;
    letter-spacing: 0.7px;
}
QLabel[metricValue="true"] {
    color: @value@;
    font-family: @mono@;
    font-size: 13pt;
    font-weight: 700;
}
QLabel[metricDetail="true"] {
    color: @muted@;
    font-family: @mono@;
    font-size: @subSize@pt;
    font-weight: 400;
}
QToolButton[disclosureButton="true"] {
    background: @btnBg@;
    color: @text@;
    border: 1px solid @btnBorder@;
    border-radius: @controlRadius@px;
    padding: 6px 10px;
    font-weight: 600;
    text-align: left;
}
QToolButton[disclosureButton="true"]:hover {
    border-color: @accent@;
    color: @accent@;
}
QToolButton[disclosureButton="true"]:checked {
    border-color: @accent@;
    background: @selection@;
}
QProgressBar {
    background: @window@;
    color: @text@;
    border: 1px solid @border@;
    border-radius: @controlRadius@px;
    text-align: center;
    min-height: 22px;
    font-weight: 600;
}
QProgressBar::chunk {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
        stop:0 @accentDark@, stop:1 @accent@);
    border-radius: @controlRadius@px;
}
QListWidget[cardList="true"] {
    background: @window@;
    color: @text@;
    border: 1px solid @border@;
    border-radius: @controlRadius@px;
    padding: 4px;
    outline: none;
}
QListWidget[cardList="true"]::item {
    padding: 4px 8px;
    border-radius: 4px;
}
QListWidget[cardList="true"]::item:selected {
    background: @selection@;
    color: @accent@;
}
QPlainTextEdit, QLineEdit, QComboBox, QSpinBox {
    background-color: @btnBg@;
    color: @text@;
    selection-background-color: @accentDark@;
    border: 1px solid @btnBorder@;
    border-radius: @controlRadius@px;
    padding: 6px 10px;
    min-height: 22px;
}
QComboBox {
    padding-right: 28px;
}
QPlainTextEdit:focus, QLineEdit:focus, QComboBox:focus, QSpinBox:focus,
QComboBox:hover:!disabled, QSpinBox:hover:!disabled {
    border-color: @accent@;
}
QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled {
    background-color: @window@;
    color: @muted@;
    border-color: @divider@;
}
QComboBox::drop-down {
    subcontrol-origin: padding;
    subcontrol-position: top right;
    border: none;
    width: 26px;
}
QComboBox::down-arrow {
    image: url(@downArrow@);
    width: 12px;
    height: 12px;
}
QComboBoxPrivateContainer,
QComboBox QAbstractItemView,
QComboBox QAbstractItemView QWidget,
QComboBox QListView,
QComboBox QListView QWidget {
    background-color: @dropdownBg@;
    color: @text@;
}
QComboBox QAbstractItemView,
QComboBox QListView {
    border: 1px solid @border@;
    selection-background-color: @dropdownSelBg@;
    selection-color: @accent@;
    outline: none;
    padding: 4px;
}
QComboBox QAbstractItemView::item,
QComboBox QListView::item {
    background-color: @dropdownBg@;
    color: @text@;
    min-height: 26px;
    padding: 4px 10px;
    border-radius: 4px;
}
QComboBox QAbstractItemView::item:selected,
QComboBox QAbstractItemView::item:hover,
QComboBox QListView::item:selected,
QComboBox QListView::item:hover {
    background-color: @dropdownSelBg@;
    color: @accent@;
}
QTableWidget, QHeaderView::section {
    background-color: @dropdownBg@;
    color: @text@;
    border: 1px solid @border@;
    gridline-color: @border@;
}
QSpinBox::up-button, QSpinBox::down-button {
    border: none;
    background: transparent;
    width: 18px;
}
QPlainTextEdit[monospace="true"] {
    font-family: @mono@;
}
QPushButton {
    min-height: 22px;
    padding: 6px 10px;
    background: @btnBg@;
    color: @text@;
    border: 1px solid @btnBorder@;
    border-radius: @controlRadius@px;
    font-weight: 600;
}
QPushButton:hover:!disabled {
    border-color: @accent@;
    color: @text@;
    background: @selection@;
}
QPushButton:pressed {
    background: @accentDark@;
    color: @toggleCheckedText@;
}
QPushButton[toggleButton="true"] {
    min-height: 22px;
    padding: 6px 10px;
    background: @btnBg@;
    color: @text@;
    border: 1px solid @btnBorder@;
    border-radius: @controlRadius@px;
    font-weight: 600;
}
QPushButton[toggleButton="true"]:hover:!disabled {
    border-color: @accent@;
    background: @selection@;
    color: @text@;
}
QPushButton[toggleButton="true"]:checked {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
        stop:0 @toggleCheckedStart@, stop:1 @toggleCheckedEnd@);
    color: @toggleCheckedText@;
    border-color: @toggleCheckedBorder@;
    font-weight: 700;
}
QPushButton[toggleButton="true"]:checked:hover:!disabled {
    border-color: @text@;
    color: @toggleCheckedText@;
}
QFrame#actionBar[hasDivider="true"] {
    border-top: 1px solid @divider@;
    margin-top: 6px;
}
QPushButton[popupAction="true"] {
    min-height: 24px;
    padding: 6px 12px;
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
        stop:0 @popupTop@, stop:1 @popupBottom@);
    color: @popupText@;
    border: 1px solid @popupBorder@;
    border-left: 3px solid @popupAccent@;
    border-radius: @controlRadius@px;
    font-weight: 700;
}
QPushButton[popupAction="true"]:hover:!disabled {
    border-color: @popupAccent@;
    color: @text@;
}
QPushButton[liveStatsBadge="true"] {
    min-height: 22px;
    padding: 3px 10px;
    background: @selection@;
    color: @popupText@;
    border: 1px solid @popupBorder@;
    border-radius: @controlRadius@px;
    font-size: @subSize@pt;
    font-weight: 700;
}
QPushButton[liveStatsBadge="true"]:hover:!disabled {
    background: @popupTop@;
    border-color: @popupAccent@;
    color: @text@;
}
QPushButton[oneshotAction="true"] {
    min-height: 24px;
    padding: 6px 12px;
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
        stop:0 @popupTop@, stop:1 @popupBottom@);
    color: @text@;
    border: 1px solid @popupAccent@;
    border-left: 3px solid @popupAccent@;
    border-radius: @controlRadius@px;
    font-weight: 700;
}
QPushButton[oneshotAction="true"]:hover:!disabled {
    border-color: @text@;
    background: @popupBorder@;
    color: @text@;
}
QPushButton[primaryAction="true"] {
    min-height: 22px;
    padding: 6px 12px;
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
        stop:0 @toggleCheckedStart@, stop:1 @toggleCheckedEnd@);
    color: @toggleCheckedText@;
    border: 1px solid @toggleCheckedBorder@;
    border-radius: @controlRadius@px;
    font-weight: 700;
}
QPushButton[primaryAction="true"]:hover:!disabled {
    border-color: @text@;
    color: @toggleCheckedText@;
}
QPushButton[dangerAction="true"] {
    min-height: 24px;
    padding: 6px 12px;
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
        stop:0 #991B1B, stop:1 #B91C1C);
    border: 1px solid #EF4444;
    border-radius: @controlRadius@px;
    color: #FFFFFF;
    font-weight: 700;
}
QPushButton[dangerAction="true"]:hover:!disabled {
    border-color: #FCA5A5;
    background: #DC2626;
    color: #FFFFFF;
}
QPushButton[modeButton="true"] {
    min-height: 22px;
    padding: 6px 8px;
    color: @text@;
    background: @btnBg@;
    border: 1px solid @btnBorder@;
    border-radius: @controlRadius@px;
    font-weight: 600;
}
QPushButton[modeButton="true"]:hover:!disabled {
    color: @text@;
    background: @selection@;
    border-color: @accent@;
}
QPushButton[modeButton="true"][activeMode="true"] {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
        stop:0 @toggleCheckedStart@, stop:1 @toggleCheckedEnd@);
    color: @toggleCheckedText@;
    border-color: @toggleCheckedBorder@;
    font-weight: 700;
}
QPushButton[summaryHint="true"] {
    min-height: 22px;
    padding: 2px 6px;
    background: transparent;
    border: none;
    color: @muted@;
    font-size: @subSize@pt;
    font-weight: 500;
}
QPushButton[summaryHint="true"]:hover {
    color: @accent@;
    background: transparent;
}
QPushButton:disabled {
    color: @muted@;
    border-color: @border@;
}
QPushButton#sidebarApply {
    min-height: 28px;
    padding: 4px 12px;
    border-radius: @controlRadius@px;
    border: 1px solid transparent;
    background: @accent@;
    color: @toggleCheckedText@;
    font-weight: 700;
}
QPushButton#sidebarApply:hover:!disabled {
    background: @toggleCheckedEnd@;
    color: @toggleCheckedText@;
}
QPushButton#sidebarApply:disabled {
    background: @applyDisabledBg@;
    color: @muted@;
    border: 1px solid transparent;
}
QPushButton#sidebarCancel,
QPushButton#sidebarDefault {
    min-height: 28px;
    padding: 4px 12px;
    border-radius: @controlRadius@px;
    border: 1px solid transparent;
    background: @btnBg@;
    color: @text@;
    font-weight: 600;
}
QPushButton#sidebarCancel:hover:!disabled,
QPushButton#sidebarDefault:hover:!disabled {
    background: @selection@;
    border-color: @accent@;
    color: @accent@;
}
QPushButton#sidebarCancel:disabled,
QPushButton#sidebarDefault:disabled {
    background: rgba(128, 128, 128, 14);
    color: @muted@;
}
QSlider::groove:horizontal {
    height: 5px;
    background: @border@;
    border-radius: 3px;
}
QSlider::sub-page:horizontal {
    background: @sliderFill@;
    border-radius: 3px;
}
QSlider::handle:horizontal {
    width: 14px;
    height: 14px;
    margin: -5px 0;
    border: 2px solid @sliderHandleBorder@;
    border-radius: 8px;
    background: #F59E0B;
}
QSlider::handle:horizontal:hover {
    background: @accent@;
}
QCheckBox::indicator {
    width: 16px;
    height: 16px;
    border: 1px solid @btnBorder@;
    border-radius: 4px;
    background: @btnBg@;
}
QCheckBox::indicator:checked {
    background: @accent@;
    border-color: @accent@;
}
QStatusBar {
    color: @muted@;
    background: @sidebar@;
    border-top: 1px solid @border@;
}
QMenuBar {
    background-color: @headerTop@;
    color: @text@;
    border: none;
    border-bottom: 1px solid @border@;
    padding: 2px 8px;
}
QMenuBar::item {
    background: transparent;
    color: @text@;
    padding: 4px 10px;
    border-radius: 4px;
}
QMenuBar::item:selected {
    background: @selection@;
    color: @accent@;
}
QMenu {
    background-color: @dropdownBg@;
    color: @text@;
    border: 1px solid @border@;
    border-radius: @controlRadius@px;
    padding: 4px;
}
QMenu::item {
    background-color: @dropdownBg@;
    padding: 6px 22px 6px 12px;
    border-radius: 4px;
}
QMenu::item:selected {
    background-color: @dropdownSelBg@;
    color: @accent@;
}
QMessageBox, QDialog {
    background: @window@;
    color: @text@;
}
)QSS");

    const int controlRadius = std::max(4, palette.radius - 4);
    const QString heroBottom = palette.imperial ? QStringLiteral("#142410")
                                                : QStringLiteral("#2A1508");

    style.replace(QStringLiteral("@window@"), palette.window);
    style.replace(QStringLiteral("@sidebar@"), palette.sidebar);
    style.replace(QStringLiteral("@headerTop@"), palette.headerTop);
    style.replace(QStringLiteral("@headerBottom@"), palette.headerBottom);
    style.replace(QStringLiteral("@headerBorder@"), palette.headerBorder);
    style.replace(QStringLiteral("@headerBorderWidth@"),
                  palette.imperial ? QStringLiteral("2px")
                                   : QStringLiteral("1px"));
    style.replace(QStringLiteral("@headerTitleColor@"),
                  palette.headerTitleColor);
    style.replace(QStringLiteral("@headerTitleSize@"),
                  QString::number(palette.imperial ? fontSize + 2
                                                   : fontSize + 1));
    style.replace(QStringLiteral("@headerLetterSpacing@"),
                  palette.imperial ? QStringLiteral("1px")
                                   : QStringLiteral("0.2px"));
    style.replace(QStringLiteral("@pageTitleColor@"), palette.pageTitleColor);
    style.replace(QStringLiteral("@pageTitleSpacing@"),
                  palette.imperial ? QStringLiteral("1.5px")
                                   : QStringLiteral("0px"));
    style.replace(QStringLiteral("@cardTitleColor@"), palette.cardTitleColor);
    style.replace(QStringLiteral("@panel@"), palette.panel);
    style.replace(QStringLiteral("@panelEnd@"), palette.panelEnd);
    style.replace(QStringLiteral("@cardBorderTop@"), palette.cardBorderTop);
    style.replace(QStringLiteral("@text@"), palette.text);
    style.replace(QStringLiteral("@sidebarText@"), sidebarText);
    style.replace(QStringLiteral("@muted@"), palette.muted);
    style.replace(QStringLiteral("@accent@"), palette.accent);
    style.replace(QStringLiteral("@accentDark@"), palette.accentDark);
    style.replace(QStringLiteral("@border@"), palette.border);
    style.replace(QStringLiteral("@selection@"), palette.selection);
    style.replace(QStringLiteral("@sidebarSelectedBg@"),
                  palette.sidebarSelectedBg);
    style.replace(QStringLiteral("@sidebarSelectedBorder@"),
                  palette.sidebarSelectedBorder);
    style.replace(QStringLiteral("@sidebarSelectedText@"),
                  palette.isLight ? palette.accentDark : palette.accent);
    style.replace(QStringLiteral("@value@"), palette.value);
    style.replace(QStringLiteral("@btnBg@"), palette.btnBg);
    style.replace(QStringLiteral("@btnBorder@"), palette.btnBorder);
    style.replace(QStringLiteral("@dropdownBg@"), palette.dropdownBg);
    style.replace(QStringLiteral("@dropdownSelBg@"), palette.dropdownSelBg);
    style.replace(
        QStringLiteral("@downArrow@"),
        palette.isLight
            ? QStringLiteral(":/org/x3d-toggle/icons/chevron-down-dark.png")
            : QStringLiteral(":/org/x3d-toggle/icons/chevron-down-light.png"));
    style.replace(QStringLiteral("@bannerBg@"), palette.bannerBg);
    style.replace(QStringLiteral("@bannerBorder@"), palette.bannerBorder);
    style.replace(QStringLiteral("@toggleCheckedStart@"),
                  palette.toggleCheckedStart);
    style.replace(QStringLiteral("@toggleCheckedEnd@"),
                  palette.toggleCheckedEnd);
    style.replace(QStringLiteral("@toggleCheckedBorder@"),
                  palette.toggleCheckedBorder);
    style.replace(QStringLiteral("@toggleCheckedText@"),
                  palette.toggleCheckedText);
    style.replace(QStringLiteral("@popupTop@"), palette.popupTop);
    style.replace(QStringLiteral("@popupBottom@"), palette.popupBottom);
    style.replace(QStringLiteral("@popupBorder@"), palette.popupBorder);
    style.replace(QStringLiteral("@popupAccent@"), palette.popupAccent);
    style.replace(QStringLiteral("@popupText@"), palette.popupText);
    style.replace(QStringLiteral("@sliderFill@"), palette.sliderFill);
    style.replace(QStringLiteral("@sliderHandleBorder@"),
                  palette.sliderHandleBorder);
    style.replace(QStringLiteral("@applyDisabledBg@"), palette.applyDisabledBg);
    style.replace(QStringLiteral("@heroBottom@"), heroBottom);
    style.replace(QStringLiteral("@divider@"),
                  QStringLiteral("rgba(128, 128, 128, 22)"));
    style.replace(QStringLiteral("@font@"), font);
    style.replace(QStringLiteral("@heading@"), heading);
    style.replace(QStringLiteral("@mono@"), mono);
    style.replace(QStringLiteral("@size@"), QString::number(fontSize));
    style.replace(QStringLiteral("@titleSize@"),
                  QString::number(std::max(8, fontSize - 2)));
    style.replace(QStringLiteral("@subSize@"),
                  QString::number(std::max(8, fontSize - 2)));
    style.replace(QStringLiteral("@radius@"),
                  QString::number(palette.radius));
    style.replace(QStringLiteral("@controlRadius@"),
                  QString::number(controlRadius));
    return style;
}

void styleComboBoxPopup(QComboBox *combo)
{
    if (!combo)
        return;
    if (!qobject_cast<QListView *>(combo->view())) {
        auto *lv = new QListView(combo);
        lv->setUniformItemSizes(true);
        combo->setView(lv);
    }
    const PopupThemeColors &c = currentPopupColors();
    if (QAbstractItemView *view = combo->view()) {
        enforceOpaqueWidget(view, c);
        enforceOpaqueWidget(view->viewport(), c);
        if (QWidget *container = view->parentWidget())
            enforceOpaqueWidget(container, c);
    }
}

ButtonTextColors currentButtonTextColors()
{
    return g_buttonColors;
}

ThemePreferences currentThemePreferences()
{
    return storedThemePreferences();
}

QPalette appPaletteFor(const ThemePreferences &preferences)
{
    const Palette pal =
        paletteFor(preferences.themeIndex, preferences.colorIndex);
    QPalette appPal = QApplication::palette();
    appPal.setColor(QPalette::Window, QColor(pal.window));
    appPal.setColor(QPalette::Base, QColor(pal.dropdownBg));
    appPal.setColor(QPalette::AlternateBase, QColor(pal.panel));
    appPal.setColor(QPalette::Button, QColor(pal.btnBg));
    appPal.setColor(QPalette::Text, QColor(pal.text));
    appPal.setColor(QPalette::WindowText, QColor(pal.text));
    appPal.setColor(QPalette::ButtonText, QColor(pal.text));
    appPal.setColor(QPalette::Highlight, QColor(pal.dropdownSelBg));
    appPal.setColor(QPalette::HighlightedText, QColor(pal.accent));
    return appPal;
}

QFont appFontFor(const ThemePreferences &preferences)
{
    QFont font = QApplication::font();
    font.setPointSize(std::clamp(preferences.fontSizePt, 9, 18));
    return font;
}

QString userPopoverStyleSheet(const ThemePreferences &preferences)
{
    const Palette pal =
        paletteFor(preferences.themeIndex, preferences.colorIndex);
    const int fontSize = std::clamp(preferences.fontSizePt, 9, 18);
    const QString font = fontFamily(preferences.fontIndex);
    const QString heading =
        headingFamily(preferences.themeIndex, preferences.fontIndex);
    const int radius = std::min(pal.radius, 8);

    QString css = QStringLiteral(R"QSS(
SniPopover[themeMode="user"] {
    background-color: @window@;
    color: @text@;
    border: 1px solid @headerBorder@;
    border-radius: @radius@px;
    font-family: @font@;
    font-size: @size@pt;
}
SniPopover[themeMode="user"] QWidget {
    background: transparent;
    color: @text@;
    font-family: @font@;
    font-size: @size@pt;
}
SniPopover[themeMode="user"] QLabel#sniPopoverTitle {
    color: @headerTitle@;
    font-family: @heading@;
    font-size: @titlePt@pt;
    font-weight: 700;
}
SniPopover[themeMode="user"] QLabel[sniSection="true"] {
    color: @cardTitle@;
    font-family: @heading@;
    font-weight: 700;
}
SniPopover[themeMode="user"] QLabel[sniMuted="true"] {
    color: @muted@;
    font-size: @smallPt@pt;
}
SniPopover[themeMode="user"] QLabel[sniValue="true"] {
    color: @value@;
    font-weight: 600;
}
SniPopover[themeMode="user"] QFrame#sniDivider {
    background-color: @border@;
    border: none;
    max-height: 1px;
    min-height: 1px;
}
SniPopover[themeMode="user"] QTabBar::tab {
    background: transparent;
    color: @muted@;
    border: none;
    border-bottom: 2px solid transparent;
    padding: 7px 12px 6px 12px;
    font-weight: 600;
}
SniPopover[themeMode="user"] QTabBar::tab:selected {
    color: @accent@;
    border-bottom: 2px solid @accent@;
    background: @selection@;
}
SniPopover[themeMode="user"] QTabBar::tab:hover:!selected {
    color: @text@;
}
SniPopover[themeMode="user"] QToolButton[sniHeaderIcon="true"] {
    background: transparent;
    border: 1px solid transparent;
    border-radius: 5px;
    padding: 4px;
    color: @accent@;
}
SniPopover[themeMode="user"] QToolButton[sniHeaderIcon="true"]:hover,
SniPopover[themeMode="user"] QToolButton[sniHeaderIcon="true"]:checked {
    background-color: @selection@;
    border-color: @accentDark@;
}
SniPopover[themeMode="user"] QToolButton#sniIrqExpander {
    background-color: @panel@;
    color: @text@;
    border: 1px solid @border@;
    border-radius: 5px;
    padding: 5px 8px;
    text-align: left;
    font-weight: 600;
}
SniPopover[themeMode="user"] QPushButton[sniPill="true"],
SniPopover[themeMode="user"] QPushButton[sniFooterBtn="true"] {
    background-color: @btnBg@;
    color: @text@;
    border: 1px solid @btnBorder@;
    border-radius: 5px;
    padding: 5px 10px;
    min-height: 26px;
    font-weight: 600;
}
SniPopover[themeMode="user"] QPushButton[sniPill="true"]:hover,
SniPopover[themeMode="user"] QPushButton[sniFooterBtn="true"]:hover {
    border-color: @accent@;
}
SniPopover[themeMode="user"] QPushButton[sniPill="true"]:checked,
SniPopover[themeMode="user"] QPushButton[sniFooterBtn="true"]:checked,
SniPopover[themeMode="user"] QPushButton#sniMasterToggle:checked {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
        stop:0 @toggleStart@, stop:1 @toggleEnd@);
    color: @toggleText@;
    border: 1px solid @toggleBorder@;
}
SniPopover[themeMode="user"] QComboBox {
    background-color: @dropdownBg@;
    color: @text@;
    border: 1px solid @btnBorder@;
    border-radius: 5px;
    padding: 4px 8px;
    min-height: 24px;
}
SniPopover[themeMode="user"] QComboBox:hover,
SniPopover[themeMode="user"] QComboBox:focus {
    border-color: @accent@;
}
SniPopover[themeMode="user"] QComboBox QAbstractItemView {
    background-color: @dropdownBg@;
    color: @text@;
    border: 1px solid @border@;
    selection-background-color: @dropdownSelBg@;
    selection-color: @accent@;
    outline: none;
}
SniPopover[themeMode="user"] QSlider::groove:horizontal {
    height: 4px;
    background: @border@;
    border-radius: 2px;
}
SniPopover[themeMode="user"] QSlider::sub-page:horizontal {
    height: 4px;
    background: @sliderFill@;
    border-radius: 2px;
}
SniPopover[themeMode="user"] QSlider::handle:horizontal {
    background: @panel@;
    border: 2px solid @sliderHandleBorder@;
    width: 14px;
    height: 14px;
    margin: -5px 0;
    border-radius: 7px;
}
QMenu[themeMode="user"] {
    background-color: @dropdownBg@;
    color: @text@;
    border: 1px solid @border@;
    border-radius: 6px;
    padding: 4px;
    font-family: @font@;
    font-size: @size@pt;
}
QMenu[themeMode="user"]::item {
    padding: 6px 16px 6px 10px;
    border-radius: 4px;
    background: transparent;
    color: @text@;
}
QMenu[themeMode="user"]::item:selected {
    background-color: @dropdownSelBg@;
    color: @accent@;
}
)QSS");

    css.replace(QStringLiteral("@window@"), pal.window);
    css.replace(QStringLiteral("@panel@"), pal.panel);
    css.replace(QStringLiteral("@headerBorder@"), pal.headerBorder);
    css.replace(QStringLiteral("@headerTitle@"), pal.headerTitleColor);
    css.replace(QStringLiteral("@cardTitle@"), pal.cardTitleColor);
    css.replace(QStringLiteral("@text@"), pal.text);
    css.replace(QStringLiteral("@muted@"), pal.muted);
    css.replace(QStringLiteral("@value@"), pal.value);
    css.replace(QStringLiteral("@accent@"), pal.accent);
    css.replace(QStringLiteral("@accentDark@"), pal.accentDark);
    css.replace(QStringLiteral("@border@"), pal.border);
    css.replace(QStringLiteral("@selection@"), pal.selection);
    css.replace(QStringLiteral("@btnBg@"), pal.btnBg);
    css.replace(QStringLiteral("@btnBorder@"), pal.btnBorder);
    css.replace(QStringLiteral("@toggleStart@"), pal.toggleCheckedStart);
    css.replace(QStringLiteral("@toggleEnd@"), pal.toggleCheckedEnd);
    css.replace(QStringLiteral("@toggleBorder@"), pal.toggleCheckedBorder);
    css.replace(QStringLiteral("@toggleText@"), pal.toggleCheckedText);
    css.replace(QStringLiteral("@dropdownBg@"), pal.dropdownBg);
    css.replace(QStringLiteral("@dropdownSelBg@"), pal.dropdownSelBg);
    css.replace(QStringLiteral("@sliderFill@"), pal.sliderFill);
    css.replace(QStringLiteral("@sliderHandleBorder@"), pal.sliderHandleBorder);
    css.replace(QStringLiteral("@font@"), font);
    css.replace(QStringLiteral("@heading@"), heading);
    css.replace(QStringLiteral("@size@"), QString::number(fontSize));
    css.replace(QStringLiteral("@titlePt@"), QString::number(fontSize + 2));
    css.replace(QStringLiteral("@smallPt@"),
                QString::number(std::max(8, fontSize - 1)));
    css.replace(QStringLiteral("@radius@"), QString::number(radius));
    return css;
}

void applyAppThemeToWidget(QWidget *widget)
{
    if (!widget)
        return;
    const ThemePreferences prefs = storedThemePreferences();
    widget->setProperty("x3dAppThemed", true);
    widget->setPalette(appPaletteFor(prefs));
    widget->setFont(appFontFor(prefs));
    widget->setStyleSheet(themeStyleSheet(prefs));
    for (QComboBox *combo : widget->findChildren<QComboBox *>())
        styleComboBoxPopup(combo);
    if (widget->style()) {
        widget->style()->unpolish(widget);
        widget->style()->polish(widget);
    }
    widget->update();
}

void applyThemePreferences(ThemePreferences preferences)
{
    preferences.themeIndex = std::clamp(preferences.themeIndex, 0, 5);
    preferences.colorIndex = std::clamp(preferences.colorIndex, 0, 5);
    preferences.fontIndex = std::clamp(preferences.fontIndex, 0, 4);
    preferences.fontSizePt = std::clamp(preferences.fontSizePt, 9, 18);
    preferences.updateIntervalMs =
        std::clamp(preferences.updateIntervalMs, 250, 5000);
    preferences.cardColumns =
        std::clamp(preferences.cardColumns, 1, 4);
    storedThemePreferences() = preferences;

    const Palette pal =
        paletteFor(preferences.themeIndex, preferences.colorIndex);
    g_buttonColors.normal = QColor(pal.text);
    g_buttonColors.checked = QColor(pal.toggleCheckedText);
    g_buttonColors.popup = QColor(pal.popupText);
    g_buttonColors.muted = QColor(pal.muted);
    g_buttonColors.danger = QColor(QStringLiteral("#FFFFFF"));
    g_buttonColors.accent = QColor(pal.accent);
    PopupThemeColors &pc = currentPopupColors();
    pc.bg = QColor(pal.dropdownBg);
    pc.fg = QColor(pal.text);
    pc.selBg = QColor(pal.dropdownSelBg);
    pc.selFg = QColor(pal.accent);

    static bool filterInstalled = false;
    if (!filterInstalled && qApp) {
        filterInstalled = true;
        qApp->installEventFilter(new OpaquePopupEventFilter(qApp));
    }

    const QPalette appPal = appPaletteFor(preferences);
    const QFont appFont = appFontFor(preferences);
    const QString popCss = userPopoverStyleSheet(preferences);

    for (QWidget *top : QApplication::topLevelWidgets()) {
        if (!top)
            continue;
        if (top->property("x3dAppThemed").toBool()) {
            applyAppThemeToWidget(top);
            continue;
        }
        if (top->objectName() == QLatin1String("sniPopover") &&
            top->property("themeMode").toString() == QLatin1String("user")) {
            top->setPalette(appPal);
            top->setFont(appFont);
            top->setStyleSheet(popCss);
            for (QMenu *menu : top->findChildren<QMenu *>()) {
                if (menu) {
                    menu->setProperty("themeMode", QStringLiteral("user"));
                    menu->setPalette(appPal);
                    menu->setFont(appFont);
                    menu->setStyleSheet(popCss);
                }
            }
            for (QComboBox *combo : top->findChildren<QComboBox *>())
                styleComboBoxPopup(combo);
            if (top->style()) {
                top->style()->unpolish(top);
                top->style()->polish(top);
            }
            top->update();
        }
    }
}
