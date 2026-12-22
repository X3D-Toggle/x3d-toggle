#include "sni_popover.hpp"

#include "../lib/theme.hpp"
#include "error.h"
#include "libc.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QCursor>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QMargins>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QScrollArea>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedWidget>
#include <QStyle>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>
#include <QVariant>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>

#ifdef HAVE_LAYER_SHELL_QT
#include <LayerShellQt/Window>
#endif

namespace {

constexpr int kPopoverPollMs = 1500;
constexpr int kDebounceMs = 200;
constexpr int kMinWidth = 340;
constexpr int kMinHeight = 360;
constexpr int kDefaultWidth = 410;
constexpr int kDefaultHeight = 560;
constexpr int kMaxWidth = 760;
constexpr int kMaxHeight = 960;
constexpr int kResizeMargin = 7;
constexpr int kOpPopoverPoll = 141;

QFrame *makeDivider(QWidget *parent)
{
    auto *line = new QFrame(parent);
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Plain);
    line->setObjectName(QStringLiteral("sniDivider"));
    return line;
}

QLabel *makeSectionLabel(const QString &text, QWidget *parent)
{
    auto *lbl = new QLabel(text, parent);
    lbl->setProperty("sniSection", true);
    return lbl;
}

QPushButton *makeToggle(const QString &label, QWidget *parent)
{
    auto *btn = new QPushButton(label, parent);
    btn->setCheckable(true);
    btn->setProperty("sniPill", true);
    btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return btn;
}

QWidget *makeFormRow(const QString &label, QWidget *control, QWidget *parent)
{
    auto *row = new QWidget(parent);
    auto *lay = new QHBoxLayout(row);
    lay->setContentsMargins(0, 2, 0, 2);
    lay->setSpacing(10);
    auto *lbl = new QLabel(label, row);
    lbl->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    lay->addWidget(lbl, 1);
    control->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    lay->addWidget(control, 1);
    return row;
}

void setComboByData(QComboBox *combo, const QString &val)
{
    if (!combo)
        return;
    QSignalBlocker blocker(combo);
    const int idx = combo->findData(val, Qt::UserRole, Qt::MatchFixedString);
    if (idx >= 0)
        combo->setCurrentIndex(idx);
}

QString formatSliderText(const sniSLIDER_SPEC *spec, int value)
{
    if (!spec || !spec->unit || !spec->unit[0])
        return QString::number(value);
    return QStringLiteral("%1 %2").arg(value).arg(QString::fromUtf8(spec->unit));
}

bool isWaylandSession()
{
    return QGuiApplication::platformName().startsWith(
        QStringLiteral("wayland"), Qt::CaseInsensitive);
}

void repolishRecursive(QWidget *root)
{
    if (!root)
        return;
    if (root->style()) {
        root->style()->unpolish(root);
        root->style()->polish(root);
    }
    for (QWidget *child : root->findChildren<QWidget *>()) {
        if (child && child->style()) {
            child->style()->unpolish(child);
            child->style()->polish(child);
            child->update();
        }
    }
    root->update();
}

} // namespace

SniPopover::SniPopover(Controller *controller, QWidget *parent)
    : QFrame(parent)
    , m_controller(controller)
    , m_pollTimer(new QTimer(this))
{
    setObjectName(QStringLiteral("sniPopover"));
    setFrameShape(QFrame::StyledPanel);
    setFrameShadow(QFrame::Plain);
    setMouseTracking(true);

    Qt::WindowFlags flags =
        isWaylandSession()
            ? (Qt::Tool | Qt::FramelessWindowHint)
            : (Qt::Popup | Qt::FramelessWindowHint);
    setWindowFlags(flags);
    setAttribute(Qt::WA_QuitOnClose, false);

    setMinimumSize(kMinWidth, kMinHeight);
    setMaximumSize(kMaxWidth, kMaxHeight);
    resize(kDefaultWidth, kDefaultHeight);

    buildUi();
    m_themeMode = sni_config_load_theme_mode(nullptr);
    applyCurrentThemeMode();

    installEventFilter(this);
    if (qGuiApp) {
        connect(qGuiApp, &QGuiApplication::applicationStateChanged, this,
                [this](Qt::ApplicationState state) {
                    if (state != Qt::ApplicationActive)
                        tryDismiss();
                });
    }

    m_pollTimer->setInterval(kPopoverPollMs);
    connect(m_pollTimer, &QTimer::timeout, this, &SniPopover::onPollTick);

    if (m_controller) {
        connect(m_controller, &Controller::commandsCompleted, this,
                &SniPopover::onCommandsCompleted);
    }
}

SniPopover::~SniPopover()
{
    m_pollTimer->stop();
}

void SniPopover::setThemeMode(sniTHEME_MODE mode)
{
    const sniTHEME_MODE normalized =
        (mode == SNI_THEME_USER) ? SNI_THEME_USER : SNI_THEME_SYSTEM;
    m_themeMode = normalized;
    applyCurrentThemeMode();
}

void SniPopover::applyCurrentThemeMode()
{
    if (m_themeMode == SNI_THEME_USER) {
        const ThemePreferences prefs = currentThemePreferences();
        const QPalette appPal = appPaletteFor(prefs);
        const QFont appFont = appFontFor(prefs);
        const QString css = userPopoverStyleSheet(prefs);

        setProperty("themeMode", QStringLiteral("user"));
        setPalette(appPal);
        setFont(appFont);
        setStyleSheet(css);

        if (m_moreMenu) {
            m_moreMenu->setProperty("themeMode", QStringLiteral("user"));
            m_moreMenu->setPalette(appPal);
            m_moreMenu->setFont(appFont);
            m_moreMenu->setStyleSheet(css);
        }
        for (QComboBox *combo : findChildren<QComboBox *>()) {
            if (!combo)
                continue;
            styleComboBoxPopup(combo);
            if (combo->view()) {
                combo->view()->setProperty("themeMode", QStringLiteral("user"));
                if (QWidget *popup = combo->view()->window())
                    popup->setProperty("themeMode", QStringLiteral("user"));
            }
        }
        repolishRecursive(this);
        return;
    }

    /* Native System Theme: zero QSS, zero custom palette/font overrides */
    setProperty("themeMode", QStringLiteral("system"));
    setStyleSheet(QString());
    setPalette(QPalette());
    setFont(QFont());

    if (m_moreMenu) {
        m_moreMenu->setProperty("themeMode", QStringLiteral("system"));
        m_moreMenu->setStyleSheet(QString());
        m_moreMenu->setPalette(QPalette());
        m_moreMenu->setFont(QFont());
        repolishRecursive(m_moreMenu);
    }
    for (QComboBox *combo : findChildren<QComboBox *>()) {
        if (!combo || !combo->view())
            continue;
        combo->view()->setProperty("themeMode", QStringLiteral("system"));
        combo->view()->setStyleSheet(QString());
        combo->view()->setPalette(QPalette());
        combo->view()->setFont(QFont());
        if (combo->view()->viewport()) {
            combo->view()->viewport()->setPalette(QPalette());
            combo->view()->viewport()->setAutoFillBackground(false);
        }
        if (QWidget *popup = combo->view()->window()) {
            popup->setProperty("themeMode", QStringLiteral("system"));
            popup->setStyleSheet(QString());
            popup->setPalette(QPalette());
            popup->setFont(QFont());
        }
    }
    repolishRecursive(this);
}

