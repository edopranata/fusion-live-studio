import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Clock of the header and the countdown to the start of the show. A click opens the
// countdown settings: a time of day or a number of minutes.
Item {
    id: root

    required property ClockModel clock

    implicitWidth: row.implicitWidth
    implicitHeight: row.implicitHeight

    RowLayout {
        id: row
        anchors.verticalCenter: parent.verticalCenter
        spacing: Theme.spacing

        // Countdown: grey, amber in the last minute, red after the start (counts up).
        Rectangle {
            visible: root.clock.countdownActive
            Layout.preferredHeight: 26
            Layout.preferredWidth: countdownText.implicitWidth + 16
            radius: Theme.radius
            readonly property color phaseColor: root.clock.countdownPhase === "over" ? Theme.programTally
                                              : root.clock.countdownPhase === "soon" ? Theme.warning
                                              : Theme.textPrimary
            color: root.clock.countdownPhase === "over" ? Qt.rgba(0.9, 0.22, 0.23, 0.18) : Theme.surfaceRaised
            border.color: root.clock.countdownPhase === "running" ? Theme.border : phaseColor
            Text {
                id: countdownText
                anchors.centerIn: parent
                text: root.clock.countdownText
                color: parent.phaseColor
                font.pixelSize: Theme.fontLarge
                font.family: Theme.monoFont
                font.bold: root.clock.countdownPhase !== "running"
            }
        }

        Text {
            text: root.clock.time
            color: Theme.textPrimary
            font.pixelSize: Theme.fontLarge
            font.family: Theme.monoFont
        }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: settings.open()
        ToolTip.visible: containsMouse && !settings.opened
        ToolTip.delay: 600
        ToolTip.text: root.clock.countdownActive
                      ? qsTr("Countdown to %1 — click to change").arg(root.clock.countdownTargetText)
                      : qsTr("Click for a countdown to the start of the show")
    }

    Popup {
        id: settings
        x: root.width - width
        y: root.height + 6
        width: 280
        padding: 12
        focus: true
        onAboutToShow: {
            timeField.text = root.clock.countdownActive ? root.clock.countdownTargetText : ""
            timeField.forceActiveFocus()
            timeField.selectAll()
            invalidText.visible = false
        }
        background: Rectangle {
            color: Theme.surface
            border.color: Theme.border
            radius: Theme.radius
        }

        function startAt() {
            if (root.clock.startCountdownAt(timeField.text))
                settings.close()
            else
                invalidText.visible = true
        }

        contentItem: ColumnLayout {
            spacing: Theme.spacing

            SectionLabel { text: qsTr("COUNTDOWN TO THE START") }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacing
                FlatTextField {
                    id: timeField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Time, e.g. 19:30")
                    inputMethodHints: Qt.ImhPreferNumbers
                    onAccepted: settings.startAt()
                    onTextEdited: invalidText.visible = false
                }
                FlatButton {
                    implicitHeight: 28
                    text: qsTr("Start")
                    accent: true
                    onClicked: settings.startAt()
                }
            }
            Text {
                id: invalidText
                visible: false
                text: qsTr("Type a time of day, such as 19:30.")
                color: Theme.warning
                font.pixelSize: Theme.fontSmall
            }
            Text {
                text: qsTr("Or in minutes from now:")
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Repeater {
                    model: [5, 10, 15, 30, 60]
                    delegate: FlatButton {
                        required property int modelData
                        Layout.fillWidth: true
                        text: modelData
                        onClicked: {
                            root.clock.startCountdownMinutes(modelData)
                            settings.close()
                        }
                    }
                }
            }
            FlatButton {
                Layout.fillWidth: true
                visible: root.clock.countdownActive
                text: qsTr("Clear Countdown")
                onClicked: {
                    root.clock.clearCountdown()
                    settings.close()
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("After the start the countdown turns red and counts up, until you clear it.")
                color: Theme.textDisabled
                font.pixelSize: Theme.fontSmall
            }
        }
    }
}
