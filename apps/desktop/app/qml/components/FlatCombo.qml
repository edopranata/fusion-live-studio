import QtQuick
import QtQuick.Controls

// Compact drop-down in the panel style, with a matching dark pop-up list.
ComboBox {
    id: control

    implicitHeight: 26
    font.pixelSize: Theme.fontSmall
    leftPadding: 8
    rightPadding: 24
    hoverEnabled: true
    opacity: enabled ? 1 : 0.5

    background: Rectangle {
        radius: Theme.radius
        color: control.hovered ? Theme.surfaceHover : Theme.surfaceRaised
        border.color: control.visualFocus || control.popup.visible ? Theme.accent : Theme.border
    }
    contentItem: Text {
        text: control.displayText
        font: control.font
        color: Theme.textPrimary
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    indicator: Icon {
        x: control.width - width - 7
        anchors.verticalCenter: control.verticalCenter
        name: "chevron-down"
        size: 12
        color: Theme.textSecondary
    }

    delegate: ItemDelegate {
        id: item
        required property int index
        required property var model
        required property var modelData
        width: ListView.view ? ListView.view.width : control.width
        implicitHeight: 26
        leftPadding: 8
        highlighted: control.highlightedIndex === index
        contentItem: Text {
            text: control.textRole ? (Array.isArray(control.model) ? item.modelData[control.textRole]
                                                                    : item.model[control.textRole])
                                   : item.modelData
            font: control.font
            color: control.currentIndex === item.index ? Theme.accent : Theme.textPrimary
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: Theme.radius - 1
            color: item.highlighted ? Theme.surfaceHover : "transparent"
        }
    }

    popup: Popup {
        y: control.height + 2
        width: control.width
        implicitHeight: Math.min(contentItem.implicitHeight + 8, 260)
        padding: 4

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
            ScrollIndicator.vertical: ScrollIndicator {}
        }
        background: Rectangle {
            radius: Theme.radius
            color: Theme.surfaceRaised
            border.color: Theme.border
        }
    }
}