void SniPopover::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    /* A. Clean Plasma Applet Header (modeled on Audio Volume) */
    auto *headerWrap = new QWidget(this);
    auto *headerRow = new QHBoxLayout(headerWrap);
    headerRow->setContentsMargins(14, 8, 10, 6);
    headerRow->setSpacing(4);

    auto *titleLbl = new QLabel(QStringLiteral("X3D Toggle"), headerWrap);
    titleLbl->setObjectName(QStringLiteral("sniPopoverTitle"));
    headerRow->addWidget(titleLbl, 1);

    m_moreBtn = new QToolButton(headerWrap);
    m_moreBtn->setAutoRaise(true);
    m_moreBtn->setProperty("sniHeaderIcon", true);
    m_moreBtn->setIcon(QIcon::fromTheme(QStringLiteral("application-menu")));
    m_moreBtn->setIconSize(QSize(16, 16));
    m_moreBtn->setToolTip(QStringLiteral("More Actions"));
    m_moreMenu = new QMenu(this);
    m_moreMenu->setObjectName(QStringLiteral("sniMoreMenu"));
    m_moreMenu->addAction(QStringLiteral("Reload Daemon Config"), this, [this] {
        dispatchCommand(QStringLiteral("CONFIG_SYNC"));
    });
    m_moreMenu->addAction(QStringLiteral("Hardware Dry Run"), this,
                          &SniPopover::openDryRunRequested);
    m_moreMenu->addAction(QStringLiteral("SNI Theme && Tooltip"), this,
                          &SniPopover::openSniStyleRequested);
    m_moreMenu->addAction(QStringLiteral("Documentation"), this,
                          &SniPopover::openDocsRequested);
    connect(m_moreBtn, &QToolButton::clicked, this, &SniPopover::showMoreMenu);
    registerMenuGuard(m_moreMenu);

    m_configureBtn = new QToolButton(headerWrap);
    m_configureBtn->setAutoRaise(true);
    m_configureBtn->setProperty("sniHeaderIcon", true);
    m_configureBtn->setIcon(QIcon::fromTheme(QStringLiteral("configure")));
    m_configureBtn->setIconSize(QSize(16, 16));
    m_configureBtn->setToolTip(QStringLiteral("Configure X3D Toggle"));
    connect(m_configureBtn, &QToolButton::clicked, this, [this] {
        if (!m_pinned)
            hide();
        emit configureRequested();
    });

    m_pinBtn = new QToolButton(headerWrap);
    m_pinBtn->setAutoRaise(true);
    m_pinBtn->setProperty("sniHeaderIcon", true);
    m_pinBtn->setCheckable(true);
    m_pinBtn->setIcon(QIcon::fromTheme(QStringLiteral("window-pin")));
    m_pinBtn->setIconSize(QSize(16, 16));
    m_pinBtn->setToolTip(QStringLiteral("Keep Open"));
    connect(m_pinBtn, &QToolButton::toggled, this, &SniPopover::setPinned);

    headerRow->addWidget(m_moreBtn);
    headerRow->addWidget(m_configureBtn);
    headerRow->addWidget(m_pinBtn);
    root->addWidget(headerWrap);

    /* B. Native QTabBar */
    m_tabBar = new QTabBar(this);
    m_tabBar->setObjectName(QStringLiteral("sniTabBar"));
    m_tabBar->setDocumentMode(true);
    m_tabBar->setExpanding(true);
    m_tabBar->setDrawBase(true);
    m_tabBar->addTab(QStringLiteral("Settings"));
    connect(m_tabBar, &QTabBar::currentChanged, this, [this](int index) {
        if (m_stack && index >= 0 && index < m_stack->count())
            m_stack->setCurrentIndex(index);
    });
    root->addWidget(m_tabBar);

    /* C. Compact Master Control + Non-Clipping Status Strip */
    auto *statusWrap = new QWidget(this);
    auto *statusLay = new QVBoxLayout(statusWrap);
    statusLay->setContentsMargins(14, 8, 14, 8);
    statusLay->setSpacing(6);

    auto *masterRow = new QHBoxLayout();
    masterRow->setContentsMargins(0, 0, 0, 0);
    masterRow->setSpacing(10);
    auto *masterLbl = new QLabel(QStringLiteral("X3D Orchestration"), statusWrap);
    masterLbl->setProperty("sniSection", true);
    m_masterToggle = makeToggle(QStringLiteral("Active"), statusWrap);
    m_masterToggle->setObjectName(QStringLiteral("sniMasterToggle"));
    m_masterToggle->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_masterToggle->setMinimumWidth(92);
    connect(m_masterToggle, &QPushButton::toggled, this, [this](bool on) {
        m_masterToggle->setText(on ? QStringLiteral("Active")
                                   : QStringLiteral("Disabled"));
        if (m_syncing)
            return;
        dispatchCommand(QString::fromUtf8(sni_master_command(on ? 1 : 0)));
    });
    masterRow->addWidget(masterLbl, 1);
    masterRow->addWidget(m_masterToggle, 0);
    statusLay->addLayout(masterRow);

    m_statusSummary = new QLabel(statusWrap);
    m_statusSummary->setProperty("sniMuted", true);
    m_statusSummary->setWordWrap(true);
    updateStatusLine();
    statusLay->addWidget(m_statusSummary);
    root->addWidget(statusWrap);
    root->addWidget(makeDivider(this));

    /* D. Scrollable Scalable Two-Tab Body */
    m_stack = new QStackedWidget(this);
    m_stack->setObjectName(QStringLiteral("sniStack"));
    m_stack->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    m_settingsScroll = new QScrollArea(m_stack);
    m_settingsScroll->setWidgetResizable(true);
    m_settingsScroll->setFrameShape(QFrame::NoFrame);
    m_settingsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_settingsScroll->setWidget(buildSettingsTab());

    m_advancedScroll = new QScrollArea(m_stack);
    m_advancedScroll->setWidgetResizable(true);
    m_advancedScroll->setFrameShape(QFrame::NoFrame);
    m_advancedScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_advancedScroll->setWidget(buildAdvancedTab());

    m_stack->addWidget(m_settingsScroll);
    m_stack->addWidget(m_advancedScroll);
    m_stack->setCurrentIndex(0);
    root->addWidget(m_stack, 1);

    /* E. Compact Single-Row Footer: Lifecycle Modes Bar */
    root->addWidget(makeDivider(this));
    auto *footerWrap = new QWidget(this);
    auto *footer = new QHBoxLayout(footerWrap);
    footer->setContentsMargins(12, 8, 12, 10);
    footer->setSpacing(6);

    m_btnWake = new QPushButton(QStringLiteral("Wake"), footerWrap);
    m_btnWake->setProperty("sniFooterBtn", true);
    m_btnSleep = new QPushButton(QStringLiteral("Sleep"), footerWrap);
    m_btnSleep->setProperty("sniFooterBtn", true);
    m_btnAutostart = makeToggle(QStringLiteral("Autostart"), footerWrap);
    m_btnAutostart->setObjectName(QStringLiteral("sniAutostartBtn"));
    m_btnAutostart->setProperty("sniFooterBtn", true);
    m_btnAutostart->setToolTip(QStringLiteral(
        "Enable / Disable Desktop Login Autostart for System Tray"));
    m_btnAutostart->setChecked(sni_autostart_is_enabled(nullptr) != 0);
    m_tbSystemdUnit = makeToggle(QStringLiteral("Boot Unit"), footerWrap);
    m_tbSystemdUnit->setProperty("sniFooterBtn", true);
    m_tbSystemdUnit->setToolTip(QStringLiteral("Enable / Disable Systemd Boot Unit"));

    connect(m_btnWake, &QPushButton::clicked, this, [this] {
        dispatchCommand(QString::fromUtf8(
            sni_lifecycle_command(SNI_LIFECYCLE_WAKE, 1)));
    });
    connect(m_btnSleep, &QPushButton::clicked, this, [this] {
        dispatchCommand(QString::fromUtf8(
            sni_lifecycle_command(SNI_LIFECYCLE_SLEEP, 1)));
    });
    connect(m_btnAutostart, &QPushButton::toggled, this, [this](bool on) {
        if (m_syncing)
            return;
        if (sni_autostart_set_enabled(nullptr, on ? 1 : 0, "qt6") !=
            ERR_SUCCESS) {
            QSignalBlocker b(m_btnAutostart);
            m_btnAutostart->setChecked(sni_autostart_is_enabled(nullptr) != 0);
            return;
        }
        if (m_controller)
            (void)m_controller->requestRefresh(CARD_PAGE_SERVICE);
    });
    connect(m_tbSystemdUnit, &QPushButton::toggled, this, [this](bool on) {
        if (m_syncing)
            return;
        dispatchCommand(QString::fromUtf8(
            sni_lifecycle_command(SNI_LIFECYCLE_SYSTEMD_UNIT, on ? 1 : 0)));
    });

    footer->addWidget(m_btnWake, 1);
    footer->addWidget(m_btnSleep, 1);
    footer->addWidget(m_btnAutostart, 1);
    footer->addWidget(m_tbSystemdUnit, 1);
    root->addWidget(footerWrap);
}

