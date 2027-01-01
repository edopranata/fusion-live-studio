import QtQuick
import QtQuick.Controls

// Compact flat button: rounded surface, hover and press states, optional accent fill.
Button {
    id: control

    property bool accent: false
    property bool checkedStyle: false
    // Icon (Lucide) shown instead of the text.
    property string iconName
    property real iconSize: 14

    implicitHeight: 24
    implicitWidth: Math.max(24, contentItem.implicitWidth + leftPadding + rightPadding)
    leftPadding: 8
    rightPadding: 8
    topPadding: 0
    bottomPadding: 0
    font.pixelSize: Theme.fontSmall
    hoverEnabled: true

    contentItem: ButtonContent {
        iconName: control.iconName
        iconSize: control.iconSize
        text: control.text
        font: control.font
        color: !control.enabled ? Theme.textDisabled
             : (control.accent || control.checkedStyle) ? Theme.onColor : Theme.textPrimary
        elide: Text.ElideRight
    }

    background: Rectangle {
        radius: Theme.radius
        color: {
            if (control.accent || control.checkedStyle)
                return !control.enabled ? Theme.surfaceRaised
                     : control.down ? Qt.darker(Theme.accent, 1.2)
                     : control.hovered ? Qt.lighter(Theme.accent, 1.1) : Theme.accent
            return control.down ? Theme.background
                 : (control.hovered && control.enabled) ? Theme.surfaceHover : Theme.surfaceRaised
        }
        border.color: (control.accent || control.checkedStyle) && control.enabled ? "transparent" : Theme.border
        border.width: 1
    }

    ToolTip.delay: 500
}
