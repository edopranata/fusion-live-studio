import QtQuick

// Inside of a button: an icon when it has one, otherwise its text.
Item {
    id: root

    property string iconName
    property real iconSize: 14
    property string text
    property font font
    property color color: Theme.textPrimary
    property int elide: Text.ElideNone

    implicitWidth: iconName.length > 0 ? iconSize : label.implicitWidth
    implicitHeight: iconName.length > 0 ? iconSize : label.implicitHeight

    Icon {
        anchors.centerIn: parent
        visible: root.iconName.length > 0
        name: root.iconName
        size: root.iconSize
        color: root.color
    }
    Text {
        id: label
        anchors.fill: parent
        visible: root.iconName.length === 0
        text: root.text
        font: root.font
        color: root.color
        elide: root.elide
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
