import QtQuick
import QtQuick.Controls

// Compact number field: [−] value [+] in one rounded box. The value is typed directly or
// stepped with the buttons (press and hold repeats). Emits edited() on user changes only.
Rectangle {
    id: root

    property int value: 0
    property int from: 0
    property int to: 100
    property int stepSize: 1
    property string suffix: ""
    // Display and parse functions; the defaults show the integer with the suffix.
    property var textFromValue: v => v + root.suffix
    property var valueFromText: t => parseInt(t)
    signal edited(int value)

    implicitWidth: 96
    implicitHeight: 24
    radius: Theme.radius
    color: Theme.background
    border.color: input.activeFocus ? Theme.accent : Theme.border
    opacity: enabled ? 1 : 0.5

    function commit(v) {
        const clamped = Math.max(root.from, Math.min(root.to, Math.round(v)))
        input.typing = false
        if (clamped !== root.value)
            root.edited(clamped)
        input.text = root.display(root.value)
    }
    function display(v) { return root.textFromValue(v) }

    component StepButton: Rectangle {
        id: stepButton
        property string glyph
        property int direction
        width: 22
        height: root.height - 2
        y: 1
        radius: Theme.radius - 1
        color: !stepButton.enabled ? "transparent"
             : area.pressed ? Theme.surfaceHover
             : area.containsMouse ? Theme.surfaceRaised : "transparent"
        enabled: direction < 0 ? root.value > root.from : root.value < root.to

        Text {
            anchors.centerIn: parent
            text: stepButton.glyph
            color: stepButton.enabled ? Theme.textPrimary : Theme.textDisabled
            font.pixelSize: Theme.fontNormal
        }
        MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: true
            onPressed: root.commit(root.value + stepButton.direction * root.stepSize)
        }
        Timer {
            property bool repeating: false
            interval: repeating ? 60 : 400
            running: area.pressed && stepButton.enabled
            repeat: true
            onRunningChanged: if (!running) repeating = false
            onTriggered: {
                repeating = true
                root.commit(root.value + stepButton.direction * root.stepSize)
            }
        }
    }

    StepButton { id: minus; x: 1; glyph: "−"; direction: -1 }
    StepButton { id: plus; x: root.width - width - 1; glyph: "+"; direction: 1 }

    Rectangle { x: minus.x + minus.width; y: 4; width: 1; height: root.height - 8; color: Theme.border }
    Rectangle { x: plus.x - 1; y: 4; width: 1; height: root.height - 8; color: Theme.border }

    TextInput {
        id: input
        property bool typing: false
        anchors.left: minus.right
        anchors.right: plus.left
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: 2
        anchors.rightMargin: 2
        horizontalAlignment: TextInput.AlignHCenter
        color: Theme.textPrimary
        selectionColor: Theme.accent
        selectedTextColor: "#ffffff"
        font.pixelSize: Theme.fontSmall
        selectByMouse: true
        clip: true
        text: root.display(root.value)
        maximumLength: 10
        onTextEdited: typing = true
        onEditingFinished: {
            const parsed = root.valueFromText(text)
            if (isNaN(parsed))
                text = root.display(root.value)
            else
                root.commit(parsed)
        }
        Keys.onUpPressed: root.commit(root.value + root.stepSize)
        Keys.onDownPressed: root.commit(root.value - root.stepSize)
    }

    // Keep the text in step with outside changes unless the user is typing.
    onValueChanged: if (!input.typing) input.text = root.display(root.value)
}
