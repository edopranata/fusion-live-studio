import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window

// PTZ Controller: a separate, non-modal window to drive the project's PTZ cameras
// (writing-block 4.11). Pan/tilt pad (arrow buttons or a joystick), zoom and focus are press-and-hold; presets come from
// the camera. Keyboard: arrows pan/tilt, + / − zoom, Home goes home, 1–9 recall presets.
Window {
    id: root

    required property PtzViewModel ptz
    // Pan / tilt control: "buttons" (eight arrows and home) or "joystick" (application setting).
    property string padStyle: "buttons"
    signal padStyleChosen(string style)

    property string lastError: ""
    // Camera the last error is about: the message goes once that camera is connected.
    property string lastErrorCamera: ""
    // 0: pan/tilt, zoom, focus, presets; 1: picture settings.
    property int page: 0
    // Token of the preset recalled last (for "Overwrite").
    property string lastPresetToken: ""
    readonly property var camera: ptz.selected
    readonly property bool hasCamera: ptz.selectedId.length > 0

    title: qsTr("PTZ Controller")
    width: 860
    height: 440
    minimumWidth: 640
    minimumHeight: 380
    color: Theme.background
    visible: false

    // The camera dialog is taller than the window's first size: grow the window to fit it
    // (on a low screen the dialog's form scrolls instead).
    function fitDialog() {
        const needed = 620
        if (root.height < needed && root.screen)
            root.height = Math.min(needed, root.screen.desktopAvailableHeight - 40)
    }

    // The picture settings are taller than the controls.
    function fitPicture() {
        const needed = 560
        if (root.height < needed && root.screen)
            root.height = Math.min(needed, root.screen.desktopAvailableHeight - 40)
    }

    function showController() {
        show()
        raise()
        requestActivate()
        keyArea.forceActiveFocus()
    }

    // Never leave a camera moving when the window goes away.
    onVisibleChanged: if (!visible) ptz.stop()
    onActiveChanged: if (!active) keyArea.releaseAll()

    Connections {
        target: root.ptz
        function onErrorOccurred(message, cameraId) {
            root.lastError = message
            root.lastErrorCamera = cameraId
        }
        function onSelectionChanged() { root.lastPresetToken = "" }
        function onCamerasChanged() {
            if (root.lastErrorCamera.length === 0)
                return
            for (const camera of root.ptz.cameras) {
                if (camera.id === root.lastErrorCamera && camera.state === "connected") {
                    root.lastError = ""
                    root.lastErrorCamera = ""
                }
            }
        }
        function onImageSettingsChanged() { autoFocus.checked = root.ptz.autoFocus }
    }

    component SectionTitle: Text {
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSmall
        font.bold: true
        font.letterSpacing: 1
    }

    PtzCameraDialog {
        id: cameraDialog
        ptz: root.ptz
        anchors.centerIn: parent
    }

    FlatDialog {
        id: removeDialog
        title: qsTr("Remove PTZ Camera")
        modal: true
        anchors.centerIn: parent
        // A fixed width: with the text's width the dialog's implicit width loops when the
        // camera's name changes (Qt warns of a binding loop).
        implicitWidth: 420
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: root.ptz.removeCamera(root.ptz.selectedId)
        Text {
            width: removeDialog.availableWidth
            wrapMode: Text.WordWrap
            text: qsTr("Remove '%1' from the project? Its video input stays.").arg(root.camera.name ?? "")
            color: Theme.textPrimary
            font.pixelSize: Theme.fontNormal
        }
    }

    // Keyboard control. Key presses (not auto-repeat) start a move, releases stop it.
    Item {
        id: keyArea
        anchors.fill: parent
        focus: true

        property bool keyLeft: false
        property bool keyRight: false
        property bool keyUp: false
        property bool keyDown: false

        function applyMove() {
            const pan = (keyRight ? 1 : 0) - (keyLeft ? 1 : 0)
            const tilt = (keyUp ? 1 : 0) - (keyDown ? 1 : 0)
            if (pan === 0 && tilt === 0)
                root.ptz.stop()
            else
                root.ptz.move(pan, tilt)
        }
        function releaseAll() {
            if (keyLeft || keyRight || keyUp || keyDown) {
                keyLeft = keyRight = keyUp = keyDown = false
                root.ptz.stop()
            }
        }

        Keys.onPressed: event => {
            if (event.isAutoRepeat) {
                event.accepted = true
                return
            }
            switch (event.key) {
            case Qt.Key_Left: keyLeft = true; applyMove(); break
            case Qt.Key_Right: keyRight = true; applyMove(); break
            case Qt.Key_Up: keyUp = true; applyMove(); break
            case Qt.Key_Down: keyDown = true; applyMove(); break
            case Qt.Key_Plus:
            case Qt.Key_Equal: root.ptz.zoom(1); break
            case Qt.Key_Minus: root.ptz.zoom(-1); break
            case Qt.Key_Home: root.ptz.home(); break
            default:
                if (event.key >= Qt.Key_1 && event.key <= Qt.Key_9) {
                    root.ptz.gotoPresetAt(event.key - Qt.Key_1)
                    break
                }
                return
            }
            event.accepted = true
        }
        Keys.onReleased: event => {
            if (event.isAutoRepeat) {
                event.accepted = true
                return
            }
            switch (event.key) {
            case Qt.Key_Left: keyLeft = false; applyMove(); break
            case Qt.Key_Right: keyRight = false; applyMove(); break
            case Qt.Key_Up: keyUp = false; applyMove(); break
            case Qt.Key_Down: keyDown = false; applyMove(); break
            case Qt.Key_Plus:
            case Qt.Key_Equal:
            case Qt.Key_Minus: root.ptz.stop(); break
            default: return
            }
            event.accepted = true
        }

        TapHandler { onTapped: keyArea.forceActiveFocus() }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 2 * Theme.spacing
        spacing: 2 * Theme.spacing

        // ---------------------------------------------------- Camera selection
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacing

            FlatCombo {
                id: cameraCombo
                Layout.preferredWidth: 220
                enabled: root.ptz.cameras.length > 0
                model: root.ptz.cameras
                textRole: "label" // name and host:port in the list
                popup.width: Math.max(width, 320)
                valueRole: "id"
                currentIndex: indexOfValue(root.ptz.selectedId)
                displayText: root.hasCamera ? root.camera.name : qsTr("No PTZ cameras")
                onActivated: {
                    root.ptz.selectCamera(currentValue)
                    keyArea.forceActiveFocus()
                }
            }
            Rectangle {
                width: 10
                height: 10
                radius: 5
                visible: root.hasCamera
                color: root.camera.state === "connected" ? Theme.previewTally
                     : root.camera.state === "error" ? Theme.programTally
                     : root.camera.state === "connecting" ? Theme.warning : Theme.idle
            }
            Text {
                Layout.fillWidth: true
                Layout.minimumWidth: 160
                // Where the camera is reached (host:port of its ONVIF service) comes first:
                // several cameras may share a name pattern.
                text: !root.hasCamera ? ""
                      : root.camera.endpoint + "  ·  "
                        + (root.camera.state === "connected"
                           ? (root.camera.inputName.length > 0 ? qsTr("Connected · video: %1").arg(root.camera.inputName)
                                                               : qsTr("Connected"))
                           : root.camera.state === "connecting" ? qsTr("Connecting…")
                           : root.camera.state === "error" ? root.camera.error
                           : qsTr("Not connected"))
                color: root.camera.state === "error" ? Theme.programTally : Theme.textSecondary
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideRight
            }
            SmallCheck {
                text: qsTr("Follow Preview")
                checked: root.ptz.followPreview
                onToggled: {
                    root.ptz.followPreview = checked
                    keyArea.forceActiveFocus()
                }
                ToolTip.visible: hovered
                ToolTip.delay: 500
                ToolTip.text: qsTr("Select the camera whose input is on Preview")
            }
            FlatButton {
                text: qsTr("Add…")
                enabled: root.ptz.hasProject
                onClicked: { root.fitDialog(); cameraDialog.openForAdd() }
            }
            FlatButton {
                text: qsTr("Edit…")
                enabled: root.hasCamera
                onClicked: { root.fitDialog(); cameraDialog.openForEdit(root.camera) }
            }
            FlatButton {
                text: qsTr("Reconnect")
                enabled: root.hasCamera
                onClicked: root.ptz.reconnect(root.ptz.selectedId)
            }
            FlatButton {
                text: qsTr("Remove")
                enabled: root.hasCamera
                onClicked: removeDialog.open()
            }
        }

        Text {
            visible: !root.hasCamera
            Layout.fillWidth: true
            Layout.fillHeight: true
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.WordWrap
            text: root.ptz.hasProject
                  ? qsTr("No PTZ camera yet. Click Add… to find ONVIF cameras on the network or enter an address.")
                  : qsTr("Open or create a project to control PTZ cameras.")
            color: Theme.textDisabled
            font.pixelSize: Theme.fontNormal
        }

        RowLayout {
            visible: root.hasCamera
            spacing: 4
            FlatButton {
                text: qsTr("Control")
                checkedStyle: root.page === 0
                onClicked: { root.page = 0; keyArea.forceActiveFocus() }
            }
            FlatButton {
                text: qsTr("Picture")
                checkedStyle: root.page === 1
                onClicked: { root.page = 1; root.fitPicture(); keyArea.forceActiveFocus() }
                ToolTip.visible: hovered
                ToolTip.delay: 500
                ToolTip.text: qsTr("Exposure, white balance and other picture settings of the camera")
            }
        }

        // ---------------------------------------------------- Picture settings
        PtzPicturePanel {
            visible: root.hasCamera && root.page === 1
            Layout.fillWidth: true
            Layout.fillHeight: true
            ptz: root.ptz
            connected: root.camera.state === "connected"
        }

        // ---------------------------------------------------- Controls
        RowLayout {
            visible: root.hasCamera && root.page === 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 3 * Theme.spacing

            // Pan / tilt pad.
            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                spacing: Theme.spacing
                RowLayout {
                    spacing: 6
                    SectionTitle { text: qsTr("PAN / TILT"); Layout.fillWidth: true }
                    FlatButton {
                        text: qsTr("Buttons")
                        implicitHeight: 20
                        checkedStyle: root.padStyle !== "joystick"
                        onClicked: { root.padStyleChosen("buttons"); keyArea.forceActiveFocus() }
                    }
                    FlatButton {
                        text: qsTr("Joystick")
                        implicitHeight: 20
                        checkedStyle: root.padStyle === "joystick"
                        onClicked: { root.padStyleChosen("joystick"); keyArea.forceActiveFocus() }
                    }
                }
                // Same size as the buttons, so the window keeps its layout.
                PtzJoystick {
                    visible: root.padStyle === "joystick"
                    Layout.preferredWidth: 152
                    Layout.preferredHeight: 152
                    Layout.leftMargin: 6 // centred under the 164 px of the buttons
                    Layout.rightMargin: 6
                    reach: 76
                    enabled: root.ptz.canPanTilt
                    onMoved: (pan, tilt) => root.ptz.move(pan, tilt)
                    onStopped: root.ptz.stop()
                    onHomeRequested: { root.ptz.home(); keyArea.forceActiveFocus() }
                    onDraggingChanged: if (!dragging) keyArea.forceActiveFocus()
                }
                GridLayout {
                    visible: root.padStyle !== "joystick"
                    columns: 3
                    rowSpacing: 4
                    columnSpacing: 4
                    enabled: root.ptz.canPanTilt

                    Repeater {
                        model: [
                            { glyph: "arrow-up-left", pan: -1, tilt: 1 }, { glyph: "arrow-up", pan: 0, tilt: 1 },
                            { glyph: "arrow-up-right", pan: 1, tilt: 1 },
                            { glyph: "arrow-left", pan: -1, tilt: 0 }, { glyph: "", pan: 0, tilt: 0 },
                            { glyph: "arrow-right", pan: 1, tilt: 0 },
                            { glyph: "arrow-down-left", pan: -1, tilt: -1 }, { glyph: "arrow-down", pan: 0, tilt: -1 },
                            { glyph: "arrow-down-right", pan: 1, tilt: -1 }
                        ]
                        delegate: HoldButton {
                            required property var modelData
                            implicitWidth: 52
                            implicitHeight: 48
                            iconName: modelData.glyph.length > 0 ? modelData.glyph : "house"
                            iconSize: 20
                            onHoldStarted: if (modelData.glyph.length > 0) root.ptz.move(modelData.pan, modelData.tilt)
                            onHoldEnded: if (modelData.glyph.length > 0) root.ptz.stop()
                            onClicked: {
                                if (modelData.glyph.length === 0)
                                    root.ptz.home()
                                keyArea.forceActiveFocus()
                            }
                            ToolTip.visible: modelData.glyph.length === 0 && hovered
                            ToolTip.text: qsTr("Home position")
                        }
                    }
                }
                RowLayout {
                    spacing: 6
                    Text { text: qsTr("Speed"); color: Theme.textSecondary; font.pixelSize: Theme.fontSmall }
                    Stepper {
                        from: root.ptz.minSpeed
                        to: root.ptz.maxSpeed
                        stepSize: 5
                        suffix: " %"
                        value: root.camera.panTiltSpeed ?? 50
                        onEdited: v => root.ptz.setSpeeds(root.ptz.selectedId, v, root.camera.zoomSpeed)
                    }
                }
            }

            // Zoom and focus.
            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                spacing: Theme.spacing
                SectionTitle { text: qsTr("ZOOM") }
                RowLayout {
                    spacing: 4
                    enabled: root.ptz.canZoom
                    HoldButton {
                        implicitWidth: 52
                        iconName: "minus"
                        iconSize: 18
                        onHoldStarted: root.ptz.zoom(-1)
                        onHoldEnded: root.ptz.stop()
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Wide (−)")
                    }
                    HoldButton {
                        implicitWidth: 52
                        iconName: "plus"
                        iconSize: 18
                        onHoldStarted: root.ptz.zoom(1)
                        onHoldEnded: root.ptz.stop()
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Tele (+)")
                    }
                }
                RowLayout {
                    spacing: 6
                    Text { text: qsTr("Speed"); color: Theme.textSecondary; font.pixelSize: Theme.fontSmall }
                    Stepper {
                        from: root.ptz.minSpeed
                        to: root.ptz.maxSpeed
                        stepSize: 5
                        suffix: " %"
                        value: root.camera.zoomSpeed ?? 50
                        onEdited: v => root.ptz.setSpeeds(root.ptz.selectedId, root.camera.panTiltSpeed, v)
                    }
                }

                SectionTitle { text: qsTr("FOCUS"); Layout.topMargin: Theme.spacing }
                RowLayout {
                    spacing: 4
                    enabled: root.ptz.canFocus
                    HoldButton {
                        implicitWidth: 52
                        font.pixelSize: Theme.fontSmall
                        text: qsTr("Near")
                        onHoldStarted: { autoFocus.checked = false; root.ptz.focus(-1) }
                        onHoldEnded: root.ptz.focus(0)
                    }
                    HoldButton {
                        implicitWidth: 52
                        font.pixelSize: Theme.fontSmall
                        text: qsTr("Far")
                        onHoldStarted: { autoFocus.checked = false; root.ptz.focus(1) }
                        onHoldEnded: root.ptz.focus(0)
                    }
                }
                SmallCheck {
                    id: autoFocus
                    enabled: root.ptz.canFocus
                    text: qsTr("Auto focus")
                    checked: root.ptz.autoFocus
                    onToggled: {
                        root.ptz.setAutoFocus(checked)
                        keyArea.forceActiveFocus()
                    }
                }
            }

            // Presets.
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: Theme.spacing
                SectionTitle { text: qsTr("PRESETS") }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: Theme.radius
                    color: Theme.surface
                    border.color: Theme.border

                    GridView {
                        id: presetGrid
                        anchors.fill: parent
                        anchors.margins: 6
                        clip: true
                        cellWidth: Math.floor(width / Math.max(1, Math.floor(width / 110)))
                        cellHeight: 40
                        enabled: root.ptz.canUsePresets
                        model: root.ptz.presets
                        delegate: Item {
                            required property var modelData
                            required property int index
                            width: presetGrid.cellWidth
                            height: presetGrid.cellHeight
                            FlatButton {
                                anchors.fill: parent
                                anchors.margins: 3
                                checkedStyle: root.lastPresetToken === parent.modelData.token
                                // The key number, unless the name is that number already.
                                text: parent.index < 9 && parent.modelData.name !== String(parent.index + 1)
                                      ? (parent.index + 1) + "  " + parent.modelData.name
                                      : parent.modelData.name
                                onClicked: {
                                    root.lastPresetToken = parent.modelData.token
                                    root.ptz.gotoPreset(parent.modelData.token)
                                    keyArea.forceActiveFocus()
                                }
                            }
                        }

                        Text {
                            anchors.centerIn: parent
                            visible: presetGrid.count === 0
                            width: parent.width - 20
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                            text: root.ptz.canUsePresets ? qsTr("No presets stored in the camera yet.")
                                                         : qsTr("Presets are available once the camera is connected.")
                            color: Theme.textDisabled
                            font.pixelSize: Theme.fontSmall
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    enabled: root.ptz.canUsePresets
                    FlatTextField {
                        id: presetName
                        Layout.fillWidth: true
                        font.pixelSize: Theme.fontSmall
                        placeholderText: qsTr("Preset name")
                        maximumLength: 64
                    }
                    FlatButton {
                        text: qsTr("Save as New")
                        onClicked: {
                            root.ptz.savePreset("", presetName.text)
                            presetName.text = ""
                            keyArea.forceActiveFocus()
                        }
                    }
                    FlatButton {
                        text: qsTr("Overwrite")
                        enabled: root.lastPresetToken.length > 0
                        onClicked: {
                            root.ptz.savePreset(root.lastPresetToken, presetName.text)
                            presetName.text = ""
                            keyArea.forceActiveFocus()
                        }
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Store the current position in the preset recalled last")
                    }
                }
            }
        }

        // ---------------------------------------------------- Status
        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: root.lastError.length > 0 ? root.lastError
                      : qsTr("Keys: arrows pan/tilt · + / − zoom · Home · 1–9 presets")
                color: root.lastError.length > 0 ? Theme.warning : Theme.textDisabled
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideRight
            }
            FlatButton {
                visible: root.lastError.length > 0
                text: qsTr("Dismiss")
                onClicked: root.lastError = ""
            }
        }
    }
}
