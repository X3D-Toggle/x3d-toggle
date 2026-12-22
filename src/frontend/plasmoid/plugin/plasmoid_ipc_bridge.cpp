#include "plasmoid_ipc_bridge.hpp"

#include "error.h"
#include "ipc_proto.h"
#include "libc.h"

#include <QMetaType>
#include <algorithm>

namespace {

bool isTruthy(const char *val)
{
    if (!val || !val[0])
        return false;
    return strcmp(val, "1") == 0 || strcasecmp(val, "true") == 0 ||
           strcasecmp(val, "on") == 0 || strcasecmp(val, "enabled") == 0;
}

void spawnDetached(const char *path, char *const argv[])
{
    if (!path || access(path, X_OK) != 0)
        return;
    pid_t pid = fork();
    if (pid != 0)
        return;
    (void)setsid();
    int sink = open("/dev/null", O_RDWR);
    if (sink >= 0) {
        (void)dup2(sink, FILENO_STDIN);
        (void)dup2(sink, FILENO_STDOUT);
        (void)dup2(sink, FILENO_STDERR);
        if (sink > FILENO_STDERR)
            close(sink);
    }
    execv(path, argv);
    _exit(127);
}

} // namespace

class PlasmoidIpcWorker final : public QObject {
    Q_OBJECT

public:
    PlasmoidIpcWorker(modelREQUEST hook, void *ctx, QObject *parent = nullptr)
        : QObject(parent)
    {
        model_init(&m_model, hook, ctx);
        sni_state_init(&m_sni);
    }

signals:
    void refreshFinished(const PlasmoidSnapshot &snapshot);
    void commandsFinished(const QString &lastCommand, int error);

public slots:
    void refresh(bool full)
    {
        const unsigned flags =
            (full || !m_model.connected) ? MODEL_REFRESH_FULL : MODEL_REFRESH_LIVE;
        (void)model_refresh_tiered(&m_model, flags);

        char irqBuf[IPC_RESPONSE_MAX] = {0};
        if (m_model.connected)
            (void)model_send(&m_model, "IRQ_STATUS", irqBuf, sizeof(irqBuf));

        sni_state_update(&m_sni, &m_model, irqBuf[0] ? irqBuf : nullptr);

        PlasmoidSnapshot snap;
        snap.connected = m_sni.connected != 0;
        snap.stale = m_sni.stale != 0;
        snap.masterEnabled = m_sni.master_enabled != 0;
        snap.advancedEnabled = m_sni.advanced_enabled != 0;
        snap.developerEnabled = m_sni.dev_enabled != 0;
        snap.bootEnabled = m_sni.boot_enabled != 0;
        snap.autostartEnabled = m_sni.autostart_enabled != 0;
        snap.irqActive = m_sni.irq_active != 0;
        snap.dynamicEppEnabled =
            m_model.policy.valid && m_model.policy.dynamic_epp != 0;
        snap.pboEnabled = isTruthy(m_model.boost);

        snap.serviceText = QString::fromUtf8(m_model.service);
        snap.modeText = m_sni.mode[0] ? QString::fromUtf8(m_sni.mode)
                                      : QStringLiteral("Default");
        snap.serviceChip = QString::fromUtf8(m_sni.service_chip);
        snap.hardwareChip = QString::fromUtf8(m_sni.hardware_chip);
        snap.irqChip = QString::fromUtf8(m_sni.irq_chip);
        snap.iconName = QString::fromUtf8(m_sni.icon_name);
        snap.statusText = QString::fromUtf8(m_sni.status);
        snap.tooltipTitle = QString::fromUtf8(m_sni.title);
        snap.tooltipDescription = QString::fromUtf8(m_sni.tooltip_desc);

        if (m_model.connected) {
            snap.driverMode = QString::fromUtf8(m_model.driver).toLower();
            snap.governor = QString::fromUtf8(m_model.governor).toLower();
            snap.eppProfile = QString::fromUtf8(m_model.epp).toLower();
            if (m_model.policy.valid) {
                snap.runtimeState =
                    QString::fromUtf8(m_model.policy.runtime_state).toLower();
                snap.hystStartStop = m_model.policy.hyst_start_stop;
                snap.hystBearing = static_cast<int>(m_model.policy.hyst_bearing);
                snap.hystUpThreshold = m_model.policy.hyst_up_threshold;
                snap.hystDownThreshold = m_model.policy.hyst_down_threshold;
                snap.hystCooldownS = m_model.policy.hyst_cooldown_s;
                snap.hystSampleMs = m_model.policy.hyst_sample_ms;
            }

            if (full || !m_configsLoaded) {
                char val[128] = {0};
                if (model_config_get(&m_model, "POLLING_INTERVAL", val, sizeof(val)) == ERR_SUCCESS)
                    m_pollingInterval = std::clamp(atoi(val), 1, 10);
                if (model_config_get(&m_model, "LOAD_THRESHOLD", val, sizeof(val)) == ERR_SUCCESS)
                    m_loadThreshold = std::clamp(atoi(val), 10, 90);
                if (model_config_get(&m_model, "DETECTION_LEVEL", val, sizeof(val)) == ERR_SUCCESS)
                    m_detectionLevel = QString::fromUtf8(val);
                if (model_config_get(&m_model, "FALLBACK_PROFILE", val, sizeof(val)) == ERR_SUCCESS)
                    m_fallbackProfile = QString::fromUtf8(val).toLower();
                if (model_config_get(&m_model, "IRQ_WATCH", val, sizeof(val)) == ERR_SUCCESS)
                    m_watchMode = isTruthy(val);
                if (model_config_get(&m_model, "EBPF_ENABLE", val, sizeof(val)) == ERR_SUCCESS)
                    m_ebpf = isTruthy(val);
                if (model_config_get(&m_model, "PROCESS_DEFAULT_POLICY", val, sizeof(val)) == ERR_SUCCESS)
                    m_runPolicy = QString::fromUtf8(val).toLower();
                if (model_config_get(&m_model, "AFFINITY_LEVEL", val, sizeof(val)) == ERR_SUCCESS)
                    m_affinityLevel = QString::fromUtf8(val);
                if (model_config_get(&m_model, "IRQ_NVME", val, sizeof(val)) == ERR_SUCCESS)
                    m_irqNvme = isTruthy(val);
                if (model_config_get(&m_model, "IRQ_NIC", val, sizeof(val)) == ERR_SUCCESS)
                    m_irqNic = isTruthy(val);
                if (model_config_get(&m_model, "IRQ_GPU", val, sizeof(val)) == ERR_SUCCESS)
                    m_irqGpu = isTruthy(val);
                if (model_config_get(&m_model, "IRQ_USB", val, sizeof(val)) == ERR_SUCCESS)
                    m_irqUsb = isTruthy(val);
                if (model_config_get(&m_model, "IRQ_AUDIO", val, sizeof(val)) == ERR_SUCCESS)
                    m_irqAudio = isTruthy(val);

                char profBuf[IPC_RESPONSE_MAX] = {0};
                if (model_send(&m_model, "PROFILE list", profBuf, sizeof(profBuf)) == ERR_SUCCESS) {
                    char names[32][64];
                    const size_t count = sni_parse_profile_list(profBuf, names, 32);
                    m_profiles.clear();
                    for (size_t i = 0; i < count; ++i)
                        m_profiles.push_back(QString::fromUtf8(names[i]));
                }
                m_configsLoaded = true;
            }
        } else {
            m_configsLoaded = false;
        }

        snap.pollingInterval = m_pollingInterval;
        snap.loadThreshold = m_loadThreshold;
        snap.detectionLevel = m_detectionLevel;
        snap.fallbackProfile = m_fallbackProfile;
        snap.watchModeEnabled = m_watchMode;
        snap.ebpfEnabled = m_ebpf;
        snap.runPolicy = m_runPolicy;
        snap.affinityLevel = m_affinityLevel;
        snap.irqNvme = m_irqNvme;
        snap.irqNic = m_irqNic;
        snap.irqGpu = m_irqGpu;
        snap.irqUsb = m_irqUsb;
        snap.irqAudio = m_irqAudio;
        snap.profiles = m_profiles;

        emit refreshFinished(snap);
    }

