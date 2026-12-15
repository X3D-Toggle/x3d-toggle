import QtQuick
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM
import org.kde.plasma.components as PlasmaComponents3

KCM.SimpleKCM {
    property alias cfg_pollIntervalMs: pollSpin.value
    property alias cfg_showTooltip: tooltipCheck.checked

    Kirigami.FormLayout {
        PlasmaComponents3.SpinBox {
            id: pollSpin
            Kirigami.FormData.label: i18n("Expanded polling interval (ms):")
            from: 500
            to: 10000
            stepSize: 250
        }

        PlasmaComponents3.CheckBox {
            id: tooltipCheck
            Kirigami.FormData.label: i18n("Tooltip:")
            text: i18n("Show live runtime status in tooltip")
        }
    }
}
