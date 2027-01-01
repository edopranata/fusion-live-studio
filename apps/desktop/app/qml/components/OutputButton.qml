import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Top-bar button of an output (STREAM, REC): a lamp (or an icon), the label and, while
// active, the running time. mode: "off", "busy" (connecting, reconnecting, stopping), "on",
// "error". On, the button is tinted and framed in its colour.
AbstractButton {
    id: control

    property string label
    property string mode: "off"
    property string time
    property color onColor: Theme.programTally
    property string toolTipText
    // Lucide icon shown in place of the lamp.
    property string iconName

    readonly property bool lit: mode === "on"
    readonly property color lampColor: mode === "on" ? onColor
                                     : mode === "busy" ? Theme.warning
                                     : mode === "error" ? Theme.warning
                                     : Theme.idle

    implicitWidth: row.implicitWidth + 2 * Theme.spacing
    implicitHeight: 24
    hoverEnabled: true
    opacity: enabled ? 1.0 : 0.45

    background: Rectangle {
        radius: Theme.radius
        color: control.lit ? Qt.tint(Theme.surfaceRaised, Theme.tint(control.onColor, control.down ? 0.3 : 0.2))
             : control.down ? Theme.background
             : control.hovered ? Theme.surfaceHover : Theme.surfaceRaised
        border.color: control.lit ? control.onColor
                    : control.mode === "error" ? Theme.warning : Theme.border
    }

    contentItem: Item {
        RowLayout {
            id: row
            anchors.centerIn: parent
            spacing: 6

            Icon {
                visible: control.iconName.length > 0
                name: control.iconName
                size: 13
                color: control.mode === "off" ? Theme.textSecondary : control.lampColor
            }
            Rectangle {
                visible: control.iconName.length === 0
                Layout.preferredWidth: 8
                Layout.preferredHeight: 8
                radius: 4
                color: control.lampColor
                // Pulse while connecting or reconnecting.
                SequentialAnimation on opacity {
                    running: control.mode === "busy"
                    loops: Animation.Infinite
                    alwaysRunToEnd: true
                    NumberAnimation { to: 0.25; duration: 450 }
                    NumberAnimation { to: 1.0; duration: 450 }
                }
            }
            Text {
                text: control.label
                color: control.lit ? Qt.lighter(control.onColor, 1.35) : Theme.textSecondary
                font.pixelSize: Theme.fontSmall
                font.bold: true
                font.letterSpacing: 0.5
            }
            Text {
                visible: control.time.length > 0
                text: control.time
                color: Theme.textPrimary
                font.pixelSize: Theme.fontSmall
                font.family: Theme.monoFont
            }
        }
    }

    ToolTip.visible: hovered && toolTipText.length > 0
    ToolTip.delay: 400
    ToolTip.text: toolTipText
}
