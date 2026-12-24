import QtQuick
import QtQuick.Controls

// Small transparent icon button (tile and transport controls): hover background only.
// Shows the icon iconName (Lucide), or its text when it has none (e.g. "PTZ").
Button {
    id: control

    property color glyphColor: Theme.textPrimary
    property string iconName
    property real iconSize: 14

    implicitWidth: 22
    implicitHeight: 20
    padding: 0
    font.pixelSize: Theme.fontSmall
    hoverEnabled: true

    contentItem: ButtonContent {
        iconName: control.iconName
        iconSize: control.iconSize
        text: control.text
        font: control.font
        color: control.enabled ? control.glyphColor : Theme.textDisabled
    }
    background: Rectangle {
        radius: Theme.radius
        color: control.down ? Theme.surfaceHover : (control.hovered ? Qt.rgba(1, 1, 1, 0.12) : "transparent")
    }
}