QWidget *SniPopover::buildSliderControl(sniSLIDER_ID id)
{
    const sniSLIDER_SPEC *spec = sni_slider_spec(id);
    auto *box = new QWidget(this);
    auto *lay = new QVBoxLayout(box);
    lay->setContentsMargins(0, 2, 0, 4);
    lay->setSpacing(4);

    auto *lbl = new QLabel(QString::fromUtf8(spec->label), box);
    lay->addWidget(lbl);

    auto *ctrlRow = new QHBoxLayout();
    ctrlRow->setContentsMargins(0, 0, 0, 0);
    ctrlRow->setSpacing(10);

    auto *slider = new QSlider(Qt::Horizontal, box);
    slider->setRange(spec->minimum, spec->maximum);
    slider->setSingleStep(spec->step);
    slider->setPageStep(
        std::max(spec->step, (spec->maximum - spec->minimum) / 10));
    slider->setValue(spec->default_value);

    auto *val = new QLabel(formatSliderText(spec, spec->default_value), box);
    val->setProperty("sniValue", true);
    val->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    val->setMinimumWidth(48);

    ctrlRow->addWidget(slider, 1);
    ctrlRow->addWidget(val, 0);
    lay->addLayout(ctrlRow);

    auto *debounce = new QTimer(this);
    debounce->setSingleShot(true);
    debounce->setInterval(kDebounceMs);

    SliderRow row;
    row.id = id;
    row.slider = slider;
    row.valueLabel = val;
    row.debounce = debounce;
    row.lastCommitted = spec->default_value;
    m_sliders.insert(static_cast<int>(id), row);

    connect(slider, &QSlider::valueChanged, this,
            [this, id, spec, val, slider, debounce](int v) {
                val->setText(formatSliderText(spec, v));
                if (m_syncing)
                    return;
                if (!slider->isSliderDown())
                    debounce->start();
            });
    connect(slider, &QSlider::sliderReleased, this,
            [this, id, slider, debounce] {
                debounce->stop();
                if (m_syncing)
                    return;
                commitSlider(id, slider->value());
            });
    connect(debounce, &QTimer::timeout, this, [this, id, slider] {
        if (m_syncing || slider->isSliderDown())
            return;
        commitSlider(id, slider->value());
    });

    return box;
}

