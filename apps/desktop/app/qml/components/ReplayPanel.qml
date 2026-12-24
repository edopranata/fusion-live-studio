import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Instant replay: mark IN/OUT on the rolling program buffer (or take the last seconds at
// once), pick a speed, and send the replay input to Preview or Program.
Panel {
    id: root

    required property ReplayViewModel replay

    title: qsTr("Replay")

    readonly property bool buffering: root.replay.state === "buffering"

    // Scrolls when the panel is too low for all controls; the main buttons come first.
    Flickable {
        id: scroller
        anchors.fill: parent
        anchors.margins: Theme.spacing
        clip: true
        contentWidth: width
        contentHeight: controls.height
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        ColumnLayout {
            id: controls
            width: parent.width
            height: Math.max(implicitHeight, scroller.height)
            spacing: 6

            // Buffer status.
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Rectangle {
                    width: 8
                    height: 8
                    radius: 4
                    color: root.replay.state === "error" ? Theme.warning
                         : root.buffering ? Theme.programTally : Theme.idle
                }
                Text {
                    Layout.fillWidth: true
                    text: root.replay.state === "error" ? qsTr("Buffer stopped")
                        : root.buffering ? qsTr("Buffer %1 / %2 s").arg(root.replay.bufferedText).arg(root.replay.bufferSeconds)
                        : qsTr("Starting buffer…")
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                    elide: Text.ElideRight
                    ToolTip.visible: statusArea.containsMouse && root.replay.error.length > 0
                    ToolTip.text: root.replay.error
                    MouseArea { id: statusArea; anchors.fill: parent; hoverEnabled: true }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                FlatButton {
                    Layout.fillWidth: true
                    text: root.replay.hasMarkIn ? root.replay.markInText : qsTr("IN")
                    checkedStyle: root.replay.hasMarkIn
                    enabled: root.buffering
                    onClicked: root.replay.markIn()
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: qsTr("Mark the start of a replay now")
                }
                FlatButton {
                    Layout.fillWidth: true
                    text: qsTr("OUT")
                    enabled: root.replay.hasMarkIn && !root.replay.cutting
                    onClicked: root.replay.markOut()
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: qsTr("End the replay now and load it")
                }
            }

            FlatButton {
                Layout.fillWidth: true
                Layout.preferredHeight: 32
                accent: true
                text: root.replay.cutting ? qsTr("Preparing…") : qsTr("REPLAY LAST %1 s").arg(root.replay.replaySeconds)
                font.bold: true
                enabled: root.buffering && !root.replay.cutting
                onClicked: root.replay.instantReplay()
            }

            // Speed.
            RowLayout {
                Layout.fillWidth: true
                spacing: 2
                Repeater {
                    model: [1.0, 0.75, 0.5, 0.25]
                    delegate: FlatButton {
                        required property real modelData
                        Layout.fillWidth: true
                        text: Math.round(modelData * 100) + "%"
                        font.pixelSize: Theme.fontSmall
                        checkedStyle: Math.abs(root.replay.speed - modelData) < 0.01
                        onClicked: root.replay.setSpeed(modelData)
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                FlatButton {
                    Layout.fillWidth: true
                    text: qsTr("Preview")
                    enabled: root.replay.currentEvent > 0
                    onClicked: root.replay.preview()
                }
                FlatButton {
                    Layout.fillWidth: true
                    text: qsTr("Take")
                    enabled: root.replay.currentEvent > 0
                    onClicked: root.replay.takeToProgram()
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: qsTr("Take the replay to Program with the transition")
                }
            }

            // Cut replays, newest first.
            ListView {
                id: list
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 40
                clip: true
                spacing: 2
                model: root.replay.events
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                delegate: Rectangle {
                    id: eventRow
                    required property var modelData
                    readonly property bool current: modelData.number === root.replay.currentEvent
                    width: list.width
                    height: 24
                    radius: Theme.radius
                    color: current ? Theme.surfaceHover : rowArea.containsMouse ? Theme.surfaceRaised : "transparent"
                    border.color: current ? Theme.accent : "transparent"
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 6
                        anchors.rightMargin: 6
                        Text {
                            text: qsTr("Replay %1").arg(eventRow.modelData.number)
                            color: Theme.textPrimary
                            font.pixelSize: Theme.fontSmall
                        }
                        Text {
                            Layout.fillWidth: true
                            text: eventRow.modelData.time
                            color: Theme.textSecondary
                            font.pixelSize: Theme.fontSmall
                        }
                        Text {
                            text: eventRow.modelData.duration
                            color: Theme.textSecondary
                            font.pixelSize: Theme.fontSmall
                        }
                    }
                    MouseArea {
                        id: rowArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: root.replay.loadEvent(eventRow.modelData.number)
                    }
                }
                Text {
                    anchors.centerIn: parent
                    visible: list.count === 0
                    text: qsTr("No replays yet")
                    color: Theme.textDisabled
                    font.pixelSize: Theme.fontSmall
                }
            }

            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 6
                rowSpacing: 4
                Text {
                    text: qsTr("Replay length")
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                    Layout.fillWidth: true
                }
                Stepper {
                    from: root.replay.minReplaySeconds
                    to: root.replay.maxReplaySeconds
                    value: root.replay.replaySeconds
                    suffix: " s"
                    onEdited: v => root.replay.setReplaySeconds(v)
                }
                Text {
                    text: qsTr("Buffer")
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                    Layout.fillWidth: true
                }
                Stepper {
                    from: root.replay.minBufferSeconds
                    to: root.replay.maxBufferSeconds
                    stepSize: 10
                    value: root.replay.bufferSeconds
                    suffix: " s"
                    onEdited: v => root.replay.setBufferSeconds(v)
                }
            }

            SmallCheck {
                Layout.fillWidth: true
                text: qsTr("Back to the previous source when a replay ends")
                checked: root.replay.returnAfterReplay
                onToggled: root.replay.setReturnAfterReplay(checked)
            }
        }
    }
}
