import QtQuick
import QtQuick.Controls

// Compact horizontal slider (trim, monitor volume): thin track, accent fill from the
// centre (bipolar) or from the start, small round handle. Double-click resets.
Slider {
    id: control

    property bool bipolar: false
    // Another color where the slider lies on the window background itself.
    property color trackColor: Theme.background
    property real resetValue: bipolar ? (from + to) / 2 : to
    signal resetRequested()

    implicitHeight: 16
    padding: 0
    leftPadding: handle.width / 2
    rightPadding: handle.width / 2

    background: Item {
        x: control.leftPadding
        y: (control.height - height) / 2
        width: control.availableWidth
        height: 3

        Rectangle {
            anchors.fill: parent
            radius: 1.5
            color: control.trackColor
        }
        Rectangle {
            readonly property real centre: control.bipolar ? 0.5 : 0
            x: parent.width * Math.min(centre, control.visualPosition)
            width: parent.width * Math.abs(control.visualPosition - centre)
            height: parent.height
            radius: 1.5
            color: Theme.accent
        }
        Rectangle {
            visible: control.bipolar
            x: parent.width / 2 - 0.5
            y: -2
            width: 1
            height: parent.height + 4
            color: Theme.textSecondary
        }
    }

    handle: Rectangle {
        x: control.leftPadding + control.visualPosition * control.availableWidth - width / 2
        y: (control.height - height) / 2
        width: 10
        height: 10
        radius: 5
        color: control.pressed ? "#ffffff" : (control.hovered ? "#e6e8eb" : "#c3c8d0")
        border.color: control.pressed ? Theme.accent : "#0d0f12"
    }

    TapHandler {
        onDoubleTapped: control.resetRequested()
    }
}