QWidget *SniPopover::buildSettingsTab()
{
    auto *page = new QWidget(this);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(14, 8, 14, 10);
    lay->setSpacing(6);

    lay->addWidget(makeSectionLabel(QStringLiteral("Service Behavior"), page));
    lay->addWidget(buildSliderControl(SNI_SLIDER_POLLING_INTERVAL));
    lay->addWidget(buildSliderControl(SNI_SLIDER_LOAD_THRESHOLD));

    m_ddDetection = new QComboBox(page);
    m_ddDetection->addItem(QStringLiteral("Strict"), QStringLiteral("1"));
    m_ddDetection->addItem(QStringLiteral("Loose"), QStringLiteral("2"));
    registerPopupGuard(m_ddDetection);
    connect(m_ddDetection, &QComboBox::currentIndexChanged, this,
            [this](int idx) {
                if (m_syncing || idx < 0)
                    return;
                dispatchCommand(QStringLiteral("SET_CONFIG DETECTION_LEVEL %1")
                                    .arg(m_ddDetection->itemData(idx).toString()));
            });
    lay->addWidget(
        makeFormRow(QStringLiteral("Detection Level"), m_ddDetection, page));

    m_ddFallback = new QComboBox(page);
    m_ddFallback->addItem(QStringLiteral("Default"), QStringLiteral("default"));
    m_ddFallback->addItem(QStringLiteral("Cache"), QStringLiteral("cache"));
    m_ddFallback->addItem(QStringLiteral("Frequency"),
                          QStringLiteral("frequency"));
    m_ddFallback->addItem(QStringLiteral("Dual"), QStringLiteral("dual"));
    registerPopupGuard(m_ddFallback);
    connect(m_ddFallback, &QComboBox::currentIndexChanged, this,
            [this](int idx) {
                if (m_syncing || idx < 0)
                    return;
                dispatchCommand(QStringLiteral("SET_CONFIG FALLBACK_PROFILE %1")
                                    .arg(m_ddFallback->itemData(idx).toString()));
            });
    lay->addWidget(
        makeFormRow(QStringLiteral("Fallback Profile"), m_ddFallback, page));

    m_ddState = new QComboBox(page);
    m_ddState->addItem(QStringLiteral("Default"), QStringLiteral("default"));
    m_ddState->addItem(QStringLiteral("Auto"), QStringLiteral("auto"));
    m_ddState->addItem(QStringLiteral("Manual"), QStringLiteral("manual"));
    registerPopupGuard(m_ddState);
    connect(m_ddState, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (m_syncing || idx < 0)
            return;
        const QString st = m_ddState->itemData(idx).toString();
        dispatchCommands({QStringLiteral("SET_CONFIG RUNTIME_STATE %1").arg(st),
                          QStringLiteral("SET_RUNTIME %1").arg(st)});
    });
    lay->addWidget(makeFormRow(QStringLiteral("Runtime State"), m_ddState, page));

    auto *togglesRow = new QHBoxLayout();
    togglesRow->setSpacing(6);
    m_tbWatchMode = makeToggle(QStringLiteral("Watch Mode"), page);
    m_tbEbpf = makeToggle(QStringLiteral("eBPF Detection"), page);
    connect(m_tbWatchMode, &QPushButton::toggled, this, [this](bool on) {
        if (m_syncing)
            return;
        dispatchCommand(
            QStringLiteral("SET_CONFIG IRQ_WATCH %1").arg(on ? 1 : 0));
    });
    connect(m_tbEbpf, &QPushButton::toggled, this, [this](bool on) {
        if (m_syncing)
            return;
        dispatchCommand(
            QStringLiteral("SET_CONFIG EBPF_ENABLE %1").arg(on ? 1 : 0));
    });
    togglesRow->addWidget(m_tbWatchMode, 1);
    togglesRow->addWidget(m_tbEbpf, 1);
    lay->addLayout(togglesRow);

    lay->addWidget(makeDivider(page));
    lay->addWidget(makeSectionLabel(QStringLiteral("Hardware & CPU"), page));

    m_ddDriver = new QComboBox(page);
    for (const char *v : {"active", "passive", "guided"})
        m_ddDriver->addItem(QString::fromLatin1(v), QString::fromLatin1(v));
    registerPopupGuard(m_ddDriver);
    connect(m_ddDriver, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (m_syncing || idx < 0)
            return;
        dispatchCommand(QStringLiteral("SET_PSTATE %1")
                            .arg(m_ddDriver->itemData(idx).toString()));
    });
    lay->addWidget(makeFormRow(QStringLiteral("Driver Mode"), m_ddDriver, page));

    m_ddGovernor = new QComboBox(page);
    for (const char *v : {"performance", "powersave", "schedutil", "ondemand",
                          "conservative", "userspace"})
        m_ddGovernor->addItem(QString::fromLatin1(v), QString::fromLatin1(v));
    registerPopupGuard(m_ddGovernor);
    connect(m_ddGovernor, &QComboBox::currentIndexChanged, this,
            [this](int idx) {
                if (m_syncing || idx < 0)
                    return;
                dispatchCommand(QStringLiteral("SET_GOVERNOR %1")
                                    .arg(m_ddGovernor->itemData(idx).toString()));
            });
    lay->addWidget(
        makeFormRow(QStringLiteral("Scaling Governor"), m_ddGovernor, page));

    m_ddEpp = new QComboBox(page);
    for (const char *v :
         {"performance", "balance_performance", "balance_power", "power"})
        m_ddEpp->addItem(QString::fromLatin1(v), QString::fromLatin1(v));
    registerPopupGuard(m_ddEpp);
    connect(m_ddEpp, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (m_syncing || idx < 0)
            return;
        dispatchCommand(QStringLiteral("SET_EPP %1")
                            .arg(m_ddEpp->itemData(idx).toString()));
    });
    lay->addWidget(makeFormRow(QStringLiteral("EPP Profile"), m_ddEpp, page));

    m_tbPbo = makeToggle(QStringLiteral("PBO / Precision Boost"), page);
    connect(m_tbPbo, &QPushButton::toggled, this, [this](bool on) {
        if (m_syncing)
            return;
        dispatchCommand(QStringLiteral("SET_BOOST %1")
                            .arg(on ? QStringLiteral("on")
                                    : QStringLiteral("off")));
    });
    lay->addWidget(m_tbPbo);

    lay->addWidget(makeDivider(page));
    lay->addWidget(makeSectionLabel(QStringLiteral("Policy Controls"), page));

    m_ddRunPolicy = new QComboBox(page);
    m_ddRunPolicy->addItem(QStringLiteral("Gaming"), QStringLiteral("gaming"));
    m_ddRunPolicy->addItem(QStringLiteral("Unrestricted"),
                           QStringLiteral("unrestricted"));
    m_ddRunPolicy->addItem(QStringLiteral("Frequency"),
                           QStringLiteral("frequency"));
    m_ddRunPolicy->addItem(QStringLiteral("Workstation"),
                           QStringLiteral("workstation"));
    registerPopupGuard(m_ddRunPolicy);
    connect(m_ddRunPolicy, &QComboBox::currentIndexChanged, this,
            [this](int idx) {
                if (m_syncing || idx < 0)
                    return;
                dispatchCommand(
                    QStringLiteral("SET_CONFIG PROCESS_DEFAULT_POLICY %1")
                        .arg(m_ddRunPolicy->itemData(idx).toString()));
            });
    lay->addWidget(
        makeFormRow(QStringLiteral("Default Run Policy"), m_ddRunPolicy, page));

    m_ddProcessProfile = new QComboBox(page);
    m_ddProcessProfile->addItem(QStringLiteral("(Select Profile)"), QString());
    registerPopupGuard(m_ddProcessProfile);
    connect(m_ddProcessProfile, &QComboBox::currentIndexChanged, this,
            [this](int idx) {
                if (m_syncing || idx <= 0)
                    return;
                const QString name =
                    m_ddProcessProfile->itemData(idx).toString();
                if (!name.isEmpty())
                    dispatchCommand(QStringLiteral("PROFILE load %1").arg(name));
            });
    lay->addWidget(makeFormRow(QStringLiteral("Process Profile"),
                               m_ddProcessProfile, page));

    lay->addStretch(1);
    return page;
}

QWidget *SniPopover::buildAdvancedTab()
{
    auto *page = new QWidget(this);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(14, 8, 14, 10);
    lay->setSpacing(6);

    /* Collapsible IRQ Subsystem Expander (collapsed by default) */
    m_irqHeaderBtn = new QToolButton(page);
    m_irqHeaderBtn->setObjectName(QStringLiteral("sniIrqExpander"));
    m_irqHeaderBtn->setCheckable(true);
    m_irqHeaderBtn->setChecked(false);
    m_irqHeaderBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_irqHeaderBtn->setArrowType(Qt::RightArrow);
    m_irqHeaderBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    updateIrqHeaderText();
    lay->addWidget(m_irqHeaderBtn);

    m_irqBody = new QWidget(page);
    m_irqBody->setVisible(false);
    auto *irqLay = new QVBoxLayout(m_irqBody);
    irqLay->setContentsMargins(6, 4, 0, 4);
    irqLay->setSpacing(6);

    connect(m_irqHeaderBtn, &QToolButton::toggled, this, [this](bool open) {
        m_irqHeaderBtn->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        m_irqBody->setVisible(open);
    });

    m_ddAffinityLevel = new QComboBox(m_irqBody);
    m_ddAffinityLevel->addItem(QStringLiteral("Automatic"), QStringLiteral("0"));
    m_ddAffinityLevel->addItem(QStringLiteral("By Die"), QStringLiteral("1"));
    m_ddAffinityLevel->addItem(QStringLiteral("Manual"), QStringLiteral("2"));
    registerPopupGuard(m_ddAffinityLevel);
    connect(m_ddAffinityLevel, &QComboBox::currentIndexChanged, this,
            [this](int idx) {
                if (m_syncing || idx < 0)
                    return;
                dispatchCommand(
                    QStringLiteral("SET_CONFIG AFFINITY_LEVEL %1")
                        .arg(m_ddAffinityLevel->itemData(idx).toString()));
            });
    irqLay->addWidget(makeFormRow(QStringLiteral("Affinity Level"),
                                  m_ddAffinityLevel, m_irqBody));

    auto *irqGrid = new QGridLayout();
    irqGrid->setSpacing(6);
    m_tbIrqEnable = makeToggle(QStringLiteral("IRQ Subsystem"), m_irqBody);
    m_tbIrqNvme = makeToggle(QStringLiteral("NVMe Storage"), m_irqBody);
    m_tbIrqNic = makeToggle(QStringLiteral("Network Interfaces"), m_irqBody);
    m_tbIrqGpu = makeToggle(QStringLiteral("GPU Interrupts"), m_irqBody);
    m_tbIrqUsb = makeToggle(QStringLiteral("USB Controllers"), m_irqBody);
    m_tbIrqAudio = makeToggle(QStringLiteral("Audio Devices"), m_irqBody);

    connect(m_tbIrqEnable, &QPushButton::toggled, this, [this](bool on) {
        if (m_syncing)
            return;
        dispatchCommands(
            {QStringLiteral("SET_CONFIG IRQ_ENABLE %1").arg(on ? 1 : 0),
             on ? QStringLiteral("IRQ_BIND") : QStringLiteral("IRQ_RESET")});
    });
    auto wireIrqToggle = [this](QPushButton *btn, const char *key) {
        connect(btn, &QPushButton::toggled, this, [this, key](bool on) {
            if (m_syncing)
                return;
            dispatchCommand(QStringLiteral("SET_CONFIG %1 %2")
                                .arg(QString::fromLatin1(key))
                                .arg(on ? 1 : 0));
        });
    };
    wireIrqToggle(m_tbIrqNvme, "IRQ_NVME");
    wireIrqToggle(m_tbIrqNic, "IRQ_NIC");
    wireIrqToggle(m_tbIrqGpu, "IRQ_GPU");
    wireIrqToggle(m_tbIrqUsb, "IRQ_USB");
    wireIrqToggle(m_tbIrqAudio, "IRQ_AUDIO");

    irqGrid->addWidget(m_tbIrqEnable, 0, 0);
    irqGrid->addWidget(m_tbIrqNvme, 0, 1);
    irqGrid->addWidget(m_tbIrqNic, 1, 0);
    irqGrid->addWidget(m_tbIrqGpu, 1, 1);
    irqGrid->addWidget(m_tbIrqUsb, 2, 0);
    irqGrid->addWidget(m_tbIrqAudio, 2, 1);
    irqLay->addLayout(irqGrid);
    lay->addWidget(m_irqBody);

    lay->addWidget(makeDivider(page));
    lay->addWidget(
        makeSectionLabel(QStringLiteral("Hysteresis Logic Controls"), page));

    lay->addWidget(buildSliderControl(SNI_SLIDER_HYST_START_STOP));
    lay->addWidget(buildSliderControl(SNI_SLIDER_HYST_BEARING));
    lay->addWidget(buildSliderControl(SNI_SLIDER_HYST_UP));
    lay->addWidget(buildSliderControl(SNI_SLIDER_HYST_DOWN));
    lay->addWidget(buildSliderControl(SNI_SLIDER_HYST_COOLDOWN));
    lay->addWidget(buildSliderControl(SNI_SLIDER_HYST_SAMPLE_MS));

    lay->addStretch(1);
    return page;
}

