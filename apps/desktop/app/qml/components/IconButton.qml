import QtQuick
import QtQuick.Controls

// Small transparent glyph button (tile and transport controls): hover background only.
Button {
    id: control

    property color glyphColor: Theme.textPrimary

    implicitWidth: 22
    implicitHeight: 20
    padding: 0
    font.pixelSize: Theme.fontSmall
    hoverEnabled: true

    contentItem: Text {
        text: control.text
        font: control.font
        color: control.enabled ? control.glyphColor : Theme.textDisabled
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        radius: Theme.radius
        color: control.down ? Theme.surfaceHover : (control.hovered ? Qt.rgba(1, 1, 1, 0.12) : "transparent")
    }
}
