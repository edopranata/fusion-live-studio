import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Pages of the document on a monitor (Preview or Program): previous, a button per page,
// next. A click shows the page at once. Pointing at a page shows a small picture of it.
Rectangle {
    id: root

    required property DocumentControlModel control

    implicitHeight: 34 // like PlaybackBar
    radius: Theme.radius
    color: Theme.surfaceRaised

    component PageButton: Button {
        id: button
        property bool current: false
        property string iconName
        implicitWidth: Math.max(28, contentItem.implicitWidth + 12)
        implicitHeight: 24
        padding: 0
        focusPolicy: Qt.NoFocus // Space and Enter stay AUTO and CUT
        font.pixelSize: Theme.fontSmall
        font.bold: true
        background: Rectangle {
            radius: Theme.radius
            color: button.current ? Theme.accent : (button.hovered ? Theme.surfaceHover : Theme.surface)
            border.color: Theme.border
        }
        contentItem: ButtonContent {
            iconName: button.iconName
            text: button.text
            font: button.font
            color: button.current ? "white" : (button.enabled ? Theme.textPrimary : Theme.textDisabled)
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        spacing: 6

        PageButton {
            iconName: "chevron-left"
            enabled: root.control.page > 1
            onClicked: root.control.showPage(root.control.page - 1)
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: qsTr("Previous page")
        }
        ListView {
            id: pages
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: ListView.Horizontal
            clip: true
            spacing: 3
            boundsBehavior: Flickable.StopAtBounds
            model: root.control.pageCount
            currentIndex: root.control.page - 1
            highlightMoveDuration: 150
            highlightFollowsCurrentItem: true

            delegate: Item {
                id: cell
                required property int index
                width: pageButton.implicitWidth
                height: pages.height

                PageButton {
                    id: pageButton
                    anchors.verticalCenter: parent.verticalCenter
                    text: cell.index + 1
                    current: cell.index + 1 === root.control.page
                    onClicked: root.control.showPage(cell.index + 1)
                    onHoveredChanged: {
                        if (hovered)
                            thumbnail.showFor(pageButton, cell.index + 1)
                        else if (thumbnail.page === cell.index + 1)
                            thumbnail.close()
                    }
                }
            }

            // A plain mouse wheel scrolls the row too.
            WheelHandler {
                acceptedDevices: PointerDevice.Mouse
                target: null
                onWheel: event => pages.contentX = Math.max(pages.originX,
                    Math.min(pages.originX + Math.max(0, pages.contentWidth - pages.width),
                             pages.contentX - event.angleDelta.y / 120 * 60))
            }
        }
        PageButton {
            iconName: "chevron-right"
            enabled: root.control.page < root.control.pageCount
            onClicked: root.control.showPage(root.control.page + 1)
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: qsTr("Next page")
        }
        Text {
            text: root.control.pageCount > 0 ? root.control.page + " / " + root.control.pageCount : "…"
            color: Theme.textPrimary
            font.pixelSize: Theme.fontSmall
            font.bold: true
        }
    }

    Popup {
        id: thumbnail
        property int page: 0

        function showFor(button, number) {
            page = number
            const at = button.mapToItem(root, button.width / 2, 0)
            x = Math.max(0, Math.min(root.width - width, at.x - width / 2))
            open()
        }

        y: -height - 4
        width: 236
        height: 150
        padding: 4
        margins: 0
        focus: false
        closePolicy: Popup.NoAutoClose
        enter: null
        exit: null
        background: Rectangle {
            color: Theme.surfaceRaised
            border.color: Theme.border
            radius: Theme.radius
        }
        contentItem: Image {
            source: thumbnail.visible ? root.control.thumbnail(thumbnail.page) : ""
            sourceSize: Qt.size(456, 284)
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            cache: false // the document may have been reloaded
        }
    }
}
