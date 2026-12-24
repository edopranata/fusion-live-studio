import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import QtMultimedia

// Operates the page of a browser input: shows it at any window size and hands clicks,
// scrolling and typing to the page. What the page shows goes to Preview and Program at
// the page's own resolution; this window's size and the mouse cursor do not.
Window {
    id: root

    required property InputListModel inputModel
    property string inputId
    property string inputName

    title: qsTr("Control Page — %1").arg(inputName)
    width: 1100
    height: 680
    minimumWidth: 480
    minimumHeight: 320
    color: Theme.background
    visible: false

    function control(id, name) {
        detach()
        inputId = id
        inputName = name
        show()
        raise()
        requestActivate()
        inputModel.attachSink(inputId, picture.videoSink)
        page.forceActiveFocus()
    }
    function detach() {
        if (inputId.length > 0)
            inputModel.detachSink(inputId, picture.videoSink)
        inputId = ""
    }

    onVisibleChanged: if (!visible) detach()

    Connections {
        target: root.inputModel
        function onCountChanged() {
            if (root.visible && !root.inputModel.hasInput(root.inputId))
                root.close()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            FlatButton {
                iconName: "arrow-left"
                implicitHeight: 26
                focusPolicy: Qt.NoFocus
                onClicked: root.inputModel.pageBack(root.inputId)
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Previous page in the history")
            }
            FlatButton {
                iconName: "arrow-right"
                implicitHeight: 26
                focusPolicy: Qt.NoFocus
                onClicked: root.inputModel.pageForward(root.inputId)
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Next page in the history")
            }
            FlatButton {
                text: qsTr("Reload")
                implicitHeight: 26
                focusPolicy: Qt.NoFocus
                onClicked: root.inputModel.reloadPage(root.inputId)
            }
            FlatButton {
                text: qsTr("Start Page")
                implicitHeight: 26
                focusPolicy: Qt.NoFocus
                onClicked: root.inputModel.pageHome(root.inputId)
            }
            Text {
                Layout.fillWidth: true
                Layout.leftMargin: 8
                elide: Text.ElideRight
                text: qsTr("If this input is on Program, viewers see what you do here (not the cursor).")
                color: Theme.textDisabled
                font.pixelSize: Theme.fontSmall
            }
        }

        // Keys for presentations on the web; the page takes them without being clicked.
        Flickable {
            Layout.fillWidth: true
            Layout.preferredHeight: 24
            contentWidth: keyRow.width
            contentHeight: height
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds
            clip: true

            Row {
                id: keyRow
                spacing: 8
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Keys")
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                }
                PageKeyButtons {
                    onKeyPressed: (name) => root.inputModel.pageKey(root.inputId, name)
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: "black"
            border.color: page.activeFocus ? Theme.accent : Theme.border

            VideoOutput {
                id: picture
                anchors.fill: parent
                anchors.margins: 1
                fillMode: VideoOutput.PreserveAspectFit

                PageControlItem {
                    id: page
                    x: picture.contentRect.x
                    y: picture.contentRect.y
                    width: picture.contentRect.width
                    height: picture.contentRect.height
                    inputModel: root.inputModel
                    inputId: root.inputId
                }
            }
        }
    }
}
