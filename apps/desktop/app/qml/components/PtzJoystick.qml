import QtQuick
import QtQuick.Controls

// Pan / tilt joystick: drag the knob; pan and tilt grow with its distance from the centre
// (a small dead zone in the middle). Released, it springs back and stopped() is emitted.
// A double click on the knob (the centre) asks for the home position.
Rectangle {
    id: root

    // Pointer distance from the centre for full speed (at least the pad's radius).
    property real reach: width / 2
    readonly property bool dragging: area.pressed
    property bool showHomeMark: width >= 80

    // Directions in −1..1; tilt positive is up. Sent on changes big enough to matter.
    signal moved(real pan, real tilt)
    signal stopped()
    signal homeRequested()

    property real knobX: 0 // −1..1
    property real knobY: 0 // −1..1, down positive
    property real sentPan: 0
    property real sentTilt: 0

    implicitWidth: 28
    implicitHeight: implicitWidth
    radius: width / 2
    color: Theme.surface
    border.color: area.pressed ? Theme.accent : Theme.border
    opacity: enabled ? 1 : 0.4

    readonly property real knobSize: Math.max(12, Math.round(width * 0.32))

    function update(mouseX, mouseY) {
        let x = (mouseX - width / 2) / reach
        let y = (mouseY - height / 2) / reach
        const length = Math.sqrt(x * x + y * y)
        if (length > 1) {
            x /= length
            y /= length
        }
        knobX = x
        knobY = y
        const pan = Math.abs(x) < 0.12 ? 0 : x
        const tilt = Math.abs(y) < 0.12 ? 0 : -y
        const wasMoving = sentPan !== 0 || sentTilt !== 0
        const moving = pan !== 0 || tilt !== 0
        if (moving === wasMoving && Math.abs(pan - sentPan) < 0.08 && Math.abs(tilt - sentTilt) < 0.08)
            return
        sentPan = pan
        sentTilt = tilt
        if (moving)
            root.moved(pan, tilt)
        else
            root.stopped()
    }
    function release() {
        const wasMoving = sentPan !== 0 || sentTilt !== 0
        knobX = 0
        knobY = 0
        sentPan = 0
        sentTilt = 0
        if (wasMoving)
            root.stopped()
    }

    // Cross hair.
    Rectangle { anchors.centerIn: parent; width: parent.width - 8; height: 1; color: Theme.border }
    Rectangle { anchors.centerIn: parent; width: 1; height: parent.height - 8; color: Theme.border }

    Rectangle {
        id: knob
        width: root.knobSize
        height: root.knobSize
        radius: width / 2
        color: area.pressed ? Theme.accent : Theme.textSecondary
        x: (root.width - width) / 2 + root.knobX * (root.width - width) / 2
        y: (root.height - height) / 2 + root.knobY * (root.height - height) / 2

        Text {
            anchors.centerIn: parent
            visible: root.showHomeMark
            text: "⌂"
            font.pixelSize: Math.round(parent.width * 0.5)
            color: Theme.surface
        }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        preventStealing: true
        hoverEnabled: true
        onPressed: mouse => root.update(mouse.x, mouse.y)
        onPositionChanged: mouse => { if (pressed) root.update(mouse.x, mouse.y) }
        onReleased: root.release()
        onCanceled: root.release()
        onDoubleClicked: mouse => {
            const dx = mouse.x - root.width / 2
            const dy = mouse.y - root.height / 2
            if (Math.sqrt(dx * dx + dy * dy) <= Math.max(root.knobSize, root.width * 0.2))
                root.homeRequested()
        }
    }

    ToolTip.visible: area.containsMouse && !area.pressed
    ToolTip.delay: 600
    ToolTip.text: qsTr("Pan / tilt: drag the knob, the further the faster. Double-click the centre: home position")
}
