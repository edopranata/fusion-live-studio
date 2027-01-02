import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// Adds or changes an audio playlist: its sound files in order (added as files or a whole
// folder, moved up and down), loop, shuffle and the picture of its sound. A playing playlist goes on with the file it
// plays when that file is still in the list.
FlatDialog {
    id: root

    required property InputListModel inputModel
    property url defaultFolder

    property string editId // empty: adding
    readonly property bool editing: editId.length > 0
    property int selected: -1

    title: editing ? qsTr("Playlist Settings") : qsTr("Add Playlist")
    modal: true
    width: Math.min(680, parent ? parent.width - 48 : 680)
    height: Math.min(560, parent ? parent.height - 48 : 560)
    standardButtons: Dialog.Ok | Dialog.Cancel

    Component.onCompleted: {
        const ok = standardButton(Dialog.Ok)
        ok.text = Qt.binding(() => root.editing ? qsTr("Save") : qsTr("Add"))
        ok.enabled = Qt.binding(() => tracks.count > 0)
    }

    function load(inputId) {
        editId = inputId
        const s = inputModel.playlistSettings(inputId)
        nameField.text = s.name
        tracks.clear()
        for (const track of s.tracks)
            tracks.append(track)
        selected = tracks.count > 0 ? 0 : -1
        loopCheck.checked = s.loop
        shuffleCheck.checked = s.shuffle
        pictureCombo.currentIndex = Math.max(0, pictureCombo.indexOfValue(s.soundPicture))
        errorText.text = ""
    }
    function openAdd() {
        load("")
        open()
    }
    function openEdit(inputId) {
        load(inputId)
        open()
    }
    function addEntries(entries) {
        for (const entry of entries)
            tracks.append(entry)
        if (entries.length > 0)
            selected = tracks.count - entries.length
        else
            errorText.text = qsTr("No sound files found there (MP3, WAV, M4A, AAC, FLAC, OGG, Opus, AIFF or WMA).")
    }
    function move(from, to) {
        if (from < 0 || to < 0 || from >= tracks.count || to >= tracks.count)
            return
        tracks.move(from, to, 1)
        selected = to
        list.positionViewAtIndex(to, ListView.Contain)
    }

    onAccepted: {
        const entries = []
        for (let i = 0; i < tracks.count; ++i)
            entries.push({ file: tracks.get(i).file })
        const ok = inputModel.savePlaylist(editId, {
            name: nameField.text,
            tracks: entries,
            loop: loopCheck.checked,
            shuffle: shuffleCheck.checked,
            soundPicture: pictureCombo.currentValue
        })
        if (!ok) {
            errorText.text = inputModel.lastError
            Qt.callLater(root.open)
        }
    }

    ListModel { id: tracks }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        RowLayout {
            spacing: 6
            Text {
                text: qsTr("Name")
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
            }
            FlatTextField {
                id: nameField
                Layout.fillWidth: true
                maximumLength: 100
            }
        }
        RowLayout {
            spacing: 6
            FlatButton {
                text: qsTr("Add Files…")
                iconName: "file-plus"
                onClicked: {
                    errorText.text = ""
                    soundDialog.currentFolder = root.defaultFolder
                    soundDialog.open()
                }
            }
            FlatButton {
                text: qsTr("Add Folder…")
                iconName: "folder-open"
                onClicked: {
                    errorText.text = ""
                    folderDialog.currentFolder = root.defaultFolder
                    folderDialog.open()
                }
            }
            Item { Layout.fillWidth: true }
            FlatButton {
                iconName: "arrow-up"
                enabled: root.selected > 0
                onClicked: root.move(root.selected, root.selected - 1)
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Play earlier")
            }
            FlatButton {
                iconName: "arrow-down"
                enabled: root.selected >= 0 && root.selected < tracks.count - 1
                onClicked: root.move(root.selected, root.selected + 1)
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Play later")
            }
            FlatButton {
                iconName: "trash-2"
                enabled: root.selected >= 0
                onClicked: {
                    tracks.remove(root.selected, 1)
                    root.selected = Math.min(root.selected, tracks.count - 1)
                }
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Remove from the playlist")
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: Theme.radius
            color: Theme.background
            border.color: Theme.border

            ListView {
                id: list
                anchors.fill: parent
                anchors.margins: 1
                clip: true
                model: tracks
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}

                delegate: Rectangle {
                    id: row
                    required property int index
                    required property string name
                    required property bool found
                    readonly property bool chosen: index === root.selected
                    width: list.width
                    height: 32
                    color: chosen ? Theme.tint(Theme.accent, 0.18) : rowMouse.containsMouse ? Theme.surfaceHover : "transparent"

                    // Chosen: a blue tint and a bar at the left, as in Add Input and the settings' page list.
                    Rectangle {
                        visible: row.chosen
                        width: 3
                        height: parent.height - 10
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        radius: 1.5
                        color: Theme.accent
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 10
                        spacing: 10
                        Text {
                            text: row.index + 1
                            color: Theme.textSecondary
                            font.pixelSize: Theme.fontSmall
                            font.family: Theme.monoFont
                            Layout.preferredWidth: 28
                            horizontalAlignment: Text.AlignRight
                        }
                        Icon {
                            name: row.found ? "volume-2" : "triangle-alert"
                            size: 14
                            color: row.found ? Theme.textSecondary : Theme.warning
                        }
                        Text {
                            Layout.fillWidth: true
                            text: row.name
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                            color: Theme.textPrimary
                            font.pixelSize: Theme.fontNormal
                            font.bold: row.chosen
                        }
                        Text {
                            visible: !row.found
                            text: qsTr("not found; skipped")
                            color: Theme.warning
                            font.pixelSize: Theme.fontSmall
                        }
                    }
                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: root.selected = row.index
                    }
                }

                Text {
                    anchors.centerIn: parent
                    width: parent.width - 40
                    visible: tracks.count === 0
                    text: qsTr("No sound files yet. Add files or a whole folder; they are played in this order.")
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                }
            }
        }
        RowLayout {
            spacing: 16
            SmallCheck {
                id: loopCheck
                text: qsTr("Loop: start again after the last file")
                checked: true
            }
            SmallCheck {
                id: shuffleCheck
                text: qsTr("Shuffle: a new order every round")
            }
            Item { Layout.fillWidth: true }
            Text {
                text: qsTr("%n file(s)", "", tracks.count)
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
            }
        }
        RowLayout {
            spacing: 6
            Text {
                text: qsTr("Picture of the sound")
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
            }
            FlatCombo {
                id: pictureCombo
                Layout.preferredWidth: 160
                textRole: "text"
                valueRole: "value"
                model: root.inputModel.soundPictures()
            }
            Text {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.leftMargin: 6
                text: qsTr("Shown on Preview and Program; also in the tile menu.")
                elide: Text.ElideRight
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.preferredWidth: 1 // wraps at the dialog's width
            text: qsTr("The files play one after the other without a gap. The playlist's sound does not follow Program: play it from its tile. With AFV on in the mixer it is heard only while it is on Program.")
            wrapMode: Text.WordWrap
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSmall
        }
        Text {
            id: errorText
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            visible: text.length > 0
            wrapMode: Text.WordWrap
            color: Theme.warning
            font.pixelSize: Theme.fontSmall
        }
    }

    FileDialog {
        id: soundDialog
        title: qsTr("Add Sound Files")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("Sound files") + " (" + root.inputModel.filePatterns("audio") + ")", qsTr("All files (*)")]
        onAccepted: root.addEntries(root.inputModel.tracksFromFiles(selectedFiles))
    }
    FolderDialog {
        id: folderDialog
        title: qsTr("Add the Sound Files of a Folder")
        onAccepted: root.addEntries(root.inputModel.tracksFromFolder(selectedFolder))
    }
}
