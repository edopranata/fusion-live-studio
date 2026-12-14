import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Network camera from its RTSP address: the form of the Add Input dialog, also for the
// settings of an IP camera input (load). The user name and password are entered
// separately (the password goes to the system keychain), never in the address.
ColumnLayout {
    id: root

    required property InputListModel inputModel

    signal submitRequested() // Enter in a field

    property string editId // empty: adding

    spacing: 10

    function reset() {
        editId = ""
        nameField.text = qsTr("IP Camera")
        urlField.text = "rtsp://"
        userField.text = ""
        passwordField.text = ""
        errorText.text = ""
    }
    // The settings of an existing input; its password stays unless a new one is typed.
    function load(inputId) {
        const values = inputModel.ipCameraSettings(inputId)
        editId = inputId
        nameField.text = values.name
        urlField.text = values.url
        userField.text = values.username
        passwordField.text = ""
        errorText.text = ""
    }
    function focusFirst() {
        urlField.forceActiveFocus()
    }
    // The password is not kept in the form, whatever the outcome.
    function forgetPassword() {
        passwordField.text = ""
    }
    // False with the message shown when the address is not valid.
    function submit() {
        const added = editId.length > 0
                ? inputModel.saveIpCamera(editId, { name: nameField.text, url: urlField.text,
                                                    username: userField.text, password: passwordField.text })
                : inputModel.addIpCamera(nameField.text, urlField.text, userField.text, passwordField.text)
        if (added) {
            passwordField.text = ""
            return true
        }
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
            Layout.fillWidth: true
            font.pixelSize: Theme.fontSmall
            onAccepted: root.submitRequested()
        }
        FieldLabel { text: qsTr("RTSP address") }
        FlatTextField {
            id: urlField
            Layout.fillWidth: true
            font.pixelSize: Theme.fontSmall
            placeholderText: "rtsp://192.168.1.20:554/stream1"
            onAccepted: root.submitRequested()
        }
        FieldLabel { text: qsTr("User name") }
        FlatTextField {
            id: userField
            Layout.fillWidth: true
            font.pixelSize: Theme.fontSmall
            onAccepted: root.submitRequested()
        }
        FieldLabel { text: qsTr("Password") }
        FlatTextField {
            id: passwordField
            Layout.fillWidth: true
            font.pixelSize: Theme.fontSmall
            echoMode: TextInput.Password
            placeholderText: root.editId.length > 0 ? qsTr("Unchanged (saved in the system keychain)")
                                                    : qsTr("Saved in the system keychain")
            onAccepted: root.submitRequested()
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
        visible: root.editId.length === 0
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: qsTr("The address is in the camera's manual or web page. For a PTZ camera with "
                   + "ONVIF, use View › PTZ Controller › Add Camera instead: it finds the address itself.")
        color: Theme.textDisabled
        font.pixelSize: Theme.fontSmall
    }
}
