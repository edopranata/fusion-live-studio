import QtQuick
import QtMultimedia

// Frame over the picture of the Text Editor: dragging it puts the text anywhere. It keeps
// the text inside the picture and snaps to the middle and the edges (hold Alt to not snap).
// After a click on it the arrow keys move the text by one pixel, with Shift by ten.
Item {
    id: root

    property var values: ({})
    property bool ticker: false // full width: only moves up and down
    property bool running: false
    // Changes wait for Apply: the running text stays where it is, so a copy moves instead.
    property bool waiting: false
    readonly property alias copySink: copy.videoSink // gets the same frames as the picture
    property var readBox // function: the box of the page now, fractions of the picture
    // pos_x and pos_y of the text input, see application/text_input.h.
    signal moved(int x, int y)

    property rect box: Qt.rect(0, 0, 0, 0)
    // The side or middle that pos_x stands for, as in text_page.html.
    readonly property real part: values.align === "left" ? 0 : values.align === "right" ? 1 : 0.5
    // A position of the user's own is known before the page shows it (or before Apply).
    readonly property bool custom: values.position === "custom"
    readonly property real boxX: ticker ? box.x
        : custom ? inside((values.pos_x ?? 0) / 10000 - box.width * part, box.width)
        : waiting ? preset(["left", "center", "right"], 1, box.width, width > 0 ? height / width : 1) : box.x
    readonly property real boxY: custom ? inside((values.pos_y ?? 0) / 10000 - box.height / 2, box.height)
        : waiting ? preset(["top", "middle", "bottom"], 0, box.height, 1) : box.y

    readonly property bool displaced: waiting && box.width > 0
        && (Math.abs(boxX - box.x) * width > 1 || Math.abs(boxY - box.y) * height > 1)

    // One of the nine fixed places, as text_page.html puts it; perHeight turns parts of the
    // height into parts of this side.
    function preset(sides, index, size, perHeight) {
        const margin = (values.margin ?? 0) / 1080 * perHeight
        const side = sides.indexOf((values.position ?? "middle-center").split("-")[index])
        return side === 0 ? margin : side === 2 ? 1 - size - margin : (1 - size) / 2
    }
    function inside(value, size) { return Math.max(0, Math.min(1 - size, value)) }
    // Start, middle or end of the box to the start, middle or end of the picture.
    function snapped(value, size, pixels) {
        const places = [0, (1 - size) / 2, 1 - size]
        for (const place of places) {
            if (Math.abs(value - place) * pixels < 7)
                return place
        }
        return value
    }

    function place(x, y) {
        moved(ticker ? 5000 : Math.round((x + box.width * part) * 10000), Math.round((y + box.height / 2) * 10000))
    }
    // Steps in pixels of a 1080-line picture, like the sizes in the form.
    function nudge(dx, dy) {
        if (box.width > 0)
            place(inside(boxX + dx * height / width / 1080, box.width), inside(boxY + dy / 1080, box.height))
    }
    Keys.onPressed: event => {
        const step = event.modifiers & Qt.ShiftModifier ? 10 : 1
        switch (event.key) {
        case Qt.Key_Left: if (!ticker) nudge(-step, 0); break
        case Qt.Key_Right: if (!ticker) nudge(step, 0); break
        case Qt.Key_Up: nudge(0, -step); break
        case Qt.Key_Down: nudge(0, step); break
        default: return
        }
        event.accepted = true
    }

    Timer {
        interval: 100
        repeat: true
        running: root.running
        triggeredOnStart: true
        onTriggered: {
            const now = root.readBox()
            if (now.x !== root.box.x || now.y !== root.box.y || now.width !== root.box.width || now.height !== root.box.height)
                root.box = now
        }
    }

    // The text's present place is covered with what a transparent picture shows there.
    Rectangle {
        visible: root.displaced
        x: root.box.x * root.width
        y: root.box.y * root.height
        width: root.box.width * root.width
        height: root.box.height * root.height
        color: "black"
    }
    Item {
        visible: root.displaced
        clip: true
        x: root.boxX * root.width
        y: root.boxY * root.height
        width: root.box.width * root.width
        height: root.box.height * root.height
        VideoOutput {
            id: copy
            x: -root.box.x * root.width
            y: -root.box.y * root.height
            width: root.width
            height: root.height
            fillMode: VideoOutput.Stretch
        }
    }

    // The middle of the picture, while the text is on it.
    Rectangle {
        visible: area.dragging && !root.ticker && Math.abs(root.boxX + root.box.width / 2 - 0.5) < 0.0005
        x: root.width / 2
        width: 1
        height: root.height
        color: Theme.accent
    }
    Rectangle {
        visible: area.dragging && Math.abs(root.boxY + root.box.height / 2 - 0.5) < 0.0005
        y: root.height / 2
        width: root.width
        height: 1
        color: Theme.accent
    }

    Rectangle {
        visible: root.box.width > 0 && root.box.height > 0
        x: root.boxX * root.width
        y: root.boxY * root.height
        width: root.box.width * root.width
        height: root.box.height * root.height
        color: "transparent"
        border.width: root.activeFocus ? 2 : 1
        border.color: root.activeFocus || area.containsMouse || area.dragging ? Theme.accent : Qt.rgba(1, 1, 1, 0.35)
    }
    MouseArea {
        id: area
        objectName: "textPositionArea"
        property bool dragging: false
        property point from
        property point start
        // Small texts stay easy to take hold of.
        x: root.boxX * root.width - 4
        y: root.boxY * root.height - 4
        width: root.box.width * root.width + 8
        height: root.box.height * root.height + 8
        visible: root.box.width > 0 && root.box.height > 0
        hoverEnabled: true
        preventStealing: true
        cursorShape: root.ticker ? Qt.SizeVerCursor : Qt.SizeAllCursor
        onPressed: mouse => {
            root.forceActiveFocus()
            from = mapToItem(root, mouse.x, mouse.y)
            start = Qt.point(root.boxX, root.boxY)
        }
        onPositionChanged: mouse => {
            if (!pressed)
                return
            const at = mapToItem(root, mouse.x, mouse.y) // the area itself moves along
            if (!dragging && Math.hypot(at.x - from.x, at.y - from.y) < 3)
                return
            dragging = true
            let x = root.inside(start.x + (at.x - from.x) / root.width, root.box.width)
            let y = root.inside(start.y + (at.y - from.y) / root.height, root.box.height)
            if (!(mouse.modifiers & Qt.AltModifier)) {
                x = root.snapped(x, root.box.width, root.width)
                y = root.snapped(y, root.box.height, root.height)
            }
            root.place(x, y)
        }
        onReleased: dragging = false
        onCanceled: dragging = false
    }
}
