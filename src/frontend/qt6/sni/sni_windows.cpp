#include "sni_windows.hpp"

#include "../lib/theme.hpp"
#include "../lib/widgets.hpp"
#include "../popups/popup_profiles.hpp"
#include "../popups/popup_telemetry.hpp"
#include "../popups/popup_topology.hpp"
#include "libc.h"

#include <QCloseEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

SniStandaloneWindow::SniStandaloneWindow(const QString &title, QWidget *content,
                                         QWidget *parent)
    : QWidget(parent, Qt::Window)
{
    setWindowTitle(title);
    applyAppThemeToWidget(this);
    setAttribute(Qt::WA_QuitOnClose, false);
    setAttribute(Qt::WA_DeleteOnClose, true);
    resize(780, 620);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(10, 8, 10, 10);
    root->setSpacing(8);

    auto *bar = new QHBoxLayout();
    bar->setContentsMargins(0, 0, 0, 0);
    auto *lbl = new QLabel(title, this);
    lbl->setProperty("pageTitle", true);
    bar->addWidget(lbl, 1);

    m_pinBtn = new QToolButton(this);
    m_pinBtn->setCheckable(true);
    m_pinBtn->setIcon(QIcon::fromTheme(QStringLiteral("window-pin")));
    m_pinBtn->setText(QStringLiteral("Pin"));
    m_pinBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_pinBtn->setToolTip(QStringLiteral("Keep Window Above Others"));
    connect(m_pinBtn, &QToolButton::toggled, this,
            &SniStandaloneWindow::setPinned);
    bar->addWidget(m_pinBtn, 0);
    root->addLayout(bar);

    if (content) {
        content->setParent(this);
        root->addWidget(content, 1);
    }
}

void SniStandaloneWindow::setPinned(bool pinned)
{
    if (m_pinned == pinned)
        return;
    m_pinned = pinned;
    if (m_pinBtn && m_pinBtn->isChecked() != pinned) {
        QSignalBlocker b(m_pinBtn);
        m_pinBtn->setChecked(pinned);
    }
    const bool wasVisible = isVisible();
    setWindowFlag(Qt::WindowStaysOnTopHint, pinned);
    if (wasVisible)
        show();
}

void SniStandaloneWindow::closeEvent(QCloseEvent *event)
{
    event->accept();
}

SniWindowManager::SniWindowManager(Controller *controller, QObject *parent)
    : QObject(parent)
    , m_controller(controller)
{
}

SniWindowManager::~SniWindowManager()
{
    closeAll();
}

QWidget *SniWindowManager::existingTarget(sniMENU_ID id) const
{
    const auto it = m_windows.constFind(static_cast<int>(id));
    return (it != m_windows.constEnd() && !it.value().isNull()) ? it.value().data()
                                                                : nullptr;
}

QWidget *SniWindowManager::openTarget(sniMENU_ID id, bool developerEnabled)
{
    if (QWidget *existing = existingTarget(id)) {
        existing->show();
        existing->raise();
        existing->activateWindow();
        return existing;
    }
    QWidget *created = createTarget(id, developerEnabled);
    if (!created)
        return nullptr;
    m_windows.insert(static_cast<int>(id), QPointer<QWidget>(created));
    created->show();
    created->raise();
    created->activateWindow();
    return created;
}

