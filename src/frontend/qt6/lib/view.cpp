#include "view.hpp"

#include "controller.hpp"
#include "error.h"
#include "theme.hpp"
#include "widgets.hpp"

#include "../pages/pg_config.hpp"
#include "../pages/pg_cpu.hpp"
#include "../pages/pg_dashboard.hpp"
#include "../pages/pg_dev.hpp"
#include "../pages/pg_extras.hpp"
#include "../pages/pg_gpu.hpp"
#include "../pages/pg_profile.hpp"
#include "../pages/pg_service.hpp"
#include "../pages/pg_thread.hpp"
#include "../pages/pg_ycruncher.hpp"
#include "../popups/popup_baselines.hpp"
#include "../popups/popup_docs.hpp"
#include "../popups/popup_floor.hpp"
#include "../popups/popup_profiles.hpp"
#include "../popups/popup_style.hpp"
#include "../popups/popup_telemetry.hpp"
#include "../popups/popup_topology.hpp"
#include "../sni/sni_controller.hpp"

#include <QAction>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QResizeEvent>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr int kDefaultRefreshMs = 1500;

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : MainWindow(false, false, parent)
{
}

MainWindow::MainWindow(bool pinned, QWidget *parent)
    : MainWindow(pinned, false, parent)
{
}

MainWindow::MainWindow(bool pinned, bool startInTray, QWidget *parent)
    : QMainWindow(parent)
    , m_controller(new Controller(this))
    , m_sni(new SniController(m_controller, this))
    , m_sidebar(new QListWidget(this))
    , m_stack(new QStackedWidget(this))
    , m_sidebarToggle(new QToolButton(this))
    , m_applyButton(new SweepButton(QStringLiteral("Apply"), this))
    , m_cancelButton(new SweepButton(QStringLiteral("Cancel"), this))
    , m_defaultButton(new SweepButton(QStringLiteral("Default"), this))
    , m_pollTimer(new QTimer(this))
    , m_pinned(pinned)
    , m_startInTray(startInTray)
{
    const ThemePreferences preferences = loadThemePreferences();
    applyThemePreferences(preferences);
    setWindowTitle(QStringLiteral("X3D Toggle"));
    setObjectName(QStringLiteral("MainWindow"));
    applyAppThemeToWidget(this);
    resize(1040, 820);
    setMinimumSize(440, 480);
    setWindowFlag(Qt::WindowStaysOnBottomHint, m_pinned);

    auto *central = new QWidget(this);
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *header = new QWidget(central);
    header->setObjectName(QStringLiteral("appHeader"));
    header->setMinimumHeight(42);
    header->setMaximumHeight(42);
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(12, 4, 12, 4);
    headerLayout->setSpacing(8);
    m_sidebarToggle->setObjectName(QStringLiteral("toolsButton"));
    m_sidebarToggle->setText(QStringLiteral("☰"));
    m_sidebarToggle->setToolTip(QStringLiteral("Toggle Navigation"));
    m_sidebarToggle->setCheckable(true);
    m_sidebarToggle->setVisible(false);
    connect(m_sidebarToggle, &QToolButton::toggled, this,
            [this](bool open) {
                m_sidebarDrawerOpen = open;
                updateResponsiveLayout();
            });
    auto *headerTitle = new QLabel(QStringLiteral("X3D Toggle"), header);
    headerTitle->setObjectName(QStringLiteral("headerTitle"));
    headerTitle->setAlignment(Qt::AlignCenter);
    m_headerRightSpacer = new QWidget(header);
    m_headerRightSpacer->setFixedWidth(m_sidebarToggle->sizeHint().width());
    m_headerRightSpacer->setVisible(false);
    headerLayout->addWidget(m_sidebarToggle);
    headerLayout->addWidget(headerTitle, 1);
    headerLayout->addWidget(m_headerRightSpacer);
    root->addWidget(header);

    auto *body = new QWidget(central);
    m_body = body;
    m_body->installEventFilter(this);
    auto *bodyLayout = new QHBoxLayout(body);
    m_bodyLayout = bodyLayout;
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(0);

    m_drawerScrim = new QWidget(body);
    m_drawerScrim->setObjectName(QStringLiteral("drawerScrim"));
    m_drawerScrim->setStyleSheet(
        QStringLiteral("background-color: rgba(0, 0, 0, 145);"));
    m_drawerScrim->setVisible(false);
    m_drawerScrim->installEventFilter(this);

    auto *sidebarPane = new QWidget(body);
    m_sidebarPane = sidebarPane;
    sidebarPane->setObjectName(QStringLiteral("sidebarPane"));
    sidebarPane->setAttribute(Qt::WA_StyledBackground, true);
    auto *sidebarLayout = new QVBoxLayout(sidebarPane);
    sidebarLayout->setContentsMargins(8, 10, 8, 10);
    sidebarLayout->setSpacing(6);
    m_sidebar->setObjectName(QStringLiteral("pageSidebar"));
    m_sidebar->setFrameShape(QFrame::NoFrame);
    m_sidebar->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sidebarLayout->addWidget(m_sidebar, 1);
    m_sidebarActionsBox = new QWidget(sidebarPane);
    m_sidebarActionsBox->setObjectName(QStringLiteral("sidebarActionsBox"));
    auto *actions = new QVBoxLayout(m_sidebarActionsBox);
    actions->setContentsMargins(0, 0, 0, 0);
    actions->setSpacing(6);
    m_applyButton->setObjectName(QStringLiteral("sidebarApply"));
    m_cancelButton->setObjectName(QStringLiteral("sidebarCancel"));
    m_defaultButton->setObjectName(QStringLiteral("sidebarDefault"));
    actions->addWidget(m_applyButton);
    actions->addWidget(m_cancelButton);
    actions->addWidget(m_defaultButton);
    sidebarLayout->addWidget(m_sidebarActionsBox);
    sidebarPane->setMinimumWidth(230);
    sidebarPane->setMaximumWidth(242);

    m_stack->setObjectName(QStringLiteral("contentStack"));
    bodyLayout->addWidget(sidebarPane);
    bodyLayout->addWidget(m_stack, 1);
    root->addWidget(body, 1);
    setCentralWidget(central);
    menuBar()->setNativeMenuBar(true);
    statusBar()->hide();

    buildPages();
    buildMenus();
    buildSidebar();

    connect(m_sidebar, &QListWidget::currentRowChanged, this,
            &MainWindow::onSelectionRequested);
    connect(m_stack, &QStackedWidget::currentChanged, this,
            &MainWindow::updateActions);
    connect(m_applyButton, &QPushButton::clicked, this,
            &MainWindow::applyCurrent);
    connect(m_cancelButton, &QPushButton::clicked, this,
            &MainWindow::cancelCurrent);
    connect(m_defaultButton, &QPushButton::clicked, this,
            &MainWindow::defaultCurrent);
    connect(m_controller, &Controller::refreshCompleted, this,
            &MainWindow::onRefreshCompleted);
    connect(m_controller, &Controller::mutationsCompleted, this,
            &MainWindow::onMutationsCompleted);
    connect(m_controller, &Controller::desktopIntegrationCompleted, this,
            [this](int error) {
                if (error != ERR_SUCCESS)
                    statusBar()->showMessage(
                        QStringLiteral("Desktop integration failed (code %1)")
                            .arg(error),
                        6000);
            });
    connect(m_controller, &Controller::commandsCompleted, this,
            [this](int operation,
                   const QVector<CommandResult> &results) {
                if (operation != 96)
                    return;
                if (results.isEmpty() ||
                    results.first().error != ERR_SUCCESS) {
                    statusBar()->showMessage(
                        Controller::errorMessage(
                            results.isEmpty() ? ERR_OFFLINE
                                              : results.first().error),
                        6000);
                    return;
                }
                showDialog(new QMessageBox(
                    QMessageBox::Information,
                    QStringLiteral("Hardware Dry Run"),
                    results.first().response, QMessageBox::Close,
                    this));
            });
    connect(m_controller, &Controller::busyChanged, this,
            [this](bool busy) {
                if (statusBar()->isVisible()) {
                    statusBar()->showMessage(
                        busy ? QStringLiteral("IPC request in progress...")
                             : statusBar()->currentMessage());
                }
                updateActions();
            });

    connect(m_sni, &SniController::launchUxRequested, this,
            &MainWindow::raiseMainWindow);
    connect(m_sni, &SniController::exitRequested, this,
            &MainWindow::requestExplicitExit);
    connect(m_sni, &SniController::openDocsRequested, this, [this] {
        showDialog(new DocsDialog(this));
    });
    connect(m_sni, &SniController::openSniStyleRequested, this, [this] {
        auto *dialog = new SniDialog(m_controller, this);
        connect(dialog, &QDialog::accepted, this, [this] {
            if (currentPageWidget())
                (void)m_controller->requestRefresh(
                    m_pages.at(m_currentRow).page);
        });
        showDialog(dialog);
    });
    connect(m_sni, &SniController::openDryRunRequested, this, [this] {
        openActionDialog(QStringLiteral("journal-audits"),
                         QStringLiteral("dry-run"));
    });
    if (m_startInTray)
        m_sni->setEnabled(true);

    m_pollTimer->setInterval(preferences.updateIntervalMs > 0
                                 ? preferences.updateIntervalMs
                                 : kDefaultRefreshMs);
    connect(m_pollTimer, &QTimer::timeout, this, &MainWindow::pollCurrent);
    m_pollTimer->start();

    updateResponsiveLayout();
    navigateTo(0);
}

