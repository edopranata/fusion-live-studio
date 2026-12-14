import QtQuick
import QtQuick.Controls

// Small check box: 14 px rounded square, accent fill with a check mark when checked;
// optional text label on the right.
CheckBox {
    id: control

    implicitWidth: text.length > 0 ? 18 + spacing + contentItem.implicitWidth : 18
    implicitHeight: 18
    padding: 0
    spacing: 6
    hoverEnabled: true
    font.pixelSize: Theme.fontSmall

    indicator: Rectangle {
        x: control.text.length > 0 ? 2 : (control.width - width) / 2
        anchors.verticalCenter: parent.verticalCenter
        width: 14
        height: 14
        radius: 3
        color: control.checked ? Theme.accent : (control.hovered ? Theme.surfaceHover : Theme.background)
        border.color: control.checked ? Theme.accent : Theme.textDisabled
        border.width: 1

        Text {
            anchors.centerIn: parent
            visible: control.checked
            text: "✓"
            color: "#ffffff"
            font.pixelSize: 10
            font.bold: true
        }
    }
    contentItem: Text {
        leftPadding: control.text.length > 0 ? 18 + control.spacing : 0
        text: control.text
        font: control.font
        color: control.enabled ? Theme.textPrimary : Theme.textDisabled
        verticalAlignment: Text.AlignVCenter
    }
}
