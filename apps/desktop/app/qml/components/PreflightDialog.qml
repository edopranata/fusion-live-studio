import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Pre-flight check: what is ready for the show and what is not, with what to do about it.
// Opened by STREAM (when the application setting is on) or from the Settings menu. Before
// streaming, a check with nothing to report starts the stream at once; otherwise the
// operator decides: Go Live Anyway or Cancel.
FlatDialog {
    id: root

    required property PreflightModel preflight

    // Opened by STREAM: the check decides whether the stream starts.
    property bool forStream: false

    // The stream should start now.
    signal goLive()

    function openFor(stream) {
        root.forStream = stream
        open()
    }

    title: qsTr("Pre-flight Check")
    modal: true
    width: 580
    anchors.centerIn: Overlay.overlay
    standardButtons: Dialog.NoButton
    footer: Item {}

    onOpened: root.preflight.run()

    Connections {
        target: root.preflight
        function onFinished() {
            if (root.opened && root.forStream && root.preflight.result === "ok") {
                root.close()
                root.goLive()
            }
        }
    }

    readonly property var levelColor: ({
        "ok": Theme.previewTally,
        "warning": Theme.warning,
        "problem": Theme.programTally
    })

    ColumnLayout {
        width: root.availableWidth
        spacing: Theme.spacing

        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: root.preflight.running ? Theme.textSecondary
                 : root.levelColor[root.preflight.result]
            font.pixelSize: Theme.fontNormal
            font.bold: !root.preflight.running
            text: root.preflight.running
                  ? qsTr("Checking… listening to the master and asking the stream servers (a few seconds).")
                  : root.preflight.result === "ok" ? qsTr("Ready to go live.")
                  : root.preflight.result === "warning" ? qsTr("Ready, with points to look at.")
                  : qsTr("Not ready: fix the problems in red, or go live anyway.")
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(list.implicitHeight, 420)
            visible: !root.preflight.running
            clip: true
            contentWidth: availableWidth

            ColumnLayout {
                id: list
                width: parent.width
                spacing: 6

                Repeater {
                    model: root.preflight.running ? [] : root.preflight.items

                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: Theme.spacing

                        Rectangle {
                            Layout.alignment: Qt.AlignTop
                            Layout.topMargin: 4
                            width: 10
                            height: 10
                            radius: 5
                            color: root.levelColor[modelData.level]
                        }
                        Text {
                            Layout.alignment: Qt.AlignTop
                            Layout.preferredWidth: 120
                            text: modelData.area
                            elide: Text.ElideRight
                            color: Theme.textSecondary
                            font.pixelSize: Theme.fontSmall
                            font.bold: true
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: modelData.text
                                color: Theme.textPrimary
                                font.pixelSize: Theme.fontSmall
                            }
                            Text {
                                Layout.fillWidth: true
                                visible: modelData.fix.length > 0
                                wrapMode: Text.WordWrap
                                text: modelData.fix
                                color: Theme.textSecondary
                                font.pixelSize: Theme.fontSmall
                            }
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: Theme.spacing
            spacing: 6

            FlatButton {
                implicitHeight: 28
                text: qsTr("Check Again")
                font.pixelSize: Theme.fontNormal
                enabled: !root.preflight.running
                onClicked: root.preflight.run()
            }
            Item { Layout.fillWidth: true }
            FlatButton {
                implicitHeight: 28
                implicitWidth: Math.max(76, contentItem.implicitWidth + 24)
                text: root.forStream ? qsTr("Cancel") : qsTr("Close")
                font.pixelSize: Theme.fontNormal
                onClicked: root.close()
            }
            FlatButton {
                visible: root.forStream
                implicitHeight: 28
                implicitWidth: Math.max(76, contentItem.implicitWidth + 24)
                accent: true
                enabled: !root.preflight.running
                text: root.preflight.result === "ok" ? qsTr("Go Live") : qsTr("Go Live Anyway")
                font.pixelSize: Theme.fontNormal
                onClicked: {
                    root.close()
                    root.goLive()
                }
            }
        }
    }
}
