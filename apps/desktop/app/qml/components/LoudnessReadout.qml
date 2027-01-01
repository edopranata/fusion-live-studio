import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Loudness of the master (EBU R128) against the target: the short-term value (3 s) and the
// integrated value of the show (click it to start again) over a bar of the short-term
// loudness with a mark at the target. Green within ±2 LU of the target, amber outside, red when
// more than 4 LU too loud.
ColumnLayout {
    id: root

    required property AudioMixerModel mixer
    required property int target

    readonly property real barFloor: -40 // left end of the bar
    readonly property real barTop: -6    // right end
    readonly property bool hasShortTerm: mixer.loudnessShortTerm > -99
    readonly property bool hasIntegrated: mixer.loudnessIntegrated > -99

    function levelColor(lufs) {
        if (lufs <= -99)
            return Theme.textDisabled
        const off = lufs - root.target
        if (off > 4)
            return Theme.programTally
        return Math.abs(off) <= 2 ? Theme.previewTally : Theme.warning
    }
    function lufsText(lufs) {
        return lufs > -99 ? lufs.toFixed(1).replace("-", "−") : "—"
    }
    function position(lufs) {
        return Math.max(0, Math.min(1, (lufs - root.barFloor) / (root.barTop - root.barFloor)))
    }

    spacing: 3

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Text {
            text: "LUFS"
            color: Theme.textSecondary
            font.pixelSize: 10
            font.bold: true
            font.letterSpacing: 0.5
        }
        Text {
            Layout.minimumWidth: 52
            text: "S: " + root.lufsText(root.mixer.loudnessShortTerm)
            color: root.levelColor(root.mixer.loudnessShortTerm)
            font.pixelSize: Theme.fontSmall
            font.family: Theme.monoFont
        }
        AbstractButton {
            id: integrated
            Layout.minimumWidth: 52
            implicitWidth: integratedLabel.implicitWidth
            implicitHeight: integratedLabel.implicitHeight
            hoverEnabled: true
            contentItem: Text {
                id: integratedLabel
                text: "I: " + root.lufsText(root.mixer.loudnessIntegrated)
                font.pixelSize: Theme.fontSmall
                font.family: Theme.monoFont
                font.underline: integrated.hovered
                color: root.levelColor(root.mixer.loudnessIntegrated)
            }
            onClicked: root.mixer.resetLoudness()
            ToolTip.visible: hovered
            ToolTip.delay: 400
            ToolTip.text: qsTr("Integrated loudness of the show (since the stream started), target %1 LUFS. "
                               + "Click to start measuring again.").arg(root.target)
        }
    }

    // Short-term loudness bar with the target mark; momentary as a thin line.
    Rectangle {
        Layout.fillWidth: true
        Layout.minimumWidth: 120
        Layout.preferredHeight: 6
        radius: 3
        color: Theme.meterTrack
        border.color: Theme.border

        Rectangle {
            x: 1
            y: 1
            height: parent.height - 2
            width: Math.max(0, (parent.width - 2) * root.position(root.mixer.loudnessShortTerm))
            radius: 2
            color: root.levelColor(root.mixer.loudnessShortTerm)
            visible: root.hasShortTerm
        }
        Rectangle {
            x: 1 + (parent.width - 2) * root.position(root.mixer.loudnessMomentary) - 1
            y: 0
            width: 2
            height: parent.height
            color: Theme.textPrimary
            opacity: 0.7
            visible: root.mixer.loudnessMomentary > -99
        }
        Rectangle {
            x: 1 + (parent.width - 2) * root.position(root.target) - 1
            y: -2
            width: 2
            height: parent.height + 4
            color: Theme.accent
        }

        HoverHandler { id: barHover }
        ToolTip.visible: barHover.hovered
        ToolTip.delay: 400
        ToolTip.text: qsTr("Loudness of the master over the last 3 s (bar) and 400 ms (line); "
                           + "the blue mark is the target, %1 LUFS (Application Settings).").arg(root.target)
    }
}