void SniPopover::updateIrqHeaderText()
{
    if (!m_irqHeaderBtn)
        return;
    m_irqHeaderBtn->setText(
        m_irqActive ? QStringLiteral("IRQ Subsystem  •  Active")
                    : QStringLiteral("IRQ Subsystem  •  Disabled"));
}

void SniPopover::updateStatusLine()
{
    if (!m_statusSummary)
        return;
    m_statusSummary->setText(
        QStringLiteral("Service: %1   •   Mode: %2   •   IRQ: %3")
            .arg(m_svcText, m_hwText, m_irqText));
}

void SniPopover::registerPopupGuard(QComboBox *combo)
{
    if (!combo || !combo->view())
        return;
    if (QWidget *popup = combo->view()->window()) {
        if (!popup->property("sniTrackedPopup").toBool()) {
            popup->setProperty("sniTrackedPopup", true);
            popup->installEventFilter(this);
        }
    }
}

void SniPopover::registerMenuGuard(QMenu *menu)
{
    if (!menu)
        return;
    connect(menu, &QMenu::aboutToShow, this,
            &SniPopover::notifyChildPopupOpened);
    connect(menu, &QMenu::aboutToHide, this,
            &SniPopover::notifyChildPopupClosed);
}

void SniPopover::notifyChildPopupOpened()
{
    ++m_childPopupOpenCount;
}

void SniPopover::notifyChildPopupClosed()
{
    if (m_childPopupOpenCount > 0)
        --m_childPopupOpenCount;
}

void SniPopover::setTrayGeometry(const QRect &rect)
{
    m_trayGeometry = rect;
}

sniPANEL_GEOMETRY SniPopover::detectPanelGeometry() const
{
    QScreen *screen = nullptr;
    if (m_trayGeometry.isValid() && !m_trayGeometry.isEmpty())
        screen = QGuiApplication::screenAt(m_trayGeometry.center());
    if (!screen)
        screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen)
        screen = QGuiApplication::primaryScreen();

    int topInset = 0;
    int botInset = 0;
    int leftInset = 0;
    int rightInset = 0;
    if (screen) {
        const QRect g = screen->geometry();
        const QRect a = screen->availableGeometry();
        topInset = std::max(0, a.top() - g.top());
        botInset = std::max(0, g.bottom() - a.bottom());
        leftInset = std::max(0, a.left() - g.left());
        rightInset = std::max(0, g.right() - a.right());
    }

    sniPANEL_GEOMETRY geom{};
    sni_detect_panel_geometry(topInset, botInset, leftInset, rightInset, &geom);

    if (!geom.from_plasma && screen && m_trayGeometry.isValid() &&
        !m_trayGeometry.isEmpty()) {
        const QRect g = screen->geometry();
        const QPoint c = m_trayGeometry.center();
        const int dTop = std::abs(c.y() - g.top());
        const int dBot = std::abs(g.bottom() - c.y());
        const int dLeft = std::abs(c.x() - g.left());
        const int dRight = std::abs(g.right() - c.x());
        const int best = std::min({dTop, dBot, dLeft, dRight});
        if (best == dTop)
            geom.edge = SNI_PANEL_TOP;
        else if (best == dBot)
            geom.edge = SNI_PANEL_BOTTOM;
        else if (best == dLeft)
            geom.edge = SNI_PANEL_LEFT;
        else
            geom.edge = SNI_PANEL_RIGHT;
    }
    return geom;
}

void SniPopover::configureAnchoring()
{
    m_panelGeom = detectPanelGeometry();
    m_panelEdge = m_panelGeom.edge;

#ifdef HAVE_LAYER_SHELL_QT
    if (isWaylandSession()) {
        winId();
        if (QWindow *wh = windowHandle()) {
            if (auto *lsw = LayerShellQt::Window::get(wh)) {
                int edgeMargin = 4;
                int exclZone = 0;
                if (m_panelGeom.from_plasma && m_panelGeom.any_non_exclusive &&
                    m_panelGeom.thickness > 0) {
                    /* Non-exclusive panels (DodgeWindows/AutoHide) reserve 0px
                       in KWin; ignore exclusive zones and offset explicitly by
                       panel thickness so all monitors nest identically. */
                    exclZone = -1;
                    edgeMargin = m_panelGeom.thickness +
                                 (m_panelGeom.floating ? 8 : 0) + 4;
                }

                lsw->setLayer(LayerShellQt::Window::LayerTop);
                LayerShellQt::Window::Anchors anchors;
                QMargins margins;
                switch (m_panelEdge) {
                case SNI_PANEL_TOP:
                    anchors = LayerShellQt::Window::Anchors(
                        LayerShellQt::Window::AnchorTop |
                        LayerShellQt::Window::AnchorRight);
                    margins = QMargins(0, edgeMargin, 8, 0);
                    break;
                case SNI_PANEL_LEFT:
                    anchors = LayerShellQt::Window::Anchors(
                        LayerShellQt::Window::AnchorBottom |
                        LayerShellQt::Window::AnchorLeft);
                    margins = QMargins(edgeMargin, 0, 0, 8);
                    break;
                case SNI_PANEL_RIGHT:
                    anchors = LayerShellQt::Window::Anchors(
                        LayerShellQt::Window::AnchorBottom |
                        LayerShellQt::Window::AnchorRight);
                    margins = QMargins(0, 0, edgeMargin, 8);
                    break;
                case SNI_PANEL_BOTTOM:
                default:
                    anchors = LayerShellQt::Window::Anchors(
                        LayerShellQt::Window::AnchorBottom |
                        LayerShellQt::Window::AnchorRight);
                    margins = QMargins(0, 0, 8, edgeMargin);
                    break;
                }
                lsw->setAnchors(anchors);
                lsw->setMargins(margins);
                lsw->setExclusiveZone(exclZone);
                lsw->setKeyboardInteractivity(
                    LayerShellQt::Window::KeyboardInteractivityOnDemand);
                lsw->setWantsToBeOnActiveScreen(true);
                lsw->setActivateOnShow(true);
                lsw->setCloseOnDismissed(false);
                lsw->setScope(QStringLiteral("dock"));
                lsw->setDesiredSize(size());
                m_layerShellConfigured = true;
                return;
            }
        }
    }
#endif
    positionFallback();
}