void MainWindow::raiseMainWindow()
{
    if (isMinimized())
        showNormal();
    else
        show();
    raise();
    activateWindow();
    pollCurrent();
}

void MainWindow::togglePopover()
{
    if (m_sni)
        m_sni->togglePopover();
}

void MainWindow::requestExplicitExit()
{
    m_explicitQuit = true;
    if (m_sni)
        m_sni->hideAll();
    m_pollTimer->stop();
    if (!isVisible()) {
        QCoreApplication::quit();
        return;
    }
    close();
}

MainWindow::~MainWindow()
{
    m_pollTimer->stop();
}

void MainWindow::buildPages()
{
    auto add = [this](const QString &title, cardPAGE page,
                      PageWidget *widget, bool advanced = false,
                      bool developer = false) {
        m_pages.push_back(
            {title, page, widget, widget, advanced, developer, false});
        m_stack->addWidget(widget);
        connect(widget, &PageWidget::dirtyChanged, this,
                &MainWindow::onDirtyChanged);
        connect(widget, &PageWidget::actionRequested, this,
                &MainWindow::openActionDialog);
        connect(widget, &PageWidget::interfacePreferencesApplied, this,
                [this](int refreshIntervalMs) {
                    m_pollTimer->setInterval(refreshIntervalMs);
                    for (const PageEntry &entry : m_pages) {
                        if (entry.widget && entry.widget->presenter())
                            entry.widget->presenter()->refreshLayout();
                    }
                    if (m_ycruncherPage)
                        m_ycruncherPage->refreshLayout();
                    updateActions();
                });
        connect(widget, &PageWidget::ycruncherStateChanged, this,
                &MainWindow::syncYcruncherGating);
        widget->setPageTitle(title);
    };

    add(QStringLiteral("Dashboard"), CARD_PAGE_DASHBOARD,
        new DashboardPage(m_controller, this));
    add(QStringLiteral("CPU"), CARD_PAGE_CPU,
        new CpuPage(m_controller, this));
    add(QStringLiteral("GPU"), CARD_PAGE_GPU,
        new GpuPage(m_controller, this));
    add(QStringLiteral("Service Settings"), CARD_PAGE_SERVICE,
        new ServicePage(m_controller, this));
    add(QStringLiteral("Advanced Config"), CARD_PAGE_ADVANCED,
        new ConfigPage(m_controller, this), true, false);
    add(QStringLiteral("Thread Settings"), CARD_PAGE_THREAD,
        new ThreadPage(m_controller, this), true, false);
    add(QStringLiteral("Developer Options"), CARD_PAGE_DEVELOPER,
        new DeveloperPage(m_controller, this), false, true);

    m_ycruncherPage = new YcruncherPage(this);
    m_pages.push_back({QStringLiteral("Y-Cruncher"), CARD_PAGE_COUNT, nullptr,
                       m_ycruncherPage, false, false, true});
    m_stack->addWidget(m_ycruncherPage);

    add(QStringLiteral("Profile Manager"), CARD_PAGE_PROFILE,
        new ProfilePage(m_controller, this));

    add(QStringLiteral("Extras"), CARD_PAGE_EXTRAS,
        new ExtrasPage(m_controller, this));
}

