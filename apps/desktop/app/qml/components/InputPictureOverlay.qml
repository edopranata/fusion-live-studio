import QtQuick

// Frame with handles over the Preview monitor: the sides stretch the picture, the corners
// resize it in its present shape, the middle moves it. Edges snap to the screen's edges.
// The arrow keys move it by one pixel of a 1080-line picture, with Shift by ten.
Item {
    id: root

    focus: true
    Component.onCompleted: forceActiveFocus()

    required property PictureEditorModel picture

    property rect start // at the beginning of a drag, in fractions of the screen

    function beginDrag() {
        start = Qt.rect(picture.x, picture.y, picture.width, picture.height)
    }
    function snapped(value) {
        if (Math.abs(value) < 0.015)
            return 0
        return Math.abs(value - 1) < 0.015 ? 1 : value
    }
    // h, v: -1 left/top edge, 1 right/bottom edge, 0 neither; dx, dy in pixels.
    function resize(h, v, dx, dy) {
        const smallest = 0.02
        let left = start.x, right = start.x + start.width
        let top = start.y, bottom = start.y + start.height
        if (h !== 0 && v !== 0) {
            // The corner follows the pointer along the axis it moved further on.
            const byWidth = (start.width + h * dx / width) / start.width
            const byHeight = (start.height + v * dy / height) / start.height
            const scale = Math.max(smallest / Math.min(start.width, start.height),
                                   Math.abs(byWidth - 1) > Math.abs(byHeight - 1) ? byWidth : byHeight)
            if (h < 0) left = right - start.width * scale
            else right = left + start.width * scale
            if (v < 0) top = bottom - start.height * scale
            else bottom = top + start.height * scale
        } else if (h < 0) {
            left = Math.min(right - smallest, snapped(left + dx / width))
        } else if (h > 0) {
            right = Math.max(left + smallest, snapped(right + dx / width))
        } else if (v < 0) {
            top = Math.min(bottom - smallest, snapped(top + dy / height))
        } else {
            bottom = Math.max(top + smallest, snapped(bottom + dy / height))
        }
        picture.setBox(left, top, right - left, bottom - top)
    }
    function move(dx, dy) {
        let x = start.x + dx / width
        let y = start.y + dy / height
        const right = snapped(x + start.width), bottom = snapped(y + start.height)
        x = snapped(x) === 0 ? 0 : right - start.width
        y = snapped(y) === 0 ? 0 : bottom - start.height
        picture.setBox(x, y, start.width, start.height)
    }

    // Steps in pixels of a 1080-line picture; the monitor has the picture's shape.
    function nudge(dx, dy) {
        if (width <= 0 || height <= 0)
            return
        picture.setBox(picture.x + dx * height / width / 1080, picture.y + dy / 1080,
                       picture.width, picture.height)
    }
    Keys.onPressed: event => {
        const step = event.modifiers & Qt.ShiftModifier ? 10 : 1
        switch (event.key) {
        case Qt.Key_Left: nudge(-step, 0); break
        case Qt.Key_Right: nudge(step, 0); break
        case Qt.Key_Up: nudge(0, -step); break
        case Qt.Key_Down: nudge(0, step); break
        default: return
        }
        event.accepted = true
    }

    Rectangle {
        id: box
        x: root.picture.x * root.width
        y: root.picture.y * root.height
        width: root.picture.width * root.width
        height: root.picture.height * root.height
        color: "transparent"
        border.width: 2
        border.color: Theme.accent

        HoverHandler { cursorShape: Qt.SizeAllCursor }
        DragHandler {
            target: null
            onActiveChanged: if (active) { root.forceActiveFocus(); root.beginDrag() }
            onTranslationChanged: if (active) root.move(translation.x, translation.y)
        }

        Repeater {
            model: [[-1, -1], [0, -1], [1, -1], [-1, 0], [1, 0], [-1, 1], [0, 1], [1, 1]]
            delegate: Item {
                id: handle
                required property var modelData
                readonly property int h: modelData[0]
                readonly property int v: modelData[1]
                // Larger than it looks, and always reachable inside the monitor.
                width: 24
                height: 24
                x: Math.max(-box.x, Math.min(root.width - box.x - width, (h + 1) / 2 * box.width - width / 2))
                y: Math.max(-box.y, Math.min(root.height - box.y - height, (v + 1) / 2 * box.height - height / 2))

                Rectangle {
                    anchors.centerIn: parent
                    width: 12
                    height: 12
                    radius: handle.h !== 0 && handle.v !== 0 ? 0 : 6
                    color: Theme.accent
                    border.color: "white"
                }
                HoverHandler {
                    cursorShape: handle.v === 0 ? Qt.SizeHorCursor : handle.h === 0 ? Qt.SizeVerCursor
                               : handle.h === handle.v ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
                }
                DragHandler {
                    target: null
                    onActiveChanged: if (active) { root.forceActiveFocus(); root.beginDrag() }
                    onTranslationChanged: if (active) root.resize(handle.h, handle.v, translation.x, translation.y)
                }
            }
        }
    }
}
