import QtQuick
import QtQuick.Layouts

// Thin line between groups of properties in a layout.
Rectangle {
    Layout.fillWidth: true
    Layout.topMargin: 2
    Layout.bottomMargin: 2
    implicitHeight: 1
    color: Theme.border
}