void MainWindow::openActionDialog(const QString &cardId,
                                  const QString &itemId)
{
    if (cardId == QStringLiteral("profile-manager")) {
        showDialog(new ProfilesDialog(m_controller, this));
        return;
    }
    if (cardId == QStringLiteral("cpu-dashboard") &&
        itemId == QStringLiteral("live-cpu-stats")) {
        showDialog(new TelemetryDialog(m_controller, TelemetryKind::Cpu,
                                       nullptr, this));
        return;
    }
    if (cardId == QStringLiteral("gpu-dashboard") &&
        itemId == QStringLiteral("live-gpu-stats")) {
        const gpuDEVICE *selected = nullptr;
        for (const PageEntry &entry : m_pages) {
            if (entry.page == CARD_PAGE_GPU && entry.widget &&
                entry.widget->presenter()) {
                selected = entry.widget->presenter()->selectedGpu();
                break;
            }
        }
        showDialog(new TelemetryDialog(m_controller, TelemetryKind::Gpu,
                                       selected, this));
        return;
    }
    if (cardId == QStringLiteral("aod-dashboard") &&
        itemId == QStringLiteral("live-aod-stats")) {
        showDialog(new TelemetryDialog(m_controller, TelemetryKind::Aod,
                                       nullptr, this));
        return;
    }
    if (cardId == QStringLiteral("system-profile") &&
        itemId == QStringLiteral("floor-frequency")) {
        showDialog(new FloorFrequencyDialog(m_controller, this));
        return;
    }
    if (cardId == QStringLiteral("system-profile") &&
        (itemId == QStringLiteral("save-profile") ||
         itemId == QStringLiteral("load-profile"))) {
        showDialog(new ProfilesDialog(m_controller, this));
        return;
    }
    if (cardId == QStringLiteral("documentation") ||
        itemId == QStringLiteral("doc-viewer")) {
        showDialog(new DocsDialog(this));
        return;
    }
    if (cardId == QStringLiteral("irq-affinity-topology") &&
        itemId == QStringLiteral("topology-map")) {
        showDialog(new TopologyDialog(m_controller, this));
        return;
    }
    if (cardId == QStringLiteral("load-hysteresis") &&
        itemId == QStringLiteral("baselines")) {
        showDialog(new HysteresisDialog(m_controller, this));
        return;
    }
    if (cardId == QStringLiteral("journal-audits") &&
        itemId == QStringLiteral("dry-run")) {
        if (!m_controller->requestCommands(
                96, {QStringLiteral("DRY_RUN mode dual")})) {
            statusBar()->showMessage(
                QStringLiteral("Wait for the active IPC request."), 4000);
        }
        return;
    }
    if (cardId == QStringLiteral("live-diagnostics") &&
        itemId == QStringLiteral("observer")) {
        showDialog(new TelemetryDialog(m_controller, TelemetryKind::Cpu,
                                       nullptr, this));
        return;
    }
    if (cardId == QStringLiteral("live-diagnostics") &&
        itemId == QStringLiteral("coredumps")) {
        showDialog(new QMessageBox(
            QMessageBox::Information, QStringLiteral("Crash CoreDumps"),
            QStringLiteral("Run `coredumpctl list x3d-toggle-runtime` or "
                           "`sudo make audit-coredump` to inspect crash dumps."),
            QMessageBox::Close, this));
        return;
    }
    if (cardId == QStringLiteral("journal-maintenance")) {
        const QString msg =
            itemId == QStringLiteral("archive-session")
                ? QStringLiteral("Session archive requested. Run `sudo "
                                 "/usr/lib/x3d-toggle/tools/archive.sh` or "
                                 "inspect `/var/log/x3d-toggle/logs`.")
                : QStringLiteral("Manual rotation requested. Run `sudo "
                                 "/usr/lib/x3d-toggle/tools/rotate.sh` to "
                                 "rotate runtime journals.");
        showDialog(new QMessageBox(QMessageBox::Information,
                                   QStringLiteral("Journal Maintenance"), msg,
                                   QMessageBox::Close, this));
        return;
    }
    if (itemId == QStringLiteral("analyze-report") &&
        (cardId == QStringLiteral("clang-tidy") ||
         cardId == QStringLiteral("cppcheck") ||
         cardId == QStringLiteral("valgrind"))) {
        const QString target =
            cardId == QStringLiteral("clang-tidy") ? QStringLiteral("clang")
                                                   : cardId;
        showDialog(new QMessageBox(
            QMessageBox::Information, QStringLiteral("Analyzer Report"),
            QStringLiteral("%1 options are saved to config; run `make "
                           "audit-%2` in the source tree to generate the "
                           "report.")
                .arg(cardId, target),
            QMessageBox::Close, this));
        return;
    }
}