void SniPopover::syncLayerDesiredSize()
{
#ifdef HAVE_LAYER_SHELL_QT
    if (m_layerShellConfigured) {
        if (QWindow *wh = windowHandle()) {
            if (auto *lsw = LayerShellQt::Window::get(wh))
                lsw->setDesiredSize(size());
        }
    }
#endif
}

void SniPopover::positionFallback()
{
    if (m_layerShellConfigured)
        return;
    QScreen *screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;
    const QRect full = screen->geometry();
    const QRect avail = screen->availableGeometry();
    const int extraOffset =
        (avail == full && m_panelGeom.from_plasma && m_panelGeom.thickness > 0)
            ? (m_panelGeom.thickness + (m_panelGeom.floating ? 8 : 0))
            : 0;
    int x = avail.right() - width() - 8;
    int y = avail.bottom() - height() - 6;

    if (m_panelEdge == SNI_PANEL_TOP) {
        y = avail.top() + extraOffset + 4;
        if (m_trayGeometry.isValid() && !m_trayGeometry.isEmpty())
            x = m_trayGeometry.center().x() - width() / 2;
    } else if (m_panelEdge == SNI_PANEL_BOTTOM) {
        y = avail.bottom() - height() - extraOffset - 4;
        if (m_trayGeometry.isValid() && !m_trayGeometry.isEmpty())
            x = m_trayGeometry.center().x() - width() / 2;
    } else if (m_panelEdge == SNI_PANEL_LEFT) {
        x = avail.left() + extraOffset + 4;
        y = avail.bottom() - height() - 8;
    } else if (m_panelEdge == SNI_PANEL_RIGHT) {
        x = avail.right() - width() - extraOffset - 4;
        y = avail.bottom() - height() - 8;
    }

    x = std::clamp(x, avail.left() + 4,
                   std::max(avail.left() + 4, avail.right() - width() - 4));
    y = std::clamp(y, avail.top() + 4,
                   std::max(avail.top() + 4, avail.bottom() - height() - 4));
    move(x, y);
}

Qt::Edges SniPopover::hitTestResizeEdges(const QPoint &pos) const
{
    Qt::Edges edges;
    const bool allowLeft = (m_panelEdge != SNI_PANEL_LEFT);
    const bool allowRight = (m_panelEdge == SNI_PANEL_LEFT);
    const bool allowTop = (m_panelEdge != SNI_PANEL_TOP);
    const bool allowBottom = (m_panelEdge == SNI_PANEL_TOP);

    if (allowLeft && pos.x() <= kResizeMargin)
        edges |= Qt::LeftEdge;
    else if (allowRight && pos.x() >= width() - kResizeMargin)
        edges |= Qt::RightEdge;

    if (allowTop && pos.y() <= kResizeMargin)
        edges |= Qt::TopEdge;
    else if (allowBottom && pos.y() >= height() - kResizeMargin)
        edges |= Qt::BottomEdge;

    return edges;
}

void SniPopover::updateResizeCursor(Qt::Edges edges)
{
    if (edges == (Qt::LeftEdge | Qt::TopEdge) ||
        edges == (Qt::RightEdge | Qt::BottomEdge)) {
        setCursor(Qt::SizeFDiagCursor);
    } else if (edges == (Qt::LeftEdge | Qt::BottomEdge) ||
               edges == (Qt::RightEdge | Qt::TopEdge)) {
        setCursor(Qt::SizeBDiagCursor);
    } else if (edges & (Qt::LeftEdge | Qt::RightEdge)) {
        setCursor(Qt::SizeHorCursor);
    } else if (edges & (Qt::TopEdge | Qt::BottomEdge)) {
        setCursor(Qt::SizeVerCursor);
    } else {
        unsetCursor();
    }
}

void SniPopover::toggleVisible()
{
    if (isVisible()) {
        hide();
        return;
    }
    applyCurrentThemeMode();
    configureAnchoring();
    show();
    raise();
    activateWindow();
}

QPoint SniPopover::computeMoreMenuLocalPos() const
{
    if (!m_moreBtn || !m_moreMenu)
        return QPoint(4, 4);
    m_moreMenu->ensurePolished();
    const QSize menuSize = m_moreMenu->sizeHint();
    const QRect btnRect(m_moreBtn->mapTo(this, QPoint(0, 0)), m_moreBtn->size());
    const int localX = std::clamp(
        btnRect.right() + 1 - menuSize.width(), 4,
        std::max(4, width() - menuSize.width() - 4));
    const int localY = btnRect.bottom() + 2;
    return QPoint(localX, localY);
}

void SniPopover::showMoreMenu()
{
    if (!m_moreBtn || !m_moreMenu)
        return;
    if (m_moreMenu->isVisible()) {
        m_moreMenu->hide();
        return;
    }

    const QRect btnRect(m_moreBtn->mapTo(this, QPoint(0, 0)), m_moreBtn->size());
    const QPoint localPos = computeMoreMenuLocalPos();

    winId();
    m_moreMenu->winId();
    if (QWindow *mw = m_moreMenu->windowHandle()) {
        mw->setTransientParent(windowHandle());
        if (isWaylandSession()) {
            mw->setProperty("_q_waylandPopupAnchorRect", btnRect);
            mw->setProperty(
                "_q_waylandPopupAnchor",
                QVariant::fromValue(Qt::Edges(Qt::BottomEdge | Qt::RightEdge)));
            mw->setProperty(
                "_q_waylandPopupGravity",
                QVariant::fromValue(Qt::Edges(Qt::BottomEdge | Qt::LeftEdge)));
            mw->setProperty("_q_waylandPopupOffset", QPoint(0, 2));
            /* xdg_positioner::constraint_adjustment: slide_x|slide_y|flip_x|flip_y */
            mw->setProperty("_q_waylandPopupConstraintAdjustment", 15u);
        }
    }

    m_moreMenu->popup(mapToGlobal(localPos));
}

void SniPopover::setPinned(bool pinned)
{
    m_pinned = pinned;
    if (m_pinBtn && m_pinBtn->isChecked() != pinned) {
        QSignalBlocker b(m_pinBtn);
        m_pinBtn->setChecked(pinned);
    }
    if (!isWaylandSession()) {
        const bool wasVisible = isVisible();
        const Qt::WindowFlags desired =
            pinned ? (Qt::Tool | Qt::FramelessWindowHint |
                      Qt::WindowStaysOnTopHint)
                   : (Qt::Popup | Qt::FramelessWindowHint);
        if (windowFlags() != desired) {
            setWindowFlags(desired);
            if (wasVisible) {
                positionFallback();
                show();
            }
        }
    }
}

bool SniPopover::isPollingActive() const noexcept
{
    return m_pollTimer && m_pollTimer->isActive();
}

bool SniPopover::isAdvancedTabVisible() const
{
    return m_advancedVisible;
}

