import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// Web page input (an address or a local HTML file): the form of the Add Input dialog,
// which also uses it to change an existing one.
ColumnLayout {
    id: root

    required property InputListModel inputModel

    property string inputId // empty: a new input

    signal submitRequested() // Enter in a field

    spacing: 10

    function load(id) {
        inputId = id
        const s = inputModel.browserSettings(id)
        nameField.text = s.name
        urlField.text = s.url
        widthStepper.value = s.width
        heightStepper.value = s.height
        fpsStepper.value = s.fps
        transparentCheck.checked = s.transparent
        soundCheck.checked = s.sound
        cssArea.text = s.css
        errorText.text = ""
    }
    function focusFirst() {
        urlField.forceActiveFocus()
    }
    // False with the message shown when the values are not valid.
    function submit() {
        if (inputModel.saveBrowser(inputId, {
                name: nameField.text, url: urlField.text, width: widthStepper.value,
                height: heightStepper.value, fps: fpsStepper.value,
                transparent: transparentCheck.checked, css: cssArea.text,
                sound: soundCheck.checked }))
            return true
        errorText.text = inputModel.lastError
        inputModel.clearError()
        return false
    }

    component FieldLabel: Text {
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSmall
        Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
    }

    GridLayout {
        Layout.fillWidth: true
        columns: 2
        columnSpacing: 12
        rowSpacing: 6

        FieldLabel { text: qsTr("Name") }
        FlatTextField {
            id: nameField
            onAccepted: root.submitRequested()
            Layout.fillWidth: true
            font.pixelSize: Theme.fontSmall
        }
        FieldLabel { text: qsTr("Address") }
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            FlatTextField {
                id: urlField
            onAccepted: root.submitRequested()
                Layout.fillWidth: true
                font.pixelSize: Theme.fontSmall
                placeholderText: "https://example.com/overlay"
            }
            FlatButton {
                text: qsTr("HTML File…")
                implicitHeight: 28
                onClicked: fileDialog.open()
            }
        }
        FieldLabel { text: qsTr("Page size") }
        RowLayout {
            spacing: 6
            Stepper {
                id: widthStepper
                Layout.preferredWidth: 120
                implicitHeight: 26
                to: 3840
                stepSize: 10
                textFromValue: v => v === 0 ? qsTr("Project") : v + " px"
                valueFromText: t => parseInt(t) || 0
                onEdited: v => value = v
            }
            Text { text: "×"; color: Theme.textSecondary }
            Stepper {
                id: heightStepper
                Layout.preferredWidth: 120
                implicitHeight: 26
                to: 2160
                stepSize: 10
                textFromValue: v => v === 0 ? qsTr("Project") : v + " px"
                valueFromText: t => parseInt(t) || 0
                onEdited: v => value = v
            }
        }
        FieldLabel { text: qsTr("Frame rate") }
        Stepper {
            id: fpsStepper
            Layout.preferredWidth: 120
            implicitHeight: 26
            from: 1
            to: 60
            suffix: " fps"
            onEdited: v => value = v
        }
        FieldLabel { text: qsTr("Background") }
        SmallCheck {
            id: transparentCheck
            text: qsTr("Transparent: remove the page's own background (for overlays)")
        }
        FieldLabel { text: qsTr("Sound") }
        SmallCheck {
            id: soundCheck
            text: qsTr("With the page's sound (a channel in the mixer)")
        }
        FieldLabel { text: qsTr("Extra CSS"); Layout.alignment: Qt.AlignRight | Qt.AlignTop }
        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: 80
            background: Rectangle {
                radius: Theme.radius
                color: Theme.background
                border.color: cssArea.activeFocus ? Theme.accent : Theme.border
            }
            TextArea {
                id: cssArea
                color: Theme.textPrimary
                font.family: Theme.monoFont
                font.pixelSize: Theme.fontSmall
                placeholderText: "body { font-size: 48px; }"
                placeholderTextColor: Theme.textDisabled
                background: null
            }
        }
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
        text: qsTr("Without sound the page is muted. Its sound comes from its videos, audio and Web Audio; "
                   + "a video from another site that does not allow it stays silent. "
                   + "The address is saved in the project file: take care when sharing a project whose overlay address contains a private key.")
        color: Theme.textDisabled
        font.pixelSize: Theme.fontSmall
    }

    FileDialog {
        id: fileDialog
        title: qsTr("Choose HTML File")
        nameFilters: [qsTr("Web pages (*.html *.htm)"), qsTr("All files (*)")]
        onAccepted: urlField.text = selectedFile.toString()
    }
}
