import QtQuick
import QtQuick.Controls

// Dialog in the panel style: dark rounded box, small caps title over a thin line, flat
// buttons under a thin line (the accept button in the accent colour). standardButtons work
// as on a plain Dialog.
Dialog {
    id: control

    padding: 16
    topPadding: 12

    background: Rectangle {
        radius: Theme.radiusLarge
        color: Theme.surface
        border.color: Theme.border
    }

    header: Item {
        visible: control.title.length > 0
        implicitHeight: heading.implicitHeight + 1

        Text {
            id: heading
            width: parent.width
            text: control.title.toUpperCase()
            leftPadding: 16
            rightPadding: 16
            topPadding: 14
            bottomPadding: 12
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
        Rectangle {
            anchors.bottom: parent.bottom
            x: 1
            width: parent.width - 2
            height: 1
            color: Theme.border
        }
    }

    footer: DialogButtonBox {
        alignment: Qt.AlignRight
        spacing: 6
        padding: 12
        background: Item {
            Rectangle {
                x: 1
                width: parent.width - 2
                height: 1
                color: Theme.border
            }
        }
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
