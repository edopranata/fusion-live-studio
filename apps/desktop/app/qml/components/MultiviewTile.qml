import QtQuick

// One multiview tile: picture, label, tally border, audio meter and connection status.
// Video is pushed into videoSink by the owner (switcher or input model).
Rectangle {
    id: root

    property string label
    // "program" (red), "preview" (green) or "" (no tally).
    property string tally: ""
    property bool hasSource: false
    property var placement: null // see PlacedVideo
    property string statusText
    property bool statusIsError: false
    // Peak in dB; NaN hides the meter (no audio).
    property real peakDb: NaN
    readonly property alias videoSink: picture.videoSink

    readonly property color tallyColor: tally === "program" ? Theme.programTally
                                       : tally === "preview" ? Theme.previewTally : Theme.border
    readonly property int labelSize: Math.max(11, Math.min(24, Math.round(height / 14)))

    color: "black"
    border.width: tally.length > 0 ? Math.max(3, Math.round(height / 90)) : 1
    border.color: tallyColor

    PlacedVideo {
        id: picture
        anchors.fill: parent
        anchors.margins: root.border.width
        placement: root.placement
        visible: root.hasSource
    }

    Text {
        anchors.centerIn: parent
        width: parent.width - 16
        visible: !root.hasSource
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        maximumLineCount: 2
        elide: Text.ElideRight
        text: root.statusText
        color: root.statusIsError ? Theme.programTally : Theme.textDisabled
        font.pixelSize: root.labelSize
    }

    // Audio meter on the right edge: -60 dB .. 0 dB.
    Rectangle {
        id: meter
        visible: !isNaN(root.peakDb)
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: labelBar.top
        anchors.margins: root.border.width + 4
        width: Math.max(4, Math.round(root.width / 60))
        color: "#80000000"

        Rectangle {
            readonly property real level: isNaN(root.peakDb) ? 0
                                          : Math.max(0, Math.min(1, (root.peakDb + 60) / 60))
            anchors.bottom: parent.bottom
            width: parent.width
            height: parent.height * level
            color: root.peakDb > -6 ? Theme.programTally
                   : root.peakDb > -18 ? Theme.warning : Theme.previewTally
        }
    }

    Rectangle {
        id: labelBar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: root.border.width
        height: root.labelSize + 10
        color: root.tally.length > 0 ? root.tallyColor : "#c0000000"

        Text {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: root.label
            color: "white"
            font.pixelSize: root.labelSize
            font.bold: root.tally.length > 0
        }
    }
}
