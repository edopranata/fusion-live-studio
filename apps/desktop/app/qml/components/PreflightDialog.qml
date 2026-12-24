import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Pre-flight check before streaming: what is ready for the show and what is not, with what
// to do about it. Opened by STREAM (when the application setting is on); a check with
// nothing to report starts the stream at once, otherwise the operator decides: Go Live
// Anyway or Cancel. (At any other time the check runs on the Settings window's page.)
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

    ColumnLayout {
        width: root.availableWidth
        spacing: Theme.spacing

        PreflightResults {
            Layout.fillWidth: true
            preflight: root.preflight
            listHeight: 420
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
