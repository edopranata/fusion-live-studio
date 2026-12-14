import QtQuick

// Layer boxes drawn over the Preview monitor while a scene is on Preview. Click selects a
// layer; dragging moves it, the corner handle resizes it. Geometry is written to the
// scene editor model, which updates the running scene live; the boxes follow the model.
Item {
    id: root

    required property SceneEditorModel editor

    Repeater {
        model: root.editor

        delegate: Item {
            id: box

            required property var model
            required property int index

            readonly property bool selected: model.selected
            // Geometry at the start of a drag, in canvas fractions.
            property real startX
            property real startY
            property real startWidth
            property real startHeight

            x: model.layerX * root.width
            y: model.layerY * root.height
            width: model.layerWidth * root.width
            height: model.layerHeight * root.height
            // Row 0 is the top layer.
            z: root.editor.count - index
            visible: model.layerVisible

            function beginDrag() {
                startX = model.layerX
                startY = model.layerY
                startWidth = model.layerWidth
                startHeight = model.layerHeight
                root.editor.selectedLayerId = model.layerId
            }

            Rectangle {
                anchors.fill: parent
                color: "transparent"
                border.width: box.selected ? 2 : 1
                border.color: box.selected ? Theme.accent : Qt.rgba(1, 1, 1, 0.35)
            }

            Text {
                visible: box.selected
                x: 4
                y: 2
                width: Math.max(0, parent.width - 8)
                elide: Text.ElideRight
                text: box.model.sourceName
                color: "white"
                style: Text.Outline
                styleColor: "black"
                font.pixelSize: Theme.fontSmall
            }

            DragHandler {
                id: moveHandler
                target: null
                enabled: box.selected
                onActiveChanged: if (active) box.beginDrag()
                onTranslationChanged: {
                    if (!active)
                        return
                    root.editor.setGeometry(box.model.layerId,
                                            box.startX + translation.x / root.width,
                                            box.startY + translation.y / root.height,
                                            box.startWidth, box.startHeight)
                }
            }

            TapHandler {
                onTapped: root.editor.selectedLayerId = box.model.layerId
            }

            // Resize handle (bottom-right corner).
            Rectangle {
                visible: box.selected
                width: 12
                height: 12
                x: parent.width - width / 2
                y: parent.height - height / 2
                color: Theme.accent
                border.color: "white"

                DragHandler {
                    target: null
                    cursorShape: Qt.SizeFDiagCursor
                    onActiveChanged: if (active) box.beginDrag()
                    onTranslationChanged: {
                        if (!active)
                            return
                        root.editor.setGeometry(box.model.layerId, box.startX, box.startY,
                                                box.startWidth + translation.x / root.width,
                                                box.startHeight + translation.y / root.height)
                    }
                }
            }
        }
    }
}
