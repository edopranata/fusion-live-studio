import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Scenes panel: list of the project's scenes. A scene is a source like an input:
// click puts it on Preview (and opens it in the scene editor), double-click cuts it to
// Program.
Panel {
    id: root

    required property SceneListModel sceneModel

    title: qsTr("Scenes")

    // The scene's layers are to be edited (a new scene, or Edit Layers in its menu): the
    // window shows the scene editor.
    signal editRequested()

    // Context of the row whose menu is open.
    property string menuSceneId
    property string menuSceneName

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.spacing
        spacing: Theme.spacing

        FlatButton {
            Layout.fillWidth: true
            accent: true
            implicitHeight: 26
            text: qsTr("+ New Scene")
            onClicked: {
                if (root.sceneModel.addScene().length > 0)
                    root.editRequested()
            }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 4
            model: root.sceneModel
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            delegate: Rectangle {
                id: row
                required property var model
                width: list.width
                height: 40
                radius: Theme.radius
                color: hover.hovered ? Theme.surfaceHover : Theme.surfaceRaised
                border.width: row.model.isProgram || row.model.isPreview ? 2 : 1
                border.color: row.model.isProgram ? Theme.programTally
                                                  : (row.model.isPreview ? Theme.previewTally : Theme.border)

                HoverHandler { id: hover }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.leftMargin: Theme.spacing
                    anchors.rightMargin: Theme.spacing
                    spacing: 0

                    Text {
                        Layout.fillWidth: true
                        text: row.model.name
                        color: Theme.textPrimary
                        font.pixelSize: Theme.fontNormal
                        elide: Text.ElideRight
                    }
                    Text {
                        Layout.fillWidth: true
                        text: row.model.layerCount === 1 ? qsTr("1 layer")
                                                          : qsTr("%1 layers").arg(row.model.layerCount)
                        color: Theme.textSecondary
                        font.pixelSize: Theme.fontSmall
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: mouse => {
                        if (mouse.button === Qt.RightButton) {
                            root.menuSceneId = row.model.sceneId
                            root.menuSceneName = row.model.name
                            sceneMenu.popup()
                        } else {
                            root.sceneModel.setPreviewScene(row.model.sceneId)
                        }
                    }
                    onDoubleClicked: root.sceneModel.cutToProgram(row.model.sceneId)
                }
            }

            Text {
                anchors.centerIn: parent
                visible: list.count === 0
                width: parent.width - 2 * Theme.spacing
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: qsTr("No scenes yet. A scene combines inputs into layers (picture-in-picture, overlays, chroma key).")
                color: Theme.textDisabled
                font.pixelSize: Theme.fontSmall
            }
        }
    }

    FlatMenu {
        id: sceneMenu

        IconMenuItem {
            text: qsTr("Edit Layers")
            iconName: "layers"
            onTriggered: {
                root.sceneModel.setPreviewScene(root.menuSceneId)
                root.editRequested()
            }
        }
        IconMenuItem {
            text: qsTr("Cut to Program")
            iconName: "scissors"
            onTriggered: root.sceneModel.cutToProgram(root.menuSceneId)
        }
        IconMenuItem {
            text: qsTr("Rename…")
            iconName: "pencil-line"
            onTriggered: {
                renameField.text = root.menuSceneName
                renameDialog.open()
            }
        }
        IconMenuItem {
            text: qsTr("Duplicate")
            iconName: "copy"
            onTriggered: root.sceneModel.duplicate(root.menuSceneId)
        }
        IconMenuItem {
            text: qsTr("Move Up")
            iconName: "arrow-up"
            onTriggered: root.sceneModel.move(root.menuSceneId, -1)
        }
        IconMenuItem {
            text: qsTr("Move Down")
            iconName: "arrow-down"
            onTriggered: root.sceneModel.move(root.menuSceneId, 1)
        }
        MenuSeparator {}
        IconMenuItem {
            text: qsTr("Remove")
            iconName: "trash-2"
            onTriggered: root.sceneModel.remove(root.menuSceneId)
        }
    }

    FlatDialog {
        id: renameDialog
        title: qsTr("Rename Scene")
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 380
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: renameField.selectAll()
        onAccepted: root.sceneModel.rename(root.menuSceneId, renameField.text)

        FlatTextField {
            id: renameField
            width: renameDialog.availableWidth
            maximumLength: 100
            focus: true
            onAccepted: renameDialog.accept()
        }
    }
}