bool SniPopover::isIrqExpanded() const noexcept
{
    return m_irqBody && m_irqBody->isVisible();
}

int SniPopover::activeTabIndex() const noexcept
{
    return m_stack ? m_stack->currentIndex() : 0;
}

void SniPopover::setActiveTab(int index)
{
    if (!m_stack)
        return;
    if (index == 1 && !m_advancedVisible)
        index = 0;
    index = std::clamp(index, 0, 1);
    m_stack->setCurrentIndex(index);
    if (m_tabBar && index < m_tabBar->count() &&
        m_tabBar->currentIndex() != index) {
        QSignalBlocker b(m_tabBar);
        m_tabBar->setCurrentIndex(index);
    }
}

QSlider *SniPopover::sliderFor(sniSLIDER_ID id) const
{
    const auto it = m_sliders.constFind(static_cast<int>(id));
    return it != m_sliders.constEnd() ? it->slider : nullptr;
}

void SniPopover::showEvent(QShowEvent *event)
{
    QFrame::showEvent(event);
    syncLayerDesiredSize();
    if (m_btnAutostart) {
        QSignalBlocker b(m_btnAutostart);
        m_btnAutostart->setChecked(sni_autostart_is_enabled(nullptr) != 0);
    }
    if (m_controller && !m_controller->busy()) {
        (void)m_controller->requestRefresh(CARD_PAGE_SERVICE);
        (void)m_controller->requestCommands(
            kOpPopoverPoll,
            {QStringLiteral("IRQ_STATUS"), QStringLiteral("PROFILE list")});
    }
    if (!m_pollTimer->isActive())
        m_pollTimer->start();
}

void SniPopover::hideEvent(QHideEvent *event)
{
    m_pollTimer->stop();
    m_resizeEdges = {};
    unsetCursor();
    QFrame::hideEvent(event);
}

void SniPopover::resizeEvent(QResizeEvent *event)
{
    QFrame::resizeEvent(event);
    syncLayerDesiredSize();
}

void SniPopover::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        const Qt::Edges edges = hitTestResizeEdges(event->position().toPoint());
        if (edges != Qt::Edges{}) {
            if (!m_layerShellConfigured && windowHandle() &&
                windowHandle()->startSystemResize(edges)) {
                event->accept();
                return;
            }
            m_resizeEdges = edges;
            m_resizeStartGlobal = event->globalPosition().toPoint();
            m_resizeStartSize = size();
            event->accept();
            return;
        }
    }
    QFrame::mousePressEvent(event);
}

void SniPopover::mouseMoveEvent(QMouseEvent *event)
{
    if (m_resizeEdges != Qt::Edges{}) {
        const QPoint delta =
            event->globalPosition().toPoint() - m_resizeStartGlobal;
        int w = m_resizeStartSize.width();
        int h = m_resizeStartSize.height();
        if (m_resizeEdges & Qt::LeftEdge)
            w -= delta.x();
        else if (m_resizeEdges & Qt::RightEdge)
            w += delta.x();
        if (m_resizeEdges & Qt::TopEdge)
            h -= delta.y();
        else if (m_resizeEdges & Qt::BottomEdge)
            h += delta.y();
        w = std::clamp(w, minimumWidth(), maximumWidth());
        h = std::clamp(h, minimumHeight(), maximumHeight());
        resize(w, h);
        if (!m_layerShellConfigured)
            positionFallback();
        event->accept();
        return;
    }
    updateResizeCursor(hitTestResizeEdges(event->position().toPoint()));
    QFrame::mouseMoveEvent(event);
}

void SniPopover::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_resizeEdges != Qt::Edges{} && event->button() == Qt::LeftButton) {
        m_resizeEdges = {};
        updateResizeCursor(hitTestResizeEdges(event->position().toPoint()));
        event->accept();
        return;
    }
    QFrame::mouseReleaseEvent(event);
}

void SniPopover::leaveEvent(QEvent *event)
{
    if (m_resizeEdges == Qt::Edges{})
        unsetCursor();
    QFrame::leaveEvent(event);
}

void SniPopover::tryDismiss()
{
    if (!m_pinned && m_childPopupOpenCount == 0 && isVisible())
        hide();
}

bool SniPopover::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == this) {
        if (event->type() == QEvent::WindowDeactivate) {
            tryDismiss();
        } else if (event->type() == QEvent::KeyPress) {
            auto *ke = static_cast<QKeyEvent *>(event);
            if (ke->key() == Qt::Key_Escape) {
                tryDismiss();
                return true;
            }
        }
    } else if (watched && watched->property("sniTrackedPopup").toBool()) {
        if (event->type() == QEvent::Show)
            notifyChildPopupOpened();
        else if (event->type() == QEvent::Hide)
            notifyChildPopupClosed();
    }
    return QFrame::eventFilter(watched, event);
}

void SniPopover::onPollTick()
{
    if (!m_controller || m_controller->busy())
        return;
    (void)m_controller->requestLiveRefresh(CARD_PAGE_SERVICE);
    (void)m_controller->requestCommands(
        kOpPopoverPoll,
        {QStringLiteral("IRQ_STATUS"), QStringLiteral("PROFILE list")});
}

void SniPopover::onCommandsCompleted(int operationId,
                                     const QVector<CommandResult> &results)
{
    if (operationId != kOpPopoverPoll || results.isEmpty())
        return;

    if (results.at(0).error == ERR_SUCCESS) {
        const QByteArray utf8 = results.at(0).response.toUtf8();
        sniSTATE tmp;
        sni_state_init(&tmp);
        sni_state_update(&tmp, nullptr, utf8.constData());
        m_irqActive = tmp.irq_active != 0;
        m_irqText = QString::fromUtf8(tmp.irq_chip);
        updateStatusLine();
        updateIrqHeaderText();
    }
    if (results.size() >= 2 && results.at(1).error == ERR_SUCCESS) {
        const QByteArray utf8 = results.at(1).response.toUtf8();
        char names[32][64];
        const size_t count =
            sni_parse_profile_list(utf8.constData(), names, 32);
        QSignalBlocker b(m_ddProcessProfile);
        const QString current = m_ddProcessProfile->currentData().toString();
        m_ddProcessProfile->clear();
        m_ddProcessProfile->addItem(QStringLiteral("(Select Profile)"),
                                    QString());
        for (size_t i = 0; i < count; ++i) {
            const QString n = QString::fromUtf8(names[i]);
            m_ddProcessProfile->addItem(n, n);
        }
        if (!current.isEmpty())
            setComboByData(m_ddProcessProfile, current);
    }
}

void SniPopover::commitSlider(sniSLIDER_ID id, int value)
{
    int peerUp = -1;
    int peerDown = -1;
    if (auto *up = sliderFor(SNI_SLIDER_HYST_UP))
        peerUp = up->value();
    if (auto *dn = sliderFor(SNI_SLIDER_HYST_DOWN))
        peerDown = dn->value();

    char cmd[128] = {0};
    if (sni_build_slider_cmd(id, value, peerUp, peerDown, cmd, sizeof(cmd)) !=
        ERR_SUCCESS) {
        auto it = m_sliders.find(static_cast<int>(id));
        if (it != m_sliders.end() && it->slider) {
            const sniSLIDER_SPEC *spec = sni_slider_spec(id);
            QSignalBlocker b(it->slider);
            it->slider->setValue(it->lastCommitted);
            if (it->valueLabel) {
                it->valueLabel->setText(
                    formatSliderText(spec, it->lastCommitted));
            }
        }
        return;
    }
    if (m_sliders.contains(static_cast<int>(id)))
        m_sliders[static_cast<int>(id)].lastCommitted = value;
    dispatchCommand(QString::fromUtf8(cmd));
}

