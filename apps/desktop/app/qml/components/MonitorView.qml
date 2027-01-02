import QtQuick
import QtQuick.Layouts

// Video monitor frame (Preview / Program) with a tally-coloured border.
// Video is pushed into videoSink by the application (see InputListModel).
Panel {
    id: root

    property color tallyColor: Theme.idle
    // Label in the picture's top-left corner, in the tally colour ("PREVIEW", "PROGRAM").
    property string badge
    property real aspectRatio: 16 / 9
    property string statusText: qsTr("No source")
    property bool hasSource: false
    // An input seen here lost its device or failed (lines of "<name>: <why>"): a warning
    // over the picture, so a frozen last picture is not taken for a live one. The operator's
    // monitor only; the output is not changed.
    property string problemText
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
                id: problemBanner
                visible: root.problemText.length > 0
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 2
                height: problemLabel.implicitHeight + 10
                color: "#d0b00020"
                Text {
                    id: problemLabel
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    verticalAlignment: Text.AlignVCenter
                    leftPadding: 18
                    text: qsTr("NO LIVE PICTURE") + " — " + root.problemText.split("\n").join(" · ")
                    color: "white"
                    font.pixelSize: Theme.fontSmall
                    font.bold: true
                    elide: Text.ElideRight
                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "triangle-alert"
                        size: 12
                        color: "white"
                    }
                }
                // Blinks slowly while it lasts, to be noticed during a show.
                SequentialAnimation on opacity {
                    running: problemBanner.visible
                    loops: Animation.Infinite
                    NumberAnimation { from: 1; to: 0.55; duration: 900; easing.type: Easing.InOutQuad }
                    NumberAnimation { from: 0.55; to: 1; duration: 900; easing.type: Easing.InOutQuad }
                }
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

            // Below the problem banner while it shows. Mouse clicks pass through.
            Rectangle {
                visible: root.badge.length > 0
                x: 8
                y: problemBanner.visible ? problemBanner.y + problemBanner.height + 6 : 8
                width: badgeLabel.implicitWidth + 12
                height: badgeLabel.implicitHeight + 6
                radius: 3
                color: Qt.rgba(0, 0, 0, 0.6)
                border.color: root.tallyColor
                Text {
                    id: badgeLabel
                    anchors.centerIn: parent
                    text: root.badge
                    color: root.tallyColor
                    font.pixelSize: 10
                    font.bold: true
                    font.letterSpacing: 0.8
                }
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
