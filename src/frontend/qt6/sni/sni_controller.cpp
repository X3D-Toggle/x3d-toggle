#include "sni_controller.hpp"

#include "ipc.h"
#include "libc.h"
#include "sni_popover.hpp"
#include "sni_windows.hpp"

#include <QAction>
#include <QByteArray>
#include <QIcon>
#include <QMenu>
#include <QMessageBox>
#include <QSocketNotifier>
#include <QStringList>
#include <QTimer>

SniController::SniController(Controller *controller, QObject *parent)
    : QObject(parent)
    , m_controller(controller)
    , m_tray(new QSystemTrayIcon(this))
    , m_menu(new QMenu(nullptr))
    , m_popover(new SniPopover(controller))
    , m_windows(new SniWindowManager(controller, this))
    , m_subReconnectTimer(new QTimer(this))
{
    sni_state_init(&m_sniState);
    m_subReconnectTimer->setSingleShot(true);
    m_subReconnectTimer->setInterval(3000);
    connect(m_subReconnectTimer, &QTimer::timeout, this,
            &SniController::startStatusSubscription);

    m_menu->setObjectName(QStringLiteral("sniContextMenu"));
    buildContextMenu();
    m_tray->setContextMenu(m_menu);
    applyTrayVisuals(resolveTrayIconName(ModelViewState{}),
                     QStringLiteral("X3D Toggle"));

    connect(m_tray, &QSystemTrayIcon::activated, this,
            &SniController::onTrayActivated);
    connect(m_popover, &SniPopover::configureRequested, this,
            &SniController::launchUxRequested);
    connect(m_popover, &SniPopover::openDocsRequested, this,
            &SniController::openDocsRequested);
    connect(m_popover, &SniPopover::openSniStyleRequested, this,
            &SniController::openSniStyleRequested);
    connect(m_popover, &SniPopover::openDryRunRequested, this,
            &SniController::openDryRunRequested);
}

SniController::~SniController()
{
    stopStatusSubscription();
    hideAll();
    delete m_popover;
    m_popover = nullptr;
    delete m_menu;
    m_menu = nullptr;
}

void SniController::buildContextMenu()
{
    size_t count = 0;
    const sniMENU_ITEM *items = sni_menu_catalog(&count);
    for (size_t i = 0; i < count; ++i) {
        const sniMENU_ITEM &item = items[i];
        if (item.is_separator) {
            m_menu->addSeparator();
            continue;
        }
        QIcon icon;
        if (item.id == SNI_MENU_EMERGENCY_OVERRIDE) {
            icon = QIcon(QStringLiteral(":/org/x3d-toggle/icons/emergency-warning.svg"));
            if (icon.isNull())
                icon = QIcon::fromTheme(QStringLiteral("dialog-warning"));
        } else if (item.icon_name && item.icon_name[0] != '\0') {
            icon = QIcon::fromTheme(QString::fromUtf8(item.icon_name));
        }

        QAction *action = m_menu->addAction(icon, QString::fromUtf8(item.label));
        action->setData(static_cast<int>(item.id));
        if (item.is_danger)
            action->setProperty("dangerAction", true);

        const sniMENU_ID id = item.id;
        connect(action, &QAction::triggered, this, [this, id] {
            triggerMenuAction(id);
        });
        m_actions.insert(static_cast<int>(id), action);
    }
}

QString SniController::resolveTrayIconName(const ModelViewState &model)
{
    if (!model.connected)
        return QStringLiteral("x3d-toggle-attention-symbolic");
    const QString vcache = model.vcache.toUpper();
    if (vcache.contains(QStringLiteral("CACHE")) ||
        vcache.contains(QStringLiteral("DUAL")))
        return QStringLiteral("x3d-toggle-cache-symbolic");
    if (vcache.contains(QStringLiteral("FREQ")))
        return QStringLiteral("x3d-toggle-freq-symbolic");
    return QStringLiteral("x3d-toggle-symbolic");
}

