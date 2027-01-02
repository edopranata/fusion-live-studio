import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Audio mixer: a strip per input with audio (trim, pan, meter, fader, mute, solo, AFV,
// routing to Master / Bus A / Bus B, FX), the strips of Bus A, Bus B and the master, and
// the monitor (headphones/speakers) output.
// Every strip is a card of the same size. The buses and the master stay in place at the
// left; the channels stand in one row while they fit beside them (full-height faders),
// else in rows when the panel is high enough, and scroll.
Panel {
    id: root

    required property AudioMixerModel mixer
    // Loudness target of the master in LUFS (application setting).
    property int loudnessTarget: -14

    title: qsTr("Audio Mixer")
    readonly property int stripWidth: 80
    readonly property int stripGap: 4
    readonly property int barRoom: 10 // scroll bar
    // Every channel side by side when they fit; otherwise rows of at least 240 px when
    // they fit; a strip grows to 300 px and no further.
    readonly property bool channelsFitInOneRow:
        root.mixer.count * (stripWidth + stripGap) <= stripArea.width - (pinnedBuses.item ? pinnedBuses.item.width : 0)
    readonly property int rows: busesPinned && !channelsFitInOneRow
        ? Math.max(1, Math.floor((stripArea.height + stripGap) / (240 + stripGap))) : 1
    readonly property real stripHeight: rows > 1
        ? Math.min(300, Math.floor((stripArea.height + stripGap) / rows) - stripGap)
        : Math.max(206, Math.min(300, stripArea.height - barRoom))
    // Too narrow to keep the buses in place: they scroll along, before the channels.
    readonly property bool busesPinned: width >= 400

    // Meter scale: −60 dBFS (bottom) to 0 dBFS (top).
    readonly property real meterFloor: -60

    component Meter: Item {
        id: meter
        property real peakDb: -100
        implicitWidth: 5
        readonly property real level: Math.max(0, Math.min(1, (peakDb - root.meterFloor) / -root.meterFloor))

        // Full-scale gradient (green, yellow from −12 dB, red from −3 dB), uncovered from
        // the bottom up to the level.
        Rectangle {
            anchors.fill: parent
            radius: 1
            gradient: Gradient {
                GradientStop { position: 0.0; color: Theme.programTally }
                GradientStop { position: 0.05; color: Theme.programTally }
                GradientStop { position: 0.06; color: Theme.warning }
                GradientStop { position: 0.2; color: Theme.warning }
                GradientStop { position: 0.21; color: Theme.previewTally }
                GradientStop { position: 1.0; color: "#1f7a4a" }
            }
        }
        Rectangle {
            anchors.top: parent.top
            width: parent.width
            height: parent.height * (1 - meter.level)
            radius: 1
            color: "#0e1013"
        }
    }

    component SmallToggle: Button {
        id: toggle
        property color onColor: Theme.accent
        checkable: true
        implicitWidth: 26
        implicitHeight: 20
        padding: 0
        font.pixelSize: 10
        font.bold: true
        background: Rectangle {
            radius: 2
            color: toggle.checked ? toggle.onColor : Theme.surfaceHover
            border.color: Theme.border
        }
        contentItem: Text {
            text: toggle.text
            color: toggle.checked ? "black" : Theme.textSecondary
            font: toggle.font
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        ToolTip.visible: hovered
        ToolTip.delay: 600
    }

    ChannelFxDialog {
        id: fxDialog
        mixer: root.mixer
    }

    // Pixels to scroll: exact from a trackpad, half a strip per notch of a mouse wheel.
    function wheelStep(pixels, angle) {
        return pixels !== 0 ? pixels : angle / 120 * stripWidth / 2
    }

    function dbText(db) {
        return db <= root.mixer.minFaderDb ? "−∞" : (db > 0 ? "+" : "") + db.toFixed(1)
    }

    // Strip of Bus A, Bus B or the master. The limiter keeps the bus below −1 dBFS.
    component BusStrip: Rectangle {
        id: busStrip
        property string busName
        property string label
        property real volumeDb: 0
        property bool muted: false
        property bool limiter: false
        property real peakLeft: -100
        property real peakRight: -100
        property bool master: false
        signal volumeMoved(real db)
        signal muteToggled(bool on)

        width: root.stripWidth
        height: root.stripHeight
        radius: Theme.radius
        color: Theme.surfaceRaised
        border.color: busStrip.master ? Theme.accent : Theme.border

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 4
            spacing: 3

            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: busStrip.label.toUpperCase()
                color: busStrip.master ? Theme.textPrimary : Theme.textSecondary
                font.pixelSize: Theme.fontSmall
                font.bold: true
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 2
                Meter { Layout.fillHeight: true; peakDb: busStrip.peakLeft }
                Meter { Layout.fillHeight: true; peakDb: busStrip.peakRight }
                Fader {
                    id: busFader
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    from: root.mixer.minFaderDb
                    to: root.mixer.maxFaderDb
                    value: busStrip.volumeDb
                    onMoved: busStrip.volumeMoved(value)
                    onResetRequested: busStrip.volumeMoved(0)
                }
            }
            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: root.dbText(busFader.value)
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
            }
            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: 2
                SmallToggle {
                    text: "M"
                    onColor: Theme.programTally
                    checked: busStrip.muted
                    onClicked: busStrip.muteToggled(checked)
                    ToolTip.text: qsTr("Mute %1").arg(busStrip.label)
                }
                SmallToggle {
                    implicitWidth: 30
                    text: "LIM"
                    onColor: Theme.warning
                    checked: busStrip.limiter
                    onClicked: root.mixer.setBusLimiter(busStrip.busName, checked)
                    ToolTip.text: qsTr("Limiter: keeps %1 below −1 dBFS").arg(busStrip.label)
                }
            }
        }
    }

    // Bus A, Bus B, master and a divider: in place, or scrolling before the channels.
    Component {
        id: busStrips

        Row {
            spacing: root.stripGap
            rightPadding: root.stripGap

            // The model is the bus count, not the list: the list is re-sent on every fader
            // move, and a list model would recreate the strips (and drop the drag).
            Repeater {
                model: root.mixer.buses.length

                delegate: BusStrip {
                    required property int index
                    readonly property var bus: root.mixer.buses[index]
                    readonly property var peaks: root.mixer.busPeaks[index]
                    busName: bus.name
                    label: bus.label
                    volumeDb: bus.volumeDb
                    muted: bus.muted
                    limiter: bus.limiter
                    peakLeft: peaks ? peaks[0] : -100
                    peakRight: peaks ? peaks[1] : -100
                    onVolumeMoved: db => root.mixer.setBusVolumeDb(busName, db)
                    onMuteToggled: on => root.mixer.setBusMuted(busName, on)
                }
            }
            BusStrip {
                master: true
                busName: "master"
                label: qsTr("Master")
                volumeDb: root.mixer.masterVolumeDb
                muted: root.mixer.masterMuted
                limiter: root.mixer.masterLimiter
                peakLeft: root.mixer.masterPeakLeft
                peakRight: root.mixer.masterPeakRight
                onVolumeMoved: db => root.mixer.setMasterVolumeDb(db)
                onMuteToggled: on => root.mixer.setMasterMuted(on)
            }
            Rectangle {
                width: 1
                height: root.stripHeight
                color: Theme.border
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.spacing
        spacing: Theme.spacing

        // Master output: the master as streamed, on an output of this computer (a sound card,
        // a mixing desk over USB, the headphone jack) for the venue's sound system.
        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            SmallCheck {
                text: qsTr("Master out")
                checked: root.mixer.masterOutEnabled
                onToggled: root.mixer.setMasterOutEnabled(checked)
                font.pixelSize: Theme.fontSmall
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Play the master, as streamed, on an output of this computer: the sound system of the venue. Solo does not change it.")
            }
            FlatCombo {
                Layout.fillWidth: true
                Layout.minimumWidth: 60
                Layout.maximumWidth: 240
                enabled: root.mixer.masterOutEnabled
                model: root.mixer.monitorDevices
                currentIndex: root.mixer.masterOutDeviceIndex
                onActivated: index => root.mixer.setMasterOutDeviceIndex(index)
                font.pixelSize: Theme.fontSmall
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Sound card, mixing desk or speakers. The default output follows the system's choice.")
            }
            SmallCheck {
                visible: root.mixer.masterOutExclusiveAvailable
                enabled: root.mixer.masterOutEnabled
                text: qsTr("Exclusive")
                checked: root.mixer.masterOutExclusive
                onToggled: root.mixer.setMasterOutExclusive(checked)
                font.pixelSize: Theme.fontSmall
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Use this device alone, past Windows' mixer: the sound comes sooner, and no other program is heard on it meanwhile. A device that refuses it plays shared.")
            }
            Text {
                visible: root.mixer.masterOutExclusiveRefused
                text: qsTr("plays shared")
                color: Theme.warning
                font.pixelSize: Theme.fontSmall
                ToolTip.visible: masterOutRefusedHover.hovered
                ToolTip.text: qsTr("This device did not keep its sample rate in exclusive mode (its sound became rough), so it plays shared, through Windows' mixer. Untick and tick Exclusive to try again.")
                HoverHandler { id: masterOutRefusedHover }
            }
            MiniSlider {
                Layout.fillWidth: true
                Layout.minimumWidth: 50
                Layout.maximumWidth: 160
                enabled: root.mixer.masterOutEnabled
                opacity: enabled ? 1 : 0.4
                from: 0
                to: 1
                value: root.mixer.masterOutVolume
                onMoved: root.mixer.setMasterOutVolume(value)
                onResetRequested: root.mixer.setMasterOutVolume(1)
                ToolTip.visible: hovered || pressed
                ToolTip.text: qsTr("Master output volume %1 % (the stream is not changed)").arg(Math.round(value * 100))
            }
            Icon {
                visible: root.mixer.outputsShareDevice
                name: "triangle-alert"
                size: 12
                color: Theme.warning
            }
            Text {
                visible: root.mixer.outputsShareDevice
                text: qsTr("same device as the monitor")
                color: Theme.warning
                font.pixelSize: Theme.fontSmall
                ToolTip.visible: shareHover.hovered
                ToolTip.text: qsTr("Master output and monitor play on the same device: both are heard there. Choose another device for one of them.")
                HoverHandler { id: shareHover }
            }
            Item { Layout.fillWidth: true }
        }

        // Monitor: what this computer's headphones or speakers play.
        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            SmallCheck {
                text: qsTr("Monitor")
                checked: root.mixer.monitorEnabled
                onToggled: root.mixer.setMonitorEnabled(checked)
                font.pixelSize: Theme.fontSmall
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Listen on headphones or speakers. Soloed channels replace the master mix.")
            }
            FlatCombo {
                Layout.preferredWidth: 84
                enabled: root.mixer.monitorEnabled
                model: [qsTr("Master"), qsTr("Bus A"), qsTr("Bus B")]
                currentIndex: ["master", "bus_a", "bus_b"].indexOf(root.mixer.monitorSource)
                onActivated: index => root.mixer.setMonitorSource(["master", "bus_a", "bus_b"][index])
                font.pixelSize: Theme.fontSmall
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("The mix to listen to")
            }
            FlatCombo {
                Layout.fillWidth: true
                Layout.minimumWidth: 60
                Layout.maximumWidth: 240
                enabled: root.mixer.monitorEnabled
                model: root.mixer.monitorDevices
                currentIndex: root.mixer.monitorDeviceIndex
                onActivated: index => root.mixer.setMonitorDeviceIndex(index)
                font.pixelSize: Theme.fontSmall
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Headphones or speakers")
            }
            SmallCheck {
                visible: root.mixer.monitorExclusiveAvailable
                enabled: root.mixer.monitorEnabled
                text: qsTr("Exclusive")
                checked: root.mixer.monitorExclusive
                onToggled: root.mixer.setMonitorExclusive(checked)
                font.pixelSize: Theme.fontSmall
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Use this device alone, past Windows' mixer: the sound comes sooner, and no other program is heard on it meanwhile. A device that refuses it plays shared.")
            }
            Text {
                visible: root.mixer.monitorExclusiveRefused
                text: qsTr("plays shared")
                color: Theme.warning
                font.pixelSize: Theme.fontSmall
                ToolTip.visible: monitorRefusedHover.hovered
                ToolTip.text: qsTr("This device did not keep its sample rate in exclusive mode (its sound became rough), so it plays shared, through Windows' mixer. Untick and tick Exclusive to try again.")
                HoverHandler { id: monitorRefusedHover }
            }
            MiniSlider {
                Layout.fillWidth: true
                Layout.minimumWidth: 50
                Layout.maximumWidth: 160
                enabled: root.mixer.monitorEnabled
                opacity: enabled ? 1 : 0.4
                from: 0
                to: 1
                value: root.mixer.monitorVolume
                onMoved: root.mixer.setMonitorVolume(value)
                onResetRequested: root.mixer.setMonitorVolume(1)
                ToolTip.visible: hovered || pressed
                ToolTip.text: qsTr("Monitor volume %1 %").arg(Math.round(value * 100))
            }
            Item { Layout.fillWidth: true }
            LoudnessReadout {
                Layout.minimumWidth: implicitWidth
                mixer: root.mixer
                target: root.loudnessTarget
            }
        }

        Text {
            Layout.fillWidth: true
            text: root.mixer.statusText
            visible: root.mixer.hasError || root.mixer.statusText !== qsTr("Running")
            color: root.mixer.hasError ? Theme.programTally : Theme.textDisabled
            font.pixelSize: 10
            elide: Text.ElideRight
            ToolTip.visible: statusHover.hovered
            ToolTip.text: root.mixer.statusText
            HoverHandler { id: statusHover }
        }

        // Scrolls up and down only when the panel is lower than one strip.
        Flickable {
            id: stripArea
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: width
            contentHeight: root.rows === 1 ? root.stripHeight + root.barRoom : height
            boundsBehavior: Flickable.StopAtBounds
            // Wheel, trackpad and scroll bars only: dragging belongs to the faders.
            // (Flickable.acceptedButtons would do, but needs Qt 6.9.)
            interactive: false
            WheelHandler {
                orientation: Qt.Vertical
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                target: null
                onWheel: event => {
                    const step = root.wheelStep(event.pixelDelta.y, event.angleDelta.y)
                    if (!channelGrid.oneRow)
                        channelGrid.scrollY(step)
                    else if (stripArea.contentHeight > stripArea.height + 1)
                        stripArea.contentY = Math.max(0, Math.min(stripArea.contentHeight - stripArea.height,
                                                                  stripArea.contentY - step))
                    else if (Math.abs(event.angleDelta.y) > Math.abs(event.angleDelta.x))
                        channelGrid.scrollX(step) // a plain mouse wheel reaches every channel
                }
            }
            WheelHandler {
                orientation: Qt.Horizontal
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                target: null
                onWheel: event => {
                    if (channelGrid.oneRow && Math.abs(event.angleDelta.x) >= Math.abs(event.angleDelta.y))
                        channelGrid.scrollX(root.wheelStep(event.pixelDelta.x, event.angleDelta.x))
                }
            }
            ScrollBar.vertical: ScrollBar {
                policy: stripArea.contentHeight > stripArea.height + 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }

            Loader {
                id: pinnedBuses
                active: root.busesPinned
                sourceComponent: busStrips
            }

            GridView {
                id: channelGrid
                readonly property bool oneRow: root.rows === 1

                anchors.left: pinnedBuses.active ? pinnedBuses.right : parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                // One row: one cell high, with room for the scroll bar. Rows: the gap
                // below the last one needs no scrolling.
                height: oneRow ? root.stripHeight + root.barRoom : stripArea.height + root.stripGap
                clip: true
                model: root.mixer
                cellWidth: root.stripWidth + root.stripGap
                cellHeight: root.stripHeight + root.stripGap
                flow: oneRow ? GridView.FlowTopToBottom : GridView.FlowLeftToRight
                header: root.busesPinned ? null : busStrips
                // A header appears before the current position: show it.
                onHeaderItemChanged: Qt.callLater(positionViewAtBeginning)
                boundsBehavior: Flickable.StopAtBounds
                interactive: false // see stripArea

                function scrollX(step) {
                    contentX = Math.max(originX, Math.min(originX + contentWidth - width, contentX - step))
                }
                function scrollY(step) {
                    contentY = Math.max(originY, Math.min(originY + contentHeight - height, contentY - step))
                }
                // Shown whenever strips overflow, so a cut-off strip reads as scrollable.
                ScrollBar.horizontal: ScrollBar {
                    policy: channelGrid.oneRow && channelGrid.contentWidth > channelGrid.width
                            ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                }
                ScrollBar.vertical: ScrollBar {
                    policy: !channelGrid.oneRow && channelGrid.contentHeight > channelGrid.height + 1
                            ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                }

                Text {
                    anchors.centerIn: parent
                    visible: channelGrid.count === 0 && root.busesPinned
                    width: parent.width - 2 * Theme.spacing
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: qsTr("No audio sources. Add an audio input or a video file, or enable the test tone of a test pattern.")
                    color: Theme.textDisabled
                    font.pixelSize: Theme.fontSmall
                }

                delegate: Rectangle {
                    id: strip
                    required property var model
                    width: root.stripWidth
                    height: root.stripHeight
                    radius: Theme.radius
                    color: Theme.surfaceRaised
                    border.color: strip.model.onAir && !strip.model.muted ? Theme.programTally : Theme.border

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 4
                        spacing: 3

                        // Two lines, so names that start alike ("PTZ Camera", "PTZ Camera 2")
                        // stay apart; the whole name in the tooltip.
                        Text {
                            id: channelName
                            Layout.fillWidth: true
                            text: strip.model.name
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            lineHeight: 0.9
                            // Room for two lines on every strip: the faders stay level.
                            Layout.preferredHeight: Math.ceil(font.pixelSize * 2.2)
                            verticalAlignment: Text.AlignVCenter
                            horizontalAlignment: Text.AlignHCenter
                            color: Theme.textPrimary
                            font.pixelSize: Theme.fontSmall
                            ToolTip.visible: nameHover.hovered && channelName.truncated
                            ToolTip.text: strip.model.name
                            HoverHandler { id: nameHover }
                        }

                        // Trim (input gain).
                        MiniSlider {
                            id: trim
                            Layout.fillWidth: true
                            bipolar: true
                            from: root.mixer.minGainDb
                            to: root.mixer.maxGainDb
                            stepSize: 0.5
                            value: strip.model.gainDb
                            onMoved: root.mixer.setGainDb(strip.model.inputId, value)
                            onResetRequested: root.mixer.setGainDb(strip.model.inputId, 0)
                            ToolTip.visible: hovered || pressed
                            ToolTip.text: qsTr("Trim %1 dB (double-click: 0)").arg((value > 0 ? "+" : "") + value.toFixed(1))
                        }

                        // Pan (balance).
                        MiniSlider {
                            Layout.fillWidth: true
                            bipolar: true
                            from: -1
                            to: 1
                            stepSize: 0.05
                            value: strip.model.pan
                            onMoved: root.mixer.setPan(strip.model.inputId, value)
                            onResetRequested: root.mixer.setPan(strip.model.inputId, 0)
                            ToolTip.visible: hovered || pressed
                            ToolTip.text: value === 0 ? qsTr("Pan centre (double-click: centre)")
                                                      : qsTr("Pan %1 %2 %").arg(value < 0 ? qsTr("L") : qsTr("R"))
                                                                           .arg(Math.round(Math.abs(value) * 100))
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 2

                            Meter { Layout.fillHeight: true; peakDb: strip.model.peakLeft }
                            Meter { Layout.fillHeight: true; peakDb: strip.model.peakRight }
                            Fader {
                                id: fader
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                from: root.mixer.minFaderDb
                                to: root.mixer.maxFaderDb
                                value: strip.model.volumeDb
                                onMoved: root.mixer.setVolumeDb(strip.model.inputId, value)
                                onResetRequested: root.mixer.setVolumeDb(strip.model.inputId, 0)
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: root.dbText(fader.value)
                            color: Theme.textSecondary
                            font.pixelSize: Theme.fontSmall
                        }

                        RowLayout {
                            Layout.alignment: Qt.AlignHCenter
                            spacing: 2
                            SmallToggle {
                                text: "M"
                                onColor: Theme.programTally
                                checked: strip.model.muted
                                onClicked: root.mixer.setMuted(strip.model.inputId, checked)
                                ToolTip.text: qsTr("Mute")
                            }
                            SmallToggle {
                                text: "S"
                                onColor: Theme.warning
                                checked: strip.model.solo
                                onClicked: root.mixer.setSolo(strip.model.inputId, checked)
                                ToolTip.text: qsTr("Solo: listen to this channel on the monitor only")
                            }
                        }
                        RowLayout {
                            Layout.alignment: Qt.AlignHCenter
                            spacing: 2
                            SmallToggle {
                                implicitWidth: 32
                                text: qsTr("AFV")
                                onColor: Theme.previewTally
                                checked: strip.model.followsVideo
                                onClicked: root.mixer.setFollowsVideo(strip.model.inputId, checked)
                                ToolTip.text: qsTr("Audio follows video: heard only while the source is on Program")
                            }
                            SmallToggle {
                                implicitWidth: 24
                                text: qsTr("FX")
                                onColor: Theme.accent
                                checkable: false
                                checked: strip.model.fxActive
                                onClicked: fxDialog.openFor(strip.model.inputId, strip.model.name)
                                ToolTip.text: qsTr("Input channels, noise gate, equalizer, compressor and delay")
                            }
                        }
                        // Routing: the buses this channel feeds.
                        RowLayout {
                            Layout.alignment: Qt.AlignHCenter
                            spacing: 2
                            SmallToggle {
                                implicitWidth: 24
                                text: qsTr("MS")
                                onColor: Theme.textPrimary
                                checked: strip.model.routeMaster
                                onClicked: root.mixer.setRoute(strip.model.inputId, "master", checked)
                                ToolTip.text: qsTr("Send to the master bus")
                            }
                            SmallToggle {
                                implicitWidth: 16
                                text: "A"
                                onColor: Theme.textPrimary
                                checked: strip.model.routeA
                                onClicked: root.mixer.setRoute(strip.model.inputId, "bus_a", checked)
                                ToolTip.text: qsTr("Send to Bus A")
                            }
                            SmallToggle {
                                implicitWidth: 16
                                text: "B"
                                onColor: Theme.textPrimary
                                checked: strip.model.routeB
                                onClicked: root.mixer.setRoute(strip.model.inputId, "bus_b", checked)
                                ToolTip.text: qsTr("Send to Bus B")
                            }
                        }
                    }
                }
            }
        }
    }
}
