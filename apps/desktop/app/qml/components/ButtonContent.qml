import QtQuick

// Inside of a button: its icon, its text, or both (icon first, e.g. a layer's number).
Item {
    id: root

    property string iconName
    property real iconSize: 14
    property string text
    property font font
    property color color: Theme.textPrimary
    property int elide: Text.ElideNone

    readonly property bool hasIcon: iconName.length > 0
    readonly property bool hasText: text.length > 0

    implicitWidth: (hasIcon ? iconSize : 0) + (hasIcon && hasText ? 2 : 0)
                   + (hasText || !hasIcon ? label.implicitWidth : 0)
    implicitHeight: Math.max(hasIcon ? iconSize : 0, hasText || !hasIcon ? label.implicitHeight : 0)

    Icon {
        id: icon
        x: root.hasText ? Math.max(0, (root.width - root.implicitWidth) / 2) : (root.width - width) / 2
        anchors.verticalCenter: parent.verticalCenter
        visible: root.hasIcon
        name: root.iconName
        size: root.iconSize
        color: root.color
    }
    Text {
        id: label
        x: root.hasIcon ? icon.x + icon.width + 2 : 0
        width: root.hasIcon ? implicitWidth : root.width
        height: root.height
        visible: root.hasText || !root.hasIcon
        text: root.text
        font: root.font
        color: root.color
        elide: root.elide
        horizontalAlignment: root.hasIcon ? Text.AlignLeft : Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
