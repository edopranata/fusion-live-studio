import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Picture settings of the selected PTZ camera (ONVIF imaging): image, white balance,
// exposure, backlight, wide dynamic range, day/night. Only what the camera offers is shown.
// A slider sends its value when it is let go; the camera keeps the settings.
ColumnLayout {
    id: root

    required property PtzViewModel ptz
    property bool connected: false

    // Settings grouped in the order the view model gives them: [{title, items}].
    readonly property var groups: {
        const result = []
        for (const setting of ptz.imageSettings) {
            if (result.length === 0 || result[result.length - 1].title !== setting.group)
                result.push({ title: setting.group, items: [] })
            result[result.length - 1].items.push(setting)
        }
        return result
    }

    spacing: Theme.spacing

    RowLayout {
        Layout.fillWidth: true
        Text {
            Layout.fillWidth: true
            text: qsTr("Stored in the camera. Hue, styles and noise reduction are only on the camera's own web page.")
            color: Theme.textDisabled
            font.pixelSize: Theme.fontSmall
            elide: Text.ElideRight
        }
        FlatButton {
            text: qsTr("Refresh")
            enabled: root.connected
            onClicked: root.ptz.refreshImageSettings()
            ToolTip.visible: hovered
            ToolTip.delay: 500
            ToolTip.text: qsTr("Read the settings from the camera again")
        }
    }

    Text {
        visible: root.groups.length === 0
        Layout.fillWidth: true
        Layout.fillHeight: true
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        wrapMode: Text.WordWrap
        text: root.connected ? qsTr("The camera offers no picture settings over ONVIF.")
                             : qsTr("Picture settings are available once the camera is connected.")
        color: Theme.textDisabled
        font.pixelSize: Theme.fontNormal
    }

    ScrollView {
        id: scroll
        visible: root.groups.length > 0
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        contentWidth: availableWidth

        Flow {
            width: scroll.availableWidth
            spacing: 2 * Theme.spacing

            Repeater {
                model: root.groups
                delegate: Rectangle {
                    id: group
                    required property var modelData
                    width: Math.max(260, (scroll.availableWidth - 2 * Theme.spacing) / 2 - 1)
                    height: groupColumn.implicitHeight + 2 * Theme.spacing
                    radius: Theme.radius
                    color: Theme.surface
                    border.color: Theme.border

                    ColumnLayout {
                        id: groupColumn
                        anchors.fill: parent
                        anchors.margins: Theme.spacing
                        spacing: 6

                        Text {
                            text: group.modelData.title.toUpperCase()
                            color: Theme.textSecondary
                            font.pixelSize: Theme.fontSmall
                            font.bold: true
                            font.letterSpacing: 1
                        }

                        Repeater {
                            model: group.modelData.items
                            delegate: RowLayout {
                                id: row
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: Theme.spacing
                                enabled: root.connected && modelData.enabled
                                opacity: enabled ? 1 : 0.45

                                Text {
                                    Layout.preferredWidth: 90
                                    text: row.modelData.label
                                    color: Theme.textSecondary
                                    font.pixelSize: Theme.fontSmall
                                    elide: Text.ElideRight
                                }
                                FlatCombo {
                                    visible: row.modelData.kind === "choice"
                                    Layout.fillWidth: true
                                    model: row.modelData.choices ?? []
                                    textRole: "label"
                                    valueRole: "value"
                                    currentIndex: indexOfValue(row.modelData.choice ?? "")
                                    onActivated: root.ptz.setImageSetting(row.modelData.key, currentValue)
                                }
                                MiniSlider {
                                    id: slider
                                    visible: row.modelData.kind === "range"
                                    Layout.fillWidth: true
                                    trackColor: Theme.background
                                    from: row.modelData.min ?? 0
                                    to: row.modelData.max ?? 1
                                    stepSize: row.modelData.step ?? 1
                                    value: row.modelData.value ?? 0
                                    onPressedChanged: if (!pressed) root.ptz.setImageSetting(row.modelData.key, value)
                                }
                                Text {
                                    visible: row.modelData.kind === "range"
                                    Layout.preferredWidth: 44
                                    horizontalAlignment: Text.AlignRight
                                    text: slider.stepSize < 1 ? slider.value.toFixed(1) : Math.round(slider.value)
                                    color: Theme.textPrimary
                                    font.pixelSize: Theme.fontSmall
                                    font.family: Theme.monoFont
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
