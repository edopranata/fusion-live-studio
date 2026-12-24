import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// What the pre-flight check found: a verdict, then one line per area with what to do about
// it. Shown by the Pre-flight Check dialog (before streaming) and the Settings window's page.
ColumnLayout {
    id: root

    required property PreflightModel preflight
    // Highest the list may grow before it scrolls (0: no limit, the page scrolls).
    property real listHeight: 0

    readonly property var levelColor: ({
        "ok": Theme.previewTally,
        "warning": Theme.warning,
        "problem": Theme.programTally
    })

    spacing: Theme.spacing

    Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: root.preflight.running ? Theme.textSecondary
             : root.levelColor[root.preflight.result] ?? Theme.textSecondary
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
        Layout.preferredHeight: root.listHeight > 0 ? Math.min(list.implicitHeight, root.listHeight)
                                                    : list.implicitHeight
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
}
