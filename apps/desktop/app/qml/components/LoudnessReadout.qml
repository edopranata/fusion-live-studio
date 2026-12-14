import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Loudness of the master (EBU R128) against the target: a bar of the short-term loudness
// (3 s) with a mark at the target, the short-term value and the integrated value of the
// show (click it to start again). Green within ±2 LU of the target, amber outside, red when
// more than 4 LU too loud.
RowLayout {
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

    spacing: 6

    Text {
        text: "LUFS"
        color: Theme.textSecondary
        font.pixelSize: 10
        font.bold: true
    }

    // Short-term loudness bar with the target mark; momentary as a thin line.
    Rectangle {
        Layout.preferredWidth: 110
        Layout.preferredHeight: 8
        radius: 2
        color: Theme.background
        border.color: Theme.border

        Rectangle {
            x: 1
            y: 1
            height: parent.height - 2
            width: Math.max(0, (parent.width - 2) * root.position(root.mixer.loudnessShortTerm))
            radius: 1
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

    Text {
        Layout.minimumWidth: 56
        text: "S " + root.lufsText(root.mixer.loudnessShortTerm)
        color: root.levelColor(root.mixer.loudnessShortTerm)
        font.pixelSize: Theme.fontSmall
        font.family: "Menlo"
    }

    FlatButton {
        Layout.minimumWidth: 64
        implicitHeight: 20
        text: "I " + root.lufsText(root.mixer.loudnessIntegrated)
        font.family: "Menlo"
        contentItem: Text {
            text: parent.text
            font: parent.font
            color: root.levelColor(root.mixer.loudnessIntegrated)
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        onClicked: root.mixer.resetLoudness()
        ToolTip.visible: hovered
        ToolTip.delay: 400
        ToolTip.text: qsTr("Integrated loudness of the show (since the stream started), target %1 LUFS. "
                           + "Click to start measuring again.").arg(root.target)
    }
}
