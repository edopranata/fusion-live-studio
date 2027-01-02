import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// CUT / AUTO controls and the transition used by AUTO.
Panel {
    id: root

    required property SwitcherViewModel switcher
    // The keys of CUT and AUTO for the tooltips; empty: no key (Application Settings).
    property string cutKey
    property string autoKey

    title: qsTr("Transition")

    implicitHeight: controls.implicitHeight + Theme.headerHeight + 2 + 2 * Theme.spacing

    ColumnLayout {
        id: controls
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: Theme.spacing
        spacing: Theme.spacing

        FlatButton {
            Layout.fillWidth: true
            Layout.preferredHeight: 40
            text: qsTr("CUT")
            font.pixelSize: Theme.fontNormal
            font.bold: true
            font.letterSpacing: 1
            enabled: root.switcher.canSwitch || root.switcher.inTransition
            onClicked: root.switcher.cut()
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: root.cutKey.length > 0 ? qsTr("Switch Preview to Program now (%1)").arg(root.cutKey)
                                                  : qsTr("Switch Preview to Program now")
        }

        FlatButton {
            id: autoButton
            Layout.fillWidth: true
            Layout.preferredHeight: 40
            text: qsTr("AUTO")
            font.pixelSize: Theme.fontNormal
            font.bold: true
            font.letterSpacing: 1
            checkedStyle: root.switcher.inTransition && !root.switcher.manualTransition
            // Also finishes a transition started with the T-bar.
            enabled: (root.switcher.canSwitch && !root.switcher.inTransition) || root.switcher.manualTransition
            onClicked: root.switcher.autoTransition()
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: root.autoKey.length > 0 ? qsTr("Run the transition from Program to Preview (%1)").arg(root.autoKey)
                                                   : qsTr("Run the transition from Program to Preview")
        }

        // Transition progress.
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 4
            radius: 2
            color: Theme.surfaceRaised
            Rectangle {
                width: parent.width * root.switcher.transitionProgress
                height: parent.height
                radius: 2
                color: Theme.programTally
                visible: root.switcher.inTransition
            }
        }

        // T-bar: moves the transition by hand; at the far end Preview is on Program. It
        // rests at either end, so the next transition starts where the last one ended.
        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.preferredWidth: 52
                text: qsTr("T-bar")
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
            }
            Slider {
                id: tBar
                Layout.fillWidth: true
                implicitHeight: 26
                padding: 0
                leftPadding: handle.width / 2
                rightPadding: handle.width / 2
                from: 0
                to: 1
                live: true
                // Keeps the switcher keys (CUT, AUTO) working after a drag.
                focusPolicy: Qt.NoFocus
                // Not while AUTO runs.
                enabled: root.switcher.manualTransition
                         || (root.switcher.canSwitch && !root.switcher.inTransition)
                value: root.switcher.tBarValue
                onMoved: root.switcher.moveTBar(value)
                // Dragging breaks the value binding: follow the view model again.
                onPressedChanged: if (!pressed) value = Qt.binding(() => root.switcher.tBarValue)
                Connections {
                    target: root.switcher
                    function onTBarChanged() { tBar.value = root.switcher.tBarValue }
                }

                ToolTip.visible: hovered && !pressed
                ToolTip.delay: 600
                ToolTip.text: qsTr("Drag to move the transition from Program to Preview by hand")

                background: Rectangle {
                    x: tBar.leftPadding
                    y: (tBar.height - height) / 2
                    width: tBar.availableWidth
                    height: 6
                    radius: 3
                    color: Theme.surfaceRaised
                }

                handle: Rectangle {
                    x: tBar.leftPadding + tBar.visualPosition * tBar.availableWidth - width / 2
                    y: (tBar.height - height) / 2
                    width: 12
                    height: 22
                    radius: 3
                    color: tBar.pressed ? "#ffffff" : (tBar.hovered ? "#e6e8eb" : "#c3c8d0")
                    border.color: root.switcher.manualTransition ? Theme.programTally : "#0d0f12"
                    border.width: root.switcher.manualTransition ? 2 : 1
                    opacity: tBar.enabled ? 1 : 0.4
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.preferredWidth: 52
                text: qsTr("Type")
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
            }
            FlatCombo {
                id: typeBox
                Layout.fillWidth: true
                textRole: "label"
                valueRole: "value"
                // The names are those of SwitcherViewModel (application::transitionTypeName).
                model: [
                    { value: "fade", label: qsTr("Fade") },
                    { value: "fade_black", label: qsTr("Fade through black") },
                    { value: "push_left", label: qsTr("Push left") },
                    { value: "push_right", label: qsTr("Push right") },
                    { value: "push_up", label: qsTr("Push up") },
                    { value: "push_down", label: qsTr("Push down") },
                    { value: "cover_left", label: qsTr("Cover left") },
                    { value: "cover_right", label: qsTr("Cover right") },
                    { value: "cover_up", label: qsTr("Cover up") },
                    { value: "cover_down", label: qsTr("Cover down") },
                    { value: "uncover_left", label: qsTr("Uncover left") },
                    { value: "uncover_right", label: qsTr("Uncover right") },
                    { value: "uncover_up", label: qsTr("Uncover up") },
                    { value: "uncover_down", label: qsTr("Uncover down") },
                    { value: "zoom_in", label: qsTr("Zoom in") },
                    { value: "zoom_out", label: qsTr("Zoom out") },
                    { value: "cut", label: qsTr("Cut") }
                ]
                enabled: !root.switcher.inTransition
                currentIndex: indexOfValue(root.switcher.transitionType)
                onActivated: root.switcher.setTransitionType(currentValue)
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: root.switcher.transitionType !== "cut"
            Text {
                Layout.preferredWidth: 52
                text: qsTr("Duration")
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
            }
            Stepper {
                Layout.fillWidth: true
                implicitHeight: 26
                enabled: !root.switcher.inTransition
                from: root.switcher.minTransitionDurationMs
                to: root.switcher.maxTransitionDurationMs
                stepSize: 100
                value: root.switcher.transitionDurationMs
                textFromValue: v => qsTr("%1 s").arg(Number(v / 1000).toLocaleString(Qt.locale(), "f", 1))
                // Typed in seconds; accepts a comma or a point as decimal separator.
                valueFromText: t => Math.round(parseFloat(t.replace(",", ".")) * 1000)
                onEdited: v => root.switcher.setTransitionDuration(v)
            }
        }
        // Quick choices of the duration, under the stepper; the one in use is lit.
        RowLayout {
            Layout.fillWidth: true
            visible: root.switcher.transitionType !== "cut"
            spacing: 2
            Item { Layout.preferredWidth: 52 }
            Repeater {
                model: [500, 1000, 2000]
                delegate: FlatButton {
                    required property int modelData
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    implicitHeight: 22
                    text: qsTr("%1 s").arg(Number(modelData / 1000).toLocaleString(Qt.locale(), "f", modelData % 1000 === 0 ? 0 : 1))
                    checkedStyle: root.switcher.transitionDurationMs === modelData
                    enabled: !root.switcher.inTransition
                    onClicked: root.switcher.setTransitionDuration(modelData)
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: qsTr("Transition duration %1").arg(text)
                }
            }
        }
    }
}
