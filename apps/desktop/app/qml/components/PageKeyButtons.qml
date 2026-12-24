import QtQuick
import QtQuick.Controls

// Keys for a web page: next and previous slide of a presentation on the web (Google Slides,
// Canva, PowerPoint for the web) and the like. Emits the key's name (inputs::pageKey).
Row {
    id: root

    signal keyPressed(string name)

    spacing: 3

    Repeater {
        model: [
            { name: "left", icon: "arrow-left", label: "", tip: qsTr("Left arrow: previous slide") },
            { name: "right", icon: "arrow-right", label: "", tip: qsTr("Right arrow: next slide") },
            { name: "up", icon: "arrow-up", label: "", tip: qsTr("Up arrow: previous slide, or scroll up") },
            { name: "down", icon: "arrow-down", label: "", tip: qsTr("Down arrow: next slide, or scroll down") },
            { name: "pageup", label: "PgUp", tip: qsTr("Page Up: previous slide (what presentation clickers send)") },
            { name: "pagedown", label: "PgDn", tip: qsTr("Page Down: next slide (what presentation clickers send)") },
            { name: "home", label: "Home", tip: qsTr("Home: first slide") },
            { name: "end", label: "End", tip: qsTr("End: last slide") },
            { name: "space", label: qsTr("Space"), tip: qsTr("Space: next slide; plays or pauses a video") },
            { name: "escape", label: "Esc", tip: qsTr("Esc: leaves full screen or the slide show") },
            { name: "b", label: "B", tip: qsTr("B: black screen in Google Slides and PowerPoint; press again to go back") }
        ]
        delegate: FlatButton {
            required property var modelData
            text: modelData.label
            iconName: modelData.icon ?? ""
            leftPadding: 6
            rightPadding: 6
            focusPolicy: Qt.NoFocus // Space and Enter stay AUTO and CUT
            onClicked: root.keyPressed(modelData.name)
            ToolTip.visible: hovered
            ToolTip.text: modelData.tip
        }
    }
}
