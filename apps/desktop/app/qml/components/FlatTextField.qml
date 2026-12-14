import QtQuick
import QtQuick.Controls

// Compact text field: dark inset box, accent border while focused.
TextField {
    id: control

    implicitHeight: 28
    leftPadding: 8
    rightPadding: 8
    topPadding: 0
    bottomPadding: 0
    verticalAlignment: TextInput.AlignVCenter
    font.pixelSize: Theme.fontNormal
    color: Theme.textPrimary
    placeholderTextColor: Theme.textDisabled
    selectionColor: Theme.accent
    selectedTextColor: "#ffffff"
    selectByMouse: true

    background: Rectangle {
        radius: Theme.radius
        color: Theme.background
        border.color: control.activeFocus ? Theme.accent : (control.hovered ? Theme.textDisabled : Theme.border)
    }
}