QIcon SniController::resolveTrayIconByName(const QString &iconName) const
{
    QIcon themed = QIcon::fromTheme(iconName);
    if (!themed.isNull())
        return themed;
    QIcon symbolicFallback = QIcon::fromTheme(QStringLiteral("x3d-toggle-symbolic"));
    if (!symbolicFallback.isNull())
        return symbolicFallback;
    QIcon fallback = QIcon::fromTheme(QStringLiteral("x3d-toggle"));
    if (!fallback.isNull())
        return fallback;
    QIcon resource(QStringLiteral(":/org/x3d-toggle/brand/hero.png"));
    if (!resource.isNull())
        return resource;
    return QIcon(QStringLiteral("/usr/share/x3d-toggle/hero.png"));
}

QIcon SniController::resolveTrayIcon(const ModelViewState &model) const
{
    return resolveTrayIconByName(resolveTrayIconName(model));
}

void SniController::applyTrayVisuals(const QString &iconName,
                                     const QString &toolTip)
{
    if (!m_tray)
        return;
    if (iconName != m_lastIconName) {
        m_lastIconName = iconName;
        m_tray->setIcon(resolveTrayIconByName(iconName));
    }
    if (toolTip != m_lastToolTip) {
        m_lastToolTip = toolTip;
        m_tray->setToolTip(toolTip);
    }
}

void SniController::startStatusSubscription()
{
    if (!m_active || m_subFd >= 0)
        return;
    if (!m_controller || !m_controller->usesLiveSocket())
        return;

    const int fd = sni_open_status_subscription(IPC_CONNECT_TIMEOUT_MS);
    if (fd < 0) {
        if (m_subReconnectTimer && !m_subReconnectTimer->isActive())
            m_subReconnectTimer->start();
        return;
    }

    if (m_subReconnectTimer)
        m_subReconnectTimer->stop();
    m_subFd = fd;
    m_subBuffer.clear();
    m_subNotifier = new QSocketNotifier(m_subFd, QSocketNotifier::Read, this);
    connect(m_subNotifier, &QSocketNotifier::activated, this,
            &SniController::onStatusReadable);
}

void SniController::stopStatusSubscription()
{
    if (m_subReconnectTimer)
        m_subReconnectTimer->stop();
    if (m_subNotifier) {
        m_subNotifier->setEnabled(false);
        delete m_subNotifier;
        m_subNotifier = nullptr;
    }
    if (m_subFd >= 0) {
        close(m_subFd);
        m_subFd = -1;
    }
    m_subBuffer.clear();
}

bool SniController::applyStatusEventLine(const QByteArray &line)
{
    if (line.isEmpty())
        return false;
    if (!sni_state_apply_status_event(&m_sniState, line.constData()))
        return false;

    const QString iconName = QString::fromUtf8(m_sniState.icon_name);
    QString toolTip = QStringLiteral("X3D Toggle");
    if (m_sniState.sni_tooltip || m_active) {
        const QString mode = m_sniState.mode[0]
                                 ? QString::fromUtf8(m_sniState.mode)
                                 : QStringLiteral("N/A");
        QString svc = QStringLiteral("ACTIVE");
        const QString chip = QString::fromUtf8(m_sniState.service_chip);
        const int sp = chip.indexOf(QLatin1Char(' '));
        if (!chip.isEmpty())
            svc = sp > 0 ? chip.left(sp) : chip;
        toolTip = QStringLiteral("X3D Toggle — %1 | Mode: %2").arg(svc, mode);
    }
    applyTrayVisuals(iconName, toolTip);
    return true;
}

void SniController::onStatusReadable()
{
    if (m_subFd < 0)
        return;

    char chunk[1024];
    bool disconnected = false;
    for (;;) {
        const ssize_t n = recv(m_subFd, chunk, sizeof(chunk), MSG_DONTWAIT);
        if (n > 0) {
            if (m_subBuffer.size() + n > IPC_RESPONSE_MAX * 2)
                m_subBuffer.clear();
            m_subBuffer.append(chunk, static_cast<qsizetype>(n));
            continue;
        }
        if (n == 0) {
            disconnected = true;
            break;
        }
        if (errno == EINTR)
            continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK)
            break;
        disconnected = true;
        break;
    }

    int nl = m_subBuffer.indexOf('\n');
    while (nl >= 0) {
        const QByteArray line = m_subBuffer.left(nl);
        m_subBuffer.remove(0, nl + 1);
        (void)applyStatusEventLine(line);
        nl = m_subBuffer.indexOf('\n');
    }

    if (disconnected) {
        stopStatusSubscription();
        sni_state_update(&m_sniState, nullptr, nullptr);
        applyTrayVisuals(QStringLiteral("x3d-toggle-attention-symbolic"),
                         QStringLiteral("X3D Toggle — OFFLINE | Mode: N/A"));
        if (m_active && m_subReconnectTimer)
            m_subReconnectTimer->start();
    }
}

