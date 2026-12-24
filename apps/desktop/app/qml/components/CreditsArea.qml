import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// Editor of a credits input's lines, as they will look (WYSIWYG): bold, italic, underline,
// size, colour and alignment, section headings and "role — name" lines. The text is kept
// to what credits can show (CreditsEditor); edited() gives the lines to save.
ColumnLayout {
    id: root

    signal edited(var blocks)
    // Format at the cursor, for the state of the buttons.
    property var format: ({})

    function load(blocks) {
        editor.load(blocks)
        refresh()
    }
    function focusText() { area.forceActiveFocus() }
    function refresh() {
        format = editor.formatAt(area.selectionStart !== area.selectionEnd ? area.selectionStart + 1 : area.cursorPosition)
    }
    function selStart() { return area.selectionStart }
    function selEnd() { return area.selectionEnd }

    spacing: 6

    CreditsEditor {
        id: editor
        document: area.textDocument
        basePixelSize: 16
        textColor: Theme.textPrimary
        onEdited: {
            root.edited(blocks())
            root.refresh()
        }
    }

    component ToolButton: FlatButton {
        property bool on: false
        focusPolicy: Qt.NoFocus // the selection stays in the text
        checkedStyle: on
        implicitHeight: 26
        implicitWidth: Math.max(28, contentItem.implicitWidth + leftPadding + rightPadding)
        ToolTip.visible: hovered && ToolTip.text.length > 0
        ToolTip.delay: 600
    }

    Flow {
        Layout.fillWidth: true
        spacing: 4

        ToolButton {
            text: "B"
            font.bold: true
            on: root.format.bold ?? false
            onClicked: editor.toggle("bold", root.selStart(), root.selEnd())
            ToolTip.text: qsTr("Bold")
        }
        ToolButton {
            text: "I"
            font.italic: true
            on: root.format.italic ?? false
            onClicked: editor.toggle("italic", root.selStart(), root.selEnd())
            ToolTip.text: qsTr("Italic")
        }
        ToolButton {
            text: "U"
            font.underline: true
            on: root.format.underline ?? false
            onClicked: editor.toggle("underline", root.selStart(), root.selEnd())
            ToolTip.text: qsTr("Underline")
        }
        FlatCombo {
            id: sizeCombo
            focusPolicy: Qt.NoFocus
            implicitWidth: 78
            implicitHeight: 26
            readonly property var sizes: [50, 75, 100, 125, 150, 200, 300]
            model: sizes.map(s => s + " %")
            currentIndex: Math.max(0, sizes.indexOf(root.format.size ?? 100))
            onActivated: {
                editor.setSize(root.selStart(), root.selEnd(), sizes[currentIndex])
                currentIndex = Qt.binding(() => Math.max(0, sizes.indexOf(root.format.size ?? 100)))
            }
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: qsTr("Size, of the text size below")
        }
        ToolButton {
            text: "A"
            font.bold: true
            contentItem: Column {
                Text {
                    text: "A"
                    font.bold: true
                    font.pixelSize: Theme.fontSmall
                    color: Theme.textPrimary
                    anchors.horizontalCenter: parent.horizontalCenter
                }
                Rectangle {
                    width: 16
                    height: 3
                    color: (root.format.color ?? "").length > 0 ? root.format.color : Theme.textPrimary
                    anchors.horizontalCenter: parent.horizontalCenter
                }
            }
            onClicked: {
                colorDialog.start = root.selStart()
                colorDialog.end = root.selEnd()
                colorDialog.selectedColor = (root.format.color ?? "").length > 0 ? root.format.color : "#ffffff"
                colorDialog.open()
            }
            ToolTip.text: qsTr("Color")
        }
        ToolButton {
            text: "A×"
            enabled: (root.format.color ?? "").length > 0
            onClicked: editor.setColor(root.selStart(), root.selEnd(), "")
            ToolTip.text: qsTr("Text color of the input (Text color below)")
        }
        Item { width: 6; height: 1 }
        Repeater {
            model: [{ value: "left", icon: "text-align-start", tip: qsTr("Left") },
                    { value: "center", icon: "text-align-center", tip: qsTr("Center") },
                    { value: "right", icon: "text-align-end", tip: qsTr("Right") }]
            delegate: ToolButton {
                required property var modelData
                iconName: modelData.icon
                enabled: (root.format.type ?? "line") !== "pair"
                on: root.format.align === modelData.value
                onClicked: editor.setAlign(root.selStart(), root.selEnd(), modelData.value)
                ToolTip.text: modelData.tip
            }
        }
        Item { width: 6; height: 1 }
        ToolButton {
            text: qsTr("Heading")
            on: root.format.type === "heading"
            onClicked: area.cursorPosition = editor.setType(root.selStart(), root.selEnd(),
                                                            root.format.type === "heading" ? "line" : "heading")
            ToolTip.text: qsTr("Section heading: bold and larger, with space above")
        }
        ToolButton {
            text: qsTr("Role — Name")
            on: root.format.type === "pair"
            onClicked: {
                const at = editor.setType(root.selStart(), root.selEnd(), root.format.type === "pair" ? "line" : "pair")
                area.cursorPosition = at
                area.forceActiveFocus()
            }
            ToolTip.text: qsTr("Two columns about the middle: the role on the left, the name on the right. Tab goes from the role to the name.")
        }
    }

    ScrollView {
        id: scroll
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 160
        background: Rectangle {
            radius: Theme.radius
            color: "#3a3f47" // like the picture: a grey that shows light and dark text
            border.color: area.activeFocus ? Theme.accent : Theme.border
        }
        TextArea {
            id: area
            textFormat: TextEdit.RichText
            wrapMode: TextArea.Wrap
            persistentSelection: true
            color: Theme.textPrimary
            selectionColor: Theme.accent
            font.pixelSize: 16
            background: null
            onCursorPositionChanged: root.refresh()
            onSelectionStartChanged: root.refresh()
            onSelectionEndChanged: root.refresh()

            function newLine() {
                if (selectionStart !== selectionEnd)
                    remove(selectionStart, selectionEnd)
                cursorPosition = editor.newLine(cursorPosition)
            }
            Keys.onReturnPressed: event => { newLine(); event.accepted = true }
            Keys.onEnterPressed: event => { newLine(); event.accepted = true }
            Keys.onTabPressed: event => {
                if (selectionStart !== selectionEnd)
                    remove(selectionStart, selectionEnd)
                insert(cursorPosition, "\t")
                event.accepted = true
            }
        }
    }

    Text {
        Layout.fillWidth: true
        text: qsTr("Enter starts a new line; an empty line is a gap. In a Role — Name line, Tab separates the role from the name.")
        wrapMode: Text.WordWrap
        color: Theme.textDisabled
        font.pixelSize: Theme.fontSmall
    }

    ColorDialog {
        id: colorDialog
        property int start
        property int end
        onAccepted: editor.setColor(start, end, "#" + [selectedColor.r, selectedColor.g, selectedColor.b]
                                    .map(c => Math.round(c * 255).toString(16).padStart(2, "0")).join(""))
    }
}
