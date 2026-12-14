import QtQuick
import QtQuick.Layouts

// Video monitor frame (Preview / Program) with a tally-coloured border.
// Video is pushed into videoSink by the application (see InputListModel).
Panel {
    id: root

    property color tallyColor: Theme.idle
    property real aspectRatio: 16 / 9
    property string statusText: qsTr("No source")
    property bool hasSource: false
    // Crop, stretch and position of the picture (PictureEditorModel.placement), or null.
    property var placement: null
    // Drawn over the picture, sized to it (e.g. scene layer boxes on Preview).
    property Component overlay: null
    // Shown under the picture (e.g. clip transport on Preview); null hides it.
    property Component footer: null
    readonly property alias videoSink: output.videoSink

    // Height at which the picture fills the given width without bands around it.
    function heightForWidth(w) {
        const picture = (w - 2 - 2 * Theme.spacing) / aspectRatio
        const below = footerLoader.active ? footerLoader.implicitHeight + Theme.spacing : 0
        return Math.ceil(picture + Theme.headerHeight + 2 + 2 * Theme.spacing + below)
    }

    Item {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: footerLoader.active ? footerLoader.top : parent.bottom
        anchors.margins: Theme.spacing

        Rectangle {
            id: screen
            anchors.centerIn: parent
            width: Math.min(parent.width, parent.height * root.aspectRatio)
            height: width / root.aspectRatio
            color: "black"

            PlacedVideo {
                id: output
                anchors.fill: parent
                anchors.margins: 2
                placement: root.placement
                visible: root.hasSource
            }

            Text {
                anchors.centerIn: parent
                visible: !root.hasSource
                text: root.statusText
                color: Theme.textDisabled
                font.pixelSize: Theme.fontNormal
            }

            Rectangle {
                anchors.fill: parent
                color: "transparent"
                border.color: root.tallyColor
                border.width: 2
            }

            Loader {
                anchors.fill: parent
                anchors.margins: 2
                active: root.overlay !== null
                sourceComponent: root.overlay
            }
        }
    }

    Loader {
        id: footerLoader
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.spacing
        active: root.footer !== null
        sourceComponent: root.footer
    }
}