void MainWindow::buildMenus()
{
    menuBar()->clear();
    m_toolsMenu = menuBar()->addMenu(QStringLiteral("&Tools"));
    QMenu *tools = m_toolsMenu;
    tools->addAction(QStringLiteral("Live Telemetry"), this, [this] {
        showDialog(new TelemetryDialog(m_controller, TelemetryKind::Cpu,
                                       nullptr, this));
    });
    tools->addAction(QStringLiteral("Topology"), this, [this] {
        showDialog(new TopologyDialog(m_controller, this));
    });
    tools->addAction(QStringLiteral("Profile Management"), this, [this] {
        showDialog(new ProfilesDialog(m_controller, this));
    });
    tools->addAction(QStringLiteral("Hysteresis Baselines"), this, [this] {
        showDialog(new HysteresisDialog(m_controller, this));
    });
    tools->addAction(QStringLiteral("KDE SNI / Desktop"), this, [this] {
        auto *dialog = new SniDialog(m_controller, this);
        connect(dialog, &QDialog::accepted, this, [this] {
            if (currentPageWidget())
                (void)m_controller->requestRefresh(
                    m_pages.at(m_currentRow).page);
        });
        showDialog(dialog);
    });
    tools->addAction(QStringLiteral("Documentation"), this, [this] {
        showDialog(new DocsDialog(this));
    });
}

