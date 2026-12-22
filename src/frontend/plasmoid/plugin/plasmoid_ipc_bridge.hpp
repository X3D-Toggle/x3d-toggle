#pragma once

#include "model.h"
#include "sni_core.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QTimer>

struct PlasmoidSnapshot {
    bool connected{false};
    bool stale{false};
    bool masterEnabled{false};
    bool advancedEnabled{false};
    bool developerEnabled{false};
    bool bootEnabled{false};
    bool autostartEnabled{false};
    bool irqActive{false};
    bool dynamicEppEnabled{false};
    bool pboEnabled{false};
    bool watchModeEnabled{false};
    bool ebpfEnabled{false};

    QString serviceText{QStringLiteral("STOPPED")};
    QString modeText{QStringLiteral("Unknown")};
    QString serviceChip{QStringLiteral("Offline")};
    QString hardwareChip{QStringLiteral("Unknown")};
    QString irqChip{QStringLiteral("Disabled")};
    QString iconName{QStringLiteral("x3d-toggle-attention-symbolic")};
    QString statusText{QStringLiteral("Passive")};
    QString tooltipTitle{QStringLiteral("X3D Toggle")};
    QString tooltipDescription{QStringLiteral("Runtime IPC is unavailable")};

    QString driverMode{QStringLiteral("active")};
    QString governor{QStringLiteral("performance")};
    QString eppProfile{QStringLiteral("performance")};
    QString runtimeState{QStringLiteral("default")};
    QString detectionLevel{QStringLiteral("2")};
    QString fallbackProfile{QStringLiteral("default")};
    QString runPolicy{QStringLiteral("gaming")};
    QString affinityLevel{QStringLiteral("0")};

    int pollingInterval{3};
    int loadThreshold{50};
    int hystStartStop{3};
    int hystBearing{50};
    int hystUpThreshold{65};
    int hystDownThreshold{35};
    int hystCooldownS{5};
    int hystSampleMs{250};

    bool irqNvme{false};
    bool irqNic{false};
    bool irqGpu{false};
    bool irqUsb{false};
    bool irqAudio{false};

    QStringList profiles;
};

Q_DECLARE_METATYPE(PlasmoidSnapshot)

class PlasmoidIpcWorker;

