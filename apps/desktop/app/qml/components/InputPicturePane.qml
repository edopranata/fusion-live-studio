import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// How the picture of the input on Preview fills the screen: presets, position and size,
// crop. "Adjust on Preview" shows the frame with its handles on the Preview monitor.
ScrollView {
    id: root

    required property PictureEditorModel picture

    contentWidth: availableWidth

    function positionText(position) {
        switch (position) {
        case "full": return qsTr("Full picture")
        case "top-left": return qsTr("Top left")
        case "top-right": return qsTr("Top right")
        case "bottom-left": return qsTr("Bottom left")
        case "bottom-right": return qsTr("Bottom right")
        default: return position
        }
    }
    clip: true

    ColumnLayout {
        width: root.availableWidth - 10 // room for the scroll bar
        spacing: 6

        // On a Program layer at a fixed position, the size and place set here do not count.
        readonly property bool layerIgnoresPlace: root.picture.layer > 0 && root.picture.layerPosition !== "auto"
        Text {
            Layout.fillWidth: true
            visible: root.picture.onProgram
            wrapMode: Text.WordWrap
            text: parent.layerIgnoresPlace
                  ? qsTr("On layer %1 as %2: there only the crop set here counts, not the size and place.")
                    .arg(root.picture.layer).arg(root.positionText(root.picture.layerPosition))
                  : qsTr("This input is on Program: changes are seen at once.")
            color: Theme.warning
            font.pixelSize: Theme.fontSmall
        }
        FlatButton {
            visible: parent.layerIgnoresPlace
            text: qsTr("Show it on the layer as placed here")
            implicitHeight: 24
            onClicked: root.picture.useOnLayer()
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Sets the layer position to \"As on Preview\" (right-click on the input → Layer Position)")
        }
        SectionLabel { text: qsTr("PICTURE") }
        Flow {
            Layout.fillWidth: true
            spacing: 4
            Repeater {
                model: [
                    { preset: "fit", label: qsTr("Fit"), tip: qsTr("The whole picture, with black bars if its shape differs") },
                    { preset: "fill", label: qsTr("Fill"), tip: qsTr("No bars and no distortion: the overhanging edges are cut off") },
                    { preset: "stretch", label: qsTr("Stretch"), tip: qsTr("The whole picture pulled over the whole screen") }
                ]
                delegate: FlatButton {
                    required property var modelData
                    text: modelData.label
                    accent: root.picture.fit === modelData.preset
                    implicitWidth: 64
                    implicitHeight: 24
                    leftPadding: 4
                    rightPadding: 4
                    onClicked: root.picture.applyPreset(modelData.preset)
                    ToolTip.visible: hovered
                    ToolTip.text: modelData.tip
                }
            }
            FlatButton {
                text: root.picture.adjusting ? qsTr("Done") : qsTr("Adjust on Preview")
                accent: root.picture.adjusting
                implicitHeight: 24
                onClicked: root.picture.adjusting = !root.picture.adjusting
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Drag the sides to stretch, the corners to resize, the middle to move. "
                                   + "The arrow keys move it by one pixel, with Shift by ten.")
            }
            FlatButton {
                text: qsTr("Reset")
                enabled: !root.picture.isDefault
                implicitHeight: 24
                onClicked: root.picture.reset()
            }
        }

        GridLayout {
            Layout.fillWidth: true
            columns: root.availableWidth < 260 ? 1 : 2
            columnSpacing: Theme.spacing
            rowSpacing: 4
            PercentField { label: "X"; value: root.picture.x; from: -200; to: 300; onEdited: v => root.picture.setBox(v, root.picture.y, root.picture.width, root.picture.height) }
            PercentField { label: "Y"; value: root.picture.y; from: -200; to: 300; onEdited: v => root.picture.setBox(root.picture.x, v, root.picture.width, root.picture.height) }
            PercentField { label: qsTr("W"); value: root.picture.width; from: 1; to: 400; onEdited: v => root.picture.setBox(root.picture.x, root.picture.y, v, root.picture.height) }
            PercentField { label: qsTr("H"); value: root.picture.height; from: 1; to: 400; onEdited: v => root.picture.setBox(root.picture.x, root.picture.y, root.picture.width, v) }
        }

        PanelDivider {}
        SectionLabel { text: qsTr("CROP") }
        PropertySlider { label: qsTr("Left"); to: 0.95; value: root.picture.cropLeft; onMoved: v => root.picture.setCrop("left", v) }
        PropertySlider { label: qsTr("Right"); to: 0.95; value: root.picture.cropRight; onMoved: v => root.picture.setCrop("right", v) }
        PropertySlider { label: qsTr("Top"); to: 0.95; value: root.picture.cropTop; onMoved: v => root.picture.setCrop("top", v) }
        PropertySlider { label: qsTr("Bottom"); to: 0.95; value: root.picture.cropBottom; onMoved: v => root.picture.setCrop("bottom", v) }

        PanelDivider {}
        RowLayout {
            Layout.fillWidth: true
            SectionLabel { text: qsTr("STYLE") }
            Item { Layout.fillWidth: true }
            FlatButton {
                text: qsTr("Reset")
                enabled: !root.picture.styleIsDefault
                implicitHeight: 22
                onClicked: root.picture.resetStyle()
            }
        }
        // Sizes are pixels of a 1080-line picture, like the sizes of texts.
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacing
            StyleLabel { text: qsTr("Border") }
            Stepper {
                from: 0; to: 40; suffix: " px"
                value: root.picture.borderWidth
                onEdited: v => root.picture.setStyle("borderWidth", v)
            }
            Rectangle {
                implicitWidth: 24
                implicitHeight: 24
                radius: Theme.radius
                color: root.picture.borderColor
                border.color: Theme.border
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        borderColorDialog.selectedColor = root.picture.borderColor
                        borderColorDialog.open()
                    }
                }
                ToolTip.visible: colorHover.hovered
                ToolTip.text: qsTr("Border colour %1").arg(root.picture.borderColor)
                HoverHandler { id: colorHover }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacing
            StyleLabel { text: qsTr("Rounded") }
            Stepper {
                from: 0; to: 540; suffix: " px"
                value: root.picture.cornerRadius
                onEdited: v => root.picture.setStyle("cornerRadius", v)
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacing
            StyleLabel { text: qsTr("Shadow") }
            Stepper {
                from: 0; to: 60; suffix: " px"
                value: root.picture.shadow
                onEdited: v => root.picture.setStyle("shadow", v)
                ToolTip.visible: shadowHover.hovered
                ToolTip.text: qsTr("Softness of the shadow below and to the right. It shows over other pictures (Program layers); on Program alone the background is black.")
                HoverHandler { id: shadowHover }
            }
        }
        PropertySlider {
            label: qsTr("Opacity")
            value: root.picture.opacity
            resetValue: 1
            onMoved: v => root.picture.setStyle("opacity", v)
        }
        SmallCheck {
            text: qsTr("Mirror (left and right swapped)")
            checked: root.picture.mirror
            onToggled: root.picture.setStyle("mirror", checked)
        }

        // Live sources arrive at different times (a USB camera ahead of an IP camera): the
        // faster ones wait, picture and sound together.
        PanelDivider { visible: root.picture.delayAvailable }
        SectionLabel { text: qsTr("TIMING"); visible: root.picture.delayAvailable }
        RowLayout {
            visible: root.picture.delayAvailable
            Layout.fillWidth: true
            spacing: Theme.spacing
            StyleLabel { text: qsTr("Delay") }
            Stepper {
                from: 0; to: 500; stepSize: 10; suffix: " ms"
                value: root.picture.delayMs
                onEdited: v => root.picture.setDelayMs(v)
                ToolTip.visible: delayHover.hovered
                ToolTip.text: qsTr("Holds this source's picture and its sound back, to line up with slower sources. Set for every input of the same camera.")
                HoverHandler { id: delayHover }
            }
        }
        // A camera whose microphone arrives later than its picture: only the picture waits.
        RowLayout {
            visible: root.picture.delayAvailable && root.picture.soundLateAvailable
            Layout.fillWidth: true
            spacing: Theme.spacing
            StyleLabel { text: qsTr("Sound late") }
            Stepper {
                from: 0; to: 500; stepSize: 10; suffix: " ms"
                value: root.picture.soundLateMs
                onEdited: v => root.picture.setSoundLateMs(v)
                ToolTip.visible: soundLateHover.hovered
                ToolTip.text: qsTr("Sound is late by this much: holds this source's picture back alone, so picture and sound meet again.")
                HoverHandler { id: soundLateHover }
            }
        }
        Item { Layout.preferredHeight: 4 }
    }

    component StyleLabel: Text {
        Layout.preferredWidth: 64
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSmall
    }

    ColorDialog {
        id: borderColorDialog
        title: qsTr("Border Colour")
        onAccepted: root.picture.setStyle("borderColor", "#" + [selectedColor.r, selectedColor.g, selectedColor.b]
                                          .map(c => Math.round(c * 255).toString(16).padStart(2, "0")).join(""))
    }
}
