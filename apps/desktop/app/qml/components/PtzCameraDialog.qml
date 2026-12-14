import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Adds or edits a PTZ camera (ONVIF): cameras found on the network or a manual address,
// user name and password (stored in the system keychain, never shown again), the input
// that shows its video, and its speeds. When adding, the camera's own video stream can be
// added as an IP camera input too.
FlatDialog {
    id: root

    required property PtzViewModel ptz

    // Empty when adding.
    property string cameraId: ""
    readonly property bool editing: cameraId.length > 0

    title: editing ? qsTr("Edit PTZ Camera") : qsTr("Add PTZ Camera")
    modal: true
    width: 520
    // At most the height of the window it is in; the form scrolls inside.
    height: parent ? Math.min(implicitHeight, parent.height - 16) : implicitHeight
    standardButtons: Dialog.Ok | Dialog.Cancel

    function openForAdd() {
        cameraId = ""
        nameField.text = qsTr("PTZ Camera")
        addressField.text = ""
        userField.text = "admin"
        passwordField.text = ""
        clearPassword.checked = false
        addVideo.checked = true
        panTiltSpeed.value = 50
        zoomSpeed.value = 50
        open()
        root.ptz.discover()
    }

    function openForEdit(camera) {
        cameraId = camera.id
        nameField.text = camera.name
        addressField.text = camera.address
        userField.text = camera.username
        passwordField.text = ""
        clearPassword.checked = false
        panTiltSpeed.value = camera.panTiltSpeed
        zoomSpeed.value = camera.zoomSpeed
        inputCombo.currentIndex = Math.max(0, inputCombo.indexOfValue(camera.inputId))
        open()
    }

    onAccepted: {
        if (editing) {
            root.ptz.updateCamera(cameraId, nameField.text, addressField.text, userField.text,
                                  passwordField.text, clearPassword.checked, inputCombo.currentValue,
                                  panTiltSpeed.value, zoomSpeed.value)
        } else {
            root.ptz.addCamera(nameField.text, addressField.text, userField.text, passwordField.text,
                               addVideo.checked)
        }
        passwordField.text = "" // never keep it in the UI
    }
    onRejected: passwordField.text = ""

    component FieldLabel: Text {
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSmall
        Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
    }

    // Scrolls when the PTZ Controller window is too low for the whole form, so that no text
    // runs under the buttons.
    ScrollView {
        id: scroll
        anchors.fill: parent
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            id: form
            width: scroll.availableWidth
            spacing: 10

            // Cameras found on the network (adding only).
            ColumnLayout {
                visible: !root.editing
                Layout.fillWidth: true
                spacing: 4

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        text: root.ptz.discovering ? qsTr("Searching the network for ONVIF cameras…")
                              : root.ptz.discovered.length > 0 ? qsTr("Cameras found — click one to use it")
                              : qsTr("No ONVIF cameras found. Enter the address below.")
                        color: Theme.textSecondary
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideRight
                    }
                    FlatButton {
                        text: qsTr("Search Again")
                        enabled: !root.ptz.discovering
                        onClicked: root.ptz.discover()
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 96
                    radius: Theme.radius
                    color: Theme.background
                    border.color: Theme.border

                    ListView {
                        id: foundList
                        anchors.fill: parent
                        anchors.margins: 2
                        clip: true
                        model: root.ptz.discovered
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            width: ListView.view.width
                            height: 26
                            radius: Theme.radius
                            color: addressField.text === modelData.address ? Theme.surfaceHover
                                 : hover.hovered ? Theme.surfaceRaised : "transparent"

                            HoverHandler { id: hover }
                            TapHandler {
                                onTapped: {
                                    addressField.text = parent.modelData.address
                                    if (parent.modelData.name.length > 0)
                                        nameField.text = parent.modelData.name
                                }
                            }
                            Text {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                verticalAlignment: Text.AlignVCenter
                                text: (parent.modelData.name.length > 0 ? parent.modelData.name : qsTr("ONVIF camera"))
                                      + (parent.modelData.hardware.length > 0 ? "  (" + parent.modelData.hardware + ")" : "")
                                      + "  —  " + parent.modelData.address
                                color: Theme.textPrimary
                                font.pixelSize: Theme.fontSmall
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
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
                    maximumLength: 100
                }

                FieldLabel { text: qsTr("Address") }
                FlatTextField {
                    id: addressField
                    Layout.fillWidth: true
                    font.pixelSize: Theme.fontSmall
                    placeholderText: "192.168.1.20  or  192.168.1.20:8000"
                }

                FieldLabel { text: qsTr("User name") }
                FlatTextField {
                    id: userField
                    Layout.fillWidth: true
                    font.pixelSize: Theme.fontSmall
                }

                FieldLabel { text: qsTr("Password") }
                FlatTextField {
                    id: passwordField
                    Layout.fillWidth: true
                    font.pixelSize: Theme.fontSmall
                    echoMode: TextInput.Password
                    placeholderText: root.editing ? qsTr("Saved in the system keychain — type to replace")
                                                  : qsTr("Camera password (saved in the system keychain)")
                }

                Item { visible: root.editing; implicitWidth: 1 }
                SmallCheck {
                    id: clearPassword
                    visible: root.editing
                    text: qsTr("Remove the saved password")
                }

                FieldLabel { text: qsTr("Video input"); visible: root.editing }
                FlatCombo {
                    id: inputCombo
                    visible: root.editing
                    Layout.fillWidth: true
                    textRole: "name"
                    valueRole: "id"
                    model: [{ id: "", name: qsTr("None") }].concat(root.ptz.videoInputs)
                }

                FieldLabel { text: qsTr("Pan/tilt speed") }
                Stepper {
                    id: panTiltSpeed
                    from: root.ptz.minSpeed
                    to: root.ptz.maxSpeed
                    suffix: " %"
                    onEdited: v => value = v
                }

                FieldLabel { text: qsTr("Zoom speed") }
                Stepper {
                    id: zoomSpeed
                    from: root.ptz.minSpeed
                    to: root.ptz.maxSpeed
                    suffix: " %"
                    onEdited: v => value = v
                }
            }

            SmallCheck {
                id: addVideo
                visible: !root.editing
                text: qsTr("Also add its video as an input (RTSP stream reported by the camera)")
            }

            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("The camera must have ONVIF enabled (see its web page or OSD menu). "
                           + "Selecting the camera's input on Preview selects the camera in the PTZ Controller.")
                color: Theme.textDisabled
                font.pixelSize: Theme.fontSmall
            }
        }
    }
}