void MainWindow::buildSidebar()
{
    m_sidebar->clear();
    for (int index = 0; index < m_pages.size(); ++index) {
        const PageEntry &entry = m_pages.at(index);
        QString label = entry.title;
        if (entry.ycruncher)
            label = QStringLiteral("        ") + entry.title;
        else if (entry.advanced || entry.developer)
            label = QStringLiteral("    ") + entry.title;
        auto *item = new QListWidgetItem(label, m_sidebar);
        item->setData(Qt::UserRole, index);
        item->setHidden(entry.developer || entry.advanced || entry.ycruncher);
        if (!entry.ycruncher)
            m_pageRows.insert(static_cast<int>(entry.page), index);
        if (index == 3 || index == 8)
            item->setFlags(item->flags() | Qt::ItemIsSelectable);
    }
    m_changingSelection = true;
    m_sidebar->setCurrentRow(0);
    m_changingSelection = false;
}

void MainWindow::onSelectionRequested(int row)
{
    if (m_changingSelection || row < 0 || row >= m_pages.size())
        return;
    requestNavigation(row);
}

void MainWindow::requestNavigation(int row)
{
    if (row == m_currentRow)
        return;
    if (!guardCurrentPage(PendingAction::Navigate, row) ||
        m_pendingAction == PendingAction::Navigate) {
        m_changingSelection = true;
        m_sidebar->setCurrentRow(m_currentRow);
        m_changingSelection = false;
    }
}

void MainWindow::navigateTo(int row)
{
    if (row < 0 || row >= m_pages.size())
        return;
    m_currentRow = row;
    m_stack->setCurrentIndex(row);
    m_changingSelection = true;
    m_sidebar->setCurrentRow(row);
    m_changingSelection = false;
    if (m_sidebarOverlay && m_sidebarDrawerOpen && m_sidebarToggle)
        m_sidebarToggle->setChecked(false);
    updateActions();
    if (!m_pages.at(row).ycruncher)
        (void)m_controller->requestRefresh(m_pages.at(row).page);
}

PageWidget *MainWindow::currentPageWidget() const
{
    return m_currentRow >= 0 && m_currentRow < m_pages.size()
               ? m_pages.at(m_currentRow).widget
               : nullptr;
}