void SniPopover::dispatchCommand(const QString &cmd, int opId)
{
    if (m_controller && !cmd.isEmpty())
        (void)m_controller->requestCommands(opId, {cmd});
}

void SniPopover::dispatchCommands(const QStringList &cmds, int opId)
{
    if (m_controller && !cmds.isEmpty())
        (void)m_controller->requestCommands(opId, cmds);
}

void SniPopover::syncState(const ModelViewState &model,
                           const QVector<CardViewState> &cards,
                           const QString &irqPayload)
{
    m_syncing = true;

    const bool svcActive =
        model.connected &&
        (model.service.compare(QStringLiteral("ACTIVE"), Qt::CaseInsensitive) ==
             0 ||
         model.service.compare(QStringLiteral("RUNNING"),
                               Qt::CaseInsensitive) == 0);
    m_masterToggle->setChecked(svcActive);
    m_masterToggle->setText(svcActive ? QStringLiteral("Active")
                                      : QStringLiteral("Disabled"));

    m_svcText = model.connected
                    ? (model.ebpf.isEmpty()
                           ? model.service
                           : QStringLiteral("%1 (%2)").arg(model.service,
                                                           model.ebpf))
                    : QStringLiteral("Offline");
    m_hwText = model.connected
                   ? (model.vcache.isEmpty() ? QStringLiteral("Default")
                                             : model.vcache)
                   : QStringLiteral("Unknown");
    if (!irqPayload.isEmpty()) {
        const QByteArray utf8 = irqPayload.toUtf8();
        sniSTATE tmp;
        sni_state_init(&tmp);
        sni_state_update(&tmp, nullptr, utf8.constData());
        m_irqActive = tmp.irq_active != 0;
        m_irqText = QString::fromUtf8(tmp.irq_chip);
        updateIrqHeaderText();
    }
    updateStatusLine();

    /* Sync tray & popover theme mode from desktop policy */
    if (model.desktopValid) {
        const sniTHEME_MODE desired =
            model.sniThemeMode ? SNI_THEME_USER : SNI_THEME_SYSTEM;
        if (!m_hasSyncedThemeMode || desired != m_themeMode) {
            m_hasSyncedThemeMode = true;
            setThemeMode(desired);
            (void)sni_config_save_theme_mode(nullptr, desired);
        }
    }

    /* Gate Tab 2 behind Advanced Options toggle */
    m_advancedVisible = model.advancedEnabled;
    if (m_tabBar) {
        QSignalBlocker b(m_tabBar);
        if (m_advancedVisible && m_tabBar->count() < 2)
            m_tabBar->addTab(QStringLiteral("Advanced Controls"));
        else if (!m_advancedVisible && m_tabBar->count() > 1)
            m_tabBar->removeTab(1);
    }
    if (!m_advancedVisible && activeTabIndex() == 1)
        setActiveTab(0);

    /* Sync direct model fields */
    setComboByData(m_ddDriver, model.driver.toLower());
    setComboByData(m_ddGovernor, model.governor.toLower());
    setComboByData(m_ddEpp, model.epp.toLower());
    m_ddEpp->setEnabled(!model.dynamicEppEnabled);
    m_tbPbo->setChecked(
        model.boost.compare(QStringLiteral("ENABLED"), Qt::CaseInsensitive) ==
            0 ||
        model.boost.compare(QStringLiteral("ON"), Qt::CaseInsensitive) == 0 ||
        model.boost == QStringLiteral("1"));
    setComboByData(m_ddState, model.runtimeState.toLower());
    if (m_btnAutostart)
        m_btnAutostart->setChecked(sni_autostart_is_enabled(nullptr) != 0);
    m_tbSystemdUnit->setChecked(model.bootEnabled);

    auto syncSlider = [&](sniSLIDER_ID id, int value) {
        auto it = m_sliders.find(static_cast<int>(id));
        if (it == m_sliders.end() || !it->slider || it->slider->isSliderDown())
            return;
        const sniSLIDER_SPEC *spec = sni_slider_spec(id);
        const int clamped = std::clamp(value, spec->minimum, spec->maximum);
        it->slider->setValue(clamped);
        it->valueLabel->setText(formatSliderText(spec, clamped));
        it->lastCommitted = clamped;
    };

    if (model.policyValid) {
        syncSlider(SNI_SLIDER_HYST_START_STOP, model.hystStartStop);
        syncSlider(SNI_SLIDER_HYST_BEARING, static_cast<int>(model.hystBearing));
        syncSlider(SNI_SLIDER_HYST_UP, model.hystUpThreshold);
        syncSlider(SNI_SLIDER_HYST_DOWN, model.hystDownThreshold);
        syncSlider(SNI_SLIDER_HYST_COOLDOWN, model.hystCooldownS);
        syncSlider(SNI_SLIDER_HYST_SAMPLE_MS, model.hystSampleMs);
    }

    for (const CardViewState &card : cards) {
        for (const ItemViewState &iv : card.items) {
            if (!iv.valid)
                continue;
            const bool isTrue =
                iv.value == QStringLiteral("1") ||
                iv.value.compare(QStringLiteral("true"), Qt::CaseInsensitive) ==
                    0 ||
                iv.value.compare(QStringLiteral("on"), Qt::CaseInsensitive) == 0;
            if (card.id == QStringLiteral("service-behavior")) {
                if (iv.id == QStringLiteral("polling-interval"))
                    syncSlider(SNI_SLIDER_POLLING_INTERVAL, iv.value.toInt());
                else if (iv.id == QStringLiteral("load-threshold"))
                    syncSlider(SNI_SLIDER_LOAD_THRESHOLD, iv.value.toInt());
                else if (iv.id == QStringLiteral("detection-level"))
                    setComboByData(m_ddDetection, iv.value);
                else if (iv.id == QStringLiteral("fallback-profile"))
                    setComboByData(m_ddFallback, iv.value.toLower());
                else if (iv.id == QStringLiteral("irq-watch"))
                    m_tbWatchMode->setChecked(isTrue);
                else if (iv.id == QStringLiteral("ebpf"))
                    m_tbEbpf->setChecked(isTrue);
            } else if (card.id == QStringLiteral("process-policies") &&
                       iv.id == QStringLiteral("default-policy")) {
                setComboByData(m_ddRunPolicy, iv.value.toLower());
            } else if (card.id == QStringLiteral("irq-affinity-topology") &&
                       iv.id == QStringLiteral("affinity-level")) {
                setComboByData(m_ddAffinityLevel, iv.value);
            } else if (card.id == QStringLiteral("irq-vectors")) {
                if (iv.id == QStringLiteral("irq-enable")) {
                    m_tbIrqEnable->setChecked(isTrue);
                    m_irqActive = isTrue;
                    updateIrqHeaderText();
                } else if (iv.id == QStringLiteral("irq-nvme")) {
                    m_tbIrqNvme->setChecked(isTrue);
                } else if (iv.id == QStringLiteral("irq-nic")) {
                    m_tbIrqNic->setChecked(isTrue);
                } else if (iv.id == QStringLiteral("irq-gpu")) {
                    m_tbIrqGpu->setChecked(isTrue);
                } else if (iv.id == QStringLiteral("irq-usb")) {
                    m_tbIrqUsb->setChecked(isTrue);
                } else if (iv.id == QStringLiteral("irq-audio")) {
                    m_tbIrqAudio->setChecked(isTrue);
                }
            }
        }
    }

    m_syncing = false;
}
