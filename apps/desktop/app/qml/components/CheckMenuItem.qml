import QtQuick
import QtQuick.Controls

// Menu item of a choice: a check mark (Lucide) before the one that is chosen, room for it
// before the others, so the names line up.
MenuItem {
    id: control

    property bool marked: false

    leftPadding: 28

    Icon {
        x: 9
        anchors.verticalCenter: parent.verticalCenter
        visible: control.marked
        name: "check"
        size: 13
        color: control.enabled ? Theme.textPrimary : Theme.textDisabled
    }
}
