import QtQuick
import QtQuick.Layouts

// Several panels in one place, one at a time: a tab per panel in the title bar, with
// the panel's title. The panels are given as children; they lose their own frame.
Rectangle {
    id: root

    default property alias pages: stack.data
    property alias currentIndex: stack.currentIndex

    color: Theme.surface
    border.color: Theme.border
    radius: Theme.radius
    clip: true

    Component.onCompleted: {
        for (let i = 0; i < stack.children.length; ++i)
            stack.children[i].framed = false
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 1
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.headerHeight
            color: Theme.surfaceRaised

            RowLayout {
                id: tabs
                anchors.fill: parent
                anchors.leftMargin: Theme.spacing / 2
                spacing: 0

                Repeater {
                    model: stack.children.length
                    delegate: Item {
                        id: tab
                        required property int index
                        readonly property bool current: stack.currentIndex === index
                        readonly property string title: stack.children[index] ? stack.children[index].title : ""
                        // Each tab as wide as its title; when they do not fit, the titles of
                        // the tabs not shown are cut short first.
                        Layout.fillHeight: true
                        Layout.preferredWidth: label.implicitWidth + 2 * Theme.spacing
                        Layout.minimumWidth: current ? Math.min(Layout.preferredWidth, 120) : Math.min(Layout.preferredWidth, 48)
                        Layout.maximumWidth: Layout.preferredWidth

                        Text {
                            id: label
                            anchors.verticalCenter: parent.verticalCenter
                            x: Theme.spacing
                            width: parent.width - 2 * Theme.spacing
                            elide: Text.ElideRight
                            text: tab.title.toUpperCase()
                            color: tab.current ? Theme.textPrimary : (tabHover.hovered ? Theme.textSecondary : Theme.textDisabled)
                            font.pixelSize: Theme.fontSmall
                            font.bold: true
                            font.letterSpacing: 1
                        }
                        Rectangle {
                            anchors.bottom: parent.bottom
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.leftMargin: Theme.spacing / 2
                            anchors.rightMargin: Theme.spacing / 2
                            height: 2
                            visible: tab.current
                            color: Theme.accent
                        }
                        HoverHandler { id: tabHover }
                        TapHandler { onTapped: stack.currentIndex = tab.index }
                    }
                }
                Item { Layout.fillWidth: true }
            }
        }

        StackLayout {
            id: stack
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }
}
