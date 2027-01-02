import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia

// One input in the Inputs panel: live thumbnail, name, status and shortcut.
Rectangle {
    id: root

    required property InputListModel inputModel
    required property string inputId
    required property string name
    required property string type
    required property string typeLabel
    required property string status
    required property string statusMessage
    required property bool inputEnabled
    required property bool isPreview
    required property bool isProgram
    required property string shortcut
    required property bool hasVideo
    required property bool hasAudio
    // Clips (video files): transport shown over the thumbnail.
    required property bool hasPlayback
    required property bool playing
    required property double positionMs
    required property double durationMs
    required property bool loop
    required property bool audioMuted
    // Documents: page shown and number of pages (0: not a document, or not known yet).
    required property int page
    required property int pageCount
    property string trackTitle // playlist: name of the file playing
    readonly property bool stepped: type === "slideshow" || type === "playlist"
    required property int programLayer // Program layer 1–8, 0: none
    required property bool frozen // on air: Program holds its picture, sound out; the tile stays live
    required property bool hasPtz // a PTZ camera shows its picture through this input
    // Peak level of the input's sound in dBFS (NaN: none); follows the mixer's levels.
    property real peakDb: NaN

    signal contextMenuRequested(Item tile)
    // The panel opens the input's settings, or asks before removing it.
    signal settingsRequested()
    signal ptzRequested() // open the PTZ Controller on this input's camera
    signal removeRequested()
    signal miniRequested() // marked as done: shown small
    signal groupsRequested(Item button) // the groups the input is in
    // Dragged to another place or onto a group tab; the panel shows what is dragged.
    signal dragStarted()
    signal dragMoved(point scenePosition)
    signal dragEnded()

    // Program holds the picture while the input is operated (log in, find a page); clips pause.
    readonly property bool canFreeze: hasVideo && !hasPlayback && type !== "replay"
    readonly property bool canReload: type === "browser" || type === "document"
    readonly property bool canReconnect: canReload || ["camera", "window", "ndi", "ip_camera"].indexOf(type) >= 0
    readonly property bool hasSettings: hasVideo || type === "text"

    readonly property color statusColor: {
        switch (status) {
        case "running": return Theme.previewTally
        case "starting": return Theme.warning
        case "disconnected": return Theme.warning
        case "error": return Theme.programTally
        default: return Theme.idle
        }
    }

    radius: Theme.radiusLarge
    // Tally: red on Program takes precedence over green on Preview; frame and a light tint.
    color: {
        const base = hover.hovered ? Theme.surfaceHover : Theme.surfaceRaised
        if (isProgram)
            return Qt.tint(base, Theme.tint(Theme.programTally, 0.1))
        return isPreview ? Qt.tint(base, Theme.tint(Theme.previewTally, 0.08)) : base
    }
    border.width: isProgram || isPreview ? 2 : 1
    border.color: isProgram ? Theme.programTally : (isPreview ? Theme.previewTally : Theme.border)

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 4
        spacing: 4

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: "black"

            VideoOutput {
                id: thumbnail
                anchors.fill: parent
                fillMode: VideoOutput.PreserveAspectFit
                visible: root.status === "running" && root.hasVideo
            }

            // Audio-only input (microphone): mixed in the Audio Mixer, not switched.
            Text {
                anchors.centerIn: parent
                visible: root.status === "running" && !root.hasVideo
                text: qsTr("Audio only")
                font.pixelSize: Theme.fontSmall
                color: Theme.textSecondary
            }

            Text {
                anchors.centerIn: parent
                width: parent.width - 8
                visible: root.status !== "running"
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                elide: Text.ElideRight
                font.pixelSize: Theme.fontSmall
                color: root.status === "error" ? Theme.programTally : Theme.textDisabled
                text: {
                    switch (root.status) {
                    case "disabled": return qsTr("Disabled")
                    case "starting": return qsTr("Starting…")
                    case "disconnected": // documents: not found, being converted, not converted
                        return root.type === "document" && root.statusMessage.length > 0
                               ? root.statusMessage.split("\n")[0] : qsTr("Disconnected")
                    case "error": return root.statusMessage.split("\n")[0]
                    default: return root.statusMessage.length > 0 ? root.statusMessage : qsTr("Stopped")
                    }
                }
            }

            // Playlist: the name of the file playing, above the transport.
            Rectangle {
                visible: root.type === "playlist" && root.status === "running" && root.trackTitle.length > 0
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 22
                height: 18
                color: "#80000000"
                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 6
                    anchors.rightMargin: 6
                    verticalAlignment: Text.AlignVCenter
                    text: "♪ " + root.trackTitle
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Theme.textPrimary
                    font.pixelSize: 10
                }
            }

            // Clip transport: play/pause, remaining time, audio and loop.
            Rectangle {
                visible: root.hasPlayback && root.status === "running"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 22
                color: "#b0000000"

                Rectangle {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    height: 2
                    width: root.durationMs > 0 ? parent.width * Math.min(1, root.positionMs / root.durationMs) : 0
                    color: root.playing ? Theme.previewTally : Theme.textSecondary
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 2
                    anchors.rightMargin: 4
                    spacing: 4

                    IconButton {
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 20
                        iconName: root.playing ? "pause" : "play"
                        iconSize: 12
                        onClicked: root.inputModel.togglePlay(root.inputId)
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: root.playing ? qsTr("Pause") : qsTr("Play")
                    }
                    IconButton {
                        visible: root.stepped
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 20
                        iconName: "chevron-left"
                        iconSize: 12
                        onClicked: root.inputModel.pageBack(root.inputId)
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: root.type === "playlist" ? qsTr("Previous file") : qsTr("Previous picture")
                    }
                    Text {
                        visible: root.stepped
                        text: root.page + " / " + root.pageCount
                        color: Theme.textPrimary
                        font.pixelSize: 10
                    }
                    IconButton {
                        visible: root.stepped
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 20
                        iconName: "chevron-right"
                        iconSize: 12
                        onClicked: root.inputModel.pageForward(root.inputId)
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: root.type === "playlist" ? qsTr("Next file") : qsTr("Next picture")
                    }
                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: root.stepped ? Text.AlignRight : Text.AlignLeft
                        text: {
                            const left = Math.max(0, Math.round((root.durationMs - root.positionMs) / 1000))
                            const s = left % 60
                            return "−" + Math.floor(left / 60) + ":" + (s < 10 ? "0" : "") + s
                        }
                        color: Theme.textPrimary
                        font.pixelSize: 10
                    }
                    IconButton {
                        visible: root.hasAudio
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 20
                        iconName: root.audioMuted ? "volume-x" : "volume-2"
                        glyphColor: root.audioMuted ? Theme.programTally : Theme.textPrimary
                        onClicked: root.inputModel.setAudioMuted(root.inputId, !root.audioMuted)
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: root.audioMuted ? qsTr("Audio off — click to turn on") : qsTr("Audio on — click to mute")
                    }
                    IconButton {
                        visible: root.type !== "text" // credits do not loop
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 20
                        iconName: "repeat"
                        opacity: root.loop ? 1.0 : 0.35
                        glyphColor: root.loop ? Theme.accent : Theme.textPrimary
                        onClicked: root.inputModel.setLoop(root.inputId, !root.loop)
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: root.loop ? qsTr("Loop on") : qsTr("Loop off")
                    }
                }
            }

            // Document: previous and next page, also while it is on a Program layer.
            // (A slideshow or playlist has its buttons in the clip transport above.)
            Rectangle {
                visible: root.type === "document" && root.pageCount > 0 && root.status === "running"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 22
                color: "#b0000000"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 2
                    anchors.rightMargin: 2
                    spacing: 4

                    IconButton {
                        Layout.preferredWidth: 26
                        Layout.preferredHeight: 20
                        enabled: root.page > 1
                        opacity: enabled ? 1.0 : 0.35
                        iconName: "chevron-left"
                        onClicked: root.inputModel.showPage(root.inputId, root.page - 1)
                    }
                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: root.page + " / " + root.pageCount
                        color: Theme.textPrimary
                        font.pixelSize: 10
                    }
                    IconButton {
                        Layout.preferredWidth: 26
                        Layout.preferredHeight: 20
                        enabled: root.page < root.pageCount
                        opacity: enabled ? 1.0 : 0.35
                        iconName: "chevron-right"
                        onClicked: root.inputModel.showPage(root.inputId, root.page + 1)
                    }
                }
            }

            Rectangle {
                visible: root.frozen
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 4
                width: frozenText.implicitWidth + 8
                height: frozenText.implicitHeight + 2
                radius: 3
                color: Theme.warning
                Text {
                    id: frozenText
                    anchors.centerIn: parent
                    text: qsTr("FROZEN ON AIR")
                    color: "#000000"
                    font.pixelSize: 10
                    font.bold: true
                }
            }

            Text {
                visible: root.shortcut.length > 0
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.margins: 4
                text: root.shortcut
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
                font.bold: true
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Rectangle {
                Layout.preferredWidth: 8
                Layout.preferredHeight: 8
                radius: 4
                color: root.statusColor
            }
            Text {
                Layout.fillWidth: true
                text: root.name
                elide: Text.ElideRight
                color: root.inputEnabled ? Theme.textPrimary : Theme.textDisabled
                font.pixelSize: Theme.fontSmall
            }
            Icon {
                // Something to know about a document that is shown, e.g. fonts that were replaced;
                // the tooltip of the tile tells.
                Layout.alignment: Qt.AlignVCenter
                visible: (root.type === "document" || root.type === "slideshow") && root.status === "running"
                         && root.statusMessage.length > 0
                name: "triangle-alert"
                size: 12
                color: Theme.warning
            }
            // Sound level, −60 to 0 dBFS: green, yellow from −18, red from −6.
            Rectangle {
                id: tileMeter
                visible: root.hasAudio && !isNaN(root.peakDb)
                readonly property real level: isNaN(root.peakDb) ? 0
                                              : Math.max(0, Math.min(1, (root.peakDb + 60) / 60))
                Layout.preferredWidth: 36
                Layout.preferredHeight: 4
                Layout.alignment: Qt.AlignVCenter
                radius: 2
                color: Theme.meterTrack
                Rectangle {
                    width: parent.width * tileMeter.level
                    height: parent.height
                    radius: 2
                    color: root.audioMuted ? Theme.idle
                         : root.peakDb > -6 ? Theme.meterHigh
                         : root.peakDb > -18 ? Theme.meterMid : Theme.meterLow
                }
            }
            Icon {
                Layout.alignment: Qt.AlignVCenter
                visible: root.hasAudio && root.hasVideo && isNaN(root.peakDb)
                name: "volume-2"
                size: 12
                color: Theme.textSecondary
            }
            Text {
                text: root.typeLabel
                color: Theme.textDisabled
                font.pixelSize: Theme.fontSmall
            }
        }

        // Actions on the input, always at hand. In a narrow tile with many actions (an IP
        // camera with PTZ on a layer) the buttons get narrower rather than leave the tile.
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: false
            spacing: 2

            IconButton {
                id: freezeButton
                visible: root.canFreeze
                Layout.preferredHeight: 18
                Layout.minimumWidth: 15
                Layout.maximumWidth: implicitWidth
                Layout.fillWidth: true
                iconName: "snowflake"
                iconSize: 12
                // Stays enabled off air (dimmed), so that its tooltip says when it works.
                opacity: root.isProgram || root.frozen ? 1.0 : 0.35
                glyphColor: root.frozen ? "#000000" : Theme.textPrimary
                background: Rectangle {
                    radius: Theme.radius
                    color: root.frozen ? Theme.warning
                                       : (freezeButton.hovered ? Qt.rgba(1, 1, 1, 0.12) : "transparent")
                }
                onClicked: if (root.isProgram || root.frozen) root.inputModel.setFrozen(root.inputId, !root.frozen)
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: root.frozen ? qsTr("Frozen on air: Program shows the held picture, without sound; this tile stays live — click to show it live again")
                              : root.isProgram ? qsTr("Freeze on air: Program keeps this picture (no sound) while you use the input, e.g. to log in or find a page")
                                               : qsTr("Freeze on air: works while the input is on Program or a layer")
            }
            IconButton {
                visible: root.hasAudio
                Layout.preferredHeight: 18
                Layout.minimumWidth: 15
                Layout.maximumWidth: implicitWidth
                Layout.fillWidth: true
                iconName: root.audioMuted ? "volume-x" : "volume-2"
                iconSize: 12
                glyphColor: root.audioMuted ? Theme.programTally : Theme.textPrimary
                onClicked: root.inputModel.setAudioMuted(root.inputId, !root.audioMuted)
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: root.audioMuted ? qsTr("Sound muted — click to turn it on") : qsTr("Mute the sound")
            }
            IconButton {
                visible: root.canReconnect
                Layout.preferredHeight: 18
                Layout.minimumWidth: 15
                Layout.maximumWidth: implicitWidth
                Layout.fillWidth: true
                iconName: "refresh-cw"
                iconSize: 12
                enabled: root.inputEnabled
                onClicked: root.canReload ? root.inputModel.reloadPage(root.inputId)
                                          : root.inputModel.reconnect(root.inputId)
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: root.type === "document" ? qsTr("Reload the document")
                              : root.type === "browser" ? qsTr("Reload the page") : qsTr("Reconnect")
            }
            IconButton {
                visible: root.hasPtz
                Layout.preferredHeight: 18
                Layout.minimumWidth: 15
                Layout.maximumWidth: implicitWidth
                Layout.fillWidth: true
                text: "PTZ"
                font.pixelSize: 8
                font.bold: true
                onClicked: root.ptzRequested()
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("PTZ Controller: move this camera, its presets and picture settings")
            }
            IconButton {
                visible: root.hasSettings
                Layout.preferredHeight: 18
                Layout.minimumWidth: 15
                Layout.maximumWidth: implicitWidth
                Layout.fillWidth: true
                iconName: "settings"
                iconSize: 12
                onClicked: root.settingsRequested()
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: root.type === "browser" ? qsTr("Page settings")
                              : root.type === "window" ? qsTr("Window settings")
                              : root.type === "text" ? qsTr("Edit the text")
                              : root.type === "slideshow" ? qsTr("Slideshow settings")
                              : root.type === "playlist" ? qsTr("Playlist settings")
                              : root.type === "visualizer" ? qsTr("Audio visualizer settings")
                              : root.type === "remote_guest" ? qsTr("Guest link") : qsTr("Adjust the picture")
            }
            // Layers over Program: one click in its list puts the input on air, whatever
            // Program shows. Lit with the layer's number while the input is on one.
            IconButton {
                id: layerButton
                visible: root.hasVideo
                Layout.preferredHeight: 18
                Layout.minimumWidth: root.programLayer > 0 ? 26 : 15
                Layout.maximumWidth: implicitWidth
                Layout.fillWidth: true
                implicitWidth: root.programLayer > 0 ? 32 : 22
                iconName: "layers"
                iconSize: 12
                text: root.programLayer > 0 ? String(root.programLayer) : ""
                font.pixelSize: 10
                font.bold: true
                glyphColor: root.programLayer > 0 ? "#ffffff" : Theme.textPrimary
                background: Rectangle {
                    radius: Theme.radius
                    color: root.programLayer > 0 ? Theme.programTally
                         : (layerButton.hovered || layerPopup.visible ? Qt.rgba(1, 1, 1, 0.12) : "transparent")
                }
                onClicked: layerPopup.opened ? layerPopup.close() : layerPopup.open()
                ToolTip.visible: hovered && !layerPopup.visible
                ToolTip.delay: 600
                ToolTip.text: root.programLayer > 0
                              ? qsTr("On air on layer %1 over Program — click for the layers").arg(root.programLayer)
                              : qsTr("Layers over Program: show this input over Program now")

                Popup {
                    id: layerPopup
                    y: -height - 4
                    padding: 4
                    background: Rectangle {
                        radius: Theme.radius
                        color: Theme.surfaceRaised
                        border.color: Theme.border
                    }

                    Row {
                        spacing: 2
                        Repeater {
                            model: 8
                            delegate: Rectangle {
                                id: layerChoice
                                required property int index
                                readonly property int number: index + 1
                                readonly property bool on: root.programLayer === number
                                width: 24
                                height: 22
                                radius: 3
                                color: on ? Theme.programTally : (choiceHover.hovered ? Theme.surfaceHover : Theme.surface)
                                border.color: on ? Theme.programTally : Theme.border
                                Text {
                                    anchors.centerIn: parent
                                    text: layerChoice.number
                                    color: layerChoice.on ? "#ffffff" : Theme.textSecondary
                                    font.pixelSize: Theme.fontSmall
                                    font.bold: layerChoice.on
                                }
                                HoverHandler { id: choiceHover }
                                TapHandler {
                                    onTapped: {
                                        root.inputModel.toggleLayer(root.inputId, layerChoice.number)
                                        layerPopup.close()
                                    }
                                }
                                ToolTip.visible: choiceHover.hovered
                                ToolTip.delay: 400
                                ToolTip.text: {
                                    if (on)
                                        return qsTr("Layer %1: on air over Program — click to take it off").arg(number)
                                    const other = choiceHover.hovered ? root.inputModel.layerInputName(number) : ""
                                    return other.length > 0 ? qsTr("Layer %1: replace \"%2\"").arg(number).arg(other)
                                                            : qsTr("Layer %1: show over Program now").arg(number)
                                }
                            }
                        }
                    }
                }
            }
            Item { Layout.fillWidth: true }
            IconButton {
                id: groupsButton
                Layout.preferredHeight: 18
                Layout.minimumWidth: 15
                Layout.maximumWidth: implicitWidth
                Layout.fillWidth: true
                iconName: "menu"
                iconSize: 12
                onClicked: root.groupsRequested(groupsButton)
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Groups: put the input in a group, or take it out")
            }
            IconButton {
                Layout.preferredHeight: 18
                Layout.minimumWidth: 15
                Layout.maximumWidth: implicitWidth
                Layout.fillWidth: true
                iconName: "chevron-down"
                iconSize: 12
                onClicked: root.miniRequested()
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Done: show it small, without its picture")
            }
            IconButton {
                Layout.preferredHeight: 18
                Layout.minimumWidth: 15
                Layout.maximumWidth: implicitWidth
                Layout.fillWidth: true
                iconName: "x"
                iconSize: 12
                glyphColor: Theme.textSecondary
                onClicked: root.removeRequested()
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Remove the input…")
            }
        }
    }

    HoverHandler { id: hover }

    opacity: drag.active ? 0.4 : 1.0
    DragHandler {
        id: drag
        target: null
        acceptedButtons: Qt.LeftButton
        onActiveChanged: active ? root.dragStarted() : root.dragEnded()
        onCentroidChanged: if (active) root.dragMoved(centroid.scenePosition)
    }

    TapHandler {
        acceptedButtons: Qt.LeftButton
        onTapped: if (root.hasVideo) root.inputModel.setPreviewInput(root.inputId)
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: root.contextMenuRequested(root)
    }

    ToolTip.visible: hover.hovered && root.statusMessage.length > 0
    ToolTip.delay: 600
    ToolTip.text: root.statusMessage

    Component.onCompleted: inputModel.attachSink(inputId, thumbnail.videoSink, true)
    Component.onDestruction: inputModel.detachSink(inputId, thumbnail.videoSink)
}
