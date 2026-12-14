import QtQuick

// Flat button for press-and-hold controls (PTZ joystick, zoom, focus): holdStarted() when the
// press starts, holdEnded() when it ends, also if the pointer left the button or the press
// was cancelled, so a camera never keeps moving.
FlatButton {
    id: control

    signal holdStarted()
    signal holdEnded()

    implicitWidth: 40
    implicitHeight: 36
    font.pixelSize: Theme.fontLarge
    autoRepeat: false

    onPressedChanged: pressed ? control.holdStarted() : control.holdEnded()
}
