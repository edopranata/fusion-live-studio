import QtQuick
import QtQuick.Controls

// Menu item with a column for an icon before its text, the same in every menu, so the
// names line up: a check mark (Lucide) for a checked or chosen item, else the Lucide icon
// iconName (or its action's iconName property), else nothing. A submenu shows a Lucide
// chevron.
// Items that cannot be used are drawn muted and are not highlighted, submenus included.
MenuItem {
    id: control

    // Lucide icon before the text. A menu's Action can name one with its own property
    // `readonly property string iconName`.
    property string iconName: action && typeof action.iconName === "string" ? action.iconName : ""
    // Shows the check mark without making the item checkable (a choice in a list).
    property bool marked: false

    readonly property bool showsCheck: marked || (checkable && checked)

    // The column of the icon: the style's own indicator would only take room when checkable.
    spacing: 0
    leftPadding: 32
    rightPadding: 10

    // A disabled submenu cannot be opened, but its item would still look usable.
    Binding {
        target: control
        property: "enabled"
        when: control.subMenu !== null
        value: control.subMenu ? control.subMenu.enabled : true
    }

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
    background: Rectangle {
        implicitWidth: 200
        implicitHeight: 40
        x: 1
        y: 1
        width: control.width - 2
        height: control.height - 2
        color: !control.enabled ? "transparent"
             : control.down ? control.palette.midlight
             : control.highlighted ? control.palette.light : "transparent"
    }
}
