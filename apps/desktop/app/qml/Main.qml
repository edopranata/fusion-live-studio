import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

ApplicationWindow {
    id: window

    required property ProjectViewModel projectViewModel
    required property InputListModel inputListModel
    required property SwitcherViewModel switcherViewModel
    required property SceneListModel sceneListModel
    required property SceneEditorModel sceneEditorModel
    required property PictureEditorModel pictureEditorModel
    required property AudioMixerModel audioMixerModel
    required property PlaybackControlModel playbackControlModel
    required property PlaybackControlModel programPlaybackModel
    required property DocumentControlModel previewDocumentModel
    required property DocumentControlModel programDocumentModel
    required property PageKeysModel previewPageKeysModel
    required property PageKeysModel programPageKeysModel
    required property OutputViewModel outputViewModel
    required property PreflightModel preflightModel
    required property ReplayViewModel replayViewModel
    required property DisplayOutputModel displayOutputModel
    required property NdiOutputModel ndiOutputModel
    required property VirtualCameraModel virtualCameraModel
    required property PtzViewModel ptzViewModel
    required property AppSettingsModel appSettingsModel
    required property ClockModel clockModel
    required property SnapshotModel snapshotModel
    required property StorageModel storageModel
    required property MidiModel midiModel
    required property AsioChannelsModel asioChannelsModel

    // Interface size of the main window (Application Settings): the header, the workspace,
    // the status bar and the overlay (popups, dialogs, menus, tooltips) are drawn larger
    // or smaller. The native menu bar and the other windows keep their size.
    readonly property real uiScale: appSettingsModel.uiScale / 100
    // The overlay fills the window at its own size; it is set again after every change.
    function fitOverlay() {
        const overlay = Overlay.overlay
        if (!overlay)
            return
        overlay.transformOrigin = Item.TopLeft
        overlay.scale = uiScale
        const w = width / uiScale
        const h = height / uiScale
        if (Math.abs(overlay.width - w) > 0.5)
            overlay.width = w
        if (Math.abs(overlay.height - h) > 0.5)
            overlay.height = h
    }
    onUiScaleChanged: fitOverlay()
    onWidthChanged: Qt.callLater(fitOverlay)
    onHeightChanged: Qt.callLater(fitOverlay)
    Connections {
        target: window.Overlay.overlay
        // Qt sizes the overlay to the window when the window changes.
        function onWidthChanged() { Qt.callLater(window.fitOverlay) }
        function onHeightChanged() { Qt.callLater(window.fitOverlay) }
    }
    // "windowed", "maximized" or "fullscreen" (Settings › Application Settings).
    required property string startMode

    // Text of the error dialog; errors come from several view models.
    property string errorText

    // Set once the user has confirmed closing with unsaved changes.
    property bool closeConfirmed: false
    // Set once the user has confirmed closing while streaming or recording.
    property bool liveCloseConfirmed: false
    // "new" or "edit": how the project settings dialog result is applied.

    readonly property string projectFileFilter: qsTr("Fusion Live Studio Project (*.flsproj)")

    width: 1600
    height: 900
    minimumWidth: 1100
    minimumHeight: 700
    visible: false // shown once complete, see startMode
    color: Theme.background
    title: projectViewModel.hasProject
           ? projectViewModel.projectName + (projectViewModel.dirty ? " •" : "") + " — Fusion Live Studio"
           : "Fusion Live Studio"

    palette {
        window: Theme.background
        windowText: Theme.textPrimary
        base: Theme.surface
        alternateBase: Theme.surfaceRaised
        text: Theme.textPrimary
        button: Theme.surfaceRaised
        buttonText: Theme.textPrimary
        highlight: Theme.accent
        highlightedText: "white"
        placeholderText: Theme.textDisabled
        mid: Theme.border
        dark: Theme.background
        light: Theme.surfaceHover
        toolTipBase: Theme.surfaceRaised
        toolTipText: Theme.textPrimary
        // Menu items and controls that cannot be used now are drawn muted, so they stand
        // apart from the ones that can (the palette above is for every state otherwise).
        disabled {
            windowText: Theme.textDisabled
            text: Theme.textDisabled
            buttonText: Theme.textDisabled
        }
    }

    Component.onCompleted: {
        fitOverlay()
        showAs(startMode)
    }

    function showAs(mode) {
        if (mode === "fullscreen")
            showFullScreen()
        else if (mode === "maximized")
            showMaximized()
        else
            showNormal()
    }

    // --screenshot-open: a dialog to picture ("settings", "settings:<page>", "add-input").
    function openForScreenshot(what) {
        const name = String(what)
        if (name === "settings" || name.startsWith("settings:"))
            settingsWindow.openAt(name.length > 9 ? name.substring(9) : "app")
        else if (name === "add-input")
            inputsPanel.openAddInput()
        else
            console.warn("--screenshot-open: unknown dialog", name)
    }

    // Puts every divider back where it is at start (a dragged divider has lost its binding).
    function resetPanels() {
        monitorRow.SplitView.preferredHeight = Qt.binding(() => monitorRow.defaultHeight)
        previewMonitor.SplitView.preferredWidth = Qt.binding(() => monitorRow.monitorWidth)
        switchColumn.SplitView.preferredWidth = Qt.binding(() => monitorRow.centreWidth)
        inputsPanel.SplitView.preferredWidth = Qt.binding(() => panelRow.inputsWidth)
        editorPanel.SplitView.preferredWidth = Qt.binding(() => panelRow.editorWidth)
    }

    // Runs action now, or after the user has saved or discarded unsaved changes.
    function runAfterUnsavedCheck(action) {
        if (projectViewModel.dirty) {
            unsavedChangesDialog.pendingAction = action
            unsavedChangesDialog.open()
        } else {
            action()
        }
    }

    function startNewProject() {
        runAfterUnsavedCheck(() => {
            projectSettingsDialog.title = qsTr("New Project")
            projectSettingsDialog.load(qsTr("Untitled Production"), projectViewModel.defaultVideoWidth,
                                       projectViewModel.defaultVideoHeight, projectViewModel.defaultFrameRate)
            projectSettingsDialog.open()
        })
    }

    function startOpenProject() {
        runAfterUnsavedCheck(() => {
            openProjectDialog.currentFolder = projectViewModel.defaultFolder
            openProjectDialog.open()
        })
    }

    function openRecent(filePath) {
        runAfterUnsavedCheck(() => projectViewModel.openRecentProject(filePath))
    }


    function startSaveAs() {
        saveAsDialog.currentFolder = projectViewModel.defaultFolder
        saveAsDialog.open()
    }

    onClosing: close => {
        if ((outputViewModel.streaming || outputViewModel.recording) && !liveCloseConfirmed) {
            close.accepted = false
            liveCloseDialog.open()
            return
        }
        if (projectViewModel.dirty && !closeConfirmed) {
            close.accepted = false
            runAfterUnsavedCheck(() => {
                closeConfirmed = true
                window.close()
            })
        }
    }

    // ---------------------------------------------------------------- Menu

    menuBar: MenuBar {
        FlatMenu {
            title: qsTr("&File")

            Action {
                text: qsTr("&New Project…")
                readonly property string iconName: "file-plus"
                shortcut: StandardKey.New
                onTriggered: window.startNewProject()
            }
            Action {
                text: qsTr("&Open Project…")
                readonly property string iconName: "folder-open"
                shortcut: StandardKey.Open
                onTriggered: window.startOpenProject()
            }
            FlatMenu {
                id: recentMenu
                title: qsTr("Open &Recent")
                enabled: window.projectViewModel.recentProjects.length > 0

                Instantiator {
                    model: window.projectViewModel.recentProjects
                    delegate: IconMenuItem {
                        required property string modelData
                        text: modelData
                        onTriggered: window.openRecent(modelData)
                    }
                    onObjectAdded: (index, object) => recentMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => recentMenu.removeItem(object)
                }
            }
            MenuSeparator {}
            Action {
                text: qsTr("&Save")
                readonly property string iconName: "save"
                shortcut: StandardKey.Save
                enabled: window.projectViewModel.hasProject
                onTriggered: window.projectViewModel.saveProject()
            }
            Action {
                text: qsTr("Save &As…")
                readonly property string iconName: "save-all"
                shortcut: StandardKey.SaveAs
                enabled: window.projectViewModel.hasProject
                onTriggered: window.startSaveAs()
            }
            Action {
                text: qsTr("&Export Configuration (JSON)…")
                readonly property string iconName: "file-braces"
                enabled: window.projectViewModel.hasProject
                onTriggered: {
                    exportDialog.currentFolder = window.projectViewModel.defaultFolder
                    exportDialog.open()
                }
            }
            MenuSeparator {}
            Action {
                text: qsTr("&Close Project")
                readonly property string iconName: "folder-x"
                enabled: window.projectViewModel.hasProject
                onTriggered: window.runAfterUnsavedCheck(() => window.projectViewModel.closeProject())
            }
            MenuSeparator {}
            Action {
                text: qsTr("&Quit")
                readonly property string iconName: "log-out"
                shortcut: StandardKey.Quit
                onTriggered: window.close()
            }
        }

        FlatMenu {
            title: qsTr("S&ettings")

            Action {
                text: qsTr("&Application Settings…")
                readonly property string iconName: "settings"
                shortcut: StandardKey.Preferences
                onTriggered: settingsWindow.openAt("app")
            }
            Action {
                text: qsTr("Cache and &Logs…")
                readonly property string iconName: "hard-drive"
                onTriggered: settingsWindow.openAt("storage")
            }
            MenuSeparator {}
            Action {
                text: qsTr("Project Se&ttings…")
                readonly property string iconName: "sliders-horizontal"
                enabled: window.projectViewModel.hasProject
                onTriggered: settingsWindow.openAt("project")
            }
            Action {
                text: qsTr("&Output Settings…")
                readonly property string iconName: "radio-tower"
                enabled: window.projectViewModel.hasProject
                onTriggered: settingsWindow.openAt("outputs")
            }
            MenuSeparator {}
            Action {
                text: qsTr("Pre-flight &Check…")
                readonly property string iconName: "list-checks"
                enabled: window.projectViewModel.hasProject
                onTriggered: settingsWindow.openAt("preflight")
            }
        }

        FlatMenu {
            title: qsTr("&View")

            Action {
                text: qsTr("F&ull Screen")
                shortcut: StandardKey.FullScreen
                checkable: true
                checked: window.visibility === Window.FullScreen
                onTriggered: {
                    window.showAs(checked ? "fullscreen" : "windowed")
                    checked = Qt.binding(() => window.visibility === Window.FullScreen)
                }
            }
            Action {
                text: qsTr("&Reset Panel Sizes")
                readonly property string iconName: "panels-top-left"
                enabled: window.projectViewModel.hasProject
                onTriggered: window.resetPanels()
            }
            MenuSeparator {}
            FlatMenu {
                id: fullscreenProgramMenu
                title: qsTr("Fullscreen &Program On")
                enabled: window.projectViewModel.hasProject

                Instantiator {
                    model: window.displayOutputModel.screens
                    delegate: IconMenuItem {
                        required property var modelData
                        text: window.screenMenuText(modelData)
                        checkable: true
                        checked: window.displayOutputModel.screenName === modelData.name
                                 && window.displayOutputModel.content === "program"
                        onTriggered: {
                            window.displayOutputModel.openFullscreen(modelData.index, "program")
                            // A click toggles "checked" and drops the binding: restore it.
                            checked = Qt.binding(() => window.displayOutputModel.screenName === modelData.name
                                                       && window.displayOutputModel.content === "program")
                        }
                    }
                    onObjectAdded: (index, object) => fullscreenProgramMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => fullscreenProgramMenu.removeItem(object)
                }
            }
            FlatMenu {
                id: fullscreenMultiviewMenu
                title: qsTr("Fullscreen &Multiview On")
                enabled: window.projectViewModel.hasProject

                Instantiator {
                    model: window.displayOutputModel.screens
                    delegate: IconMenuItem {
                        required property var modelData
                        text: window.screenMenuText(modelData)
                        checkable: true
                        checked: window.displayOutputModel.screenName === modelData.name
                                 && window.displayOutputModel.content === "multiview"
                        onTriggered: {
                            window.displayOutputModel.openFullscreen(modelData.index, "multiview")
                            // A click toggles "checked" and drops the binding: restore it.
                            checked = Qt.binding(() => window.displayOutputModel.screenName === modelData.name
                                                       && window.displayOutputModel.content === "multiview")
                        }
                    }
                    onObjectAdded: (index, object) => fullscreenMultiviewMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => fullscreenMultiviewMenu.removeItem(object)
                }
            }
            Action {
                text: qsTr("P&TZ Controller")
                readonly property string iconName: "move"
                shortcut: "Ctrl+Shift+P"
                onTriggered: ptzWindow.showController()
            }
            MenuSeparator {}
            Action {
                text: qsTr("Program in a &Window")
                readonly property string iconName: "app-window"
                enabled: window.projectViewModel.hasProject
                onTriggered: window.displayOutputModel.openWindow("program")
            }
            Action {
                text: qsTr("Multiview in a W&indow")
                readonly property string iconName: "layout-grid"
                enabled: window.projectViewModel.hasProject
                onTriggered: window.displayOutputModel.openWindow("multiview")
            }
            FlatMenu {
                title: qsTr("Multiview &Layout")

                Action {
                    text: qsTr("&Standard (Preview and Program large)")
                    checkable: true
                    checked: window.displayOutputModel.layout === "standard"
                    onTriggered: {
                        window.displayOutputModel.setLayout("standard")
                        checked = Qt.binding(() => window.displayOutputModel.layout === "standard")
                    }
                }
                Action {
                    text: qsTr("&Grid (equal tiles)")
                    checkable: true
                    checked: window.displayOutputModel.layout === "grid"
                    onTriggered: {
                        window.displayOutputModel.setLayout("grid")
                        checked = Qt.binding(() => window.displayOutputModel.layout === "grid")
                    }
                }
            }
            MenuSeparator {}
            Action {
                // Over other applications on that display, e.g. a meeting that goes fullscreen.
                text: qsTr("Keep Fullscreen Output on &Top")
                checkable: true
                checked: window.displayOutputModel.onTop
                onTriggered: {
                    window.displayOutputModel.setOnTop(checked)
                    checked = Qt.binding(() => window.displayOutputModel.onTop)
                }
            }
            Action {
                text: qsTr("&Keep Display Awake")
                checkable: true
                checked: window.displayOutputModel.keepDisplayAwake
                onTriggered: {
                    window.displayOutputModel.setKeepDisplayAwake(checked)
                    checked = Qt.binding(() => window.displayOutputModel.keepDisplayAwake)
                }
            }
            MenuSeparator {}
            Action {
                text: qsTr("&Close Output")
                readonly property string iconName: "monitor-x"
                enabled: window.displayOutputModel.active
                onTriggered: window.displayOutputModel.close()
            }
        }

        FlatMenu {
            title: qsTr("&Help")

            Action {
                // The log files help when something went wrong during a show.
                text: qsTr("Open &Logs Folder")
                readonly property string iconName: "folder-open"
                onTriggered: window.storageModel.openLogsFolder()
            }
        }
    }

    // ------------------------------------------------------------- Top bar

    header: Item {
        implicitHeight: headerBar.height * window.uiScale
        Rectangle {
            id: headerBar
            width: parent.width / window.uiScale
            height: 44
            scale: window.uiScale
            transformOrigin: Item.TopLeft
            color: Theme.surface
            border.color: Theme.border

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 2 * Theme.spacing
                anchors.rightMargin: 2 * Theme.spacing
                spacing: 2 * Theme.spacing

                Text {
                    text: "FUSION LIVE STUDIO"
                    color: Theme.textPrimary
                    font.pixelSize: Theme.fontNormal
                    font.bold: true
                    font.letterSpacing: 2
                }
                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    Layout.topMargin: 10
                    Layout.bottomMargin: 10
                    color: Theme.border
                }
                Text {
                    text: window.projectViewModel.hasProject
                          ? window.projectViewModel.projectName + (window.projectViewModel.dirty ? "  •" : "")
                          : qsTr("No project")
                    color: window.projectViewModel.hasProject ? Theme.textPrimary : Theme.textSecondary
                    font.pixelSize: Theme.fontNormal
                }
                Text {
                    text: window.projectViewModel.formatSummary
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                }

                Item { Layout.fillWidth: true }

                // Outputs lose frames: the computer cannot encode all of them in time.
                Rectangle {
                    readonly property var vm: window.outputViewModel
                    visible: vm.framesDropping
                    implicitWidth: dropText.implicitWidth + 16 + 2 * Theme.spacing
                    implicitHeight: 24
                    radius: Theme.radius
                    color: Qt.darker(Theme.warning, 3)
                    border.color: Theme.warning
                    Icon {
                        anchors.right: dropText.left
                        anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        name: "triangle-alert"
                        size: 12
                        color: Theme.warning
                    }
                    Text {
                        id: dropText
                        anchors.centerIn: parent
                        anchors.horizontalCenterOffset: 8
                        text: qsTr("FRAMES LOST")
                        color: Theme.warning
                        font.pixelSize: Theme.fontSmall
                        font.bold: true
                        font.letterSpacing: 0.5
                    }
                    HoverHandler { id: dropHover }
                    ToolTip.visible: dropHover.hovered
                    ToolTip.delay: 300
                    ToolTip.text: qsTr("%1 lose frames: the computer cannot encode every output in time. "
                                       + "Use fewer outputs at once (ISO recordings, stream destinations, "
                                       + "replay buffer), close other applications, or connect the power "
                                       + "adapter: power saving slows the encoders down.").arg(vm.droppingOutputs)
                }

                // Streaming and recording: click to start or stop.
                OutputButton {
                    readonly property var vm: window.outputViewModel
                    label: qsTr("STREAM")
                    onColor: Theme.previewTally
                    enabled: window.projectViewModel.hasProject
                    mode: vm.streamState === "live" ? "on"
                         : (vm.streamState === "connecting" || vm.streamState === "reconnecting"
                            || vm.streamState === "stopping") ? "busy"
                         : vm.streamState === "error" ? "error" : "off"
                    time: vm.streaming && vm.streamState !== "connecting" ? vm.streamTime : ""
                    // With additional destinations: one line per destination under the summary.
                    readonly property string destinationLines: {
                        const list = vm.destinations.filter(d => d.configured && (d.enabled || d.state !== "offline"))
                        if (vm.destinations.length < 2)
                            return ""
                        return list.map(d => "\n" + d.name + ": " + window.destinationText(d)).join("")
                    }
                    toolTipText: summary + destinationLines
                    readonly property string summary: {
                        switch (vm.streamState) {
                        case "live":
                            return qsTr("Live · %1 kbps · %2 dropped frames · %3 — click to stop")
                                .arg(Math.round(vm.streamBitrateKbps)).arg(vm.streamDroppedFrames).arg(vm.streamEncoder)
                        case "connecting":
                            return qsTr("Connecting… — click to cancel")
                        case "reconnecting":
                            return qsTr("Connection lost (%1). Retrying in %2 s — click to stop")
                                .arg(vm.streamError).arg(vm.streamRetryInSec)
                        case "error":
                            return qsTr("%1 — click to try again").arg(vm.streamError)
                        default:
                            return qsTr("Start streaming (Settings → Output Settings to configure)")
                        }
                    }
                    onClicked: {
                        if (vm.streamState === "live")
                            stopStreamDialog.open()
                        else if ((vm.streamState === "offline" || vm.streamState === "error")
                                 && window.appSettingsModel.preflightOnStream)
                            preflightDialog.openFor(true)
                        else
                            vm.toggleStreaming()
                    }
                }
                OutputButton {
                    readonly property var vm: window.outputViewModel
                    label: qsTr("REC")
                    enabled: window.projectViewModel.hasProject
                    mode: vm.recordState === "recording" ? "on"
                         : (vm.recordState === "starting" || vm.recordState === "stopping") ? "busy"
                         : vm.recordState === "error" ? "error" : "off"
                    time: vm.recordState === "recording" ? vm.recordTime + "  " + vm.recordFileSize : ""
                    toolTipText: vm.recordState === "recording"
                                 ? qsTr("Recording to %1 · %2 free — click to stop").arg(vm.recordFile).arg(vm.recordFreeSpace)
                                   + (vm.recordDroppedFrames > 0 ? "\n" + qsTr("%n frame(s) lost", "", vm.recordDroppedFrames) : "")
                                 : vm.recordState === "error" ? qsTr("%1 — click to try again").arg(vm.recordError)
                                 : vm.recordFile.length > 0 ? qsTr("Start recording (last: %1)").arg(vm.recordFile)
                                 : qsTr("Start recording")
                    onClicked: vm.toggleRecording()
                }
                OutputButton {
                    readonly property var ndi: window.ndiOutputModel
                    label: qsTr("NDI")
                    iconName: "cast"
                    onColor: Theme.accent
                    enabled: window.projectViewModel.hasProject
                    mode: ndi.state === "on" ? "on" : ndi.state === "starting" ? "busy"
                         : ndi.state === "error" ? "error" : "off"
                    toolTipText: ndi.state === "on"
                                 ? qsTr("Sending Program on the network as NDI \"%1\" — click to stop").arg(ndi.name)
                                 : ndi.state === "error" ? qsTr("%1 — click to try again").arg(ndi.error)
                                 : qsTr("Send Program on the network as NDI \"%1\" (name in Output Settings)").arg(ndi.name)
                    onClicked: ndi.toggle()
                }
                // Program as the camera "Fusion Live Studio" in other applications (Windows 11).
                OutputButton {
                    readonly property var camera: window.virtualCameraModel
                    visible: camera.supportedSystem
                    label: qsTr("CAMERA")
                    iconName: "video"
                    onColor: Theme.accent
                    enabled: window.projectViewModel.hasProject
                    mode: camera.state === "on" ? "on" : camera.state === "starting" ? "busy"
                         : camera.state === "error" ? "error" : "off"
                    toolTipText: camera.state === "on"
                                 ? (camera.inUse
                                    ? qsTr("Program is shown as the camera \"%1\" — click to stop").arg(camera.cameraName)
                                    : qsTr("Camera \"%1\" is ready: choose it in Teams, Zoom or a browser — click to stop").arg(camera.cameraName))
                                   + "\n" + qsTr("Picture only: choose the sound in the other application.")
                                 : camera.state === "error" ? qsTr("%1 — click to try again").arg(camera.error)
                                 : qsTr("Show Program as the camera \"%1\" in other applications").arg(camera.cameraName)
                    onClicked: camera.toggle()
                }
                // One click: Program fullscreen on the second display (same as View ›
                // Fullscreen Program On), or the display output closed again.
                OutputButton {
                    readonly property var output: window.displayOutputModel
                    // Re-evaluated when displays are added or removed.
                    readonly property int targetIndex: (output.screens, output.externalScreenIndex(window.screen.name))
                    label: qsTr("FULLSCREEN")
                    iconName: "maximize"
                    enabled: window.projectViewModel.hasProject && (output.active || targetIndex >= 0)
                    mode: output.active ? "on" : "off"
                    onColor: Theme.accent
                    toolTipText: output.active
                                 ? qsTr("Close the display output (Esc in the output window)")
                                 : targetIndex >= 0
                                   ? qsTr("Program fullscreen on %1").arg(output.screens[targetIndex].label)
                                   : qsTr("Connect a second display for a fullscreen Program output")
                    onClicked: output.active ? output.close() : output.openFullscreen(targetIndex, "program")
                }
                OutputButton {
                    label: qsTr("PTZ")
                    iconName: "move"
                    onClicked: ptzWindow.showController()
                    toolTipText: qsTr("Open the PTZ Controller (View → PTZ Controller)")
                }

                HeaderClock {
                    clock: window.clockModel
                }
            }
        }
    }

    // ----------------------------------------------------------- Workspace

    // Everything in the window at the interface size (Application Settings); the overlay
    // with popups and dialogs follows below.
    Item {
        id: scaledContent
        width: parent.width / window.uiScale
        height: parent.height / window.uiScale
        scale: window.uiScale
        transformOrigin: Item.TopLeft

        SplitView {
            id: workspace
            anchors.fill: parent
            anchors.margins: Theme.spacing
            orientation: Qt.Vertical
            visible: window.projectViewModel.hasProject

            SplitView {
                id: monitorRow
                // As high as the pictures need at this width, so no empty bands around them;
                // the panels below get the rest. The dividers can still be dragged.
                SplitView.preferredHeight: defaultHeight
                // The transition controls, with replay also its main buttons.
                SplitView.minimumHeight: window.replayViewModel.available ? 360 : transitionPanel.implicitHeight
                // Transition and replay; below it the scenes and the editor (narrow layout).
                readonly property int centreWidth: 260
                readonly property int dividerWidth: 6
                readonly property real monitorWidth: Math.floor((width - centreWidth - 2 * dividerWidth) / 2)
                // On a small screen (e.g. 1366×768) the pictures give way, so the mixer below
                // keeps faders of a usable length.
                readonly property real defaultHeight: Math.min(previewMonitor.heightForWidth(monitorWidth),
                                                               workspace.height - dividerWidth
                                                               - Math.max(280, mixerPanel.comfortableHeight))
                orientation: Qt.Horizontal

                // Only one SplitView item may fill; Preview starts at half of the space left
                // by the column between so both monitors begin the same size.
                MonitorView {
                    id: previewMonitor
                    SplitView.preferredWidth: monitorRow.monitorWidth
                    SplitView.minimumWidth: 300
                    title: window.switcherViewModel.previewInputName.length > 0
                           ? qsTr("Preview — %1").arg(window.switcherViewModel.previewInputName)
                           : qsTr("Preview")
                    tallyColor: Theme.previewTally
                    badge: qsTr("PREVIEW")
                    aspectRatio: window.projectViewModel.videoWidth / window.projectViewModel.videoHeight
                    hasSource: window.switcherViewModel.previewInputId.length > 0
                    problemText: window.switcherViewModel.previewProblem
                    statusText: window.inputListModel.count > 0 ? qsTr("Select an input") : qsTr("No source")
                    overlay: window.switcherViewModel.previewIsScene ? layerOverlay
                             : window.pictureEditorModel.adjusting ? pictureOverlay : null
                    placement: window.pictureEditorModel.placement
                    // Always shown (empty without a clip) so Preview and Program line up.
                    footer: window.previewDocumentModel.available ? documentBar
                            : window.previewPageKeysModel.available ? pageKeysBar
                            : previewPtz.id !== undefined ? ptzBar : playbackBar
                    Component.onCompleted: window.switcherViewModel.setPreviewSink(videoSink)

                    // The PTZ camera linked to the input on Preview (empty if none); cameras
                    // tells when its state or presets change.
                    readonly property var previewPtz: {
                        window.ptzViewModel.cameras
                        return window.switcherViewModel.previewIsScene ? ({})
                               : window.ptzViewModel.cameraForInput(window.switcherViewModel.previewInputId)
                    }

                    Component {
                        id: ptzBar
                        PtzBar {
                            ptz: window.ptzViewModel
                            camera: previewMonitor.previewPtz
                            onControllerRequested: {
                                window.ptzViewModel.selectForInput(window.switcherViewModel.previewInputId)
                                ptzWindow.showController()
                            }
                        }
                    }

                    Component {
                        id: playbackBar
                        PlaybackBar { control: window.playbackControlModel }
                    }

                    Component {
                        id: documentBar
                        DocumentBar { control: window.previewDocumentModel }
                    }

                    Component {
                        id: pageKeysBar
                        PageKeysBar { control: window.previewPageKeysModel }
                    }

                    Component {
                        id: layerOverlay
                        SceneLayerOverlay { editor: window.sceneEditorModel }
                    }

                    Component {
                        id: pictureOverlay
                        InputPictureOverlay { picture: window.pictureEditorModel }
                    }
                }

                // Between the monitors: what goes on air, and how.
                ColumnLayout {
                    id: switchColumn
                    SplitView.preferredWidth: monitorRow.centreWidth
                    SplitView.minimumWidth: 200
                    spacing: 6

                    TransitionPanel {
                        id: transitionPanel
                        Layout.fillWidth: true
                        Layout.fillHeight: !window.replayViewModel.available
                        Layout.preferredHeight: implicitHeight
                        switcher: window.switcherViewModel
                        cutKey: window.cutKeyText
                        autoKey: window.autoKeyText
                    }
                    ReplayPanel {
                        visible: window.replayViewModel.available
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        replay: window.replayViewModel
                    }
                }

                // Shows the rendered program output (black when nothing is on Program).
                MonitorView {
                    id: programMonitor
                    SplitView.fillWidth: true
                    SplitView.minimumWidth: 300
                    title: window.switcherViewModel.programInputName.length > 0
                           ? qsTr("Program — %1").arg(window.switcherViewModel.programInputName)
                           : qsTr("Program")
                    tallyColor: Theme.programTally
                    badge: qsTr("PROGRAM")
                    aspectRatio: window.projectViewModel.videoWidth / window.projectViewModel.videoHeight
                    hasSource: window.switcherViewModel.outputStatus === "running"
                    problemText: window.switcherViewModel.programProblem
                    // Snapshot of Program as a PNG file in the output folder; after saving,
                    // Show opens that folder for a few seconds.
                    actions: [
                        FlatButton {
                            id: snapshotShow
                            visible: false
                            implicitHeight: 20
                            text: qsTr("Saved · Show")
                            onClicked: window.snapshotModel.showFolder()
                            ToolTip.visible: hovered
                            ToolTip.delay: 300
                            ToolTip.text: window.snapshotModel.lastFileName
                            Timer {
                                id: snapshotShowTimer
                                interval: 6000
                                onTriggered: snapshotShow.visible = false
                            }
                            Connections {
                                target: window.snapshotModel
                                function onSaved() {
                                    snapshotShow.visible = true
                                    snapshotShowTimer.restart()
                                }
                            }
                        },
                        FlatButton {
                            implicitHeight: 20
                            text: qsTr("Snapshot")
                            enabled: window.snapshotModel.canTake
                            onClicked: window.snapshotModel.take()
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                            ToolTip.text: qsTr("Save the picture on Program as a PNG file in the output folder")
                        }
                    ]
                    statusText: window.switcherViewModel.outputStatus === "error"
                                ? window.switcherViewModel.outputMessage
                                : qsTr("Output stopped")
                    footer: window.programDocumentModel.available ? programDocumentBar
                            : window.programPageKeysModel.available ? programPageKeysBar
                            : programPtz.id !== undefined ? programPtzBar : programPlaybackBar
                    Component.onCompleted: window.switcherViewModel.setProgramSink(videoSink)

                    readonly property var programPtz: {
                        window.ptzViewModel.cameras
                        return window.ptzViewModel.cameraForInput(window.switcherViewModel.programInputId)
                    }

                    Component {
                        id: programPtzBar
                        PtzBar {
                            ptz: window.ptzViewModel
                            camera: programMonitor.programPtz
                            onControllerRequested: {
                                window.ptzViewModel.selectForInput(window.switcherViewModel.programInputId)
                                ptzWindow.showController()
                            }
                        }
                    }

                    Component {
                        id: programDocumentBar
                        DocumentBar { control: window.programDocumentModel }
                    }

                    Component {
                        id: programPageKeysBar
                        PageKeysBar { control: window.programPageKeysModel }
                    }

                    Component {
                        id: programPlaybackBar
                        PlaybackBar { control: window.programPlaybackModel }
                    }
                }
            }

            SplitView {
                id: panelRow
                SplitView.fillHeight: true
                SplitView.minimumHeight: 160
                orientation: Qt.Horizontal

                // The dividers continue those above, the same on both sides: Inputs below
                // Preview, scenes and editor (one panel with tabs) below Transition, the mixer
                // below Program. In a small window Inputs gives way, so the mixer can keep the
                // buses in place (400).
                readonly property real editorWidth: monitorRow.centreWidth
                readonly property real inputsWidth: Math.min(monitorRow.monitorWidth,
                    width - 2 * monitorRow.dividerWidth - editorWidth - 400)

                InputsPanel {
                    id: inputsPanel
                    SplitView.preferredWidth: panelRow.inputsWidth
                    SplitView.minimumWidth: 240
                    inputModel: window.inputListModel
                    picture: window.pictureEditorModel
                    asioModel: window.asioChannelsModel
                    mixer: window.audioMixerModel
                    defaultFolder: window.projectViewModel.defaultFolder
                    onPtzRequested: inputId => {
                        window.ptzViewModel.selectForInput(inputId)
                        ptzWindow.showController()
                    }
                }
                // Scenes and the editor (a scene's layers, or the picture of the input on
                // Preview) share one place; the editor comes forward when it is asked for.
                TabbedPanel {
                    id: editorPanel
                    SplitView.preferredWidth: panelRow.editorWidth
                    SplitView.minimumWidth: 260

                    ScenesPanel {
                        id: scenesPanel
                        sceneModel: window.sceneListModel
                        onEditRequested: editorPanel.currentIndex = 1
                    }
                    SceneEditorPanel {
                        editor: window.sceneEditorModel
                        picture: window.pictureEditorModel
                    }
                    Connections {
                        target: window.pictureEditorModel
                        function onAdjustingChanged() {
                            if (window.pictureEditorModel.adjusting)
                                editorPanel.currentIndex = 1
                        }
                    }
                }
                AudioMixerPanel {
                    id: mixerPanel
                    SplitView.fillWidth: true
                    SplitView.minimumWidth: 260
                    mixer: window.audioMixerModel
                    loudnessTarget: window.appSettingsModel.loudnessTarget
                }
            }
        }

        WelcomeView {
            anchors.fill: parent
            visible: !window.projectViewModel.hasProject
            recentProjects: window.projectViewModel.recentProjects
            onNewProjectRequested: window.startNewProject()
            onOpenProjectRequested: window.startOpenProject()
            onRecentProjectRequested: filePath => window.openRecent(filePath)
        }
    }

    // ---------------------------------------------------------- Status bar

    footer: Item {
        implicitHeight: statusBar.height * window.uiScale
        Rectangle {
            id: statusBar
            width: parent.width / window.uiScale
            height: 26
            scale: window.uiScale
            transformOrigin: Item.TopLeft
            color: Theme.surface
            border.color: Theme.border

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.spacing
                anchors.rightMargin: Theme.spacing
                spacing: 2 * Theme.spacing

                Text {
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    font.pixelSize: Theme.fontSmall
                    font.features: { "tnum": 1 } // digits of one width: numbers do not jiggle
                    color: window.projectViewModel.lastError.length > 0 ? Theme.warning : Theme.textSecondary
                    text: window.projectViewModel.lastError.length > 0
                          ? window.projectViewModel.lastError.split("\n")[0]
                          : (window.projectViewModel.hasProject ? window.projectViewModel.filePath.split("/").pop() : qsTr("Ready"))
                    // Only the file's name, so a shared screen shows no folders; the place on hover.
                    ToolTip.visible: pathHover.hovered && window.projectViewModel.hasProject
                                     && window.projectViewModel.lastError.length === 0
                    ToolTip.text: window.projectViewModel.filePath
                    HoverHandler { id: pathHover }
                }
                // Measured program output frame rate against the project rate.
                Text {
                    readonly property var vm: window.switcherViewModel
                    text: vm.outputStatus === "running" && vm.outputFrameRate > 0
                          ? qsTr("Output: %1 / %2 fps").arg(vm.outputFrameRate.toFixed(1)).arg(vm.targetFrameRate.toFixed(2).replace(/\.?0+$/, ""))
                          : (vm.outputStatus === "error" ? qsTr("Output: error") : qsTr("Output: —"))
                    color: vm.outputStatus === "error" || !vm.outputHealthy ? Theme.warning : Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                    font.features: { "tnum": 1 } // digits of one width: numbers do not jiggle
                    ToolTip.visible: outputHover.hovered && text.length > 0
                    ToolTip.text: vm.outputHealthy ? qsTr("Program output frame rate")
                                                   : qsTr("Program output is below the project frame rate")
                    HoverHandler { id: outputHover }
                }
                // Streaming statistics while streaming: what the stream sends, all destinations
                // together (each one on hover).
                Text {
                    readonly property var vm: window.outputViewModel
                    visible: vm.streamState === "live" || vm.streamState === "reconnecting"
                    text: vm.streamState === "live"
                          ? qsTr("Stream ↑ %1 Mbit/s · dropped %2").arg((vm.streamBitrateKbps / 1000).toFixed(1)).arg(vm.streamDroppedFrames)
                          : qsTr("Stream: reconnecting in %1 s").arg(vm.streamRetryInSec)
                    color: vm.streamState === "reconnecting" || vm.streamDroppedFrames > 0 ? Theme.warning : Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                    font.features: { "tnum": 1 } // digits of one width: numbers do not jiggle
                    ToolTip.visible: streamHover.hovered
                    ToolTip.text: qsTr("Upload used by the stream, all destinations together:")
                                  + vm.destinations.filter(d => d.state === "live" || d.state === "reconnecting")
                                       .map(d => "\n" + d.name + ": " + (d.bitrateKbps / 1000).toFixed(1) + " Mbit/s").join("")
                    HoverHandler { id: streamHover }
                }
                // Network traffic of the whole computer: other applications use the upload too.
                Text {
                    readonly property var vm: window.outputViewModel
                    visible: vm.networkUploadMbps >= 0
                    text: qsTr("Network ↑ %1 ↓ %2 Mbit/s").arg(vm.networkUploadMbps.toFixed(1)).arg(vm.networkDownloadMbps.toFixed(1))
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                    font.features: { "tnum": 1 } // digits of one width: numbers do not jiggle
                    ToolTip.visible: networkHover.hovered
                    ToolTip.text: qsTr("Everything this computer sends (↑) and receives (↓) on the network, all "
                                       + "applications together, IP cameras and NDI included. Keep the upload "
                                       + "well below what the internet connection gives.")
                    HoverHandler { id: networkHover }
                }
                // ISO recordings and MP4 conversion.
                Text {
                    readonly property var vm: window.outputViewModel
                    visible: vm.recordIsoCount > 0 || vm.recordConverting
                    text: vm.recordConverting ? qsTr("Writing MP4 copy…")
                                              : qsTr("ISO: %n input(s)", "", vm.recordIsoCount)
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                    font.features: { "tnum": 1 } // digits of one width: numbers do not jiggle
                }
                // Resource use of the application.
                Text {
                    readonly property var vm: window.outputViewModel
                    // A share of all cores: "115%" of one core reads as overloaded (user, 2026-12-25).
                    text: qsTr("CPU %1% of %2 cores · RAM %3").arg(Math.round(vm.cpuSharePercent))
                                                             .arg(vm.logicalCores).arg(vm.memoryText)
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                    font.features: { "tnum": 1 } // digits of one width: numbers do not jiggle
                    ToolTip.visible: resourceHover.hovered
                    ToolTip.text: qsTr("CPU use of Fusion Live Studio as a share of all %1 cores (100% = every core busy; %2% of one core, as Activity Monitor shows it) and its memory")
                                      .arg(vm.logicalCores).arg(Math.round(vm.cpuPercent))
                    HoverHandler { id: resourceHover }
                }
                Text {
                    text: "v" + Qt.application.version
                    color: Theme.textDisabled
                    font.pixelSize: Theme.fontSmall
                    font.features: { "tnum": 1 } // digits of one width: numbers do not jiggle
                }
            }
        }
    }

    // ------------------------------------------------------------- Dialogs

    ProjectSettingsDialog {
        id: projectSettingsDialog
        onAccepted: {
            newProjectFileDialog.currentFolder = window.projectViewModel.defaultFolder
            newProjectFileDialog.open()
        }
    }

    FileDialog {
        id: newProjectFileDialog
        title: qsTr("Create Project")
        fileMode: FileDialog.SaveFile
        nameFilters: [window.projectFileFilter]
        defaultSuffix: "flsproj"
        onAccepted: window.projectViewModel.createProject(
                        selectedFile, projectSettingsDialog.projectName, projectSettingsDialog.videoWidth,
                        projectSettingsDialog.videoHeight, projectSettingsDialog.frameRate)
    }

    FileDialog {
        id: openProjectDialog
        title: qsTr("Open Project")
        fileMode: FileDialog.OpenFile
        nameFilters: [window.projectFileFilter]
        onAccepted: window.projectViewModel.openProject(selectedFile)
    }

    FileDialog {
        id: saveAsDialog
        title: qsTr("Save Project As")
        fileMode: FileDialog.SaveFile
        nameFilters: [window.projectFileFilter]
        defaultSuffix: "flsproj"
        onAccepted: window.projectViewModel.saveProjectAs(selectedFile)
    }

    FileDialog {
        id: exportDialog
        title: qsTr("Export Configuration")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("JSON (*.json)")]
        defaultSuffix: "json"
        onAccepted: window.projectViewModel.exportConfiguration(selectedFile)
    }

    FlatDialog {
        id: unsavedChangesDialog

        property var pendingAction: null

        function finish(runAction) {
            const action = pendingAction
            pendingAction = null
            close()
            if (runAction && action)
                action()
        }

        title: qsTr("Unsaved Changes")
        modal: true
        anchors.centerIn: Overlay.overlay
        width: 460
        standardButtons: Dialog.Save | Dialog.Discard | Dialog.Cancel

        Label {
            width: unsavedChangesDialog.availableWidth
            wrapMode: Text.WordWrap
            text: qsTr("Save changes to \"%1\" before continuing?").arg(window.projectViewModel.projectName)
        }

        onAccepted: finish(window.projectViewModel.saveProject())
        onDiscarded: {
            // The changes are not wanted: no recovery copy of them either.
            window.projectViewModel.discardRecovery()
            finish(true)
        }
        onRejected: finish(false)
    }

    // A run that ended without saving (crash, power off) left a recovery copy of this
    // project's changes: restore them, or discard them. Closed otherwise, it asks again
    // the next time the project is opened.
    FlatDialog {
        id: recoveryDialog
        title: qsTr("Unsaved Changes Found")
        modal: true
        anchors.centerIn: Overlay.overlay
        width: 480
        standardButtons: Dialog.Ok | Dialog.Discard

        Component.onCompleted: standardButton(Dialog.Ok).text = qsTr("Restore")

        Label {
            width: recoveryDialog.availableWidth
            wrapMode: Text.WordWrap
            text: qsTr("Fusion Live Studio ended before the changes to \"%1\" were saved. "
                       + "Restore the changes from %2? The project file itself changes only when you save.")
                  .arg(window.projectViewModel.projectName).arg(window.projectViewModel.recoveryTime)
        }

        onAccepted: window.projectViewModel.restoreRecovery()
        onDiscarded: {
            window.projectViewModel.discardRecovery()
            close()
        }
    }
    Connections {
        target: window.projectViewModel
        function onRecoveryChanged() {
            if (window.projectViewModel.recoveryAvailable)
                recoveryDialog.open()
            else
                recoveryDialog.close()
        }
    }

    SettingsWindow {
        id: settingsWindow
        settings: window.appSettingsModel
        display: window.displayOutputModel
        project: window.projectViewModel
        outputs: window.outputViewModel
        ndi: window.ndiOutputModel
        storage: window.storageModel
        preflight: window.preflightModel
        midi: window.midiModel
        onWindowModeChosen: mode => window.showAs(mode)
    }

    PreflightDialog {
        id: preflightDialog
        preflight: window.preflightModel
        onGoLive: window.outputViewModel.toggleStreaming()
    }

    FlatDialog {
        id: stopStreamDialog
        title: qsTr("Stop Streaming")
        modal: true
        anchors.centerIn: Overlay.overlay
        width: 420
        standardButtons: Dialog.Yes | Dialog.No
        onAccepted: window.outputViewModel.stopStreaming()

        ColumnLayout {
            width: stopStreamDialog.availableWidth
            spacing: 8

            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: window.outputViewModel.destinations.length > 1
                      ? qsTr("End the live stream on every destination now? Viewers will see the stream end. To stop or restart one destination only, use its button.")
                      : qsTr("End the live stream now? Viewers will see the stream end.")
            }
            Repeater {
                model: window.outputViewModel.destinations.length > 1
                       ? window.outputViewModel.destinations.filter(d => d.configured) : []
                delegate: RowLayout {
                    required property var modelData
                    readonly property bool active: modelData.state !== "offline" && modelData.state !== "error"
                    Layout.fillWidth: true
                    spacing: 8
                    Rectangle {
                        implicitWidth: 8
                        implicitHeight: 8
                        radius: 4
                        color: modelData.state === "live" ? Theme.programTally
                             : modelData.state === "error" ? Theme.warning
                             : active ? Theme.textSecondary : Theme.border
                    }
                    Label {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        text: modelData.name + " — " + window.destinationText(modelData)
                    }
                    FlatButton {
                        implicitHeight: 24
                        text: active ? qsTr("Stop") : qsTr("Start")
                        enabled: modelData.state !== "stopping"
                        onClicked: active ? window.outputViewModel.stopDestination(modelData.id)
                                          : window.outputViewModel.startDestination(modelData.id)
                    }
                }
            }
        }
    }

    FlatDialog {
        id: liveCloseDialog
        title: qsTr("Quit While Live")
        modal: true
        anchors.centerIn: Overlay.overlay
        width: 460
        standardButtons: Dialog.Yes | Dialog.No
        onAccepted: {
            window.liveCloseConfirmed = true
            window.close()
        }

        Label {
            width: liveCloseDialog.availableWidth
            wrapMode: Text.WordWrap
            text: qsTr("Streaming or recording is running. Quit and stop it? The recording file will be finished.")
        }
    }

    FlatDialog {
        id: errorDialog
        title: qsTr("Error")
        modal: true
        anchors.centerIn: Overlay.overlay
        width: 480
        standardButtons: Dialog.Ok

        Label {
            width: errorDialog.availableWidth
            wrapMode: Text.WordWrap
            text: window.errorText
        }
    }

    Connections {
        target: window.projectViewModel
        function onLastErrorChanged() {
            if (window.projectViewModel.lastError.length > 0) {
                window.errorText = window.projectViewModel.lastError
                errorDialog.open()
            }
        }
    }

    Connections {
        target: window.outputViewModel
        function onLastErrorChanged() {
            if (window.outputViewModel.lastError.length > 0) {
                window.errorText = window.outputViewModel.lastError
                errorDialog.open()
            }
        }
    }

    // Display output (fullscreen Program or Multiview on another screen, or a window).
    PtzControllerWindow {
        id: ptzWindow
        ptz: window.ptzViewModel
        padStyle: window.appSettingsModel.ptzPadStyle
        onPadStyleChosen: style => window.appSettingsModel.ptzPadStyle = style
    }

    OutputWindow {
        display: window.displayOutputModel
        switcher: window.switcherViewModel
        inputs: window.inputListModel
        mixer: window.audioMixerModel
        picture: window.pictureEditorModel
        aspectRatio: window.projectViewModel.videoHeight > 0
                     ? window.projectViewModel.videoWidth / window.projectViewModel.videoHeight : 16 / 9
        projectName: window.projectViewModel.projectName
        homeScreen: window.screen
    }

    // Short status of one stream destination (an entry of OutputViewModel.destinations).
    function destinationText(d) {
        switch (d.state) {
        case "live":
            return qsTr("live %1 · %2 kbps").arg(d.time).arg(Math.round(d.bitrateKbps))
        case "connecting":
            return qsTr("connecting…")
        case "reconnecting":
            return qsTr("reconnecting in %1 s").arg(d.retryInSec)
        case "stopping":
            return qsTr("stopping…")
        case "error":
            return d.error
        default:
            return d.enabled ? qsTr("off") : qsTr("off (not started with STREAM)")
        }
    }

    function screenMenuText(entry) {
        let text = entry.label
        if (entry.name === window.screen.name) {
            text += qsTr(" — this window")
        } else if (entry.primary) {
            text += qsTr(" — main display")
        }
        return text
    }

    Connections {
        target: window.projectViewModel
        function onProjectChanged() {
            if (!window.projectViewModel.hasProject) {
                window.displayOutputModel.close()
            }
        }
    }

    Connections {
        target: window.displayOutputModel
        function onNoticeChanged() {
            if (window.displayOutputModel.notice.length > 0) {
                window.errorText = window.displayOutputModel.notice
                window.displayOutputModel.clearNotice()
                errorDialog.open()
            }
        }
    }

    Connections {
        target: window.appSettingsModel
        function onErrorOccurred(message) {
            window.errorText = message
            errorDialog.open()
        }
    }

    Connections {
        target: window.clockModel
        function onErrorOccurred(message) {
            window.errorText = message
            errorDialog.open()
        }
    }

    Connections {
        target: window.snapshotModel
        function onErrorOccurred(message) {
            window.errorText = message
            errorDialog.open()
        }
    }

    Connections {
        target: window.storageModel
        function onErrorOccurred(message) {
            window.errorText = message
            errorDialog.open()
        }
    }

    Connections {
        target: window.midiModel
        function onErrorOccurred(message) {
            window.errorText = message
            errorDialog.open()
        }
    }
    Connections {
        target: window.virtualCameraModel
        function onErrorOccurred(message) {
            window.errorText = message
            errorDialog.open()
        }
    }

    Connections {
        target: window.replayViewModel
        function onErrorOccurred(message) {
            window.errorText = message
            errorDialog.open()
        }
    }

    Connections {
        target: window.sceneListModel
        function onLastErrorChanged() {
            if (window.sceneListModel.lastError.length > 0) {
                window.errorText = window.sceneListModel.lastError
                errorDialog.open()
            }
        }
    }

    Connections {
        target: window.sceneEditorModel
        function onLastErrorChanged() {
            if (window.sceneEditorModel.lastError.length > 0) {
                window.errorText = window.sceneEditorModel.lastError
                errorDialog.open()
            }
        }
    }

    Connections {
        target: window.inputListModel
        function onLastErrorChanged() {
            if (window.inputListModel.lastError.length > 0) {
                window.errorText = window.inputListModel.lastError
                errorDialog.open()
            }
        }
    }

    Connections {
        target: window.playbackControlModel
        function onLastErrorChanged() {
            if (window.playbackControlModel.lastError.length > 0) {
                window.errorText = window.playbackControlModel.lastError
                errorDialog.open()
            }
        }
    }

    Connections {
        target: window.programPlaybackModel
        function onLastErrorChanged() {
            if (window.programPlaybackModel.lastError.length > 0) {
                window.errorText = window.programPlaybackModel.lastError
                errorDialog.open()
            }
        }
    }

    Connections {
        target: window.audioMixerModel
        function onLastErrorChanged() {
            if (window.audioMixerModel.lastError.length > 0) {
                window.errorText = window.audioMixerModel.lastError
                errorDialog.open()
            }
        }
    }

    // Switcher keys are disabled while typing in a text field.
    readonly property bool switcherKeysEnabled: projectViewModel.hasProject
                                                && !(activeFocusItem instanceof TextInput)

    // Keys 1–9 put the corresponding input on Preview.
    Instantiator {
        model: 9
        delegate: Shortcut {
            required property int index
            sequence: String(index + 1)
            enabled: window.switcherKeysEnabled
            onActivated: window.inputListModel.setPreviewInputAt(index)
        }
    }
    // CUT and AUTO: Enter and Space, with Shift only, or not from the keyboard at all
    // (Application Settings › Switching).
    readonly property string switcherKeys: appSettingsModel.switcherKeys
    readonly property string cutKeyText: switcherKeys === "shift" ? qsTr("Shift+Enter")
                                       : switcherKeys === "off" ? "" : qsTr("Enter")
    readonly property string autoKeyText: switcherKeys === "shift" ? qsTr("Shift+Space")
                                        : switcherKeys === "off" ? "" : qsTr("Space")
    Shortcut {
        sequences: window.switcherKeys === "shift" ? ["Shift+Return", "Shift+Enter"] : ["Return", "Enter"]
        enabled: window.switcherKeysEnabled && window.switcherKeys !== "off"
        onActivated: window.switcherViewModel.cut()
    }
    Shortcut {
        sequence: window.switcherKeys === "shift" ? "Shift+Space" : "Space"
        enabled: window.switcherKeysEnabled && window.switcherKeys !== "off"
        onActivated: window.switcherViewModel.autoTransition()
    }

    // Presentation clickers send Page Down and Page Up: the next or previous slide of the web
    // page or the page of the document on Program, else on Preview.
    function clickerKey(name, step) {
        const documentPage = (model) => {
            const page = Math.max(1, Math.min(model.page + step, model.pageCount))
            if (page !== model.page)
                model.showPage(page)
        }
        if (programPageKeysModel.available)
            programPageKeysModel.press(name)
        else if (programDocumentModel.available)
            documentPage(programDocumentModel)
        else if (previewPageKeysModel.available)
            previewPageKeysModel.press(name)
        else if (previewDocumentModel.available)
            documentPage(previewDocumentModel)
    }
    Shortcut {
        sequence: "PgDown"
        enabled: window.switcherKeysEnabled
        onActivated: window.clickerKey("pagedown", 1)
    }
    Shortcut {
        sequence: "PgUp"
        enabled: window.switcherKeysEnabled
        onActivated: window.clickerKey("pageup", -1)
    }
}
