import QtQuick
import QtQuick.Layouts

// Titled container used for every workspace panel. Inside a TabbedPanel it shows
// neither its title bar nor its frame (framed: false); the tab carries the title.
Rectangle {
    id: root

    property string title
    property bool framed: true
    default property alias content: body.data
    // Small buttons at the right end of the title bar (e.g. Snapshot on Program).
    property alias actions: actionRow.data

    color: framed ? Theme.surface : "transparent"
    border.color: Theme.border
    border.width: framed ? 1 : 0
    radius: Theme.radius
    clip: true

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.framed ? 1 : 0
        spacing: 0

        Rectangle {
            visible: root.framed
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.headerHeight
            color: Theme.surfaceRaised

            Text {
                anchors.verticalCenter: parent.verticalCenter
                x: Theme.spacing
                width: parent.width - 2 * Theme.spacing - (actionRow.width > 0 ? actionRow.width + Theme.spacing : 0)
                elide: Text.ElideRight
                text: root.title.toUpperCase()
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
                font.bold: true
                font.letterSpacing: 1
            }
            Row {
                id: actionRow
                anchors.verticalCenter: parent.verticalCenter
                anchors.right: parent.right
                anchors.rightMargin: 4
                spacing: 4
            }
        }

        Item {
            id: body
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }
}
