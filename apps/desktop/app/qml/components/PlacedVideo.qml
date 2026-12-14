import QtQuick
import QtQuick.Effects
import QtMultimedia

// Video shown where an input's picture placement says (see PictureEditorModel.placement):
// cropped, stretched, moved and styled (border, round corners, shadow, opacity, mirror),
// as the program output draws it. Without one the whole picture is shown, with bars.
Item {
    id: root

    property var placement: null
    readonly property alias videoSink: output.videoSink

    // Monitor pixels per pixel of a 1080-line picture, the unit of the style's sizes.
    readonly property real unit: height / 1080
    readonly property real radius: placement
                                   ? Math.min(placement.cornerRadius * unit, box.width / 2, box.height / 2) : 0
    readonly property real border: placement && placement.borderWidth > 0
                                   ? Math.max(1, placement.borderWidth * unit) : 0
    readonly property real shadow: placement && placement.shadow > 0 ? Math.max(1, placement.shadow * unit) : 0

    clip: placement !== null

    // The shadow: a soft dark copy of the outline, below and to the right.
    Rectangle {
        id: shadowShape
        x: box.x + Math.max(1, root.shadow / 2)
        y: box.y + Math.max(1, root.shadow / 2)
        width: box.width
        height: box.height
        radius: root.radius
        color: "#99000000"
        visible: false
    }
    MultiEffect {
        visible: root.shadow > 0
        source: shadowShape
        anchors.fill: shadowShape
        autoPaddingEnabled: true
        blurEnabled: true
        blurMax: 64
        blur: Math.min(1, root.shadow / 32)
        opacity: box.opacity
    }

    Item {
        id: box
        x: root.placement ? root.placement.x * root.width : 0
        y: root.placement ? root.placement.y * root.height : 0
        width: root.placement ? root.placement.width * root.width : root.width
        height: root.placement ? root.placement.height * root.height : root.height
        opacity: root.placement ? root.placement.opacity : 1
        // Round corners: the box is drawn through a mask of its outline.
        layer.enabled: root.radius > 0
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: outline
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }

        Item {
            anchors.fill: parent
            clip: root.placement !== null
            transform: Scale {
                origin.x: box.width / 2
                xScale: root.placement && root.placement.mirror ? -1 : 1
            }

            VideoOutput {
                id: output
                width: root.placement ? box.width / root.placement.sourceWidth : box.width
                height: root.placement ? box.height / root.placement.sourceHeight : box.height
                x: root.placement ? -root.placement.sourceX * width : 0
                y: root.placement ? -root.placement.sourceY * height : 0
                fillMode: root.placement ? VideoOutput.Stretch : VideoOutput.PreserveAspectFit
            }
        }
        // The border lies inside the box.
        Rectangle {
            anchors.fill: parent
            visible: root.border > 0
            color: "transparent"
            radius: root.radius
            border.width: root.border
            border.color: root.placement ? root.placement.borderColor : "white"
        }
    }
    Rectangle {
        id: outline
        width: box.width
        height: box.height
        radius: root.radius
        visible: false
        layer.enabled: true
    }
}
