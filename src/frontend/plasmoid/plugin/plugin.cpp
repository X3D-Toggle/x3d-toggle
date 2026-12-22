#include "plasmoid_ipc_bridge.hpp"

#include <QQmlExtensionPlugin>
#include <qqml.h>

class PlasmoidIpcPlugin final : public QQmlExtensionPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QQmlExtensionInterface_iid)

public:
    void registerTypes(const char *uri) override
    {
        qmlRegisterType<PlasmoidIpcBridge>(uri, 1, 0, "IpcBridge");
    }
};

#include "plugin.moc"
