import QtQuick
import QtQuick.Layouts

import org.kde.plasma.components as PlasmaComponents3
import org.kde.plasma.extras as PlasmaExtras
import org.kde.kirigami as Kirigami

PlasmaExtras.Representation {
    id: fullRoot

    required property var bridge
    signal closeRequested()
    signal pinnedChanged(bool pinned)

    property bool isPinned: false
    property bool irqExpanded: false

    Layout.minimumWidth: Kirigami.Units.gridUnit * 20
    Layout.minimumHeight: Kirigami.Units.gridUnit * 24
    Layout.preferredWidth: Kirigami.Units.gridUnit * 24
    Layout.preferredHeight: Kirigami.Units.gridUnit * 32

    readonly property var detectModel: [
        { text: i18n("Strict"), value: "1" },
        { text: i18n("Loose"), value: "2" }
    ]
    readonly property var fallbackModel: [
        { text: i18n("Default"), value: "default" },
        { text: i18n("Cache"), value: "cache" },
        { text: i18n("Frequency"), value: "frequency" },
        { text: i18n("Dual"), value: "dual" }
    ]
    readonly property var stateModel: [
        { text: i18n("Default"), value: "default" },
        { text: i18n("Auto"), value: "auto" },
        { text: i18n("Manual"), value: "manual" }
    ]
    readonly property var driverModel: ["active", "passive", "guided"]
    readonly property var governorModel: ["performance", "powersave", "schedutil", "ondemand", "conservative", "userspace"]
    readonly property var eppModel: ["performance", "balance_performance", "balance_power", "power"]
    readonly property var policyModel: [
        { text: i18n("Gaming"), value: "gaming" },
        { text: i18n("Unrestricted"), value: "unrestricted" },
        { text: i18n("Frequency"), value: "frequency" },
        { text: i18n("Workstation"), value: "workstation" }
    ]
    readonly property var affinityModel: [
        { text: i18n("Automatic"), value: "0" },
        { text: i18n("By Die"), value: "1" },
        { text: i18n("Manual"), value: "2" }
    ]

    function indexForValue(model, val) {
        for (let i = 0; i < model.length; ++i) {
            const entry = model[i];
            const candidate = (typeof entry === "string") ? entry : entry.value;
            if (candidate === val) {
                return i;
            }
        }
        return 0;
    }

    header: PlasmaExtras.PlasmoidHeading {
        ColumnLayout {
            anchors.fill: parent
            spacing: Kirigami.Units.smallSpacing

            RowLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                PlasmaExtras.Heading {
                    Layout.fillWidth: true
                    level: 3
                    text: i18n("X3D Toggle")
                    elide: Text.ElideRight
                }

                PlasmaComponents3.ToolButton {
                    icon.name: "view-refresh"
                    display: PlasmaComponents3.AbstractButton.IconOnly
                    PlasmaComponents3.ToolTip.text: i18n("Reload Daemon Config")
                    PlasmaComponents3.ToolTip.visible: hovered
                    onClicked: fullRoot.bridge.sendCommand("CONFIG_SYNC")
                }

                PlasmaComponents3.ToolButton {
                    icon.name: "configure"
                    display: PlasmaComponents3.AbstractButton.IconOnly
                    PlasmaComponents3.ToolTip.text: i18n("Launch X3D Toggle UX")
                    PlasmaComponents3.ToolTip.visible: hovered
                    onClicked: {
                        fullRoot.bridge.launchDashboard();
                        fullRoot.closeRequested();
                    }
                }

                PlasmaComponents3.ToolButton {
                    icon.name: "window-pin"
                    checkable: true
                    checked: fullRoot.isPinned
                    display: PlasmaComponents3.AbstractButton.IconOnly
                    PlasmaComponents3.ToolTip.text: i18n("Keep Open")
                    PlasmaComponents3.ToolTip.visible: hovered
                    onToggled: {
                        fullRoot.isPinned = checked;
                        fullRoot.pinnedChanged(checked);
                    }
                }
            }

            PlasmaComponents3.TabBar {
                id: tabBar
                Layout.fillWidth: true
                visible: fullRoot.bridge.advancedEnabled

                PlasmaComponents3.TabButton {
                    text: i18n("Settings")
                }
                PlasmaComponents3.TabButton {
                    text: i18n("Advanced Controls")
                }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Kirigami.Units.smallSpacing

        /* Master Orchestration & Live Status Header */
        ColumnLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.largeSpacing
            Layout.rightMargin: Kirigami.Units.largeSpacing
            Layout.topMargin: Kirigami.Units.smallSpacing
            spacing: Kirigami.Units.smallSpacing

            RowLayout {
                Layout.fillWidth: true

                PlasmaComponents3.Label {
                    Layout.fillWidth: true
                    text: i18n("X3D Orchestration")
                    font.bold: true
                }

                PlasmaComponents3.Switch {
                    checked: fullRoot.bridge.masterEnabled
                    enabled: fullRoot.bridge.connected && !fullRoot.bridge.busy
                    onToggled: fullRoot.bridge.setMasterEnabled(checked)
                }
            }

            PlasmaComponents3.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                opacity: 0.72
                font.pointSize: Kirigami.Theme.smallFont.pointSize
                text: i18n("Service: %1  •  Mode: %2  •  IRQ: %3",
                           fullRoot.bridge.serviceChip,
                           fullRoot.bridge.modeText,
                           fullRoot.bridge.irqChip)
            }
        }

        Kirigami.Separator {
            Layout.fillWidth: true
        }

        /* Scrollable Tab Content */
        PlasmaComponents3.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth

            StackLayout {
                width: parent.width
                currentIndex: (fullRoot.bridge.advancedEnabled && tabBar.currentIndex === 1) ? 1 : 0

                /* Tab 0: Settings */
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.margins: Kirigami.Units.largeSpacing
                        spacing: Kirigami.Units.smallSpacing

                        PlasmaExtras.Heading {
                            level: 5
                            text: i18n("Service Behavior")
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            PlasmaComponents3.Label { text: i18n("Polling Interval"); Layout.fillWidth: true }
                            PlasmaComponents3.Label { text: Math.round(pollSlider.value) + " s" }
                        }
                        PlasmaComponents3.Slider {
                            id: pollSlider
                            Layout.fillWidth: true
                            from: 1
                            to: 10
                            stepSize: 1
                            value: fullRoot.bridge.pollingInterval
                            onMoved: fullRoot.bridge.setSlider(0, Math.round(value))
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            PlasmaComponents3.Label { text: i18n("Load Threshold"); Layout.fillWidth: true }
                            PlasmaComponents3.Label { text: Math.round(loadSlider.value) + " %" }
                        }
                        PlasmaComponents3.Slider {
                            id: loadSlider
                            Layout.fillWidth: true
                            from: 10
                            to: 90
                            stepSize: 1
                            value: fullRoot.bridge.loadThreshold
                            onMoved: fullRoot.bridge.setSlider(1, Math.round(value))
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            PlasmaComponents3.Label { text: i18n("Detection Level"); Layout.fillWidth: true }
                            PlasmaComponents3.ComboBox {
                                model: fullRoot.detectModel
                                textRole: "text"
                                currentIndex: fullRoot.indexForValue(fullRoot.detectModel, fullRoot.bridge.detectionLevel)
                                onActivated: function(idx) {
                                    fullRoot.bridge.setConfig("DETECTION_LEVEL", fullRoot.detectModel[idx].value);
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            PlasmaComponents3.Label { text: i18n("Fallback Profile"); Layout.fillWidth: true }
                            PlasmaComponents3.ComboBox {
                                model: fullRoot.fallbackModel
                                textRole: "text"
                                currentIndex: fullRoot.indexForValue(fullRoot.fallbackModel, fullRoot.bridge.fallbackProfile)
                                onActivated: function(idx) {
                                    fullRoot.bridge.setConfig("FALLBACK_PROFILE", fullRoot.fallbackModel[idx].value);
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            PlasmaComponents3.Label { text: i18n("Runtime State"); Layout.fillWidth: true }
                            PlasmaComponents3.ComboBox {
                                model: fullRoot.stateModel
                                textRole: "text"
                                currentIndex: fullRoot.indexForValue(fullRoot.stateModel, fullRoot.bridge.runtimeState)
                                onActivated: function(idx) {
                                    fullRoot.bridge.setConfig("RUNTIME_STATE", fullRoot.stateModel[idx].value);
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Kirigami.Units.smallSpacing
                            PlasmaComponents3.Button {
                                Layout.fillWidth: true
                                text: i18n("Watch Mode")
                                checkable: true
                                checked: fullRoot.bridge.watchModeEnabled
                                onToggled: fullRoot.bridge.setConfig("IRQ_WATCH", checked ? "1" : "0")
                            }
                            PlasmaComponents3.Button {
                                Layout.fillWidth: true
                                text: i18n("eBPF Detection")
                                checkable: true
                                checked: fullRoot.bridge.ebpfEnabled
                                onToggled: fullRoot.bridge.setConfig("EBPF_ENABLE", checked ? "1" : "0")
                            }
                        }

                        Kirigami.Separator { Layout.fillWidth: true }

                        PlasmaExtras.Heading {
                            level: 5
                            text: i18n("Hardware & CPU")
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            PlasmaComponents3.Label { text: i18n("Driver Mode"); Layout.fillWidth: true }
                            PlasmaComponents3.ComboBox {
                                model: fullRoot.driverModel
                                currentIndex: fullRoot.indexForValue(fullRoot.driverModel, fullRoot.bridge.driverMode)
                                onActivated: function(idx) {
                                    fullRoot.bridge.setHardware("SET_PSTATE", fullRoot.driverModel[idx]);
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            PlasmaComponents3.Label { text: i18n("Scaling Governor"); Layout.fillWidth: true }
                            PlasmaComponents3.ComboBox {
                                model: fullRoot.governorModel
                                currentIndex: fullRoot.indexForValue(fullRoot.governorModel, fullRoot.bridge.governor)
                                onActivated: function(idx) {
                                    fullRoot.bridge.setHardware("SET_GOVERNOR", fullRoot.governorModel[idx]);
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            PlasmaComponents3.Label { text: i18n("EPP Profile"); Layout.fillWidth: true }
                            PlasmaComponents3.ComboBox {
                                model: fullRoot.eppModel
                                enabled: !fullRoot.bridge.dynamicEppEnabled
                                currentIndex: fullRoot.indexForValue(fullRoot.eppModel, fullRoot.bridge.eppProfile)
                                onActivated: function(idx) {
                                    fullRoot.bridge.setHardware("SET_EPP", fullRoot.eppModel[idx]);
                                }
                            }
                        }

                        PlasmaComponents3.Button {
                            Layout.fillWidth: true
                            text: i18n("PBO / Precision Boost")
                            checkable: true
                            checked: fullRoot.bridge.pboEnabled
                            onToggled: fullRoot.bridge.setHardware("SET_BOOST", checked ? "on" : "off")
                        }

                        Kirigami.Separator { Layout.fillWidth: true }

                        PlasmaExtras.Heading {
                            level: 5
                            text: i18n("Policy Controls")
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            PlasmaComponents3.Label { text: i18n("Default Run Policy"); Layout.fillWidth: true }
                            PlasmaComponents3.ComboBox {
                                model: fullRoot.policyModel
                                textRole: "text"
                                currentIndex: fullRoot.indexForValue(fullRoot.policyModel, fullRoot.bridge.runPolicy)
                                onActivated: function(idx) {
                                    fullRoot.bridge.setConfig("PROCESS_DEFAULT_POLICY", fullRoot.policyModel[idx].value);
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            visible: fullRoot.bridge.profiles.length > 0
                            PlasmaComponents3.Label { text: i18n("Process Profile"); Layout.fillWidth: true }
                            PlasmaComponents3.ComboBox {
                                model: [i18n("(Select Profile)")].concat(fullRoot.bridge.profiles)
                                onActivated: function(idx) {
                                    if (idx > 0) {
                                        fullRoot.bridge.sendCommand("PROFILE load " + fullRoot.bridge.profiles[idx - 1]);
                                    }
                                }
                            }
                        }
                    }
                }

                /* Tab 1: Advanced Controls */
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.margins: Kirigami.Units.largeSpacing
                        spacing: Kirigami.Units.smallSpacing

                        PlasmaComponents3.Button {
                            Layout.fillWidth: true
                            text: fullRoot.bridge.irqActive
                                  ? i18n("IRQ Subsystem  •  Active")
                                  : i18n("IRQ Subsystem  •  Disabled")
                            icon.name: fullRoot.irqExpanded ? "arrow-down" : "arrow-right"
                            onClicked: fullRoot.irqExpanded = !fullRoot.irqExpanded
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            visible: fullRoot.irqExpanded
                            spacing: Kirigami.Units.smallSpacing

                            RowLayout {
                                Layout.fillWidth: true
                                PlasmaComponents3.Label { text: i18n("Affinity Level"); Layout.fillWidth: true }
                                PlasmaComponents3.ComboBox {
                                    model: fullRoot.affinityModel
                                    textRole: "text"
                                    currentIndex: fullRoot.indexForValue(fullRoot.affinityModel, fullRoot.bridge.affinityLevel)
                                    onActivated: function(idx) {
                                        fullRoot.bridge.setConfig("AFFINITY_LEVEL", fullRoot.affinityModel[idx].value);
                                    }
                                }
                            }

                            GridLayout {
                                Layout.fillWidth: true
                                columns: 2
                                columnSpacing: Kirigami.Units.smallSpacing
                                rowSpacing: Kirigami.Units.smallSpacing

                                PlasmaComponents3.Button {
                                    Layout.fillWidth: true
                                    text: i18n("IRQ Subsystem")
                                    checkable: true
                                    checked: fullRoot.bridge.irqActive
                                    onToggled: fullRoot.bridge.setConfig("IRQ_ENABLE", checked ? "1" : "0")
                                }
                                PlasmaComponents3.Button {
                                    Layout.fillWidth: true
                                    text: i18n("NVMe Storage")
                                    checkable: true
                                    checked: fullRoot.bridge.irqNvme
                                    onToggled: fullRoot.bridge.setConfig("IRQ_NVME", checked ? "1" : "0")
                                }
                                PlasmaComponents3.Button {
                                    Layout.fillWidth: true
                                    text: i18n("Network Interfaces")
                                    checkable: true
                                    checked: fullRoot.bridge.irqNic
                                    onToggled: fullRoot.bridge.setConfig("IRQ_NIC", checked ? "1" : "0")
                                }
                                PlasmaComponents3.Button {
                                    Layout.fillWidth: true
                                    text: i18n("GPU Interrupts")
                                    checkable: true
                                    checked: fullRoot.bridge.irqGpu
                                    onToggled: fullRoot.bridge.setConfig("IRQ_GPU", checked ? "1" : "0")
                                }
                                PlasmaComponents3.Button {
                                    Layout.fillWidth: true
                                    text: i18n("USB Controllers")
                                    checkable: true
                                    checked: fullRoot.bridge.irqUsb
                                    onToggled: fullRoot.bridge.setConfig("IRQ_USB", checked ? "1" : "0")
                                }
                                PlasmaComponents3.Button {
                                    Layout.fillWidth: true
                                    text: i18n("Audio Devices")
                                    checkable: true
                                    checked: fullRoot.bridge.irqAudio
                                    onToggled: fullRoot.bridge.setConfig("IRQ_AUDIO", checked ? "1" : "0")
                                }
                            }
                        }

                        Kirigami.Separator { Layout.fillWidth: true }

                        PlasmaExtras.Heading {
                            level: 5
                            text: i18n("Hysteresis Logic Controls")
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            PlasmaComponents3.Label { text: i18n("Up Threshold"); Layout.fillWidth: true }
                            PlasmaComponents3.Label { text: Math.round(hystUpSlider.value) + " %" }
                        }
                        PlasmaComponents3.Slider {
                            id: hystUpSlider
                            Layout.fillWidth: true
                            from: 0
                            to: 100
                            stepSize: 1
                            value: fullRoot.bridge.hystUpThreshold
                            onMoved: fullRoot.bridge.setSlider(4, Math.round(value))
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            PlasmaComponents3.Label { text: i18n("Down Threshold"); Layout.fillWidth: true }
                            PlasmaComponents3.Label { text: Math.round(hystDownSlider.value) + " %" }
                        }
                        PlasmaComponents3.Slider {
                            id: hystDownSlider
                            Layout.fillWidth: true
                            from: 0
                            to: 100
                            stepSize: 1
                            value: fullRoot.bridge.hystDownThreshold
                            onMoved: fullRoot.bridge.setSlider(5, Math.round(value))
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            PlasmaComponents3.Label { text: i18n("Cooldown"); Layout.fillWidth: true }
                            PlasmaComponents3.Label { text: Math.round(hystCoolSlider.value) + " s" }
                        }
                        PlasmaComponents3.Slider {
                            id: hystCoolSlider
                            Layout.fillWidth: true
                            from: 0
                            to: 300
                            stepSize: 1
                            value: fullRoot.bridge.hystCooldownS
                            onMoved: fullRoot.bridge.setSlider(6, Math.round(value))
                        }

                        Kirigami.Separator { Layout.fillWidth: true }

                        PlasmaComponents3.Button {
                            Layout.fillWidth: true
                            text: i18n("Emergency Override…")
                            icon.name: "dialog-warning"
                            onClicked: emergencyDialog.open()
                        }
                    }
                }
            }
        }
    }

    footer: PlasmaExtras.PlasmoidHeading {
        position: PlasmaComponents3.ToolBar.Footer

        RowLayout {
            anchors.fill: parent
            spacing: Kirigami.Units.smallSpacing

            PlasmaComponents3.Button {
                Layout.fillWidth: true
                text: i18n("Wake")
                onClicked: fullRoot.bridge.triggerLifecycle(0, true)
            }
            PlasmaComponents3.Button {
                Layout.fillWidth: true
                text: i18n("Sleep")
                onClicked: fullRoot.bridge.triggerLifecycle(1, true)
            }
            PlasmaComponents3.Button {
                Layout.fillWidth: true
                text: i18n("Autostart")
                checkable: true
                checked: fullRoot.bridge.autostartEnabled
                PlasmaComponents3.ToolTip.text: i18n("Enable / Disable Desktop Login Autostart for System Tray")
                PlasmaComponents3.ToolTip.visible: hovered
                onToggled: fullRoot.bridge.triggerLifecycle(2, checked)
            }
            PlasmaComponents3.Button {
                Layout.fillWidth: true
                text: i18n("Boot Unit")
                checkable: true
                checked: fullRoot.bridge.bootEnabled
                onToggled: fullRoot.bridge.triggerLifecycle(3, checked)
            }
        }
    }

    Kirigami.PromptDialog {
        id: emergencyDialog
        title: i18n("Confirm Emergency Override")
        subtitle: i18n("Emergency Override resets all hardware and runtime states to stock defaults, returns CCD and CPPC control to native kernel drivers, and erases saved profiles.")
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        onAccepted: fullRoot.bridge.triggerEmergencyOverride()
    }
}