    void executeCommands(const QStringList &commands)
    {
        int lastError = ERR_SUCCESS;
        QString lastCmd;
        for (const QString &cmd : commands) {
            lastCmd = cmd;
            const QByteArray bytes = cmd.toUtf8();
            char resp[IPC_RESPONSE_MAX] = {0};
            lastError = model_send(&m_model, bytes.constData(), resp, sizeof(resp));
            if (lastError != ERR_SUCCESS)
                break;
        }
        m_configsLoaded = false;
        emit commandsFinished(lastCmd, lastError);
        refresh(true);
    }

private:
    modelSTATE m_model{};
    sniSTATE m_sni{};
    bool m_configsLoaded{false};
    int m_pollingInterval{3};
    int m_loadThreshold{50};
    QString m_detectionLevel{QStringLiteral("2")};
    QString m_fallbackProfile{QStringLiteral("default")};
    bool m_watchMode{false};
    bool m_ebpf{false};
    QString m_runPolicy{QStringLiteral("gaming")};
    QString m_affinityLevel{QStringLiteral("0")};
    bool m_irqNvme{false};
    bool m_irqNic{false};
    bool m_irqGpu{false};
    bool m_irqUsb{false};
    bool m_irqAudio{false};
    QStringList m_profiles;
};

#include "plasmoid_ipc_bridge.moc"

