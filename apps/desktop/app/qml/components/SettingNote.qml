import QtQuick
import QtQuick.Layouts

// Explanation under a setting: small, muted, wrapped at a readable width.
Text {
    Layout.fillWidth: true
    Layout.maximumWidth: 640
    wrapMode: Text.WordWrap
    color: Theme.textDisabled
    font.pixelSize: Theme.fontSmall
}
