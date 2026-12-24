import QtQuick
import QtQuick.Controls

// PTZ controls on a monitor (Preview or Program) whose input is linked to a PTZ camera:
// a small joystick (drag the knob; the further, the faster; double-click it: home), zoom − / + (hold) and the
// camera's presets. Commands go to that camera, whatever the PTZ Controller has selected.
Rectangle {
    id: root

    required property PtzViewModel ptz
    // ptz.cameraForInput(): {id, name, state, canPanTilt, canZoom, canUsePresets, presets}.
    required property var camera
    property string lastPresetToken: ""

    signal controllerRequested()

    implicitHeight: 34 // like PlaybackBar
    radius: Theme.radius
    color: Theme.surfaceRaised

    readonly property string cameraId: camera.id ?? ""
    readonly property bool connected: camera.state === "connected"

    // Never leave a camera moving when the bar goes away or shows another camera.
    property string movingCamera: ""
    function startMove(pan, tilt) {
        if (cameraId.length === 0)
            return
        movingCamera = cameraId
        ptz.moveCamera(cameraId, pan, tilt)
    }
    function startZoom(direction) {
        if (cameraId.length === 0)
            return
        movingCamera = cameraId
        ptz.zoomCamera(cameraId, direction)
    }
    function stopMoving() {
        if (movingCamera.length > 0)
            ptz.stopCamera(movingCamera)
        movingCamera = ""
    }
    onCameraIdChanged: { stopMoving(); lastPresetToken = "" }
    Component.onDestruction: stopMoving()

    component BarButton: HoldButton {
        implicitWidth: Math.max(26, contentItem.implicitWidth + 12)
        implicitHeight: 24
        leftPadding: 4
        rightPadding: 4
        font.pixelSize: Theme.fontSmall
        font.bold: true
        ToolTip.visible: hovered
        ToolTip.delay: 600
    }

    // Scrolls sideways when the monitor is narrower than the controls.
    Flickable {
        anchors.fill: parent
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        contentWidth: row.width
        contentHeight: height
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentWidth > width && !pad.dragging
        clip: true

        Row {
            id: row
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "PTZ"
                font.pixelSize: Theme.fontSmall
                font.bold: true
                color: root.connected ? Theme.textSecondary : Theme.textDisabled
            }

            // Joystick: the reach is larger than the pad, so slow moves are easy.
            PtzJoystick {
                id: pad
                anchors.verticalCenter: parent.verticalCenter
                width: 28
                height: 28
                reach: 40
                enabled: root.camera.canPanTilt ?? false
                onMoved: (pan, tilt) => root.startMove(pan, tilt)
                onStopped: root.stopMoving()
                onHomeRequested: if (root.cameraId.length > 0) root.ptz.homeCamera(root.cameraId)
            }

            BarButton {
                anchors.verticalCenter: parent.verticalCenter
                enabled: root.camera.canZoom ?? false
                iconName: "minus"
                onHoldStarted: root.startZoom(-1)
                onHoldEnded: root.stopMoving()
                ToolTip.text: qsTr("Zoom out (hold)")
            }
            BarButton {
                anchors.verticalCenter: parent.verticalCenter
                enabled: root.camera.canZoom ?? false
                iconName: "plus"
                onHoldStarted: root.startZoom(1)
                onHoldEnded: root.stopMoving()
                ToolTip.text: qsTr("Zoom in (hold)")
            }

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 1
                height: 18
                color: Theme.border
                visible: presets.count > 0
            }

            Repeater {
                id: presets
                model: (root.camera.canUsePresets ?? false) ? root.camera.presets : []
                delegate: FlatButton {
                    required property var modelData
                    required property int index
                    anchors.verticalCenter: parent.verticalCenter
                    implicitWidth: Math.min(90, Math.max(26, contentItem.implicitWidth + 12))
                    leftPadding: 4
                    rightPadding: 4
                    checkedStyle: root.lastPresetToken === modelData.token
                    text: modelData.name
                    onClicked: {
                        root.lastPresetToken = modelData.token
                        root.ptz.gotoPresetOn(root.cameraId, modelData.token)
                    }
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: qsTr("Go to preset %1").arg(modelData.name)
                }
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: !root.connected
                text: root.camera.state === "connecting" ? qsTr("Connecting…")
                      : root.camera.state === "error" ? qsTr("Camera not reachable")
                      : qsTr("Not connected")
                font.pixelSize: Theme.fontSmall
                color: root.camera.state === "error" ? Theme.warning : Theme.textDisabled
            }

            FlatButton {
                anchors.verticalCenter: parent.verticalCenter
                iconName: "ellipsis"
                onClicked: root.controllerRequested()
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Open the PTZ Controller for %1").arg(root.camera.name ?? "")
            }
        }
    }
}