QWidget *SniWindowManager::createTarget(sniMENU_ID id, bool developerEnabled)
{
    auto buildScopedCardWindow = [this](const QString &title, cardPAGE page,
                                        PageScope scope) -> QWidget * {
        auto *container = new QWidget();
        auto *vbox = new QVBoxLayout(container);
        vbox->setContentsMargins(0, 0, 0, 0);
        vbox->setSpacing(8);

        auto *presenter = new CardPresenter(m_controller, page, scope, container);
        vbox->addWidget(presenter, 1);

        auto *cta = new QHBoxLayout();
        auto *btnApply = new QPushButton(QStringLiteral("Apply"), container);
        auto *btnCancel = new QPushButton(QStringLiteral("Cancel"), container);
        auto *btnDefault = new QPushButton(QStringLiteral("Default"), container);
        connect(btnApply, &QPushButton::clicked, presenter, [presenter] {
            (void)presenter->apply();
        });
        connect(btnCancel, &QPushButton::clicked, presenter,
                &CardPresenter::cancel);
        connect(btnDefault, &QPushButton::clicked, presenter,
                &CardPresenter::defaultValues);
        cta->addStretch(1);
        cta->addWidget(btnDefault);
        cta->addWidget(btnCancel);
        cta->addWidget(btnApply);
        vbox->addLayout(cta);

        if (m_controller)
            (void)m_controller->requestRefresh(page);
        return new SniStandaloneWindow(title, container);
    };

    switch (id) {
    case SNI_MENU_CPU_DASHBOARD: {
        auto *dlg = new TelemetryDialog(m_controller, TelemetryKind::Cpu);
        dlg->setWindowFlags(Qt::Widget);
        return new SniStandaloneWindow(QStringLiteral("CPU Dashboard"), dlg);
    }
    case SNI_MENU_GPU_DASHBOARD: {
        auto *dlg = new TelemetryDialog(m_controller, TelemetryKind::Gpu);
        dlg->setWindowFlags(Qt::Widget);
        return new SniStandaloneWindow(QStringLiteral("GPU Dashboard"), dlg);
    }
    case SNI_MENU_AOD_DASHBOARD: {
        auto *dlg = new TelemetryDialog(m_controller, TelemetryKind::Aod);
        dlg->setWindowFlags(Qt::Widget);
        return new SniStandaloneWindow(QStringLiteral("AOD Dashboard"), dlg);
    }
    case SNI_MENU_KERNEL_SETTINGS:
        return buildScopedCardWindow(QStringLiteral("Kernel Settings"),
                                     CARD_PAGE_ADVANCED, PageScope::KernelOnly);
    case SNI_MENU_NETWORK_SETTINGS:
        return buildScopedCardWindow(QStringLiteral("Network Settings"),
                                     CARD_PAGE_ADVANCED, PageScope::NetworkOnly);
    case SNI_MENU_GAMES_LIST:
        return buildScopedCardWindow(QStringLiteral("Games List"),
                                     CARD_PAGE_PROFILE, PageScope::GamesOnly);
    case SNI_MENU_PROFILES_MANAGER: {
        auto *dlg = new ProfilesDialog(m_controller);
        dlg->setWindowFlags(Qt::Widget);
        return new SniStandaloneWindow(QStringLiteral("Profiles Manager"), dlg);
    }
    case SNI_MENU_IRQ_MAP: {
        auto *dlg = new TopologyDialog(m_controller);
        dlg->setWindowFlags(Qt::Widget);
        return new SniStandaloneWindow(QStringLiteral("IRQ Pinning / Binding Map"),
                                       dlg);
    }
    case SNI_MENU_DEV_ENV: {
        if (!sni_dev_env_installed() || !developerEnabled) {
            auto *box = new QMessageBox(
                QMessageBox::Information,
                QStringLiteral("Developer Environment"),
                !sni_dev_env_installed()
                    ? QStringLiteral(
                          "The optional X3D Toggle Developer Environment package "
                          "(x3d-toggle-dev) is not installed.\n\n"
                          "Install it with `sudo pacman -U x3d-toggle-dev-*.pkg.tar.zst` "
                          "or `sudo make install-dev`, then enable Developer Options in Extras.")
                    : QStringLiteral(
                          "Developer Options are currently disabled.\n\n"
                          "Enable Developer Options under Extras to open the "
                          "Developer Environment window."),
                QMessageBox::Close);
            box->setAttribute(Qt::WA_QuitOnClose, false);
            box->setAttribute(Qt::WA_DeleteOnClose, true);
            applyAppThemeToWidget(box);
            return box;
        }
        return buildScopedCardWindow(QStringLiteral("Developer Environment"),
                                     CARD_PAGE_DEVELOPER, PageScope::All);
    }
    default:
        return nullptr;
    }
}

void SniWindowManager::closeAll()
{
    for (auto it = m_windows.begin(); it != m_windows.end(); ++it) {
        if (!it.value().isNull())
            it.value()->close();
    }
    m_windows.clear();
}
