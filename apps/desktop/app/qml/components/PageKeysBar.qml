import QtQuick

// Keys for the web page on a monitor (Preview or Program), so a presentation on the web can
// go to the next slide without opening Control Page.
Rectangle {
    id: root

    required property PageKeysModel control

    implicitHeight: 34 // like PlaybackBar
    radius: Theme.radius
    color: Theme.surfaceRaised

    // Scrolls sideways when the monitor is narrower than the keys.
    Flickable {
        anchors.fill: parent
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        contentWidth: keys.width
        contentHeight: height
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        PageKeyButtons {
            id: keys
            anchors.verticalCenter: parent.verticalCenter
            onKeyPressed: (name) => root.control.press(name)
        }
    }
}