bool MainWindow::guardCurrentPage(PendingAction action, int destination)
{
    PageWidget *page = currentPageWidget();
    if (!page || !page->hasDirty()) {
        if (action == PendingAction::Navigate)
            navigateTo(destination);
        else if (action == PendingAction::HideToTray) {
            hide();
        } else if (action == PendingAction::Close) {
            m_forceClose = true;
            close();
        }
        return true;
    }

    QMessageBox dialog(this);
    applyAppThemeToWidget(&dialog);
    dialog.setIcon(QMessageBox::Warning);
    dialog.setWindowTitle(QStringLiteral("Unapplied changes"));
    dialog.setText(QStringLiteral(
        "This page has staged edits. Save, discard, or cancel?"));
    auto *save = dialog.addButton(QStringLiteral("Save"),
                                  QMessageBox::AcceptRole);
    auto *discard = dialog.addButton(QStringLiteral("Discard"),
                                     QMessageBox::DestructiveRole);
    dialog.addButton(QMessageBox::Cancel);
    dialog.exec();

    if (dialog.clickedButton() == discard) {
        page->cancel();
        if (action == PendingAction::Navigate)
            navigateTo(destination);
        else if (action == PendingAction::HideToTray) {
            hide();
        } else {
            m_forceClose = true;
            close();
        }
        return true;
    }
    if (dialog.clickedButton() != save)
        return false;

    m_pendingAction = action;
    m_pendingDestination = destination;
    if (!page->apply()) {
        m_pendingAction = PendingAction::None;
        m_pendingDestination = -1;
        statusBar()->showMessage(
            QStringLiteral("Save could not be queued; staged values were kept."),
            5000);
        return false;
    }
    return true;
}

void MainWindow::completePendingAction()
{
    const PendingAction action = m_pendingAction;
    const int destination = m_pendingDestination;
    m_pendingAction = PendingAction::None;
    m_pendingDestination = -1;
    if (action == PendingAction::Navigate)
        navigateTo(destination);
    else if (action == PendingAction::HideToTray)
        hide();
    else if (action == PendingAction::Close) {
        m_forceClose = true;
        close();
    }
}

void MainWindow::applyCurrent()
{
    PageWidget *page = currentPageWidget();
    if (page && !page->apply())
        statusBar()->showMessage(
            QStringLiteral("Apply could not be queued."), 4000);
}

void MainWindow::cancelCurrent()
{
    if (PageWidget *page = currentPageWidget())
        page->cancel();
    updateActions();
}

void MainWindow::defaultCurrent()
{
    if (PageWidget *page = currentPageWidget())
        page->defaultValues();
    updateActions();
}

void MainWindow::onRefreshCompleted(
    int page, int error, const ModelViewState &model,
    const QVector<CardViewState> &cards)
{
    Q_UNUSED(page)
    if (!reconcilePinnedDesktop(model.pinnedEnabled))
        statusBar()->showMessage(
            QStringLiteral("Pinned desktop state could not be applied"),
            6000);
    if (m_sni) {
        m_sni->setEnabled(m_startInTray || model.sniEnabled);
        m_sni->syncState(model, cards);
    }
    if (m_ycruncherPage)
        m_ycruncherPage->syncTopologyMasks(model.cacheMask, model.frequencyMask);
    updateCapabilityGating(model);
    if (statusBar()->isVisible()) {
        statusBar()->showMessage(error == ERR_SUCCESS
                                     ? QStringLiteral("Runtime status updated")
                                     : Controller::errorMessage(error),
                                 3000);
    }
    updateActions();
}

bool MainWindow::reconcilePinnedDesktop(bool enabled)
{
    if (m_pinnedStateKnown && enabled == m_pinned)
        return true;
    QString base = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (base.isEmpty()) {
        const QString home = qEnvironmentVariable("HOME");
        if (home.isEmpty())
            return false;
        base = home + QStringLiteral("/.config");
    }
    const QString directory = base + QStringLiteral("/autostart");
    QDir dir;
    if (!dir.mkpath(directory)) {
        QFileInfo info(directory);
        if (!info.exists() || !info.isDir())
            return false;
    }
    const QString path =
        directory + QStringLiteral("/x3d-toggle-pinned.desktop");
    bool fileOk = true;
    if (enabled) {
        if (QFileInfo(path).isSymLink())
            return false;
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return false;
        file.setPermissions(QFileDevice::ReadOwner |
                            QFileDevice::WriteOwner);
        static const QByteArray contents =
            "[Desktop Entry]\n"
            "Type=Application\n"
            "Name=X3D Toggle Pinned Desktop\n"
            "Exec=/usr/bin/x3d-toggle-gui --pin-desktop\n"
            "Terminal=false\n"
            "NoDisplay=true\n"
            "X-GNOME-Autostart-enabled=true\n";
        fileOk = file.write(contents) == contents.size() && file.commit();
        if (!fileOk)
            file.cancelWriting();
    } else if (QFileInfo::exists(path)) {
        fileOk = QFile::remove(path);
    }
    if (!fileOk)
        return false;
    const bool wasVisible = isVisible();
    m_pinned = enabled;
    m_pinnedStateKnown = true;
    setWindowFlag(Qt::WindowStaysOnBottomHint, enabled);
    if (enabled)
        resize(520, 560);
    if (wasVisible)
        show();
    return true;
}