class PlasmoidIpcBridge : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool connected READ connected NOTIFY stateChanged)
    Q_PROPERTY(bool stale READ stale NOTIFY stateChanged)
    Q_PROPERTY(bool masterEnabled READ masterEnabled NOTIFY stateChanged)
    Q_PROPERTY(bool advancedEnabled READ advancedEnabled NOTIFY stateChanged)
    Q_PROPERTY(bool developerEnabled READ developerEnabled NOTIFY stateChanged)
    Q_PROPERTY(bool bootEnabled READ bootEnabled NOTIFY stateChanged)
    Q_PROPERTY(bool autostartEnabled READ autostartEnabled NOTIFY stateChanged)
    Q_PROPERTY(bool irqActive READ irqActive NOTIFY stateChanged)
    Q_PROPERTY(bool dynamicEppEnabled READ dynamicEppEnabled NOTIFY stateChanged)
    Q_PROPERTY(bool pboEnabled READ pboEnabled NOTIFY stateChanged)
    Q_PROPERTY(bool watchModeEnabled READ watchModeEnabled NOTIFY stateChanged)
    Q_PROPERTY(bool ebpfEnabled READ ebpfEnabled NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

    Q_PROPERTY(QString serviceText READ serviceText NOTIFY stateChanged)
    Q_PROPERTY(QString modeText READ modeText NOTIFY stateChanged)
    Q_PROPERTY(QString serviceChip READ serviceChip NOTIFY stateChanged)
    Q_PROPERTY(QString hardwareChip READ hardwareChip NOTIFY stateChanged)
    Q_PROPERTY(QString irqChip READ irqChip NOTIFY stateChanged)
    Q_PROPERTY(QString iconName READ iconName NOTIFY stateChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
    Q_PROPERTY(QString tooltipTitle READ tooltipTitle NOTIFY stateChanged)
    Q_PROPERTY(QString tooltipDescription READ tooltipDescription NOTIFY stateChanged)

    Q_PROPERTY(QString driverMode READ driverMode NOTIFY stateChanged)
    Q_PROPERTY(QString governor READ governor NOTIFY stateChanged)
    Q_PROPERTY(QString eppProfile READ eppProfile NOTIFY stateChanged)
    Q_PROPERTY(QString runtimeState READ runtimeState NOTIFY stateChanged)
    Q_PROPERTY(QString detectionLevel READ detectionLevel NOTIFY stateChanged)
    Q_PROPERTY(QString fallbackProfile READ fallbackProfile NOTIFY stateChanged)
    Q_PROPERTY(QString runPolicy READ runPolicy NOTIFY stateChanged)
    Q_PROPERTY(QString affinityLevel READ affinityLevel NOTIFY stateChanged)

    Q_PROPERTY(int pollingInterval READ pollingInterval NOTIFY stateChanged)
    Q_PROPERTY(int loadThreshold READ loadThreshold NOTIFY stateChanged)
    Q_PROPERTY(int hystStartStop READ hystStartStop NOTIFY stateChanged)
    Q_PROPERTY(int hystBearing READ hystBearing NOTIFY stateChanged)
    Q_PROPERTY(int hystUpThreshold READ hystUpThreshold NOTIFY stateChanged)
    Q_PROPERTY(int hystDownThreshold READ hystDownThreshold NOTIFY stateChanged)
    Q_PROPERTY(int hystCooldownS READ hystCooldownS NOTIFY stateChanged)
    Q_PROPERTY(int hystSampleMs READ hystSampleMs NOTIFY stateChanged)

    Q_PROPERTY(bool irqNvme READ irqNvme NOTIFY stateChanged)
    Q_PROPERTY(bool irqNic READ irqNic NOTIFY stateChanged)
    Q_PROPERTY(bool irqGpu READ irqGpu NOTIFY stateChanged)
    Q_PROPERTY(bool irqUsb READ irqUsb NOTIFY stateChanged)
    Q_PROPERTY(bool irqAudio READ irqAudio NOTIFY stateChanged)
    Q_PROPERTY(QStringList profiles READ profiles NOTIFY stateChanged)

    Q_PROPERTY(bool expanded READ expanded WRITE setExpanded NOTIFY expandedChanged)
    Q_PROPERTY(int pollIntervalMs READ pollIntervalMs WRITE setPollIntervalMs NOTIFY pollIntervalMsChanged)
    Q_PROPERTY(bool lockHeld READ lockHeld CONSTANT)

public:
    explicit PlasmoidIpcBridge(QObject *parent = nullptr);
    PlasmoidIpcBridge(modelREQUEST requestHook, void *requestContext,
                      bool acquireLock, QObject *parent = nullptr);
    ~PlasmoidIpcBridge() override;

    bool connected() const noexcept { return m_state.connected; }
    bool stale() const noexcept { return m_state.stale; }
    bool masterEnabled() const noexcept { return m_state.masterEnabled; }
    bool advancedEnabled() const noexcept { return m_state.advancedEnabled; }
    bool developerEnabled() const noexcept { return m_state.developerEnabled; }
    bool bootEnabled() const noexcept { return m_state.bootEnabled; }
    bool autostartEnabled() const noexcept { return m_state.autostartEnabled; }
    bool irqActive() const noexcept { return m_state.irqActive; }
    bool dynamicEppEnabled() const noexcept { return m_state.dynamicEppEnabled; }
    bool pboEnabled() const noexcept { return m_state.pboEnabled; }
    bool watchModeEnabled() const noexcept { return m_state.watchModeEnabled; }
    bool ebpfEnabled() const noexcept { return m_state.ebpfEnabled; }
    bool busy() const noexcept { return m_busy; }

    QString serviceText() const { return m_state.serviceText; }
    QString modeText() const { return m_state.modeText; }
    QString serviceChip() const { return m_state.serviceChip; }
    QString hardwareChip() const { return m_state.hardwareChip; }
    QString irqChip() const { return m_state.irqChip; }
    QString iconName() const { return m_state.iconName; }
    QString statusText() const { return m_state.statusText; }
    QString tooltipTitle() const { return m_state.tooltipTitle; }
    QString tooltipDescription() const { return m_state.tooltipDescription; }

    QString driverMode() const { return m_state.driverMode; }
    QString governor() const { return m_state.governor; }
    QString eppProfile() const { return m_state.eppProfile; }
    QString runtimeState() const { return m_state.runtimeState; }
    QString detectionLevel() const { return m_state.detectionLevel; }
    QString fallbackProfile() const { return m_state.fallbackProfile; }
    QString runPolicy() const { return m_state.runPolicy; }
    QString affinityLevel() const { return m_state.affinityLevel; }

    int pollingInterval() const noexcept { return m_state.pollingInterval; }
    int loadThreshold() const noexcept { return m_state.loadThreshold; }
    int hystStartStop() const noexcept { return m_state.hystStartStop; }
    int hystBearing() const noexcept { return m_state.hystBearing; }
    int hystUpThreshold() const noexcept { return m_state.hystUpThreshold; }
    int hystDownThreshold() const noexcept { return m_state.hystDownThreshold; }
    int hystCooldownS() const noexcept { return m_state.hystCooldownS; }
    int hystSampleMs() const noexcept { return m_state.hystSampleMs; }

    bool irqNvme() const noexcept { return m_state.irqNvme; }
    bool irqNic() const noexcept { return m_state.irqNic; }
    bool irqGpu() const noexcept { return m_state.irqGpu; }
    bool irqUsb() const noexcept { return m_state.irqUsb; }
    bool irqAudio() const noexcept { return m_state.irqAudio; }
    QStringList profiles() const { return m_state.profiles; }

    bool expanded() const noexcept { return m_expanded; }
    void setExpanded(bool expanded);
    int pollIntervalMs() const noexcept { return m_pollIntervalMs; }
    void setPollIntervalMs(int intervalMs);
    bool lockHeld() const noexcept { return m_lockFd >= 0; }

    Q_INVOKABLE void refreshNow();
    Q_INVOKABLE void sendCommand(const QString &command);
    Q_INVOKABLE void setMasterEnabled(bool enabled);
    Q_INVOKABLE void setSlider(int sliderId, int value);
    Q_INVOKABLE void setConfig(const QString &key, const QString &value);
    Q_INVOKABLE void setHardware(const QString &command, const QString &value);
    Q_INVOKABLE void triggerLifecycle(int action, bool enabled);
    Q_INVOKABLE void setAutostartEnabled(bool enabled);
    Q_INVOKABLE void triggerEmergencyOverride();
    Q_INVOKABLE void launchDashboard();
    Q_INVOKABLE void openDocs();

signals:
    void stateChanged();
    void busyChanged();
    void expandedChanged();
    void pollIntervalMsChanged();
    void commandCompleted(const QString &command, int error);

    void runWorkerRefresh(bool full);
    void runWorkerCommands(const QStringList &commands);

private slots:
    void onWorkerRefreshFinished(const PlasmoidSnapshot &snapshot);
    void onWorkerCommandsFinished(const QString &lastCommand, int error);

private:
    void initBridge(modelREQUEST requestHook, void *requestContext,
                    bool acquireLock);
    void updateTimerState();
    void queueCommands(const QStringList &commands);

    QThread m_thread;
    PlasmoidIpcWorker *m_worker{nullptr};
    QTimer *m_pollTimer{nullptr};
    PlasmoidSnapshot m_state;
    int m_lockFd{-1};
    bool m_expanded{false};
    bool m_busy{false};
    int m_pollIntervalMs{1500};
};
