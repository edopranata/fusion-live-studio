import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings window page: the pre-flight check of the open project, run when the page is
// opened and again with Check Again. Changes nothing.
SettingsPage {
    id: root

    required property PreflightModel preflight
    property bool hasProject: false
    // Run at least once since the window opened.
    property bool checked: false

    // Runs the check the first time the page is shown in an opening of the window.
    function runOnce() {
        if (!root.unavailable && !root.checked && !root.preflight.running) {
            root.checked = true
            root.preflight.run()
        }
    }
    function load() {
        root.checked = false
    }

    pageId: "preflight"
    title: qsTr("Pre-flight Check")
    unavailable: !root.hasProject
    unavailableText: qsTr("Open a project to check it before the show.")

    SettingsGroup {
        title: qsTr("Ready for the show?")
        keywords: qsTr("check inputs program sound stream keys servers disk space computer go live")
        filter: root.filter
        SettingNote {
            text: qsTr("Checks the inputs, Program, sound, stream keys and servers, disk space and the "
                       + "computer. STREAM runs it too when Application › Going live says so.")
        }
        FlatButton {
            Layout.alignment: Qt.AlignLeft
            implicitHeight: 28
            text: root.checked ? qsTr("Check Again") : qsTr("Check Now")
            enabled: !root.preflight.running
            onClicked: {
                root.checked = true
                root.preflight.run()
            }
        }
        PreflightResults {
            Layout.fillWidth: true
            Layout.maximumWidth: 760
            visible: root.checked
            preflight: root.preflight
        }
    }
}