PlasmoidIpcBridge::PlasmoidIpcBridge(QObject *parent)
    : QObject(parent)
{
    const char *noLock = getenv("X3D_PLASMOID_NO_LOCK");
    const bool acquire = !(noLock && strcmp(noLock, "1") == 0);
    initBridge(nullptr, nullptr, acquire);
}

PlasmoidIpcBridge::PlasmoidIpcBridge(modelREQUEST requestHook,
                                     void *requestContext,
                                     bool acquireLock,
                                     QObject *parent)
    : QObject(parent)
{
    initBridge(requestHook, requestContext, acquireLock);
}

void PlasmoidIpcBridge::initBridge(modelREQUEST requestHook,
                                   void *requestContext,
                                   bool acquireLock)
{
    qRegisterMetaType<PlasmoidSnapshot>();
    m_state.autostartEnabled = (sni_autostart_is_enabled(nullptr) != 0);

    if (acquireLock)
        m_lockFd = sni_plasmoid_lock_acquire();

    m_worker = new PlasmoidIpcWorker(requestHook, requestContext);
    m_worker->moveToThread(&m_thread);
    m_thread.setObjectName(QStringLiteral("plasmoid-ipc-worker"));

    connect(this, &PlasmoidIpcBridge::runWorkerRefresh, m_worker,
            &PlasmoidIpcWorker::refresh, Qt::QueuedConnection);
    connect(this, &PlasmoidIpcBridge::runWorkerCommands, m_worker,
            &PlasmoidIpcWorker::executeCommands, Qt::QueuedConnection);
    connect(m_worker, &PlasmoidIpcWorker::refreshFinished, this,
            &PlasmoidIpcBridge::onWorkerRefreshFinished, Qt::QueuedConnection);
    connect(m_worker, &PlasmoidIpcWorker::commandsFinished, this,
            &PlasmoidIpcBridge::onWorkerCommandsFinished, Qt::QueuedConnection);

    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(m_pollIntervalMs);
    connect(m_pollTimer, &QTimer::timeout, this, [this] {
        if (!m_busy)
            emit runWorkerRefresh(false);
    });

    m_thread.start(QThread::LowPriority);
    refreshNow();
    updateTimerState();
}

PlasmoidIpcBridge::~PlasmoidIpcBridge()
{
    if (m_pollTimer)
        m_pollTimer->stop();
    if (m_thread.isRunning()) {
        m_thread.quit();
        m_thread.wait();
    }
    delete m_worker;
    m_worker = nullptr;
    if (m_lockFd >= 0) {
        sni_plasmoid_lock_release(m_lockFd);
        m_lockFd = -1;
    }
}

void PlasmoidIpcBridge::setExpanded(bool expanded)
{
    if (m_expanded == expanded)
        return;
    m_expanded = expanded;
    emit expandedChanged();
    updateTimerState();
    if (m_expanded)
        refreshNow();
}

void PlasmoidIpcBridge::setPollIntervalMs(int intervalMs)
{
    const int clamped = std::clamp(intervalMs, 500, 10000);
    if (m_pollIntervalMs == clamped)
        return;
    m_pollIntervalMs = clamped;
    if (m_pollTimer)
        m_pollTimer->setInterval(m_expanded ? m_pollIntervalMs : 5000);
    emit pollIntervalMsChanged();
}

void PlasmoidIpcBridge::updateTimerState()
{
    if (!m_pollTimer)
        return;
    m_pollTimer->setInterval(m_expanded ? m_pollIntervalMs : 5000);
    if (!m_pollTimer->isActive())
        m_pollTimer->start();
}

void PlasmoidIpcBridge::refreshNow()
{
    emit runWorkerRefresh(true);
}

void PlasmoidIpcBridge::queueCommands(const QStringList &commands)
{
    if (commands.isEmpty())
        return;
    if (!m_busy) {
        m_busy = true;
        emit busyChanged();
    }
    emit runWorkerCommands(commands);
}

void PlasmoidIpcBridge::sendCommand(const QString &command)
{
    if (!command.isEmpty())
        queueCommands({command});
}

