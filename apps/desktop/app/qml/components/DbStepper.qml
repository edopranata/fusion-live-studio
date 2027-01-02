import QtQuick
import QtQuick.Controls

// Compact dB field under a mixer fader: [−] value [+]. Type a value (Enter) or step with
// the buttons (press and hold repeats). At or below `from` the value shows as −∞ (off);
// "-inf" or "−∞" typed turns it off. Emits edited() on user changes only.
Rectangle {
    id: root

    property real value: 0
    property real from: -60
    property real to: 10
    property real stepSize: 0.5
    signal edited(real value)

    implicitWidth: 76
    implicitHeight: 18
    radius: Theme.radius
    color: Theme.background
    border.color: input.activeFocus ? Theme.accent : Theme.border
    opacity: enabled ? 1 : 0.5

    function display(v) {
        if (v <= root.from)
            return "−∞ dB"
        return (v > 0 ? "+" : "") + v.toFixed(1).replace("-", "−") + " dB"
    }
    function parse(text) {
        const t = text.replace(/dB/i, "").replace(/−/g, "-").replace(",", ".").trim()
        if (/^-?(∞|inf)$/i.test(t))
            return root.from
        return parseFloat(t)
    }
    function commit(v) {
        // Steps land on the step grid; off stays off.
        const stepped = Math.round(v / root.stepSize) * root.stepSize
        const clamped = Math.max(root.from, Math.min(root.to, stepped))
        input.typing = false
        if (clamped !== root.value)
            root.edited(clamped)
        input.text = root.display(root.value)
    }

    // − in red, + in green, on a tint of their colour: not mistaken for the minus sign of
    // the value next to them.
    component StepButton: Rectangle {
        id: stepButton
        property int direction
        readonly property color tone: direction < 0 ? Theme.programTally : Theme.previewTally
        width: 15
        height: root.height - 2
        y: 1
        radius: Theme.radius - 1
        color: !stepButton.enabled ? "transparent"
             : Theme.tint(stepButton.tone, area.pressed ? 0.45 : area.containsMouse ? 0.32 : 0.18)
        enabled: direction < 0 ? root.value > root.from : root.value < root.to

        Icon {
            anchors.centerIn: parent
            name: stepButton.direction < 0 ? "minus" : "plus"
            size: 10
            color: stepButton.enabled ? Qt.lighter(stepButton.tone, 1.25) : Theme.textDisabled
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

    StepButton { id: minus; x: 1; direction: -1 }
    StepButton { id: plus; x: root.width - width - 1; direction: 1 }

    TextInput {
        id: input
        property bool typing: false
        anchors.left: minus.right
        anchors.right: plus.left
        anchors.verticalCenter: parent.verticalCenter
        horizontalAlignment: TextInput.AlignHCenter
        color: Theme.textPrimary
        selectionColor: Theme.accent
        selectedTextColor: Theme.onColor
        font.pixelSize: 10
        font.features: { "tnum": 1 }
        selectByMouse: true
        clip: true
        text: root.display(root.value)
        maximumLength: 10
        onTextEdited: typing = true
        onActiveFocusChanged: if (activeFocus) selectAll()
        onEditingFinished: {
            const parsed = root.parse(text)
            if (isNaN(parsed))
                root.commit(root.value)
            else
                root.commit(parsed)
        }
        Keys.onUpPressed: root.commit(root.value + root.stepSize)
        Keys.onDownPressed: root.commit(root.value - root.stepSize)
        Keys.onEscapePressed: {
            typing = false
            text = root.display(root.value)
            focus = false
        }
    }

    // Keep the text in step with outside changes (fader, wheel) unless the user is typing.
    onValueChanged: if (!input.typing) input.text = root.display(root.value)

    ToolTip.visible: hoverArea.hovered && !input.activeFocus
    ToolTip.delay: 700
    ToolTip.text: qsTr("Type a level in dB and press Enter, or step with − and + (−inf: off)")
    HoverHandler { id: hoverArea }
}