void MainWindow::onMutationsCompleted(
    const QVector<MutationResult> &results)
{
    bool allSucceeded = !results.isEmpty();
    int failure = ERR_SUCCESS;
    for (const MutationResult &result : results) {
        if (result.error != ERR_SUCCESS) {
            allSucceeded = false;
            failure = result.error;
            break;
        }
    }
    if (allSucceeded) {
        statusBar()->showMessage(QStringLiteral("Changes applied"), 3000);
        if (m_pendingAction != PendingAction::None)
            completePendingAction();
        if (currentPageWidget())
            (void)m_controller->requestRefresh(m_pages.at(m_currentRow).page);
    } else {
        statusBar()->showMessage(Controller::errorMessage(failure), 5000);
        m_pendingAction = PendingAction::None;
        m_pendingDestination = -1;
    }
    updateActions();
}

void MainWindow::onDirtyChanged(int count)
{
    Q_UNUSED(count)
    updateActions();
}

void MainWindow::updateActions()
{
    const bool hideGlobal =
        m_ycruncherPage && m_stack && m_stack->currentWidget() == m_ycruncherPage;
    if (m_sidebarActionsBox)
        m_sidebarActionsBox->setVisible(!hideGlobal);
    PageWidget *page = currentPageWidget();
    const bool dirty = page && page->hasDirty();
    const bool enabled = !m_controller->busy();
    const bool applyEn = dirty && enabled;
    const bool cancelEn = dirty && enabled;
    const bool defaultEn = page != nullptr && enabled;
    if (m_applyButton->isEnabled() != applyEn)
        m_applyButton->setEnabled(applyEn);
    if (m_cancelButton->isEnabled() != cancelEn)
        m_cancelButton->setEnabled(cancelEn);
    if (m_defaultButton->isEnabled() != defaultEn)
        m_defaultButton->setEnabled(defaultEn);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_drawerScrim && event &&
        event->type() == QEvent::MouseButtonPress) {
        if (m_sidebarToggle)
            m_sidebarToggle->setChecked(false);
        return true;
    }
    if (watched == m_body && event && event->type() == QEvent::Resize &&
        m_sidebarOverlay && m_sidebarDrawerOpen) {
        updateResponsiveLayout();
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    updateResponsiveLayout();
}

void MainWindow::updateResponsiveLayout()
{
    if (!m_sidebarPane || !m_sidebarToggle || !m_body || !m_bodyLayout)
        return;
    const int w = width();
    const bool drawerMode = (w < 760);
    m_sidebarToggle->setVisible(drawerMode);
    if (m_headerRightSpacer)
        m_headerRightSpacer->setVisible(drawerMode);
    if (drawerMode) {
        if (!m_sidebarOverlay) {
            m_bodyLayout->removeWidget(m_sidebarPane);
            m_sidebarPane->setParent(m_body);
            m_sidebarOverlay = true;
        }
        const int drawerW =
            std::min(232, std::max(204, m_body->width() - 48));
        m_sidebarPane->setMinimumWidth(drawerW);
        m_sidebarPane->setMaximumWidth(drawerW);
        if (m_sidebarDrawerOpen) {
            if (m_drawerScrim) {
                m_drawerScrim->setGeometry(m_body->rect());
                m_drawerScrim->setVisible(true);
                m_drawerScrim->raise();
            }
            m_sidebarPane->setGeometry(0, 0, drawerW, m_body->height());
            m_sidebarPane->setVisible(true);
            m_sidebarPane->raise();
        } else {
            if (m_drawerScrim)
                m_drawerScrim->setVisible(false);
            m_sidebarPane->setVisible(false);
        }
        return;
    }

    if (m_sidebarOverlay) {
        if (m_drawerScrim)
            m_drawerScrim->setVisible(false);
        m_sidebarDrawerOpen = false;
        {
            QSignalBlocker blocker(m_sidebarToggle);
            m_sidebarToggle->setChecked(false);
        }
        m_bodyLayout->insertWidget(0, m_sidebarPane);
        m_sidebarOverlay = false;
    }
    m_sidebarPane->setVisible(true);
    if (w >= 960) {
        m_sidebarPane->setMinimumWidth(230);
        m_sidebarPane->setMaximumWidth(242);
    } else {
        m_sidebarPane->setMinimumWidth(204);
        m_sidebarPane->setMaximumWidth(220);
    }
}