void PlasmoidIpcBridge::setMasterEnabled(bool enabled)
{
    const char *cmd = sni_master_command(enabled ? 1 : 0);
    if (cmd && cmd[0])
        queueCommands({QString::fromUtf8(cmd)});
}

void PlasmoidIpcBridge::setSlider(int sliderId, int value)
{
    if (sliderId < 0 || sliderId >= static_cast<int>(SNI_SLIDER_COUNT))
        return;
    char cmd[128] = {0};
    if (sni_build_slider_cmd(static_cast<sniSLIDER_ID>(sliderId), value,
                             m_state.hystUpThreshold,
                             m_state.hystDownThreshold, cmd,
                             sizeof(cmd)) == ERR_SUCCESS) {
        queueCommands({QString::fromUtf8(cmd)});
    }
}

void PlasmoidIpcBridge::setConfig(const QString &key, const QString &value)
{
    if (key.isEmpty() || value.isEmpty())
        return;
    if (key == QLatin1String("RUNTIME_STATE")) {
        queueCommands({QStringLiteral("SET_CONFIG RUNTIME_STATE %1").arg(value),
                       QStringLiteral("SET_RUNTIME %1").arg(value)});
        return;
    }
    if (key == QLatin1String("IRQ_ENABLE")) {
        const bool on = (value == QLatin1String("1"));
        queueCommands({QStringLiteral("SET_CONFIG IRQ_ENABLE %1").arg(on ? 1 : 0),
                       on ? QStringLiteral("IRQ_BIND")
                          : QStringLiteral("IRQ_RESET")});
        return;
    }
    queueCommands({QStringLiteral("SET_CONFIG %1 %2").arg(key, value)});
}

void PlasmoidIpcBridge::setHardware(const QString &command,
                                    const QString &value)
{
    if (command.isEmpty() || value.isEmpty())
        return;
    queueCommands({QStringLiteral("%1 %2").arg(command, value)});
}

void PlasmoidIpcBridge::triggerLifecycle(int action, bool enabled)
{
    if (action < 0 || action > static_cast<int>(SNI_LIFECYCLE_SYSTEMD_UNIT))
        return;
    if (action == static_cast<int>(SNI_LIFECYCLE_AUTOSTART)) {
        setAutostartEnabled(enabled);
        return;
    }
    const char *cmd = sni_lifecycle_command(
        static_cast<sniLIFECYCLE_ACTION>(action), enabled ? 1 : 0);
    if (cmd && cmd[0])
        queueCommands({QString::fromUtf8(cmd)});
}

void PlasmoidIpcBridge::setAutostartEnabled(bool enabled)
{
    (void)sni_autostart_set_enabled(nullptr, enabled ? 1 : 0, "qt6");
    m_state.autostartEnabled = (sni_autostart_is_enabled(nullptr) != 0);
    emit stateChanged();
}

void PlasmoidIpcBridge::triggerEmergencyOverride()
{
    queueCommands({QStringLiteral("EMERGENCY OVERRIDE")});
}

void PlasmoidIpcBridge::launchDashboard()
{
    static const char *const candidates[] = {
        "/usr/bin/x3d-toggle-qt6",
        "/usr/bin/x3d-toggle-gtk4",
        "/usr/bin/x3d-toggle",
    };
    for (const char *bin : candidates) {
        if (access(bin, X_OK) == 0) {
            if (strcmp(bin, "/usr/bin/x3d-toggle") == 0) {
                char *argv[] = {const_cast<char *>(bin),
                                const_cast<char *>("ux"), nullptr};
                spawnDetached(bin, argv);
            } else {
                char *argv[] = {const_cast<char *>(bin), nullptr};
                spawnDetached(bin, argv);
            }
            return;
        }
    }
}

void PlasmoidIpcBridge::openDocs()
{
    static const char kBrowser[] = "/usr/bin/xdg-open";
    static const char kDocPath[] = "/usr/share/doc/x3d-toggle/README.md";
    if (access(kBrowser, X_OK) == 0 && access(kDocPath, R_OK) == 0) {
        char *argv[] = {const_cast<char *>(kBrowser),
                        const_cast<char *>(kDocPath), nullptr};
        spawnDetached(kBrowser, argv);
    }
}

void PlasmoidIpcBridge::onWorkerRefreshFinished(
    const PlasmoidSnapshot &snapshot)
{
    m_state = snapshot;
    emit stateChanged();
}

void PlasmoidIpcBridge::onWorkerCommandsFinished(const QString &lastCommand,
                                                 int error)
{
    if (m_busy) {
        m_busy = false;
        emit busyChanged();
    }
    emit commandCompleted(lastCommand, error);
}
