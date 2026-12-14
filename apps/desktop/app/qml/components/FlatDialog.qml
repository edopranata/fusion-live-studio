import QtQuick
import QtQuick.Controls

// Dialog in the panel style: dark rounded box, small caps title, flat buttons (the
// accept button in the accent colour). standardButtons work as on a plain Dialog.
Dialog {
    id: control

    padding: 16
    topPadding: 12

    background: Rectangle {
        radius: 6
        color: Theme.surface
        border.color: Theme.border
    }

    header: Text {
        id: heading
        visible: control.title.length > 0
        text: control.title.toUpperCase()
        leftPadding: 16
        rightPadding: 16
        topPadding: 14
        // Titles may hold the name of an input, which is often a long file name.
        elide: Text.ElideRight
        HoverHandler { id: headingHover }
        ToolTip.visible: headingHover.hovered && heading.truncated
        ToolTip.delay: 400
        ToolTip.text: control.title
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSmall
        font.bold: true
        font.letterSpacing: 1
    }

    footer: DialogButtonBox {
        alignment: Qt.AlignRight
        spacing: 6
        padding: 12
        topPadding: 0
        background: Item {}
        delegate: FlatButton {
            required property int index
            accent: DialogButtonBox.buttonRole === DialogButtonBox.AcceptRole
            implicitHeight: 28
            implicitWidth: Math.max(76, contentItem.implicitWidth + 24)
            font.pixelSize: Theme.fontNormal
        }
    }

    Overlay.modal: Rectangle {
        color: Qt.rgba(0, 0, 0, 0.55)
    }
}