void MainWindow::syncYcruncherGating()
{
    if (m_ycruncherPage)
        m_ycruncherPage->reloadState();
    const ModelViewState &model = m_controller->modelState();
    const bool ycVisible =
        yc_build_verified() &&
        (model.developerEnabled || model.forceUnsupported) &&
        yc_state_is_enabled();
    bool changedPage = false;
    for (int index = 0; index < m_pages.size(); ++index) {
        const PageEntry &entry = m_pages.at(index);
        if (!entry.ycruncher)
            continue;
        if (auto *item = m_sidebar->item(index))
            item->setHidden(!ycVisible);
        if (index == m_currentRow && !ycVisible)
            changedPage = true;
    }
    if (changedPage)
        navigateTo(m_pageRows.value(static_cast<int>(CARD_PAGE_EXTRAS), 0));
}

void MainWindow::updateCapabilityGating(const ModelViewState &model)
{
    bool changedPage = false;
    bool returnToService = false;
    bool returnToExtras = false;
    for (int index = 0; index < m_pages.size(); ++index) {
        const PageEntry &entry = m_pages.at(index);
        if (entry.ycruncher) {
            const bool ycVisible =
                yc_build_verified() &&
                (model.developerEnabled || model.forceUnsupported) &&
                yc_state_is_enabled();
            if (auto *item = m_sidebar->item(index))
                item->setHidden(!ycVisible);
            if (index == m_currentRow && !ycVisible) {
                changedPage = true;
                returnToExtras = true;
            }
            continue;
        }
        const bool visible =
            (!entry.advanced || model.advancedEnabled ||
             model.forceUnsupported) &&
            (!entry.developer || model.developerEnabled ||
             model.forceUnsupported);
        if (auto *item = m_sidebar->item(index))
            item->setHidden(!visible);
        if (index == m_currentRow && !visible) {
            changedPage = true;
            if (entry.advanced)
                returnToService = true;
            else if (entry.developer)
                returnToExtras = true;
        }
    }
    if (changedPage) {
        const int target =
            returnToExtras
                ? m_pageRows.value(static_cast<int>(CARD_PAGE_EXTRAS), 0)
                : (returnToService
                       ? m_pageRows.value(
                             static_cast<int>(CARD_PAGE_SERVICE), 0)
                       : 0);
        navigateTo(target);
    }
}

void MainWindow::showDialog(QDialog *dialog)
{
    if (!dialog)
        return;
    applyAppThemeToWidget(dialog);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
}

void MainWindow::pollCurrent()
{
    if (!isVisible() && m_sni && m_sni->isActive())
        return;
    if (!currentPageWidget())
        return;
    (void)m_controller->requestLiveRefresh(
        m_pages.at(m_currentRow).page);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!m_explicitQuit && m_sni && m_sni->isActive()) {
        (void)guardCurrentPage(PendingAction::HideToTray);
        event->ignore();
        return;
    }

    if (m_forceClose || !guardCurrentPage(PendingAction::Close)) {
        if (!m_forceClose) {
            event->ignore();
            return;
        }
    }
    if (m_forceClose) {
        m_pollTimer->stop();
        if (m_sni)
            m_sni->hideAll();
        event->accept();
        if (m_explicitQuit || !QGuiApplication::quitOnLastWindowClosed())
            QCoreApplication::quit();
    } else if (m_controller->busy()) {
        event->ignore();
    }
}
