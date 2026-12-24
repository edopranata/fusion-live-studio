import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The name and output format of a new project. (An open project's are changed on the
// Project page of the Settings window.)
FlatDialog {
    id: root

    property alias projectName: form.projectName
    readonly property alias videoWidth: form.videoWidth
    readonly property alias videoHeight: form.videoHeight
    readonly property alias frameRate: form.frameRate

    // Prepares the dialog before open(); unknown values fall back to 1080p30.
    function load(name, width, height, fps) {
        form.load(name, width, height, fps)
    }

    modal: true
    width: 440
    anchors.centerIn: Overlay.overlay
    standardButtons: Dialog.Ok | Dialog.Cancel

    Component.onCompleted: standardButton(Dialog.Ok).enabled = Qt.binding(() => form.valid)
    onOpened: form.focusName()

    ProjectForm {
        id: form
        anchors.fill: parent
    }
}
