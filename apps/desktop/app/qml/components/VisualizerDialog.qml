import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Adds or changes an audio visualizer: the picture of a mixer bus's sound (Master by
// default), its style, and a transparent background for layers and scenes.
FlatDialog {
    id: root

    required property InputListModel inputModel

    property string editId // empty: adding
    readonly property bool editing: editId.length > 0

    title: editing ? qsTr("Audio Visualizer Settings") : qsTr("Add Audio Visualizer")
    modal: true
    width: Math.min(520, parent ? parent.width - 48 : 520)
    standardButtons: Dialog.Ok | Dialog.Cancel

    Component.onCompleted: {
        const ok = standardButton(Dialog.Ok)
        ok.text = Qt.binding(() => root.editing ? qsTr("Save") : qsTr("Add"))
    }

    function load(inputId) {
        editId = inputId
        const s = inputModel.visualizerSettings(inputId)
        nameField.text = s.name
        busCombo.currentIndex = Math.max(0, busCombo.indexOfValue(s.bus))
        pictureCombo.currentIndex = Math.max(0, pictureCombo.indexOfValue(s.soundPicture))
        transparentCheck.checked = s.transparent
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

    onAccepted: {
        const ok = inputModel.saveVisualizer(editId, {
            name: nameField.text,
            bus: busCombo.currentValue,
            soundPicture: pictureCombo.currentValue,
            transparent: transparentCheck.checked
        })
        if (!ok) {
            errorText.text = inputModel.lastError
            Qt.callLater(root.open)
        }
    }

    component FieldLabel: Text {
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSmall
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 10
            rowSpacing: 8

            FieldLabel { text: qsTr("Name") }
            FlatTextField {
                id: nameField
                Layout.fillWidth: true
                maximumLength: 100
            }
            FieldLabel { text: qsTr("Sound of") }
            FlatCombo {
                id: busCombo
                Layout.fillWidth: true
                textRole: "text"
                valueRole: "value"
                model: root.inputModel.audioBuses()
            }
            FieldLabel { text: qsTr("Picture") }
            FlatCombo {
                id: pictureCombo
                Layout.fillWidth: true
                textRole: "text"
                valueRole: "value"
                model: root.inputModel.soundPictures()
            }
            Item { implicitWidth: 1 }
            SmallCheck {
                id: transparentCheck
                text: qsTr("Transparent background (over other pictures)")
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.preferredWidth: 1 // wraps at the dialog's width
            text: qsTr("Shows the sound of the chosen mixer bus as it leaves the mixer. It has no sound of its own. With a transparent background, put it on a layer or in a scene over a camera or a picture.")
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
}
