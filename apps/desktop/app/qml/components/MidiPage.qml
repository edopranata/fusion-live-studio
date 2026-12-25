import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings window page: the MIDI controller of this computer. Its port, and which button or
// fader does what: Learn, then press the button or move the fader. Changes apply at once,
// not with the window's OK.
SettingsPage {
    id: root

    required property MidiModel midi

    function load() {
        root.midi.refreshPorts()
    }

    pageId: "midi"
    title: qsTr("MIDI Controller")
    unavailable: !root.midi.available
    unavailableText: qsTr("MIDI controllers are not supported on this system yet.")

    SettingsGroup {
        title: qsTr("Controller")
        keywords: qsTr("midi port device usb pad fader knob")
        filter: root.filter
        SettingRow {
            label: qsTr("MIDI port")
            FlatCombo {
                id: portBox
                Layout.preferredWidth: 340
                model: [qsTr("None")].concat(root.midi.ports)
                currentIndex: root.midi.port.length > 0 ? root.midi.ports.indexOf(root.midi.port) + 1 : 0
                onActivated: index => root.midi.choosePort(index > 0 ? root.midi.ports[index - 1] : "")
            }
            IconButton {
                iconName: "refresh-cw"
                implicitWidth: 28
                implicitHeight: 28
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Look for controllers again")
                onClicked: root.midi.refreshPorts()
            }
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: root.midi.port.length === 0
                  ? qsTr("Choose the port of your controller. Without one, a virtual MIDI port works too: "
                         + "on a Mac the IAC Driver (Audio MIDI Setup), on Windows loopMIDI.")
                  : root.midi.portOpen ? qsTr("Connected. Last message: %1").arg(root.midi.lastMessage.length > 0 ? root.midi.lastMessage : qsTr("none yet"))
                                       : qsTr("Not plugged in: it is used as soon as it is there.")
            color: root.midi.port.length > 0 && !root.midi.portOpen ? Theme.warning : Theme.textDisabled
            font.pixelSize: Theme.fontSmall
        }
    }

    SettingsGroup {
        title: qsTr("Buttons and faders")
        keywords: qsTr("midi learn mapping cut auto preview fader mute channel master")
        filter: root.filter
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Click Learn, then press the button or move the fader on the controller. Faders and "
                       + "knobs need a control (CC); buttons can be notes or controls. Preview 1–9 are the "
                       + "inputs in the order of the Inputs panel, channels 1–8 the mixer's from the left.")
            color: Theme.textDisabled
            font.pixelSize: Theme.fontSmall
        }
        Repeater {
            model: root.midi.rows
            delegate: ColumnLayout {
                id: rowItem
                required property var modelData
                required property int index
                readonly property bool firstOfGroup: index === 0 || root.midi.rows[index - 1].group !== modelData.group

                Layout.fillWidth: true
                spacing: 2

                Text {
                    visible: rowItem.firstOfGroup
                    Layout.topMargin: rowItem.index === 0 ? 0 : 8
                    text: rowItem.modelData.group
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                    font.bold: true
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.spacing
                    Text {
                        Layout.preferredWidth: 170
                        text: rowItem.modelData.label
                        color: Theme.textPrimary
                        font.pixelSize: Theme.fontSmall
                    }
                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        text: rowItem.modelData.learning
                              ? (rowItem.modelData.continuous ? qsTr("Move the fader or knob…") : qsTr("Press the button…"))
                              : rowItem.modelData.trigger.length > 0 ? rowItem.modelData.trigger : "—"
                        color: rowItem.modelData.learning ? Theme.accent
                             : rowItem.modelData.trigger.length > 0 ? Theme.textPrimary : Theme.textDisabled
                        font.pixelSize: Theme.fontSmall
                    }
                    FlatButton {
                        implicitHeight: 24
                        Layout.preferredWidth: 78
                        enabled: root.midi.portOpen
                        accent: rowItem.modelData.learning
                        text: rowItem.modelData.learning ? qsTr("Cancel") : qsTr("Learn")
                        onClicked: rowItem.modelData.learning ? root.midi.cancelLearn() : root.midi.learn(rowItem.index)
                    }
                    IconButton {
                        iconName: "x"
                        implicitWidth: 24
                        implicitHeight: 24
                        enabled: rowItem.modelData.trigger.length > 0
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Remove this mapping")
                        onClicked: root.midi.clear(rowItem.index)
                    }
                }
            }
        }
        FlatButton {
            Layout.alignment: Qt.AlignLeft
            Layout.topMargin: 6
            implicitHeight: 28
            iconName: "trash-2"
            text: qsTr("Remove All Mappings…")
            enabled: root.midi.mappedCount > 0
            onClicked: confirmClear.open()
        }
    }

    FlatDialog {
        id: confirmClear
        title: qsTr("Remove All Mappings")
        modal: true
        width: 420
        anchors.centerIn: Overlay.overlay
        standardButtons: Dialog.Ok | Dialog.Cancel
        Component.onCompleted: standardButton(Dialog.Ok).text = qsTr("Remove")
        onAccepted: root.midi.clearAll()

        Text {
            anchors.fill: parent
            wrapMode: Text.WordWrap
            text: qsTr("Remove the mappings of all %n button(s) and fader(s)? The controller does nothing "
                       + "until they are learned again.", "", root.midi.mappedCount)
            color: Theme.textPrimary
            font.pixelSize: Theme.fontNormal
        }
    }
}