void SniController::setEnabled(bool enabled)
{
    const bool effective = enabled && (sni_plasmoid_is_active() == 0);
    if (m_active == effective)
        return;
    m_active = effective;
    if (m_active) {
        if (QSystemTrayIcon::isSystemTrayAvailable())
            m_tray->show();
        startStatusSubscription();
    } else {
        stopStatusSubscription();
        hideAll();
        m_tray->hide();
    }
}

void SniController::syncState(const ModelViewState &model,
                              const QVector<CardViewState> &cards)
{
    m_developerEnabled = model.developerEnabled;
    if (model.desktopValid) {
        m_sniState.sni_tooltip = model.sniTooltip ? 1 : 0;
        m_sniState.sni_badge = model.sniBadge ? 1 : 0;
    }

    const QString iconName = resolveTrayIconName(model);
    QString toolTip = QStringLiteral("X3D Toggle");
    if (model.sniTooltip || model.sniEnabled || m_active) {
        const QString mode = model.vcache.isEmpty() ? QStringLiteral("N/A")
                                                    : model.vcache;
        const QString svc = model.service.isEmpty()
                                ? (model.connected ? QStringLiteral("ONLINE")
                                                   : QStringLiteral("OFFLINE"))
                                : model.service;
        toolTip = QStringLiteral("X3D Toggle — %1 | Mode: %2").arg(svc, mode);
    }
    applyTrayVisuals(iconName, toolTip);

    if (m_popover)
        m_popover->syncState(model, cards);
}

void SniController::togglePopover()
{
    if (m_popover) {
        if (m_tray)
            m_popover->setTrayGeometry(m_tray->geometry());
        m_popover->toggleVisible();
    }
}

void SniController::hideAll()
{
    if (m_popover && m_popover->isVisible())
        m_popover->hide();
    if (m_windows)
        m_windows->closeAll();
}

void SniController::setEmergencyConfirmHandler(std::function<bool()> handler)
{
    m_confirmEmergency = std::move(handler);
}

QAction *SniController::menuAction(sniMENU_ID id) const
{
    return m_actions.value(static_cast<int>(id), nullptr);
}

void SniController::onTrayActivated(QSystemTrayIcon::ActivationReason reason)
{
    if (reason == QSystemTrayIcon::Trigger ||
        reason == QSystemTrayIcon::DoubleClick) {
        togglePopover();
    }
}

void SniController::handleEmergencyOverride()
{
    bool confirmed = false;
    if (m_confirmEmergency) {
        confirmed = m_confirmEmergency();
    } else {
        QMessageBox box;
        box.setIcon(QMessageBox::Warning);
        box.setWindowTitle(QStringLiteral("Confirm Emergency Override"));
        box.setText(QStringLiteral(
            "Emergency Override resets all hardware and runtime states to "
            "stock defaults, returns CCD and CPPC control to native kernel "
            "drivers, and erases saved profiles."));
        box.setInformativeText(QStringLiteral("Proceed with Emergency Override?"));
        box.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
        box.setDefaultButton(QMessageBox::Cancel);
        confirmed = (box.exec() == QMessageBox::Yes);
    }

    if (confirmed && m_controller) {
        (void)m_controller->requestCommands(
            140, {QStringLiteral("EMERGENCY OVERRIDE")});
    }
}

void SniController::triggerMenuAction(sniMENU_ID id)
{
    switch (id) {
    case SNI_MENU_LAUNCH_UX:
        emit launchUxRequested();
        break;
    case SNI_MENU_EMERGENCY_OVERRIDE:
        handleEmergencyOverride();
        break;
    case SNI_MENU_EXIT:
        emit exitRequested();
        break;
    case SNI_MENU_SEPARATOR:
        break;
    default:
        if (m_windows)
            (void)m_windows->openTarget(id, m_developerEnabled);
        break;
    }
}
