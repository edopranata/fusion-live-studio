import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings window page: name and output format of the open project. Applied with the
// window's OK, only when something changed.
SettingsPage {
    id: root

    required property ProjectViewModel project

    readonly property bool valid: root.unavailable || form.valid
    readonly property bool changed: !root.unavailable
        && (form.projectName !== root.project.projectName
            || form.videoWidth !== root.project.videoWidth
            || form.videoHeight !== root.project.videoHeight
            || form.frameRate !== Math.round(root.project.frameRate))

    function load() {
        if (!root.unavailable)
            form.load(root.project.projectName, root.project.videoWidth, root.project.videoHeight,
                      Math.round(root.project.frameRate))
    }
    function apply() {
        if (root.changed)
            root.project.updateProjectSettings(form.projectName, form.videoWidth, form.videoHeight,
                                               form.frameRate)
    }

    pageId: "project"
    title: qsTr("Project")
    unavailable: !root.project.hasProject
    unavailableText: qsTr("Open or create a project to change its settings.")

    SettingsGroup {
        title: qsTr("Name and format")
        keywords: qsTr("resolution frame rate fps 720p 1080p 4K")
        filter: root.filter
        ProjectForm {
            id: form
            Layout.fillWidth: true
            Layout.maximumWidth: 520
        }
        SettingNote {
            text: qsTr("Stream, recordings and outputs use this resolution and frame rate.")
        }
    }
}
