import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Shown when no project is open.
Rectangle {
    id: root

    property var recentProjects: []

    signal newProjectRequested()
    signal openProjectRequested()
    signal recentProjectRequested(string filePath)

    color: Theme.background

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(560, parent.width - 4 * Theme.spacing)
        spacing: 2 * Theme.spacing

        Text {
            text: "Fusion Live Studio"
            color: Theme.textPrimary
            font.pixelSize: Theme.fontTitle
            font.bold: true
        }
        Text {
            text: qsTr("Create a new production or open an existing project.")
            color: Theme.textSecondary
            font.pixelSize: Theme.fontNormal
        }

        RowLayout {
            spacing: Theme.spacing
            FlatButton {
                accent: true
                implicitHeight: 32
                leftPadding: 16
                rightPadding: 16
                font.pixelSize: Theme.fontNormal
                text: qsTr("New Project…")
                onClicked: root.newProjectRequested()
            }
            FlatButton {
                implicitHeight: 32
                leftPadding: 16
                rightPadding: 16
                font.pixelSize: Theme.fontNormal
                text: qsTr("Open Project…")
                onClicked: root.openProjectRequested()
            }
        }

        Text {
            visible: root.recentProjects.length > 0
            Layout.topMargin: Theme.spacing
            text: qsTr("RECENT PROJECTS")
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSmall
            font.bold: true
            font.letterSpacing: 1
        }

        Repeater {
            model: root.recentProjects

            delegate: ItemDelegate {
                id: recentItem
                required property string modelData

                Layout.fillWidth: true
                text: modelData
                onClicked: root.recentProjectRequested(modelData)

                contentItem: Text {
                    text: recentItem.modelData
                    color: Theme.textPrimary
                    font.pixelSize: Theme.fontNormal
                    elide: Text.ElideMiddle
                }
                background: Rectangle {
                    color: recentItem.hovered ? Theme.surfaceHover : Theme.surface
                    radius: Theme.radius
                }
            }
        }
    }
}
