import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Inputs panel: grid of input tiles plus add / rename / enable / remove actions.
Panel {
    id: root

    required property InputListModel inputModel
    required property PictureEditorModel picture
    property url defaultFolder
    property var asioModel: null // the channels of the ASIO drivers (Windows)
    // Sound levels of the inputs, for the meters in the tiles (null: no meters).
    property AudioMixerModel mixer: null

    title: qsTr("Inputs")

    // Context of the tile whose menu is open.
    property string menuInputId
    property string menuInputName
    property string menuInputType
    property bool menuInputEnabled
    property bool menuInputHasVideo
    property bool menuInputTone
    property bool menuTextTimed // text input that counts time
    property string menuSoundPicture // playlist, sound-only clip: its picture; else empty
    property bool menuTextCredits // credits roll
    property var menuInputGroups: [] // ids of the groups the input is in
    property bool menuInputMini
    property bool menuInputHasPtz

    // The PTZ Controller window belongs to the main window.
    signal ptzRequested(string inputId)

    // Group tab shown: a group id, or "" for All.
    property string groupId: ""
    // Input being dragged to another place or onto a group tab.
    property string draggedId: ""
    property string draggedName: ""
    property int draggedIndex: -1

    Connections {
        target: root.inputModel
        function onGroupsChanged() {
            if (root.groupId !== "" && !root.inputModel.groups.some(g => g.id === root.groupId))
                root.groupId = ""
        }
    }

    InputFilterModel {
        id: fullInputs
        sourceModel: root.inputModel
        group: root.groupId
        mini: false
    }
    InputFilterModel {
        id: miniInputs
        sourceModel: root.inputModel
        group: root.groupId
        mini: true
    }

    function openMenu(model) {
        root.menuInputId = model.inputId
        root.menuInputName = model.name
        root.menuInputType = model.type
        root.menuInputEnabled = model.enabled
        root.menuInputHasVideo = model.hasVideo
        root.menuInputTone = model.tone
        root.menuInputGroups = model.groups
        root.menuInputMini = model.mini
        root.menuInputHasPtz = model.hasPtz
        const textKind = model.type === "text" ? root.inputModel.textSettings(model.inputId).kind : ""
        root.menuTextTimed = ["timer", "countdown"].indexOf(textKind) >= 0
        root.menuTextCredits = textKind === "credits"
        root.menuSoundPicture = root.inputModel.soundPicture(model.inputId)
        inputMenu.popup()
    }

    function startDrag(inputId, name, index) {
        root.draggedName = name
        root.draggedIndex = index
        root.draggedId = inputId
    }
    function moveDrag(scenePosition) {
        // In the ghost's own parent: the panel puts its contents below its title, so the
        // panel's coordinates would leave the ghost (and the drop place) below the pointer.
        const p = dragGhost.parent.mapFromItem(null, scenePosition.x, scenePosition.y)
        dragGhost.x = p.x - dragGhost.width / 2
        dragGhost.y = p.y - dragGhost.height / 2
    }
    function endDrag() {
        if (root.draggedId !== "")
            dragGhost.Drag.drop()
        root.draggedId = ""
        root.draggedIndex = -1
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.spacing
        spacing: Theme.spacing

        RowLayout {
            Layout.fillWidth: true

            FlatButton {
                id: addButton
                accent: true
                implicitHeight: 26
                text: qsTr("+ Add Input")
                onClicked: addDialog.openAdd()
            }
            FlatButton {
                visible: root.inputModel.layersInUse > 0
                implicitHeight: 26
                text: qsTr("Layers Off (%1)").arg(root.inputModel.layersInUse)
                onClicked: root.inputModel.clearLayers()
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Take every layer off Program (Restore Layers shows them again)")
            }
            // The layers the project keeps: after opening it, or after Layers Off.
            FlatButton {
                visible: root.inputModel.canRestoreLayers
                implicitHeight: 26
                text: qsTr("Restore Layers (%1)").arg(root.inputModel.savedLayerCount)
                onClicked: root.inputModel.restoreLayers()
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Show the layers of this project over Program again, as you set them last")
            }
            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
                text: root.inputModel.count > 0 ? qsTr("Click: preview · drag: move · 1–9: shortcut · right-click: options") : ""
                color: Theme.textDisabled
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideRight
            }
        }

        // Groups: All, the project's groups, and + to add one. Drop a tile on a tab to put
        // the input in that group.
        Flow {
            Layout.fillWidth: true
            spacing: 4

            GroupTab {
                groupId: ""
                label: qsTr("All")
                selected: root.groupId === ""
                onSelectRequested: root.groupId = ""
            }
            Repeater {
                model: root.inputModel.groups
                delegate: GroupTab {
                    required property var modelData
                    groupId: modelData.id
                    label: modelData.name
                    selected: root.groupId === groupId
                    onSelectRequested: root.groupId = groupId
                    onMenuRequested: {
                        groupMenu.groupId = groupId
                        groupMenu.groupName = label
                        groupMenu.popup()
                    }
                    onInputDropped: root.inputModel.setInGroup(groupId, root.draggedId, true)
                }
            }
            IconButton {
                implicitHeight: 22
                implicitWidth: 24
                iconName: "plus"
                onClicked: groupDialog.ask("", "")
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("New group")
            }
        }

        GridView {
            id: grid
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: fullInputs
            cellWidth: Math.max(160, width / Math.max(1, Math.floor(width / 190)))
            cellHeight: cellWidth * 9 / 16 + 52 // name and the row of actions
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: cell
                required property var model
                required property int index
                width: grid.cellWidth
                height: grid.cellHeight

                // Another tile dragged here: the input goes to this place.
                DropArea {
                    id: cellDrop
                    anchors.fill: parent
                    keys: ["fusion/input"]
                    onDropped: root.inputModel.moveInput(root.draggedId, cell.model.inputId)
                }
                Rectangle {
                    visible: cellDrop.containsDrag && root.draggedId !== cell.model.inputId
                    // Before this input when coming from further on, after it otherwise.
                    x: root.draggedIndex > cell.index ? 0 : parent.width - width
                    width: 3
                    height: parent.height
                    radius: 1.5
                    color: Theme.accent
                    z: 2
                }

                InputTile {
                    anchors.fill: parent
                    anchors.margins: 4
                    inputModel: root.inputModel
                    inputId: cell.model.inputId
                    name: cell.model.name
                    type: cell.model.type
                    typeLabel: cell.model.typeLabel
                    status: cell.model.status
                    statusMessage: cell.model.statusMessage
                    inputEnabled: cell.model.enabled
                    isPreview: cell.model.isPreview ?? false // undefined while the row goes away
                    isProgram: cell.model.isProgram ?? false
                    shortcut: cell.model.shortcut
                    hasVideo: cell.model.hasVideo
                    hasAudio: cell.model.hasAudio
                    hasPlayback: cell.model.hasPlayback
                    playing: cell.model.playing
                    positionMs: cell.model.positionMs
                    durationMs: cell.model.durationMs
                    loop: cell.model.loop
                    audioMuted: cell.model.audioMuted
                    programLayer: cell.model.programLayer ?? 0
                    page: cell.model.page
                    pageCount: cell.model.pageCount
                    trackTitle: cell.model.trackTitle ?? ""
                    frozen: cell.model.frozen
                    hasPtz: cell.model.hasPtz
                    id: tile
                    peakDb: root.mixer && hasAudio ? root.mixer.peakOf(inputId) : NaN

                    Connections {
                        target: root.mixer
                        enabled: tile.hasAudio
                        function onChannelLevelsChanged() { tile.peakDb = root.mixer.peakOf(tile.inputId) }
                    }
                    onSettingsRequested: root.openSettings(inputId, type)
                    onPtzRequested: root.ptzRequested(inputId)
                    onRemoveRequested: root.confirmRemove(inputId, name, isProgram, programLayer)
                    onMiniRequested: root.inputModel.setMini(inputId, true)
                    onGroupsRequested: button => {
                        root.menuInputId = inputId
                        root.menuInputGroups = cell.model.groups
                        tileGroupMenu.popup(button, 0, button.height)
                    }
                    onDragStarted: root.startDrag(inputId, name, cell.index)
                    onDragMoved: position => root.moveDrag(position)
                    onDragEnded: root.endDrag()
                    onContextMenuRequested: tile => root.openMenu(cell.model)
                }
            }

            Text {
                anchors.centerIn: parent
                visible: root.groupId !== "" && fullInputs.count === 0 && miniInputs.count === 0
                width: parent.width - 4 * Theme.spacing
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: qsTr("No inputs in this group yet. Drag a tile onto the group's tab, or right-click a tile › Groups.")
                color: Theme.textDisabled
                font.pixelSize: Theme.fontNormal
            }
            Text {
                anchors.centerIn: parent
                visible: root.inputModel.count === 0
                width: parent.width - 4 * Theme.spacing
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: qsTr("No inputs yet. Add a camera, video or audio file, web page, image, audio input or test pattern, or drop files here.")
                color: Theme.textDisabled
                font.pixelSize: Theme.fontNormal
            }
        }

        // Inputs marked as done: small, without their picture. ▴ shows one in full again.
        Text {
            visible: miniInputs.count > 0
            text: qsTr("Done (%1)").arg(miniInputs.count)
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSmall
        }
        Flickable {
            visible: miniInputs.count > 0
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(miniFlow.implicitHeight, 3 * 26 + 2 * 4)
            contentHeight: miniFlow.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            Flow {
                id: miniFlow
                width: parent.width
                spacing: 4

                Repeater {
                    model: miniInputs
                    delegate: MiniTile {
                        onRestoreRequested: root.inputModel.setMini(model.inputId, false)
                        onPreviewRequested: if (model.hasVideo) root.inputModel.setPreviewInput(model.inputId)
                        onMenuRequested: root.openMenu(model)
                    }
                }
            }
        }
    }

    // A tab of the group bar. Inline components do not see the panel's ids: signals.
    component GroupTab: Rectangle {
        id: tab
        property string groupId
        property string label
        property bool selected
        signal selectRequested()
        signal menuRequested()
        signal inputDropped()

        implicitWidth: tabText.implicitWidth + 20
        implicitHeight: 22
        radius: Theme.radius
        color: selected ? Theme.accent : (tabDrop.containsDrag || tabHover.hovered ? Theme.surfaceHover : Theme.surface)
        border.color: tabDrop.containsDrag ? Theme.accent : Theme.border

        Text {
            id: tabText
            anchors.centerIn: parent
            text: tab.label
            color: tab.selected ? "#ffffff" : Theme.textPrimary
            font.pixelSize: Theme.fontSmall
            font.bold: tab.selected
        }
        HoverHandler { id: tabHover }
        TapHandler {
            acceptedButtons: Qt.LeftButton
            onTapped: tab.selectRequested()
        }
        TapHandler {
            acceptedButtons: Qt.RightButton
            enabled: tab.groupId !== ""
            onTapped: tab.menuRequested()
        }
        DropArea {
            id: tabDrop
            anchors.fill: parent
            keys: ["fusion/input"]
            enabled: tab.groupId !== ""
            onDropped: tab.inputDropped()
        }
        ToolTip.visible: tabHover.hovered && tab.groupId !== ""
        ToolTip.delay: 800
        ToolTip.text: qsTr("Drop a tile here to add it · right-click: rename, remove")
    }

    // An input marked as done: name and tally only.
    component MiniTile: Rectangle {
        id: mini
        required property var model
        signal restoreRequested()
        signal previewRequested()
        signal menuRequested()

        implicitWidth: Math.min(200, miniRow.implicitWidth + 12)
        implicitHeight: 26
        radius: Theme.radius
        color: miniHover.hovered ? Theme.surfaceHover : Theme.surfaceRaised
        border.width: mini.model.isProgram || mini.model.isPreview ? 2 : 1
        border.color: mini.model.isProgram ? Theme.programTally
                      : (mini.model.isPreview ? Theme.previewTally : Theme.border)

        RowLayout {
            id: miniRow
            anchors.fill: parent
            anchors.leftMargin: 6
            anchors.rightMargin: 2
            spacing: 4
            Text {
                visible: mini.model.shortcut.length > 0
                text: mini.model.shortcut
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
                font.bold: true
            }
            Text {
                Layout.fillWidth: true
                Layout.maximumWidth: 140
                text: mini.model.name
                elide: Text.ElideRight
                color: mini.model.enabled ? Theme.textSecondary : Theme.textDisabled
                font.pixelSize: Theme.fontSmall
            }
            IconButton {
                Layout.preferredHeight: 20
                iconName: "chevron-up"
                iconSize: 12
                onClicked: mini.restoreRequested()
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Show in full again")
            }
        }
        HoverHandler { id: miniHover }
        TapHandler {
            acceptedButtons: Qt.LeftButton
            onTapped: mini.previewRequested()
        }
        TapHandler {
            acceptedButtons: Qt.RightButton
            onTapped: mini.menuRequested()
        }
    }

    // What is being dragged: follows the pointer; tiles and group tabs are the drop places.
    Rectangle {
        id: dragGhost
        z: 100
        visible: root.draggedId !== ""
        width: Math.min(180, ghostText.implicitWidth + 16)
        height: 26
        radius: Theme.radius
        color: Theme.surfaceRaised
        border.color: Theme.accent
        border.width: 2
        opacity: 0.9
        Drag.active: root.draggedId !== ""
        Drag.keys: ["fusion/input"]
        Drag.hotSpot.x: width / 2
        Drag.hotSpot.y: height / 2
        Text {
            id: ghostText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, 164)
            text: root.draggedName
            elide: Text.ElideRight
            color: Theme.textPrimary
            font.pixelSize: Theme.fontSmall
        }
    }

    // Files from the Finder or Explorer, several at once: one input per file.
    DropArea {
        id: fileDrop
        anchors.fill: parent
        keys: ["text/uri-list"] // not tiles dragged within the panel
        onEntered: drag => {
            // Copy, never move: the files stay where they are.
            if (drag.hasUrls && (drag.supportedActions & Qt.CopyAction))
                drag.accept(Qt.CopyAction)
            else
                drag.accepted = false
        }
        onDropped: drop => {
            if (!drop.hasUrls)
                return
            drop.accept(Qt.CopyAction)
            // A copy: drop.urls is read from the event, which is empty afterwards.
            const urls = Array.from(drop.urls)
            // After the drop has ended: starting the inputs must not hold up the Finder.
            Qt.callLater(() => root.inputModel.addFiles(urls))
        }

        Rectangle {
            anchors.fill: parent
            visible: fileDrop.containsDrag
            color: Qt.alpha(Theme.background, 0.8)
            border.color: Theme.accent
            border.width: 2
            radius: Theme.radius
            Text {
                anchors.centerIn: parent
                text: qsTr("Drop to add as inputs")
                color: Theme.textPrimary
                font.pixelSize: Theme.fontLarge
            }
        }
    }

    // Opens the Add Input dialog (menu, or a screenshot of it).
    function openAddInput() {
        addDialog.openAdd()
    }

    AddInputDialog {
        id: addDialog
        inputModel: root.inputModel
        asioModel: root.asioModel
        defaultFolder: root.defaultFolder
        parent: Overlay.overlay
        anchors.centerIn: parent
        onTextAdded: inputId => textEditor.edit(inputId)
        onSlideshowRequested: slideshowDialog.openAdd()
        onPlaylistRequested: playlistDialog.openAdd()
        onVisualizerRequested: visualizerDialog.openAdd()
        onRemoteGuestRequested: remoteGuestDialog.openAdd()
    }

    RemoteGuestDialog {
        id: remoteGuestDialog
        inputModel: root.inputModel
        parent: Overlay.overlay
        anchors.centerIn: parent
    }

    VisualizerDialog {
        id: visualizerDialog
        inputModel: root.inputModel
        parent: Overlay.overlay
        anchors.centerIn: parent
    }

    PlaylistDialog {
        id: playlistDialog
        inputModel: root.inputModel
        defaultFolder: root.defaultFolder
        parent: Overlay.overlay
        anchors.centerIn: parent
    }
    SlideshowDialog {
        id: slideshowDialog
        inputModel: root.inputModel
        defaultFolder: root.defaultFolder
        parent: Overlay.overlay
        anchors.centerIn: parent
    }

    TextEditorWindow {
        id: textEditor
        inputModel: root.inputModel
    }

    BrowserControlWindow {
        id: browserControl
        inputModel: root.inputModel
    }

    FlatMenu {
        id: inputMenu

        IconMenuItem {
            text: qsTr("Show in Preview")
            iconName: "eye"
            enabled: root.menuInputHasVideo
            onTriggered: root.inputModel.setPreviewInput(root.menuInputId)
        }
        IconMenuItem {
            text: qsTr("Cut to Program")
            iconName: "scissors"
            enabled: root.menuInputHasVideo
            onTriggered: root.inputModel.cutToProgram(root.menuInputId)
        }
        IconMenuItem {
            text: qsTr("Adjust Picture…")
            iconName: "sliders-horizontal"
            enabled: root.menuInputHasVideo
            onTriggered: {
                root.inputModel.setPreviewInput(root.menuInputId)
                root.picture.adjusting = true
            }
        }
        FlatMenu {
            id: soundMenu
            title: qsTr("Camera Sound")
            enabled: root.menuInputType === "camera"
            property string current: ""
            onAboutToShow: current = root.inputModel.cameraSound(root.menuInputId)

            IconMenuItem {
                marked: soundMenu.current === ""
                text: qsTr("No sound")
                onTriggered: root.inputModel.setCameraSound(root.menuInputId, "", "")
            }
            Instantiator {
                model: root.inputModel.audioDevices
                delegate: IconMenuItem {
                    required property var modelData
                    marked: soundMenu.current === modelData.id
                    text: modelData.name
                    onTriggered: root.inputModel.setCameraSound(root.menuInputId, modelData.id, modelData.name)
                }
                onObjectAdded: (index, object) => soundMenu.insertItem(index + 1, object)
                onObjectRemoved: (index, object) => soundMenu.removeItem(object)
            }
        }
        IconMenuItem {
            text: qsTr("Test Tone")
            checkable: true
            checked: root.menuInputTone
            visible: root.menuInputType === "test_pattern"
            height: visible ? implicitHeight : 0
            onTriggered: root.inputModel.setTone(root.menuInputId, !root.menuInputTone)
        }
        FlatMenu {
            id: positionMenu
            title: qsTr("Layer Position")
            enabled: root.menuInputHasVideo
            property string current
            onAboutToShow: current = root.inputModel.layerPosition(root.menuInputId)
            Instantiator {
                model: [
                    { value: "auto", text: qsTr("As on Preview") },
                    { value: "full", text: qsTr("Full picture") },
                    { value: "top-left", text: qsTr("Top left") },
                    { value: "top-right", text: qsTr("Top right") },
                    { value: "bottom-left", text: qsTr("Bottom left") },
                    { value: "bottom-right", text: qsTr("Bottom right") }
                ]
                delegate: IconMenuItem {
                    required property var modelData
                    marked: positionMenu.current === modelData.value
                    text: modelData.text
                    onTriggered: root.inputModel.setLayerPosition(root.menuInputId, modelData.value)
                }
                onObjectAdded: (index, object) => positionMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => positionMenu.removeItem(object)
            }
        }
        FlatMenu {
            id: soundPictureMenu
            title: qsTr("Sound Picture")
            enabled: root.menuSoundPicture !== ""
            Instantiator {
                model: root.inputModel.soundPictures()
                delegate: IconMenuItem {
                    required property var modelData
                    marked: root.menuSoundPicture === modelData.value
                    text: modelData.text
                    onTriggered: root.inputModel.setSoundPicture(root.menuInputId, modelData.value)
                }
                onObjectAdded: (index, object) => soundPictureMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => soundPictureMenu.removeItem(object)
            }
        }
        IconMenuItem {
            text: qsTr("Edit Text…")
            iconName: "pencil"
            visible: root.menuInputType === "text"
            height: visible ? implicitHeight : 0
            onTriggered: textEditor.edit(root.menuInputId)
        }
        Instantiator {
            model: [
                { command: "show", text: qsTr("Show Text"), timed: false },
                { command: "hide", text: qsTr("Hide Text"), timed: false },
                { command: "start", text: qsTr("Start Time"), timed: true },
                { command: "pause", text: qsTr("Pause Time"), timed: true },
                { command: "reset", text: qsTr("Reset Time"), timed: true }
            ]
            delegate: IconMenuItem {
                required property var modelData
                text: modelData.text
                visible: root.menuInputType === "text" && (!modelData.timed || root.menuTextTimed)
                height: visible ? implicitHeight : 0
                enabled: root.menuInputEnabled
                onTriggered: root.inputModel.textCommand(root.menuInputId, modelData.command)
            }
            onObjectAdded: (index, object) => inputMenu.insertItem(4 + index, object)
            onObjectRemoved: (index, object) => inputMenu.removeItem(object)
        }
        // Credits: also on their tile, for credits shown as a layer or in a scene.
        IconMenuItem {
            text: qsTr("Play / Pause Credits")
            iconName: "play"
            visible: root.menuTextCredits
            height: visible ? implicitHeight : 0
            enabled: root.menuInputEnabled
            onTriggered: root.inputModel.togglePlay(root.menuInputId)
        }
        IconMenuItem {
            text: qsTr("Credits Back to the Start")
            iconName: "skip-back"
            visible: root.menuTextCredits
            height: visible ? implicitHeight : 0
            enabled: root.menuInputEnabled
            onTriggered: root.inputModel.seek(root.menuInputId, 0)
        }
        // Playlist: also on its tile.
        IconMenuItem {
            text: qsTr("Playlist Settings…")
            iconName: "settings"
            visible: root.menuInputType === "playlist"
            height: visible ? implicitHeight : 0
            onTriggered: playlistDialog.openEdit(root.menuInputId)
        }
        IconMenuItem {
            text: qsTr("Audio Visualizer Settings…")
            iconName: "settings"
            visible: root.menuInputType === "visualizer"
            height: visible ? implicitHeight : 0
            onTriggered: visualizerDialog.openEdit(root.menuInputId)
        }
        IconMenuItem {
            text: qsTr("Guest Link…")
            iconName: "link"
            visible: root.menuInputType === "remote_guest"
            height: visible ? implicitHeight : 0
            onTriggered: remoteGuestDialog.openEdit(root.menuInputId)
        }
        IconMenuItem {
            text: qsTr("Disconnect Guest")
            iconName: "phone-off"
            visible: root.menuInputType === "remote_guest"
            height: visible ? implicitHeight : 0
            enabled: root.menuInputEnabled
            onTriggered: root.inputModel.disconnectGuest(root.menuInputId)
        }
        IconMenuItem {
            text: qsTr("Play / Pause Playlist")
            iconName: "play"
            visible: root.menuInputType === "playlist"
            height: visible ? implicitHeight : 0
            enabled: root.menuInputEnabled
            onTriggered: root.inputModel.togglePlay(root.menuInputId)
        }
        IconMenuItem {
            text: qsTr("Next File")
            iconName: "chevron-right"
            visible: root.menuInputType === "playlist"
            height: visible ? implicitHeight : 0
            enabled: root.menuInputEnabled
            onTriggered: root.inputModel.pageForward(root.menuInputId)
        }
        IconMenuItem {
            text: qsTr("Previous File")
            iconName: "chevron-left"
            visible: root.menuInputType === "playlist"
            height: visible ? implicitHeight : 0
            enabled: root.menuInputEnabled
            onTriggered: root.inputModel.pageBack(root.menuInputId)
        }
        // Slideshow: also on its tile, for a slideshow shown as a layer or in a scene.
        IconMenuItem {
            text: qsTr("Slideshow Settings…")
            iconName: "images"
            visible: root.menuInputType === "slideshow"
            height: visible ? implicitHeight : 0
            onTriggered: slideshowDialog.openEdit(root.menuInputId)
        }
        IconMenuItem {
            text: qsTr("Play / Pause Slideshow")
            iconName: "play"
            visible: root.menuInputType === "slideshow"
            height: visible ? implicitHeight : 0
            enabled: root.menuInputEnabled
            onTriggered: root.inputModel.togglePlay(root.menuInputId)
        }
        IconMenuItem {
            text: qsTr("Next Picture")
            iconName: "chevron-right"
            visible: root.menuInputType === "slideshow"
            height: visible ? implicitHeight : 0
            enabled: root.menuInputEnabled
            onTriggered: root.inputModel.pageForward(root.menuInputId)
        }
        IconMenuItem {
            text: qsTr("Previous Picture")
            iconName: "chevron-left"
            visible: root.menuInputType === "slideshow"
            height: visible ? implicitHeight : 0
            enabled: root.menuInputEnabled
            onTriggered: root.inputModel.pageBack(root.menuInputId)
        }
        IconMenuItem {
            text: qsTr("PTZ Controller…")
            iconName: "move"
            visible: root.menuInputHasPtz
            height: visible ? implicitHeight : 0
            onTriggered: root.ptzRequested(root.menuInputId)
        }
        IconMenuItem {
            text: qsTr("Control Page…")
            iconName: "globe"
            visible: root.menuInputType === "browser"
            height: visible ? implicitHeight : 0
            enabled: root.menuInputEnabled
            onTriggered: browserControl.control(root.menuInputId, root.menuInputName)
        }
        IconMenuItem {
            text: qsTr("Browser Settings…")
            iconName: "globe"
            visible: root.menuInputType === "browser"
            height: visible ? implicitHeight : 0
            onTriggered: addDialog.openEdit(root.menuInputId, "browser")
        }
        IconMenuItem {
            text: qsTr("IP Camera Settings…")
            iconName: "cctv"
            visible: root.menuInputType === "ip_camera"
            height: visible ? implicitHeight : 0
            onTriggered: addDialog.openEdit(root.menuInputId, "ip_camera")
        }
        IconMenuItem {
            text: qsTr("Window Settings…")
            iconName: "app-window"
            visible: root.menuInputType === "window" && root.inputModel.canCaptureWindows
            height: visible ? implicitHeight : 0
            onTriggered: addDialog.openEdit(root.menuInputId, "window")
        }
        IconMenuItem {
            text: root.menuInputType === "document" ? qsTr("Reload Document") : qsTr("Reload Page")
            iconName: "refresh-cw"
            visible: root.menuInputType === "browser" || root.menuInputType === "document"
            height: visible ? implicitHeight : 0
            enabled: root.menuInputEnabled
            onTriggered: root.inputModel.reloadPage(root.menuInputId)
        }
        FlatMenu {
            id: groupsMenu
            title: qsTr("Groups")
            Instantiator {
                model: root.inputModel.groups
                delegate: IconMenuItem {
                    required property var modelData
                    readonly property bool member: root.menuInputGroups.indexOf(modelData.id) >= 0
                    marked: member
                    text: modelData.name
                    onTriggered: root.inputModel.setInGroup(modelData.id, root.menuInputId, !member)
                }
                onObjectAdded: (index, object) => groupsMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => groupsMenu.removeItem(object)
            }
            MenuSeparator {}
            IconMenuItem {
                text: qsTr("New Group…")
                iconName: "folder-plus"
                onTriggered: groupDialog.ask("", root.menuInputId)
            }
        }
        IconMenuItem {
            text: root.menuInputMini ? qsTr("Show in Full") : qsTr("Mark as Done (small)")
            iconName: root.menuInputMini ? "chevron-up" : "chevron-down"
            onTriggered: root.inputModel.setMini(root.menuInputId, !root.menuInputMini)
        }
        IconMenuItem {
            text: qsTr("Rename…")
            iconName: "pencil-line"
            onTriggered: {
                renameField.text = root.menuInputName
                renameDialog.open()
            }
        }
        IconMenuItem {
            text: root.menuInputEnabled ? qsTr("Disable") : qsTr("Enable")
            iconName: root.menuInputEnabled ? "circle-off" : "circle"
            onTriggered: root.inputModel.setEnabled(root.menuInputId, !root.menuInputEnabled)
        }
        IconMenuItem {
            text: qsTr("Reconnect")
            iconName: "plug"
            enabled: root.menuInputEnabled
            onTriggered: root.inputModel.reconnect(root.menuInputId)
        }
        MenuSeparator {}
        IconMenuItem {
            text: qsTr("Remove…")
            iconName: "trash-2"
            onTriggered: root.confirmRemove(root.menuInputId, root.menuInputName,
                                            root.inputModel.isOnAir(root.menuInputId), 0)
        }
    }

    // The settings of an input: its own dialog where it has one, else its picture.
    function openSettings(inputId, type) {
        if (type === "browser" || (type === "window" && root.inputModel.canCaptureWindows)) {
            addDialog.openEdit(inputId, type)
        } else if (type === "text") {
            textEditor.edit(inputId)
        } else if (type === "slideshow") {
            slideshowDialog.openEdit(inputId)
        } else if (type === "playlist") {
            playlistDialog.openEdit(inputId)
        } else if (type === "visualizer") {
            visualizerDialog.openEdit(inputId)
        } else if (type === "remote_guest") {
            remoteGuestDialog.openEdit(inputId)
        } else {
            root.inputModel.setPreviewInput(inputId)
            root.picture.adjusting = true
        }
    }

    function confirmRemove(inputId, name, onAir, layer) {
        removeDialog.inputId = inputId
        removeDialog.inputName = name
        removeDialog.onAir = onAir
        removeDialog.layer = layer
        removeDialog.open()
    }

    FlatDialog {
        id: removeDialog
        property string inputId: ""
        property string inputName: ""
        property bool onAir: false
        property int layer: 0
        title: qsTr("Remove Input")
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 400
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: root.inputModel.remove(inputId)
        Component.onCompleted: standardButton(Dialog.Ok).text = qsTr("Remove")

        ColumnLayout {
            width: removeDialog.availableWidth
            spacing: Theme.spacing

            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("Remove \"%1\" from the project?").arg(removeDialog.inputName)
                color: Theme.textPrimary
                font.pixelSize: Theme.fontNormal
            }
            Text {
                Layout.fillWidth: true
                visible: removeDialog.onAir
                wrapMode: Text.WordWrap
                text: removeDialog.layer > 0
                      ? qsTr("It is on air now, on layer %1: it disappears from Program.").arg(removeDialog.layer)
                      : qsTr("It is on air now: it disappears from Program.")
                color: Theme.programTally
                font.pixelSize: Theme.fontNormal
            }
        }
    }

    FlatDialog {
        id: renameDialog
        title: qsTr("Rename Input")
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 380
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: renameField.selectAll()
        onAccepted: root.inputModel.rename(root.menuInputId, renameField.text)

        FlatTextField {
            id: renameField
            width: renameDialog.availableWidth
            maximumLength: 100
            focus: true
            onAccepted: renameDialog.accept()
        }
    }

    // The tile's ☰ button: groups of the input, ticked; on a group's tab, also "move" out of it.
    FlatMenu {
        id: tileGroupMenu
        Instantiator {
            model: root.inputModel.groups
            delegate: IconMenuItem {
                required property var modelData
                readonly property bool member: root.menuInputGroups.indexOf(modelData.id) >= 0
                marked: member
                text: modelData.name
                onTriggered: root.inputModel.setInGroup(modelData.id, root.menuInputId, !member)
            }
            onObjectAdded: (index, object) => tileGroupMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => tileGroupMenu.removeItem(object)
        }
        FlatMenu {
            id: moveMenu
            title: qsTr("Move to")
            enabled: root.groupId !== ""
            Instantiator {
                model: root.inputModel.groups
                delegate: IconMenuItem {
                    required property var modelData
                    text: modelData.name
                    enabled: modelData.id !== root.groupId
                    onTriggered: {
                        root.inputModel.setInGroup(modelData.id, root.menuInputId, true)
                        root.inputModel.setInGroup(root.groupId, root.menuInputId, false)
                    }
                }
                onObjectAdded: (index, object) => moveMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => moveMenu.removeItem(object)
            }
        }
        MenuSeparator {}
        IconMenuItem {
            text: qsTr("New Group…")
            iconName: "folder-plus"
            onTriggered: groupDialog.ask("", root.menuInputId)
        }
    }

    FlatMenu {
        id: groupMenu
        property string groupId
        property string groupName
        IconMenuItem {
            text: qsTr("Rename Group…")
            iconName: "pencil-line"
            onTriggered: groupDialog.ask(groupMenu.groupId, "")
        }
        IconMenuItem {
            text: qsTr("Move Left")
            iconName: "arrow-left"
            onTriggered: root.inputModel.moveGroup(groupMenu.groupId,
                root.inputModel.groups.findIndex(g => g.id === groupMenu.groupId) - 1)
        }
        IconMenuItem {
            text: qsTr("Move Right")
            iconName: "arrow-right"
            onTriggered: root.inputModel.moveGroup(groupMenu.groupId,
                root.inputModel.groups.findIndex(g => g.id === groupMenu.groupId) + 1)
        }
        MenuSeparator {}
        IconMenuItem {
            text: qsTr("Remove Group (inputs stay)")
            iconName: "trash-2"
            onTriggered: root.inputModel.removeGroup(groupMenu.groupId)
        }
    }

    // Name of a new group (that the input of the menu joins, if any), or a group's new name.
    FlatDialog {
        id: groupDialog
        property string groupId: ""  // renaming this group; "" adds one
        property string inputId: ""  // added to the new group
        title: groupId === "" ? qsTr("New Group") : qsTr("Rename Group")
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 340
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: groupField.selectAll()

        function ask(groupId, inputId) {
            groupDialog.groupId = groupId
            groupDialog.inputId = inputId
            const group = root.inputModel.groups.find(g => g.id === groupId)
            groupField.text = group ? group.name : ""
            open()
        }
        onAccepted: {
            if (groupId !== "") {
                root.inputModel.renameGroup(groupId, groupField.text)
                return
            }
            const id = root.inputModel.addGroup(groupField.text)
            if (id !== "" && inputId !== "")
                root.inputModel.setInGroup(id, inputId, true)
        }

        FlatTextField {
            id: groupField
            width: groupDialog.availableWidth
            maximumLength: 40
            placeholderText: qsTr("e.g. Video, Bumper, File")
            focus: true
            onAccepted: groupDialog.accept()
        }
    }
}
