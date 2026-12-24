import QtQuick

// An icon of the interface (Lucide, resources/icons/lucide) in one colour, drawn sharp at
// its size on every screen.
Image {
    id: root

    // File name without .svg, e.g. "play".
    property string name
    property color color: Theme.textPrimary
    property real size: 14

    width: size
    height: size
    sourceSize: Qt.size(Math.ceil(size), Math.ceil(size))
    source: name.length > 0 ? "image://icon/" + name + "/" + String(root.color).slice(1) : ""
    fillMode: Image.PreserveAspectFit
    smooth: true
}
