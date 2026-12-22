#include "plasmoid_ipc_bridge.hpp"

#include "error.h"
#include "libc.h"
#include "sni_core.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QStringList>
#include <QTimer>

#include <cassert>

namespace {

struct MockIpc {
    QStringList commands;
    int advanced{1};
    QString vcache{QStringLiteral("CACHE")};
};

int mockRequest(void *ctx, const char *command, char *response,
                size_t responseSize)
{
    auto *mock = static_cast<MockIpc *>(ctx);
    const QString cmd = QString::fromUtf8(command ? command : "");
    mock->commands.push_back(cmd);

    QString reply;
    if (cmd == QLatin1String("LIVE_SNAPSHOT") || cmd == QLatin1String("STATUS")) {
        reply = QStringLiteral(
            "SERVICE=ACTIVE|EBPF=HEALTHY|DET_TRACKED=2|DET_ENGINE=EBPF|"
            "DET_REASON=NONE|SCHED=ACTIVE|VCACHE=%1|BOOST=ENABLED|"
            "CCD=DUAL|CCD0=CACHE|CCD1=FREQ|DRIVER=active|EPP=performance|"
            "DYNEPP=DISABLED|GOV=performance|SMT=ENABLED|PLAT=9950X3D|"
            "CPU_LOAD=22%|CPU_CLOCKS=5200MHz|CPU_TEMP=58C|PPT=120W|TDC=80A|"
            "EDC=110A|MEM=6000MT/s|CPU_THROTTLED=No|CAPS=0xFFFF|AOD_SUP=1")
                    .arg(mock->vcache);
    } else if (cmd == QLatin1String("GET_TOPOLOGY")) {
        reply = QStringLiteral("CACHE=0-7,16-23;FREQ=8-15,24-31;CCD1=8;TOTAL=32");
    } else if (cmd == QLatin1String("AOD_INFO")) {
        reply = QStringLiteral(
            "SUPPORTED=1|PPT=1,1,65,230,5,170,170|TDC=1,1,60,180,5,120,120|"
            "EDC=1,1,90,240,5,180,180|MEM=1,0,4800,6400,200,5600,6000|SMT=1,1");
    } else if (cmd == QLatin1String("POLICY_STATUS")) {
        reply = QStringLiteral(
            "HYST_START_STOP=4|HYST_BEARING=55.00|HYST_UP_THRESH=70|"
            "HYST_DOWN_THRESH=30|HYST_COOLDOWN_S=6|HYST_SAMPLE_MS=300|"
            "LOAD_ESTIMATE=18.5|NET_PRESET=balanced|NET_QDISC=fq_codel|"
            "NET_CONGESTION=bbr|NET_FASTOPEN=3|NET_SLOW_START_IDLE=0|"
            "NET_ECN=1|NET_KEEPALIVE_TIME=60|NET_KEEPALIVE_INTVL=10|"
            "NET_KEEPALIVE_PROBES=6|PCIE_ASPM=performance|DYNAMIC_EPP=0|"
            "DMA_LATENCY_GUARD=0|BOOT_ENABLED=1|BOOT_KNOWN=1|LAT_TIMER=0|"
            "LAT_NS=0|LAT_SAMPLES=0|LAT_LAST=0|ADVANCED_ENABLED=%1|"
            "DEV_ENABLED=0|FORCE_UNSUPPORTED=0|RUNTIME_STATE=auto")
                    .arg(mock->advanced);
    } else if (cmd == QLatin1String("FLOOR_FREQ_STATUS")) {
        reply = QStringLiteral("EMPTY");
    } else if (cmd == QLatin1String("DESKTOP_STATUS")) {
        reply = QStringLiteral(
            "PINNED=0|PLASMOID=1|SNI=1|SNI_STYLE=0|SNI_THEME_MODE=0|"
            "SNI_BADGE=1|SNI_TOOLTIP=1");
    } else if (cmd == QLatin1String("IRQ_STATUS")) {
        reply = QStringLiteral("EN=1|STEER=CCD1");
    } else if (cmd == QLatin1String("PROFILE list")) {
        reply = QStringLiteral("gaming\nworkstation\n");
    } else if (cmd == QLatin1String("GET_CONFIG POLLING_INTERVAL")) {
        reply = QStringLiteral("4");
    } else if (cmd == QLatin1String("GET_CONFIG LOAD_THRESHOLD")) {
        reply = QStringLiteral("55");
    } else if (cmd.startsWith(QLatin1String("GET_CONFIG "))) {
        reply = QStringLiteral("1");
    } else {
        reply = QStringLiteral("OK");
    }

    const QByteArray bytes = reply.toUtf8();
    const size_t n = bytes.size() < static_cast<qsizetype>(responseSize)
                         ? static_cast<size_t>(bytes.size())
                         : responseSize - 1;
    memcpy(response, bytes.constData(), n);
    response[n] = '\0';
    return ERR_SUCCESS;
}

void pumpEvents(int ms = 120)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    char tmpRuntime[] = "/tmp/x3d-plasmoid-test-XXXXXX";
    assert(mkdtemp(tmpRuntime) != nullptr);
    assert(setenv("XDG_RUNTIME_DIR", tmpRuntime, 1) == 0);
    assert(sni_plasmoid_is_active() == 0);

