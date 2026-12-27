import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Adds a remote guest input, or shows its guest link: the guest opens it in a browser on
// the same network, allows the camera and microphone, and is a source like a camera.
// While the dialog is open it follows the guest's status; Disconnect Guest ends the call.
FlatDialog {
    id: root

    required property InputListModel inputModel

    property string editId // empty: adding
    readonly property bool editing: editId.length > 0
    property var info: ({ links: [], connected: false, waiting: false, status: "", guestName: "", problem: "" })

    title: editing ? qsTr("Remote Guest") : qsTr("Add Remote Guest")
    modal: true
    width: Math.min(560, parent ? parent.width - 48 : 560)
    standardButtons: Dialog.Ok | Dialog.Cancel

    Component.onCompleted: {
        const ok = standardButton(Dialog.Ok)
        ok.text = Qt.binding(() => root.editing ? qsTr("Save") : qsTr("Add"))
    }

    function load(inputId) {
        editId = inputId
        info = inputModel.remoteGuestSettings(inputId)
        nameField.text = info.name
        qualityCombo.currentIndex = Math.max(0, qualityCombo.model.indexOf(info.quality))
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
        const id = inputModel.saveRemoteGuest(editId, { name: nameField.text, quality: qualityCombo.currentText })
        if (id.length === 0) {
            errorText.text = inputModel.lastError
            Qt.callLater(root.open)
        } else if (!editing) {
            // Added: shown again with its link, to send to the guest.
            load(id)
            Qt.callLater(root.open)
        }
    }

    Timer {
        interval: 1000
        repeat: true
        running: root.visible && root.editing
        onTriggered: root.info = root.inputModel.remoteGuestSettings(root.editId)
    }

    component FieldLabel: Text {
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSmall
    }
    component Note: Text {
        Layout.fillWidth: true
        Layout.preferredWidth: 1 // wraps at the dialog's width
        wrapMode: Text.WordWrap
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

            FieldLabel { text: qsTr("Guest camera") }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                FlatCombo {
                    id: qualityCombo
                    Layout.preferredWidth: 110
                    model: ["480p", "720p", "1080p"]
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("Lower is steadier on a weak Wi-Fi or a phone; the guest's next join uses it.")
                    wrapMode: Text.WordWrap
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                }
            }
        }

        Note {
            visible: !root.editing
            text: qsTr("Adds a source for one guest who joins from a browser on a phone or computer, with camera and microphone. After adding, this dialog shows the guest link to send.")
        }

        // The link, one per address of this computer (Wi-Fi, Ethernet).
        ColumnLayout {
            visible: root.editing
            Layout.fillWidth: true
            spacing: 6
            FieldLabel { text: qsTr("Guest link") }
            Repeater {
                model: root.info.links
                delegate: RowLayout {
                    required property string modelData
                    Layout.fillWidth: true
                    spacing: 6
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 28
                        radius: Theme.radius
                        color: Theme.surface
                        border.color: Theme.border
                        TextInput {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            verticalAlignment: Text.AlignVCenter
                            text: modelData
                            readOnly: true
                            selectByMouse: true
                            clip: true
                            color: Theme.textPrimary
                            font.pixelSize: Theme.fontSmall
                        }
                    }
                    FlatButton {
                        text: qsTr("Copy")
                        iconName: "copy"
                        implicitHeight: 28
                        onClicked: root.inputModel.copyText(modelData)
                    }
                    FlatButton {
                        text: qsTr("QR Code")
                        iconName: "qr-code"
                        implicitHeight: 28
                        onClicked: qrPopup.showFor(modelData)
                    }
                }
            }
            Note {
                visible: root.info.links.length === 0
                color: Theme.warning
                text: qsTr("This computer has no network address. Connect it to the network (Wi-Fi or Ethernet) the guest uses.")
            }
        }

        RowLayout {
            visible: root.editing
            Layout.fillWidth: true
            spacing: 8
            Rectangle {
                implicitWidth: 8
                implicitHeight: 8
                radius: 4
                color: root.info.connected ? Theme.previewTally : Theme.textDisabled
            }
            Text {
                Layout.fillWidth: true
                text: root.info.connected ? (root.info.guestName.length > 0 ? qsTr("%1 is connected.").arg(root.info.guestName)
                                                                            : root.info.status)
                                          : root.info.waiting ? qsTr("Waiting for the guest to open the link.")
                                          : root.info.status.length > 0 ? root.info.status : qsTr("Not running.")
                elide: Text.ElideRight
                color: Theme.textPrimary
                font.pixelSize: Theme.fontSmall
            }
            FlatButton {
                text: qsTr("Disconnect Guest")
                iconName: "phone-off"
                implicitHeight: 26
                enabled: root.info.connected
                onClicked: root.inputModel.disconnectGuest(root.editId)
            }
        }

        // The link as a QR code, for the guest to scan with the phone's camera or with
        // the Fusion Live Camera app.
        Popup {
            id: qrPopup
            property string link

            function showFor(text) {
                link = text
                open()
            }

            parent: Overlay.overlay
            anchors.centerIn: parent
            modal: true
            padding: 16
            background: Rectangle {
                color: Theme.surfaceRaised
                border.color: Theme.border
                radius: Theme.radius
            }
            contentItem: ColumnLayout {
                spacing: 10
                QrCode {
                    Layout.alignment: Qt.AlignHCenter
                    implicitWidth: 300
                    implicitHeight: 300
                    text: qrPopup.link
                }
                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: 300
                    text: qrPopup.link
                    elide: Text.ElideMiddle
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                }
                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: 300
                    text: qsTr("Scan with the phone's camera, or in Fusion Live Camera.")
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    color: Theme.textPrimary
                    font.pixelSize: Theme.fontSmall
                }
                FlatButton {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Close")
                    onClicked: qrPopup.close()
                }
            }
        }

        Note {
            visible: root.editing
            text: qsTr("The guest sees and hears the show (Program, and the master without their own sound) and sees when they are on air. The guest opens the link in Chrome, Edge, Safari or Firefox, on the same network as this computer. The browser warns once that the connection is not private, because this computer made its own certificate: the guest chooses Advanced › Proceed (Show Details › visit this website on an iPhone). Guests over the internet are not supported yet.")
        }
        Note {
            visible: root.info.problem.length > 0
            color: Theme.warning
            text: root.info.problem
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
