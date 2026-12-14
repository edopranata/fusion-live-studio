import QtQuick
import QtQuick.Controls

// Compact on/off switch: 28 x 16 track with a sliding knob.
Switch {
    id: control

    implicitWidth: 32
    implicitHeight: 20
    padding: 0
    spacing: 0
    hoverEnabled: true

    indicator: Rectangle {
        anchors.centerIn: parent
        width: 28
        height: 16
        radius: 8
        color: control.checked ? Theme.accent : (control.hovered ? Theme.surfaceHover : Theme.background)
        border.color: control.checked ? Theme.accent : Theme.border

        Rectangle {
            x: control.checked ? parent.width - width - 2 : 2
            anchors.verticalCenter: parent.verticalCenter
            width: 12
            height: 12
            radius: 6
            color: control.enabled ? "#ffffff" : Theme.textDisabled
            Behavior on x { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
        }
    }
    contentItem: Item {}
}
