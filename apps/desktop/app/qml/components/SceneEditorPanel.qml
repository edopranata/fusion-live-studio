import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Editor of the scene on Preview: layer list (top layer first) and the properties of the
// selected layer. Changes apply live to the running scene.
Panel {
    id: root

    required property SceneEditorModel editor
    // With an input instead of a scene on Preview, the panel edits the input's picture.
    required property PictureEditorModel picture

    title: root.editor.active ? qsTr("Scene Editor — %1").arg(root.editor.sceneName)
         : root.picture.active ? qsTr("Picture — %1").arg(root.picture.inputName) : qsTr("Scene Editor")

    InputPicturePane {
        anchors.fill: parent
        anchors.margins: Theme.spacing
        visible: !root.editor.active && root.picture.active
        picture: root.picture
    }

    Text {
        anchors.centerIn: parent
        visible: !root.editor.active && !root.picture.active
        width: parent.width - 4 * Theme.spacing
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        text: qsTr("Put an input on Preview to adjust its picture, or a scene to edit its layers.")
        color: Theme.textDisabled
        font.pixelSize: Theme.fontNormal
    }

    // Wide: layer list on the left, properties on the right. Narrow (< 460 px): the
    // layer list sits above the properties.
    GridLayout {
        id: body
        readonly property bool narrow: width < 460

        anchors.fill: parent
        anchors.margins: Theme.spacing
        columns: narrow ? 1 : 3
        rowSpacing: Theme.spacing
        columnSpacing: Theme.spacing
        visible: root.editor.active

        // ------------------------------------------------------------ Layers
        ColumnLayout {
            Layout.preferredWidth: body.narrow ? -1 : 180
            Layout.maximumWidth: body.narrow ? Number.POSITIVE_INFINITY : 180
            Layout.fillWidth: body.narrow
            Layout.fillHeight: !body.narrow
            // Narrow: the list shows up to three rows and scrolls beyond that.
            Layout.preferredHeight: body.narrow ? 30 + Math.min(Math.max(layerList.contentHeight, 26), 3 * 28) : -1
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 4

                FlatButton {
                    id: addLayerButton
                    Layout.fillWidth: true
                    accent: true
                    text: qsTr("+ Add Layer")
                    enabled: root.editor.sources.length > 0
                    onClicked: sourceMenu.popup(addLayerButton, 0, addLayerButton.height)
                }
                FlatButton {
                    iconName: "chevron-up"
                    enabled: root.editor.selectedRow > 0
                    onClicked: root.editor.moveLayer(root.editor.selectedLayerId, 1)
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Move layer up")
                }
                FlatButton {
                    iconName: "chevron-down"
                    enabled: root.editor.selectedRow >= 0 && root.editor.selectedRow < root.editor.count - 1
                    onClicked: root.editor.moveLayer(root.editor.selectedLayerId, -1)
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Move layer down")
                }
                FlatButton {
                    iconName: "x"
                    enabled: root.editor.selectedRow >= 0
                    onClicked: root.editor.removeLayer(root.editor.selectedLayerId)
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Remove layer")
                }
            }

            ListView {
                id: layerList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 2
                model: root.editor
                boundsBehavior: Flickable.StopAtBounds

                delegate: Rectangle {
                    id: layerRow
                    required property var model
                    width: layerList.width
                    height: 26
                    radius: Theme.radius
                    color: layerRow.model.selected ? Qt.rgba(0.24, 0.545, 0.992, 0.22)
                         : rowHover.hovered ? Theme.surfaceHover : Theme.surfaceRaised
                    border.color: layerRow.model.selected ? Theme.accent : "transparent"

                    HoverHandler { id: rowHover }
                    TapHandler {
                        onTapped: root.editor.selectedLayerId = layerRow.model.layerId
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 4
                        anchors.rightMargin: Theme.spacing
                        spacing: 6

                        SmallCheck {
                            checked: layerRow.model.layerVisible
                            onToggled: root.editor.setLayerProperty(layerRow.model.layerId, "visible", checked)
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Visible")
                        }
                        Text {
                            Layout.fillWidth: true
                            text: layerRow.model.sourceName
                            color: layerRow.model.layerVisible ? Theme.textPrimary : Theme.textDisabled
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                    }
                }

                Text {
                    anchors.centerIn: parent
                    visible: layerList.count === 0
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: qsTr("Empty scene. Add an input as a layer.")
                    color: Theme.textDisabled
                    font.pixelSize: Theme.fontSmall
                }
            }
        }

        Rectangle {
            Layout.preferredWidth: 1
            Layout.preferredHeight: 1
            Layout.fillWidth: body.narrow
            Layout.fillHeight: !body.narrow
            color: Theme.border
        }

        // -------------------------------------------------------- Properties
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Text {
                anchors.centerIn: parent
                visible: root.editor.selectedRow < 0
                text: qsTr("Select a layer")
                color: Theme.textDisabled
                font.pixelSize: Theme.fontSmall
            }

            // One property pane per layer; only the selected one is shown. Panes stay
            // alive while values change, so controls keep their interaction state.
            Repeater {
                model: root.editor

                delegate: ScrollView {
                    id: pane
                    required property var model
                    anchors.fill: parent
                    visible: model.selected
                    contentWidth: availableWidth
                    clip: true

                    function set(name, value) {
                        root.editor.setLayerProperty(pane.model.layerId, name, value)
                    }

                    ColumnLayout {
                        width: pane.availableWidth - 10 // room for the scroll bar
                        spacing: 6

                        SectionLabel { text: qsTr("LAYOUT") }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 4
                            Repeater {
                                model: [
                                    { preset: "full", label: qsTr("Full") },
                                    { preset: "pip-top-left", label: "PiP ↖" },
                                    { preset: "pip-top-right", label: "PiP ↗" },
                                    { preset: "pip-bottom-left", label: "PiP ↙" },
                                    { preset: "pip-bottom-right", label: "PiP ↘" },
                                    { preset: "left-half", label: qsTr("Left") },
                                    { preset: "right-half", label: qsTr("Right") }
                                ]
                                delegate: FlatButton {
                                    required property var modelData
                                    text: modelData.label
                                    implicitWidth: 48
                                    implicitHeight: 22
                                    leftPadding: 4
                                    rightPadding: 4
                                    onClicked: root.editor.applyPreset(pane.model.layerId, modelData.preset)
                                }
                            }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: pane.availableWidth < 260 ? 1 : 2
                            columnSpacing: Theme.spacing
                            rowSpacing: 4
                            PercentField { label: "X"; value: pane.model.layerX; from: -200; to: 300; onEdited: v => pane.set("x", v) }
                            PercentField { label: "Y"; value: pane.model.layerY; from: -200; to: 300; onEdited: v => pane.set("y", v) }
                            PercentField { label: qsTr("W"); value: pane.model.layerWidth; from: 1; to: 400; onEdited: v => pane.set("width", v) }
                            PercentField { label: qsTr("H"); value: pane.model.layerHeight; from: 1; to: 400; onEdited: v => pane.set("height", v) }
                        }

                        PropertySlider {
                            label: qsTr("Opacity")
                            value: pane.model.opacity
                            resetValue: 1
                            onMoved: v => pane.set("opacity", v)
                        }

                        PanelDivider {}
                        SectionLabel { text: qsTr("CROP") }
                        PropertySlider { label: qsTr("Left"); to: 0.95; value: pane.model.cropLeft; onMoved: v => pane.set("cropLeft", v) }
                        PropertySlider { label: qsTr("Right"); to: 0.95; value: pane.model.cropRight; onMoved: v => pane.set("cropRight", v) }
                        PropertySlider { label: qsTr("Top"); to: 0.95; value: pane.model.cropTop; onMoved: v => pane.set("cropTop", v) }
                        PropertySlider { label: qsTr("Bottom"); to: 0.95; value: pane.model.cropBottom; onMoved: v => pane.set("cropBottom", v) }

                        PanelDivider {}
                        RowLayout {
                            Layout.fillWidth: true
                            SectionLabel { text: qsTr("CHROMA KEY") }
                            Item { Layout.fillWidth: true }
                            ToggleSwitch {
                                checked: pane.model.chromaEnabled
                                onToggled: pane.set("chromaEnabled", checked)
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            enabled: pane.model.chromaEnabled
                            opacity: enabled ? 1 : 0.5
                            spacing: 4
                            FlatCombo {
                                Layout.fillWidth: true
                                model: [
                                    { value: "green", text: qsTr("Green") },
                                    { value: "blue", text: qsTr("Blue") },
                                    { value: "custom", text: qsTr("Custom") }
                                ]
                                textRole: "text"
                                valueRole: "value"
                                currentIndex: indexOfValue(pane.model.chromaColor)
                                onActivated: pane.set("chromaColor", currentValue)
                            }
                            Rectangle {
                                Layout.preferredWidth: 84
                                Layout.preferredHeight: 24
                                visible: pane.model.chromaColor === "custom"
                                radius: Theme.radius
                                color: Theme.background
                                border.color: colorInput.activeFocus ? Theme.accent : Theme.border

                                Rectangle {
                                    id: swatch
                                    x: 5
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 14
                                    height: 14
                                    radius: 3
                                    color: pane.model.customColor
                                    border.color: Theme.border
                                }
                                TextInput {
                                    id: colorInput
                                    anchors.left: swatch.right
                                    anchors.right: parent.right
                                    anchors.leftMargin: 5
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: pane.model.customColor
                                    color: Theme.textPrimary
                                    font.pixelSize: Theme.fontSmall
                                    selectByMouse: true
                                    maximumLength: 7
                                    validator: RegularExpressionValidator { regularExpression: /#[0-9a-fA-F]{0,6}/ }
                                    onEditingFinished: if (/^#[0-9a-fA-F]{6}$/.test(text)) pane.set("customColor", text)
                                }
                            }
                        }
                        PropertySlider {
                            enabled: pane.model.chromaEnabled
                            label: qsTr("Similarity")
                            from: 1
                            to: 90
                            stepSize: 1
                            percent: false
                            value: pane.model.similarity
                            onMoved: v => pane.set("similarity", v)
                        }
                        PropertySlider {
                            enabled: pane.model.chromaEnabled
                            label: qsTr("Smoothness")
                            from: 0
                            to: 64
                            stepSize: 0.5
                            percent: false
                            value: pane.model.smoothness
                            onMoved: v => pane.set("smoothness", v)
                        }
                        Item { Layout.preferredHeight: 4 }
                    }
                }
            }
        }
    }

    FlatMenu {
        id: sourceMenu
        Instantiator {
            model: root.editor.sources
            delegate: IconMenuItem {
                required property var modelData
                text: modelData.name
                onTriggered: root.editor.addLayer(modelData.id)
            }
            onObjectAdded: (index, object) => sourceMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => sourceMenu.removeItem(object)
        }
    }
}
