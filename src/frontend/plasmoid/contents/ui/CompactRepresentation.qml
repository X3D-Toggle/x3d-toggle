import QtQuick
import QtQuick.Layouts

import org.kde.kirigami as Kirigami

MouseArea {
    id: compactRoot

    required property var bridge
    signal toggleRequested()

    implicitWidth: Kirigami.Units.iconSizes.medium
    implicitHeight: Kirigami.Units.iconSizes.medium

    hoverEnabled: true
    acceptedButtons: Qt.LeftButton

    onClicked: compactRoot.toggleRequested()

    Kirigami.Icon {
        anchors.fill: parent
        source: compactRoot.bridge ? compactRoot.bridge.iconName : "x3d-toggle-symbolic"
        isMask: true
        active: compactRoot.containsMouse
    }
}
