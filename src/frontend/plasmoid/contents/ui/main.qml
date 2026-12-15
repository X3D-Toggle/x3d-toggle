import QtQuick
import QtQuick.Layouts

import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.plasmoid
import org.kde.kirigami as Kirigami

import org.x3dtoggle.ipc 1.0

PlasmoidItem {
    id: root

    IpcBridge {
        id: bridge
        expanded: root.expanded
        pollIntervalMs: Plasmoid.configuration.pollIntervalMs
    }

    switchWidth: Kirigami.Units.gridUnit * 18
    switchHeight: Kirigami.Units.gridUnit * 20

    Plasmoid.icon: bridge.iconName
    Plasmoid.status: {
        if (bridge.statusText === "NeedsAttention") {
            return PlasmaCore.Types.NeedsAttentionStatus;
        }
        if (bridge.connected) {
            return PlasmaCore.Types.ActiveStatus;
        }
        return PlasmaCore.Types.PassiveStatus;
    }

    toolTipMainText: bridge.tooltipTitle
    toolTipSubText: Plasmoid.configuration.showTooltip ? bridge.tooltipDescription : ""

    compactRepresentation: CompactRepresentation {
        bridge: bridge
        onToggleRequested: root.expanded = !root.expanded
    }

    fullRepresentation: FullRepresentation {
        bridge: bridge
        onCloseRequested: {
            if (!root.hideOnWindowDeactivate) {
                return;
            }
            root.expanded = false;
        }
        onPinnedChanged: function(pinned) {
            root.hideOnWindowDeactivate = !pinned;
        }
    }

    Plasmoid.contextualActions: [
        PlasmaCore.Action {
            text: i18n("Launch X3D Toggle UX")
            icon.name: "x3d-toggle-symbolic"
            onTriggered: bridge.launchDashboard()
        },
        PlasmaCore.Action {
            text: i18n("Reload Daemon Config")
            icon.name: "view-refresh"
            onTriggered: bridge.sendCommand("CONFIG_SYNC")
        },
        PlasmaCore.Action {
            text: i18n("Documentation")
            icon.name: "help-contents"
            onTriggered: bridge.openDocs()
        }
    ]
}
