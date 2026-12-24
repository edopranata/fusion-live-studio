import QtQuick
import QtQuick.Controls

// Menu item with a column for an icon before its text, the same in every menu, so the
// names line up: a check mark (Lucide) for a chosen or checked item, else the item's icon
// (iconName), else nothing. A submenu shows a Lucide chevron.
MenuItem {
    id: control

    // Icon (Lucide) before the text.
    property string iconName
    // Shows the check mark without making the item checkable (a choice in a list).
    property bool marked: false

    readonly property bool showsCheck: marked || (checkable && checked)

    // The column of the icon: the style's own indicator would only take room when checkable.
    spacing: 0
    leftPadding: 32
    rightPadding: 10

    indicator: Item {
        width: 0
        height: control.height

        Icon {
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            visible: control.showsCheck || control.iconName.length > 0
            name: control.showsCheck ? "check" : control.iconName
            size: 14
            color: control.palette.windowText
        }
    }
    arrow: Icon {
        x: control.width - width - 8
        y: (control.height - height) / 2
        visible: control.subMenu !== null
        name: "chevron-right"
        size: 14
        color: control.palette.windowText
    }
}
