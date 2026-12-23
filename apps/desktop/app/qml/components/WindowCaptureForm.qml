import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Window of another application (a meeting, a presentation) as an input: the form of the
// Add Input dialog, which also uses it to change an existing one. The window is captured
// also while other windows cover it.
ColumnLayout {
    id: root

    required property InputListModel inputModel

    property string inputId // empty: a new input
    property string app
    property string windowTitle
    property bool ownName: false // typed by the user: choosing a window keeps it

    signal submitRequested() // Enter in the name field, or a double click on a window

    spacing: 10

    function load(id) {
        inputId = id
        const s = inputModel.windowSettings(id)
        nameField.text = s.name
        ownName = s.name.length > 0
        app = s.app
        windowTitle = s.title
        soundCheck.checked = s.sound
        cursorCheck.checked = s.cursor
        errorText.text = ""
        inputModel.refreshWindows()
    }
    function focusFirst() {
        list.forceActiveFocus()
    }
    // False with the message shown when nothing is chosen.
    function submit() {
        if (app.length === 0) {
            errorText.text = qsTr("Choose a window first.")
            return false
        }
        if (inputModel.saveWindow(inputId, { name: nameField.text, app: app,
                                             title: windowTitle, sound: soundCheck.checked,
                                             cursor: cursorCheck.checked }))
            return true
        errorText.text = inputModel.lastError
        inputModel.clearError()
        return false
    }

    RowLayout {
        Layout.fillWidth: true
        Text {
            Layout.fillWidth: true
            elide: Text.ElideRight
            text: root.windowTitle.length > 0 ? qsTr("Chosen: %1").arg(root.windowTitle)
                                              : qsTr("Open windows")
            textFormat: Text.PlainText
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSmall
        }
        FlatButton {
            text: qsTr("Refresh")
            implicitHeight: 26
            onClicked: root.inputModel.refreshWindows()
        }
    }
    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 140
        radius: Theme.radius
        color: Theme.background
        border.color: Theme.border

        ListView {
            id: list
            anchors.fill: parent
            anchors.margins: 1
            clip: true
            model: root.inputModel.windows
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property bool chosen: modelData.app === root.app && modelData.title === root.windowTitle
                width: list.width
                height: 40
                color: chosen ? Theme.accent : rowMouse.containsMouse ? Theme.surfaceHover : "transparent"

                Column {
                    anchors.left: parent.left
                    anchors.right: sizeText.left
                    anchors.margins: 10
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: row.modelData.title
                        textFormat: Text.PlainText
                        color: row.chosen ? "#ffffff" : Theme.textPrimary
                        font.pixelSize: Theme.fontNormal
                    }
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: row.modelData.appName
                        textFormat: Text.PlainText
                        color: row.chosen ? "#ffffff" : Theme.textSecondary
                        font.pixelSize: Theme.fontSmall
                    }
                }
                Text {
                    id: sizeText
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.modelData.size
                    color: row.chosen ? "#ffffff" : Theme.textDisabled
                    font.pixelSize: Theme.fontSmall
                }
                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        root.app = row.modelData.app
                        root.windowTitle = row.modelData.title
                        errorText.text = ""
                        if (!root.ownName)
                            nameField.text = row.modelData.appName
                    }
                    onDoubleClicked: root.submitRequested()
                }
            }
        }
        Text {
            anchors.centerIn: parent
            width: parent.width - 40
            visible: list.count === 0
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: root.inputModel.windowStatus.length > 0 ? root.inputModel.windowStatus : qsTr("Looking for windows…")
            color: Theme.textSecondary
            font.pixelSize: Theme.fontNormal
        }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        Text {
            text: qsTr("Name")
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSmall
        }
        FlatTextField {
            id: nameField
            Layout.fillWidth: true
            font.pixelSize: Theme.fontSmall
            onTextEdited: root.ownName = text.length > 0
            onAccepted: root.submitRequested()
        }
    }
    SmallCheck {
        id: soundCheck
        text: qsTr("With the sound of the application (a channel in the mixer)")
    }
    // The new Teams app on Windows gives other applications silence only (process loopback);
    // what it plays reaches an output device, which can be taken as an audio input instead.
    Text {
        Layout.fillWidth: true
        visible: soundCheck.checked && Qt.platform.os === "windows" && root.app === "ms-teams.exe"
        wrapMode: Text.WordWrap
        text: qsTr("Microsoft Teams does not share its sound with other applications on Windows. Set the speaker in Teams to an output that Fusion does not use for monitoring, and add that output as an audio input (Add Input › Audio).")
        color: Theme.warning
        font.pixelSize: Theme.fontSmall
    }
    SmallCheck {
        id: cursorCheck
        text: qsTr("Show the mouse pointer when it is over the window")
    }
    Text {
        id: errorText
        Layout.fillWidth: true
        visible: text.length > 0
        wrapMode: Text.WordWrap
        color: Theme.warning
        font.pixelSize: Theme.fontSmall
    }
    Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: qsTr("The window may be covered by others, but do not minimize it: its picture would stop. The application still plays its sound itself, so turn off monitoring of this channel if you hear it twice. Tell the people in a meeting that it is recorded or broadcast.")
        color: Theme.textDisabled
        font.pixelSize: Theme.fontSmall
    }
}
