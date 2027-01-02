import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Transport of the clip on a monitor (Preview or Program): restart, play/pause, position
// with seek, remaining time, audio, loop and the auto play / auto pause options; for
// credits their speed in place of audio and loop; for a slideshow or playlist the previous and next
// picture and which one is shown. Without
// a clip the bar stays, empty, so the Preview and Program pictures keep the same size.
Rectangle {
    id: root

    required property PlaybackControlModel control

    implicitHeight: 34
    radius: Theme.radius
    color: Theme.surfaceRaised

    function timeText(ms) {
        const total = Math.max(0, Math.round(ms / 1000))
        const minutes = Math.floor(total / 60)
        const seconds = total % 60
        return minutes + ":" + (seconds < 10 ? "0" : "") + seconds
    }

    component TransportButton: Button {
        id: button
        property color onColor: Theme.accent
        property bool lit: false
        property string iconName
        implicitWidth: Math.max(30, contentItem.implicitWidth + 12)
        implicitHeight: 24
        padding: 0
        font.pixelSize: Theme.fontSmall
        font.bold: true
        background: Rectangle {
            radius: Theme.radius
            color: button.lit ? button.onColor : (button.hovered ? Theme.surfaceHover : Theme.surface)
            border.color: Theme.border
        }
        contentItem: ButtonContent {
            iconName: button.iconName
            text: button.text
            font: button.font
            color: button.lit ? "black" : Theme.textPrimary
        }
        ToolTip.visible: hovered
        ToolTip.delay: 600
    }

    RowLayout {
        visible: root.control.available
        anchors.fill: parent
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        spacing: 6

        TransportButton {
            iconName: "skip-back"
            onClicked: root.control.restart()
            ToolTip.text: root.control.playing ? qsTr("Play again from the beginning")
                                               : qsTr("Back to the beginning, stopped")
        }
        TransportButton {
            iconName: root.control.playing ? "pause" : "play"
            lit: root.control.playing
            onColor: Theme.previewTally
            onClicked: root.control.togglePlay()
            ToolTip.text: root.control.playing ? qsTr("Pause") : qsTr("Play")
        }
        Text {
            text: root.timeText(seek.pressed ? seek.value : root.control.positionMs)
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSmall
            font.family: Theme.monoFont
        }
        MiniSlider {
            id: seek
            Layout.fillWidth: true
            from: 0
            to: Math.max(1, root.control.durationMs)
            enabled: root.control.durationMs > 0
            value: pressed ? value : root.control.positionMs
            // Seek once on release: dragging does not flood the pipeline.
            onPressedChanged: if (!pressed) root.control.seek(value)
        }
        Text {
            text: "−" + root.timeText(root.control.durationMs - (seek.pressed ? seek.value : root.control.positionMs))
            color: root.control.durationMs - root.control.positionMs < 10000 && root.control.playing
                   ? Theme.programTally : Theme.textPrimary
            font.pixelSize: Theme.fontSmall
            font.family: Theme.monoFont
            font.bold: true
            ToolTip.visible: remainingHover.hovered
            ToolTip.text: qsTr("Remaining time")
            HoverHandler { id: remainingHover }
        }
        TransportButton {
            visible: root.control.hasAudio
            text: root.control.audioMuted ? qsTr("MUTED") : qsTr("AUDIO")
            lit: true
            onColor: root.control.audioMuted ? Theme.programTally : Theme.previewTally
            onClicked: root.control.setAudioMuted(!root.control.audioMuted)
            ToolTip.text: qsTr("Audio on/off (the M button of the Audio Mixer)")
        }
        TransportButton {
            // AFV on: heard only on Program. Playing off air with AFV on means the clip
            // is not heard, which the button says, so it can be switched off for a backsound.
            readonly property bool silentOffAir: root.control.followsVideo && root.control.playing
                                                 && !root.control.onAir && !root.control.audioMuted
            visible: root.control.hasAudio
            text: silentOffAir ? qsTr("AFV · NOT HEARD") : qsTr("AFV")
            lit: root.control.followsVideo
            onColor: silentOffAir ? Theme.warning : Theme.previewTally
            onClicked: root.control.setFollowsVideo(!root.control.followsVideo)
            ToolTip.text: root.control.followsVideo
                          ? qsTr("Audio follows video: heard only while the clip is on Program. Click to hear it from Preview too (backsound).")
                          : qsTr("Always heard, also while the clip is not on Program (backsound). Click to hear it only on Program.")
        }
        // Credits: speed, in pixels a second on a 1080-line picture.
        TransportButton {
            visible: root.control.credits
            iconName: "minus"
            enabled: root.control.speed > 20
            autoRepeat: true
            onClicked: root.control.changeSpeed(-1)
            ToolTip.text: qsTr("Slower")
        }
        Text {
            visible: root.control.credits
            text: qsTr("SPEED %1").arg(root.control.speed)
            color: Theme.textPrimary
            font.pixelSize: Theme.fontSmall
            font.family: Theme.monoFont
            ToolTip.visible: speedHover.hovered
            ToolTip.text: qsTr("Speed of the credits; the remaining time follows it")
            HoverHandler { id: speedHover }
        }
        TransportButton {
            visible: root.control.credits
            iconName: "plus"
            enabled: root.control.speed < 1500
            autoRepeat: true
            onClicked: root.control.changeSpeed(1)
            ToolTip.text: qsTr("Faster")
        }
        // Slideshow or playlist: previous and next picture or file, and which one is shown.
        TransportButton {
            visible: root.control.slideshow || root.control.playlist
            iconName: "chevron-left"
            onClicked: root.control.previousPicture()
            ToolTip.text: root.control.playlist ? qsTr("Previous file") : qsTr("Previous picture")
        }
        Text {
            visible: root.control.slideshow || root.control.playlist
            text: root.control.page + " / " + root.control.pageCount
            color: Theme.textPrimary
            font.pixelSize: Theme.fontSmall
            font.family: Theme.monoFont
            ToolTip.visible: pageHover.hovered
            ToolTip.text: root.control.playlist ? qsTr("File playing, of all files") : qsTr("Picture shown, of all pictures")
            HoverHandler { id: pageHover }
        }
        TransportButton {
            visible: root.control.slideshow || root.control.playlist
            iconName: "chevron-right"
            onClicked: root.control.nextPicture()
            ToolTip.text: root.control.playlist ? qsTr("Next file") : qsTr("Next picture")
        }
        Text {
            visible: root.control.playlist && root.control.title.length > 0
            Layout.maximumWidth: 160
            text: root.control.title
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSmall
        }
        TransportButton {
            visible: !root.control.credits
            text: qsTr("LOOP")
            lit: root.control.loop
            onClicked: root.control.setLoop(!root.control.loop)
            ToolTip.text: qsTr("Loop: start again at the end")
        }
        TransportButton {
            id: autoButton
            text: qsTr("AUTO ▾")
            lit: root.control.autoPlay
            onColor: Theme.warning
            onClicked: autoMenu.popup(autoButton, 0, autoButton.height)
            ToolTip.text: root.control.credits ? qsTr("What the credits do when they go on and off air")
                        : root.control.slideshow ? qsTr("What the slideshow does when it goes on and off air")
                        : root.control.playlist ? qsTr("What the playlist does when it goes on and off air")
                                                 : qsTr("What the clip does when it goes on and off air")

            FlatMenu {
                id: autoMenu
                IconMenuItem {
                    text: root.control.credits ? qsTr("Roll when on air") : qsTr("Auto play when on air")
                    checkable: true
                    checked: root.control.autoPlay
                    onTriggered: root.control.setAutoPlay(checked)
                }
                IconMenuItem {
                    text: root.control.credits ? qsTr("Stop and go back to the start when off air")
                                               : qsTr("Pause and rewind when off air")
                    checkable: true
                    checked: root.control.autoPause
                    onTriggered: root.control.setAutoPause(checked)
                }
            }
        }
    }
}
