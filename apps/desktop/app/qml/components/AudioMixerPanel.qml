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
    readonly property int stripWidth: 84
    readonly property int stripGap: 4
    // Every strip has the same sections at the same heights, so that meters, faders and
    // buttons line up across buses and channels: name (two lines), trim and pan, meters and
    // fader, the fader's value, three rows of buttons.
    readonly property int stripSpacing: 3
    readonly property int nameHeight: Math.ceil(Theme.fontSmall * 2.2)
    readonly property int knobsHeight: 2 * 16 + stripSpacing
    readonly property int toggleHeight: 20
    readonly property int buttonsHeight: 3 * toggleHeight + 2 * stripSpacing
    readonly property int barRoom: 10 // scroll bar
    // Lowest strip: the fader keeps a track of about 90 px; a lower panel scrolls instead of
    // squeezing the fader.
    readonly property int minStripHeight: 250
    // Height at which the whole mixer shows without scrolling: title, outputs, info line,
    // one row of strips at their lowest. The window gives the panels below the monitors at
    // least this much when it can.
    readonly property real comfortableHeight: Theme.headerHeight + 2 + 4 * Theme.spacing
        + outputsGrid.implicitHeight + 20 + minStripHeight + barRoom
    // Every channel side by side when they fit; otherwise rows of at least minStripHeight when
    // they fit; a strip grows to 300 px and no further.
    readonly property bool channelsFitInOneRow:
        root.mixer.count * (stripWidth + stripGap) <= stripArea.width - (pinnedBuses.item ? pinnedBuses.item.width : 0)
    readonly property int rows: busesPinned && !channelsFitInOneRow
        ? Math.max(1, Math.floor((stripArea.height + stripGap) / (minStripHeight + stripGap))) : 1
    readonly property real stripHeight: rows > 1
        ? Math.min(300, Math.floor((stripArea.height + stripGap) / rows) - stripGap)
        : Math.max(minStripHeight, Math.min(300, stripArea.height - barRoom))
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
                GradientStop { position: 0.0; color: Theme.meterHigh }
                GradientStop { position: 0.05; color: Theme.meterHigh }
                GradientStop { position: 0.06; color: Theme.meterMid }
                GradientStop { position: 0.2; color: Theme.meterMid }
                GradientStop { position: 0.21; color: Theme.meterLow }
                GradientStop { position: 1.0; color: Qt.darker(Theme.meterLow, 1.6) }
            }
        }
        Rectangle {
            anchors.top: parent.top
            width: parent.width
            height: parent.height * (1 - meter.level)
            radius: 1
            color: Theme.meterTrack
        }

        // Peak hold: the highest peak for 1.5 s, then the level again.
        property real holdDb: -100
        readonly property real holdLevel: Math.max(0, Math.min(1, (holdDb - root.meterFloor) / -root.meterFloor))
        onPeakDbChanged: {
            if (peakDb >= holdDb) {
                holdDb = peakDb
                holdTimer.restart()
            }
        }
        Timer {
            id: holdTimer
            interval: 1500
            onTriggered: meter.holdDb = meter.peakDb
        }
        Rectangle {
            visible: meter.holdLevel > 0
            y: Math.min(parent.height - height, parent.height * (1 - meter.holdLevel))
            width: parent.width
            height: 2
            color: meter.holdDb >= -3 ? Theme.meterHigh
                 : meter.holdDb >= -12 ? Theme.meterMid : Theme.textPrimary
        }
    }

    // Left and right meters of a strip with a peak hold and a clip lamp. The hold line stays
    // at the highest peak for 1.5 s, then follows the level down. The lamp on top lights when
    // a side reaches 0 dBFS and stays lit until clicked.
    component MeterPair: Item {
        id: pair
        property real peakLeft: -100
        property real peakRight: -100
        property bool clipped: false
        readonly property int lampHeight: 4

        implicitWidth: 12

        function check(db) {
            if (db >= -0.1)
                pair.clipped = true
        }
        onPeakLeftChanged: check(peakLeft)
        onPeakRightChanged: check(peakRight)

        // Clip lamp above the meters (the meters' scale starts below it, as the dB marks).
        Rectangle {
            width: parent.width
            height: pair.lampHeight - 1
            radius: 1
            color: pair.clipped ? Theme.meterHigh : Theme.meterTrack
        }
        Row {
            y: pair.lampHeight
            width: parent.width
            height: parent.height - pair.lampHeight
            spacing: 2
            Meter { width: 5; height: parent.height; peakDb: pair.peakLeft }
            Meter { width: 5; height: parent.height; peakDb: pair.peakRight }
        }

        TapHandler { onTapped: pair.clipped = false }
        HoverHandler { id: pairHover }
        ToolTip.visible: pairHover.hovered && pair.clipped
        ToolTip.delay: 300
        ToolTip.text: qsTr("Reached 0 dBFS (clipping) — click to clear")
    }

    // dB marks left of the meters, on the meters' scale (0 dBFS at the top).
    component DbScale: Item {
        // Top of the meters' scale, below the clip lamp of MeterPair.
        property int topInset: 4
        implicitWidth: 15
        Repeater {
            model: [0, -6, -12, -24, -48]
            delegate: Text {
                required property int modelData
                // −6 only where it does not touch 0.
                visible: modelData !== -6 || parent.height >= 130
                anchors.right: parent.right
                readonly property real scaleHeight: parent.height - parent.topInset
                y: Math.max(0, Math.min(parent.height - height,
                                        parent.topInset + scaleHeight * modelData / root.meterFloor - height / 2))
                text: modelData === 0 ? "0" : "−" + (-modelData)
                color: Theme.textDisabled
                font.pixelSize: 8
            }
        }
    }

    component SmallToggle: Button {
        id: toggle
        property color onColor: Theme.accent
        // Light fills (solo, routing) take dark text; the others white.
        readonly property bool lightFill: onColor.hslLightness > 0.6
        checkable: true
        // The buttons of a row share the strip's width equally (flush left and right).
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        implicitWidth: 26
        implicitHeight: root.toggleHeight
        padding: 0
        font.pixelSize: 10
        font.bold: true
        background: Rectangle {
            radius: 3
            color: toggle.checked ? toggle.onColor : (toggle.hovered ? Theme.surfaceHover : Theme.surface)
            border.color: toggle.checked ? toggle.onColor : Theme.border
        }
        contentItem: Text {
            text: toggle.text
            color: toggle.checked ? (toggle.lightFill ? Theme.background : Theme.onColor) : Theme.textSecondary
            font: toggle.font
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        ToolTip.visible: hovered
        ToolTip.delay: 600
    }

    // Name cell of an output in the outputs grid: switch, icon and name (a click on the name
    // switches too), all of the same width so the columns after it line up.
    component OutputName: RowLayout {
        id: outputName
        property string iconName
        property string text
        property bool checked
        property string toolTip
        signal toggled(bool on)

        // In a narrow mixer the name gives way first (switch and icon stay).
        Layout.fillWidth: true
        Layout.preferredWidth: 104
        Layout.maximumWidth: 104
        Layout.minimumWidth: 36
        spacing: 6

        SmallCheck {
            checked: outputName.checked
            onToggled: outputName.toggled(checked)
        }
        Icon {
            name: outputName.iconName
            size: 13
            color: outputName.checked ? Theme.textPrimary : Theme.textSecondary
        }
        Text {
            Layout.fillWidth: true
            text: outputName.text
            color: outputName.checked ? Theme.textPrimary : Theme.textSecondary
            font.pixelSize: Theme.fontSmall
            elide: Text.ElideRight
            TapHandler { onTapped: outputName.toggled(!outputName.checked) }
        }
        HoverHandler { id: nameHover }
        ToolTip.visible: nameHover.hovered
        ToolTip.delay: 600
        ToolTip.text: outputName.toolTip
    }

    ChannelFxDialog {
        id: fxDialog
        mixer: root.mixer
    }

    // Pixels to scroll: exact from a trackpad, half a strip per notch of a mouse wheel.
    function wheelStep(pixels, angle) {
        return pixels !== 0 ? pixels : angle / 120 * stripWidth / 2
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
        radius: Theme.radiusLarge
        // Master: a blue bar on top and a light blue tint.
        color: busStrip.master ? Qt.tint(Theme.surfaceRaised, Theme.tint(Theme.accent, 0.07)) : Theme.surfaceRaised
        border.color: Theme.border

        Rectangle {
            visible: busStrip.master
            anchors.top: parent.top
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width - 2 * Theme.radiusLarge
            height: 3
            radius: 1.5
            color: Theme.accent
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 4
            spacing: root.stripSpacing

            Text {
                Layout.fillWidth: true
                Layout.preferredHeight: root.nameHeight
                verticalAlignment: Text.AlignVCenter
                horizontalAlignment: Text.AlignHCenter
                text: busStrip.label.toUpperCase()
                color: busStrip.master ? Theme.accent : Theme.textSecondary
                font.pixelSize: Theme.fontSmall
                font.bold: true
                font.letterSpacing: 0.5
            }
            // Where a channel has its trim and pan.
            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: root.knobsHeight
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 2
                DbScale { Layout.fillHeight: true }
                MeterPair {
                    Layout.fillHeight: true
                    peakLeft: busStrip.peakLeft
                    peakRight: busStrip.peakRight
                }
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
            DbStepper {
                Layout.fillWidth: true
                from: root.mixer.minFaderDb
                to: root.mixer.maxFaderDb
                value: busFader.value
                onEdited: v => busStrip.volumeMoved(v)
            }
            // Three rows of buttons high, as on a channel.
            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: root.buttonsHeight

                RowLayout {
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    spacing: 2
                    SmallToggle {
                        text: "M"
                        onColor: Theme.programTally
                        checked: busStrip.muted
                        onClicked: busStrip.muteToggled(checked)
                        ToolTip.text: qsTr("Mute %1").arg(busStrip.label)
                    }
                    SmallToggle {
                        text: "LIM"
                        onColor: Theme.warning
                        checked: busStrip.limiter
                        onClicked: root.mixer.setBusLimiter(busStrip.busName, checked)
                        ToolTip.text: qsTr("Limiter: keeps %1 below −1 dBFS").arg(busStrip.label)
                    }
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

        // Master out and monitor as a grid (columns line up across both rows, like a CSS
        // grid): switch, icon and name | source | device | Exclusive | volume | … | loudness.
        // The master out's device takes the source column too; the loudness card spans both
        // rows.
        GridLayout {
            id: outputsGrid
            Layout.fillWidth: true
            columns: 7
            rowSpacing: 6
            columnSpacing: 8

            // Row 1: master output, the master as streamed, on an output of this computer (a
            // sound card, a mixing desk over USB, the headphone jack) for the venue's sound system.
            OutputName {
                Layout.row: 0
                Layout.column: 0
                iconName: "volume-2"
                text: qsTr("Master Out")
                checked: root.mixer.masterOutEnabled
                onToggled: on => root.mixer.setMasterOutEnabled(on)
                toolTip: qsTr("Play the master, as streamed, on an output of this computer: the sound system of the venue. Solo does not change it.")
            }
            FlatCombo {
                Layout.row: 0
                Layout.column: 1
                Layout.columnSpan: 2
                Layout.fillWidth: true
                Layout.minimumWidth: 90
                Layout.maximumWidth: 360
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
                Layout.row: 0
                Layout.column: 3
                // Always in place on Windows, so nothing moves when the device changes.
                visible: Qt.platform.os === "windows"
                enabled: root.mixer.masterOutEnabled && root.mixer.masterOutExclusiveAvailable
                text: qsTr("Exclusive")
                checked: root.mixer.masterOutExclusive
                onToggled: root.mixer.setMasterOutExclusive(checked)
                font.pixelSize: Theme.fontSmall
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Use this device alone, past Windows' mixer: the sound comes sooner, and no other program is heard on it meanwhile. A device that refuses it plays shared.")
            }
            MiniSlider {
                Layout.row: 0
                Layout.column: 4
                Layout.fillWidth: true
                Layout.minimumWidth: 44
                Layout.maximumWidth: 180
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

            // Row 2: monitor, what this computer's headphones or speakers play.
            OutputName {
                Layout.row: 1
                Layout.column: 0
                iconName: "headphones"
                text: qsTr("Monitor")
                checked: root.mixer.monitorEnabled
                onToggled: on => root.mixer.setMonitorEnabled(on)
                toolTip: qsTr("Listen on headphones or speakers. Soloed channels replace the master mix.")
            }
            FlatCombo {
                Layout.row: 1
                Layout.column: 1
                Layout.preferredWidth: 76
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
                Layout.row: 1
                Layout.column: 2
                Layout.fillWidth: true
                Layout.minimumWidth: 60
                Layout.maximumWidth: 360 - 76 - outputsGrid.columnSpacing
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
                Layout.row: 1
                Layout.column: 3
                visible: Qt.platform.os === "windows"
                enabled: root.mixer.monitorEnabled && root.mixer.monitorExclusiveAvailable
                text: qsTr("Exclusive")
                checked: root.mixer.monitorExclusive
                onToggled: root.mixer.setMonitorExclusive(checked)
                font.pixelSize: Theme.fontSmall
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Use this device alone, past Windows' mixer: the sound comes sooner, and no other program is heard on it meanwhile. A device that refuses it plays shared.")
            }
            MiniSlider {
                Layout.row: 1
                Layout.column: 4
                Layout.fillWidth: true
                Layout.minimumWidth: 44
                Layout.maximumWidth: 180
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

            // Free space, then the loudness of the master in a card over both rows.
            Item {
                Layout.row: 0
                Layout.column: 5
                Layout.rowSpan: 2
                Layout.fillWidth: true
            }
            Rectangle {
                Layout.row: 0
                Layout.column: 6
                Layout.rowSpan: 2
                Layout.fillHeight: true
                Layout.preferredWidth: loudness.implicitWidth + 20
                radius: Theme.radius
                color: Theme.surface
                border.color: Theme.border

                LoudnessReadout {
                    id: loudness
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.margins: 10
                    mixer: root.mixer
                    target: root.loudnessTarget
                }
            }
        }

        // Messages of the audio engine and the outputs, in a line of their own that is always
        // there: a message that comes and goes does not move the strips. One line; the whole
        // text in the tooltip.
        Rectangle {
            id: infoBar
            // Each message: [text, tooltip]; the most serious first.
            readonly property var messages: {
                const list = []
                const status = root.mixer.statusText
                if (root.mixer.hasError || status !== qsTr("Running"))
                    list.push([status, status])
                if (root.mixer.outputsShareDevice)
                    list.push([qsTr("Master out and monitor on the same device"),
                               qsTr("Master output and monitor play on the same device: both are heard there. Choose another device for one of them.")])
                const refused = qsTr("This device did not keep its sample rate in exclusive mode (its sound became rough), so it plays shared, through Windows' mixer. Untick and tick Exclusive to try again.")
                if (root.mixer.masterOutExclusiveRefused)
                    list.push([qsTr("Master out plays shared"), refused])
                if (root.mixer.monitorExclusiveRefused)
                    list.push([qsTr("Monitor plays shared"), refused])
                return list
            }
            readonly property bool quiet: messages.length === 0
            Layout.fillWidth: true
            Layout.preferredHeight: 20
            radius: Theme.radius
            color: quiet ? "transparent"
                 : root.mixer.hasError ? Theme.tint(Theme.programTally, 0.14) : Theme.tint(Theme.warning, 0.12)
            border.color: quiet ? Theme.border
                        : root.mixer.hasError ? Theme.programTally : Theme.tint(Theme.warning, 0.5)

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 6
                anchors.rightMargin: 6
                spacing: 6

                Rectangle {
                    visible: infoBar.quiet
                    Layout.preferredWidth: 6
                    Layout.preferredHeight: 6
                    radius: 3
                    color: Theme.previewTally
                }
                Icon {
                    visible: !infoBar.quiet
                    name: "triangle-alert"
                    size: 12
                    color: root.mixer.hasError ? Theme.programTally : Theme.warning
                }
                Text {
                    Layout.fillWidth: true
                    text: infoBar.quiet ? qsTr("Audio engine running")
                                        : infoBar.messages.map(m => m[0]).join("  ·  ")
                    color: infoBar.quiet ? Theme.textDisabled
                         : root.mixer.hasError ? Theme.programTally : Theme.warning
                    font.pixelSize: 10
                    elide: Text.ElideRight
                }
            }
            HoverHandler { id: infoHover }
            ToolTip.visible: infoHover.hovered && !infoBar.quiet
            ToolTip.delay: 300
            ToolTip.text: infoBar.messages.map(m => m[1]).join("\n")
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
                    readonly property bool live: strip.model.onAir && !strip.model.muted
                    width: root.stripWidth
                    height: root.stripHeight
                    radius: Theme.radiusLarge
                    // Heard on air: a red frame and tint.
                    color: strip.live ? Qt.tint(Theme.surfaceRaised, Theme.tint(Theme.programTally, 0.08))
                                      : Theme.surfaceRaised
                    border.color: strip.live ? Theme.programTally : Theme.border
                    border.width: strip.live ? 2 : 1

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 4
                        spacing: root.stripSpacing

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
                            Layout.preferredHeight: root.nameHeight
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
                            Layout.preferredHeight: 16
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
                            Layout.preferredHeight: 16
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

                            DbScale { Layout.fillHeight: true }
                            MeterPair {
                                Layout.fillHeight: true
                                peakLeft: strip.model.peakLeft
                                peakRight: strip.model.peakRight
                            }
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

                        DbStepper {
                            Layout.fillWidth: true
                            from: root.mixer.minFaderDb
                            to: root.mixer.maxFaderDb
                            value: fader.value
                            onEdited: v => root.mixer.setVolumeDb(strip.model.inputId, v)
                        }

                        RowLayout {
                            Layout.fillWidth: true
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
                                onColor: Theme.solo
                                checked: strip.model.solo
                                onClicked: root.mixer.setSolo(strip.model.inputId, checked)
                                ToolTip.text: qsTr("Solo: listen to this channel on the monitor only")
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            SmallToggle {
                                text: qsTr("AFV")
                                onColor: Theme.previewTally
                                checked: strip.model.followsVideo
                                onClicked: root.mixer.setFollowsVideo(strip.model.inputId, checked)
                                ToolTip.text: qsTr("Audio follows video: heard only while the source is on Program")
                            }
                            SmallToggle {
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
                            Layout.fillWidth: true
                            spacing: 2
                            SmallToggle {
                                text: qsTr("MS")
                                onColor: Theme.textPrimary
                                checked: strip.model.routeMaster
                                onClicked: root.mixer.setRoute(strip.model.inputId, "master", checked)
                                ToolTip.text: qsTr("Send to the master bus")
                            }
                            SmallToggle {
                                text: "A"
                                onColor: Theme.textPrimary
                                checked: strip.model.routeA
                                onClicked: root.mixer.setRoute(strip.model.inputId, "bus_a", checked)
                                ToolTip.text: qsTr("Send to Bus A")
                            }
                            SmallToggle {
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