    const char *origCfg = getenv("XDG_CONFIG_HOME");
    char savedCfg[512] = {0};
    const bool hadCfg = origCfg != nullptr;
    if (hadCfg)
        snprintf(savedCfg, sizeof(savedCfg), "%s", origCfg);
    char tmpCfg[] = "/tmp/x3d-plasmoid-cfg-XXXXXX";
    assert(mkdtemp(tmpCfg) != nullptr);
    assert(setenv("XDG_CONFIG_HOME", tmpCfg, 1) == 0);

    /* 1. Verify PlasmoidIpcBridge properties, mock IPC, and atomic flock */
    MockIpc mock;
    {
        PlasmoidIpcBridge bridge(mockRequest, &mock, true);
        assert(bridge.lockHeld());

        /* Verify child process sees flock as active (cross-process collision guard) */
        pid_t pid = fork();
        assert(pid >= 0);
        if (pid == 0)
            _exit(sni_plasmoid_is_active() == 1 ? 0 : 1);
        int status = 0;
        assert(waitpid(pid, &status, 0) == pid);
        assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);

        pumpEvents(200);
        assert(bridge.connected());
        assert(bridge.masterEnabled());
        assert(bridge.advancedEnabled());
        assert(bridge.bootEnabled());
        assert(bridge.irqActive());
        assert(bridge.iconName() == QStringLiteral("x3d-toggle-cache-symbolic"));
        assert(bridge.pollingInterval() == 4);
        assert(bridge.loadThreshold() == 55);
        assert(bridge.hystUpThreshold() == 70);
        assert(bridge.profiles().contains(QStringLiteral("gaming")));

        /* Dispatch command through bridge */
        bridge.setMasterEnabled(false);
        pumpEvents(150);
        assert(mock.commands.contains(QStringLiteral("SERVICE_DISABLE")));

        /* Desktop login autostart active/passive toggle (local XDG entry, no IPC) */
        assert(!bridge.autostartEnabled());
        assert(sni_autostart_is_enabled(nullptr) == 0);
        bridge.triggerLifecycle(static_cast<int>(SNI_LIFECYCLE_AUTOSTART), true);
        assert(bridge.autostartEnabled());
        assert(sni_autostart_is_enabled(nullptr) == 1);
        assert(!mock.commands.contains(QStringLiteral("SET_RUNTIME auto")));
        bridge.setAutostartEnabled(false);
        assert(!bridge.autostartEnabled());
        assert(sni_autostart_is_enabled(nullptr) == 0);
    }

    /* Lock must be cleanly released on bridge destruction */
    assert(sni_plasmoid_is_active() == 0);

    /* 2. Verify QML extension plugin loads cleanly via QQmlEngine */
    assert(setenv("X3D_PLASMOID_NO_LOCK", "1", 1) == 0);
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral(X3D_PLASMOID_QML_IMPORT_DIR));
    QQmlComponent comp(&engine);
    comp.setData(
        "import QtQml\n"
        "import org.x3dtoggle.ipc 1.0\n"
        "IpcBridge { expanded: false }\n",
        QUrl::fromLocalFile(
            QStringLiteral(X3D_PLASMOID_QML_IMPORT_DIR "/plasmoid_ipc_test.qml")));
    if (comp.status() != QQmlComponent::Ready) {
        const QByteArray err = comp.errorString().toUtf8();
        fprintf(stderr, "QML component status=%d error: %s\n",
                static_cast<int>(comp.status()), err.constData());
    }
    assert(comp.status() == QQmlComponent::Ready);
    QObject *obj = comp.create();
    assert(obj != nullptr);
    assert(obj->property("iconName").toString().endsWith(
        QStringLiteral("-symbolic")));
    delete obj;

    char lockDir[384];
    snprintf(lockDir, sizeof(lockDir), "%s/x3d-toggle", tmpRuntime);
    (void)rmdir(lockDir);
    (void)rmdir(tmpRuntime);

    char autoDir[384];
    snprintf(autoDir, sizeof(autoDir), "%s/autostart", tmpCfg);
    (void)rmdir(autoDir);
    (void)rmdir(tmpCfg);
    if (hadCfg)
        assert(setenv("XDG_CONFIG_HOME", savedCfg, 1) == 0);
    else
        assert(unsetenv("XDG_CONFIG_HOME") == 0);
    return 0;
}
