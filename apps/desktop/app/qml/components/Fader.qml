import QtQuick
import QtQuick.Controls

// Vertical mixer fader: thin groove, filled below the cap, flat console-style cap with a
// grip line, and a mark at unity (0 dB). Double-click returns to unity.
Slider {
    id: control

    property real unity: 0
    signal resetRequested()

    orientation: Qt.Vertical
    stepSize: 0.5
    implicitWidth: 26
    padding: 0
    topPadding: handle.height / 2
    bottomPadding: handle.height / 2

    readonly property real unityY: topPadding + (1 - (unity - from) / (to - from)) * availableHeight

    background: Item {
        x: control.leftPadding
        y: 0
        width: control.availableWidth
        height: control.height

        // Groove.
        Rectangle {
            id: groove
            anchors.horizontalCenter: parent.horizontalCenter
            y: control.topPadding
            width: 4
            height: control.availableHeight
            radius: 2
            color: Theme.background
            border.color: Theme.border

            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: parent.height * (1 - control.visualPosition)
                radius: 2
                color: control.value <= control.from ? "transparent" : Theme.accent
                opacity: 0.8
            }
        }

        // Unity mark.
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            y: control.unityY
            width: parent.width
            height: 1
            color: Theme.textSecondary
            opacity: 0.6
        }
    }

    handle: Rectangle {
        x: control.leftPadding + (control.availableWidth - width) / 2
        y: control.topPadding + control.visualPosition * control.availableHeight - height / 2
        width: Math.min(control.availableWidth, 24)
        height: 12
        radius: 2
        border.color: control.pressed ? Theme.accent : "#0d0f12"
        gradient: Gradient {
            GradientStop { position: 0; color: control.hovered || control.pressed ? "#f2f4f7" : "#d9dde3" }
            GradientStop { position: 1; color: control.hovered || control.pressed ? "#b9c0ca" : "#9aa1ac" }
        }

        Rectangle {
            anchors.centerIn: parent
            width: parent.width - 6
            height: 2
            color: "#1a1d22"
        }
    }

    TapHandler {
        onDoubleTapped: control.resetRequested()
    }
}
