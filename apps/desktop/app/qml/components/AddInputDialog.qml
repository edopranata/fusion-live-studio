import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// Adds an input, chosen by kind from the categories on the left. Devices plugged in after
// the start appear by themselves within a few seconds; Refresh lists them at once. The
// same dialog changes a browser, window or IP camera input (openEdit), on that input's page.
FlatDialog {
    id: root

    required property InputListModel inputModel
    property var asioModel: null // the channels of the ASIO drivers (Windows)
    property url defaultFolder

    // A text input was added: its editor opens.
    signal textAdded(string inputId)
    // Image Slideshow was chosen: its own dialog adds it.
    signal slideshowRequested()
    // Audio Playlist was chosen: its own dialog adds it.
    signal playlistRequested()
    // Audio Visualizer was chosen: its own dialog adds it.
    signal visualizerRequested()
    // Remote Guest was chosen: its own dialog adds it and shows the link.
    signal remoteGuestRequested()

    property string category: "camera"
    property string lastCategory: "camera" // opened again on it while the app runs
    property string editId // empty: adding
    property string editType // type of the input changed: browser, window or ip_camera
    property string webPage: "page"   // page | window
    property string networkPage: "ndi" // ndi | ip | guest
    property bool windowsLoaded: false // listing windows only once that page is shown

    property string cameraId
    property string cameraName
    property string cameraSoundId
    property bool cameraNameOwn: false // typed by the user: choosing a camera keeps it
    property var busy: [] // cameras another application has open
    property string audioId
    property string audioName
    property string audioSides: "stereo" // stereo | left | right | both (two inputs)
    property string ndiName

    readonly property bool editing: editId.length > 0
    readonly property var categories: [
        { key: "camera", text: qsTr("Camera & Capture") },
        { key: "audio", text: qsTr("Audio") },
        { key: "files", text: qsTr("Files") },
        { key: "web", text: qsTr("Web & Apps") },
        { key: "text", text: qsTr("Text & Graphics") },
        { key: "network", text: qsTr("Network") },
        { key: "other", text: qsTr("Other") }
    ]
    // Pages with a choice or a form take OK (Enter); the others add with a click on a card.
    readonly property bool canSubmit: {
        switch (category) {
        case "camera": return cameraId.length > 0 && busy.indexOf(cameraId) < 0
        case "audio": return audioId.length > 0
        case "web": return true
        case "network": return networkPage === "ip" || (networkPage === "ndi" && ndiName.length > 0)
        default: return false
        }
    }

    title: !editing ? qsTr("Add Input")
                    : editType === "ip_camera" ? qsTr("IP Camera Settings")
                    : editType === "window" ? qsTr("Window Settings") : qsTr("Browser Settings")
    modal: true
    width: Math.min(860, parent ? parent.width - 48 : 860)
    height: Math.min(600, parent ? parent.height - 48 : 600)
    standardButtons: Dialog.Ok | Dialog.Cancel

    Component.onCompleted: {
        const ok = standardButton(Dialog.Ok)
        ok.text = Qt.binding(() => root.editing ? qsTr("Save") : qsTr("Add"))
        ok.enabled = Qt.binding(() => root.canSubmit)
    }

    function openAdd() {
        editId = ""
        cameraId = ""
        cameraName = ""
        cameraSoundId = ""
        cameraNameOwn = false
        cameraNameField.text = ""
        audioId = ""
        audioName = ""
        audioSides = "stereo"
        ndiName = ""
        windowsLoaded = false
        errorText.text = ""
        browserForm.load("")
        ipForm.reset()
        open()
        show(lastCategory)
    }
    // type: browser, window or ip_camera.
    function openEdit(inputId, type) {
        editId = inputId
        editType = type
        errorText.text = ""
        if (type === "ip_camera") {
            category = "network"
            networkPage = "ip"
            ipForm.load(inputId)
            open()
            Qt.callLater(focusPage)
            return
        }
        category = "web"
        webPage = type === "window" ? "window" : "page"
        if (webPage === "window") {
            windowForm.load(inputId)
            windowsLoaded = true
        } else {
            browserForm.load(inputId)
        }
        open()
        Qt.callLater(focusPage)
    }
    function show(key) {
        category = key
        if (!editing)
            lastCategory = key
        errorText.text = ""
        if (key === "camera")
            busy = inputModel.camerasInUseElsewhere()
        else if (key === "network" && networkPage === "ndi")
            inputModel.discoverNdiSources()
        else if (key === "web" && webPage === "window" && !windowsLoaded) {
            windowForm.load("")
            windowsLoaded = true
        }
        Qt.callLater(focusPage)
    }
    function focusPage() {
        if (category === "web")
            (webPage === "window" ? windowForm : browserForm).focusFirst()
        else if (category === "network" && networkPage === "ip")
            ipForm.focusFirst()
        else
            keyCatcher.forceActiveFocus()
    }
    function chooseCamera(device) {
        cameraId = device.id
        cameraName = device.name
        cameraSoundId = device.soundId ?? ""
        if (!cameraNameOwn)
            cameraNameField.text = device.name
        errorText.text = ""
    }
    // Enter from a field and from the dialog may both arrive: one OK.
    property bool acceptQueued: false
    function tryAccept() {
        if (acceptQueued)
            return
        acceptQueued = true
        Qt.callLater(() => {
            acceptQueued = false
            if (root.visible && root.canSubmit)
                root.accept()
        })
    }
    function failed() {
        errorText.text = inputModel.lastError
        inputModel.clearError()
        return false
    }
    // False (the dialog opens again with the message) when the input was not added or saved.
    function submit() {
        switch (category) {
        case "camera": {
            const sound = inputModel.audioDevices.find(d => d.id === cameraSoundId)
            return inputModel.addCamera(cameraId, cameraName, {
                name: cameraNameField.text, soundId: cameraSoundId, soundName: sound ? sound.name : "" })
                    || failed()
        }
        case "audio":
            return inputModel.addAudioInput(audioId, audioName, audioSides) || failed()
        case "web":
            return webPage === "window" ? windowForm.submit() : browserForm.submit()
        case "network":
            return networkPage === "ip" ? ipForm.submit() : inputModel.addNdi(ndiName) || failed()
        }
        return true
    }
    // Cards add at once and close the dialog.
    function added(ok) {
        if (ok)
            close()
        else
            failed()
    }

    onAccepted: {
        if (!submit())
            Qt.callLater(root.open)
    }
    onRejected: ipForm.forgetPassword()

    // While the camera page is shown: another application may take or free a camera.
    Timer {
        interval: 2000
        repeat: true
        running: root.visible && root.category === "camera"
        onTriggered: root.busy = root.inputModel.camerasInUseElsewhere()
    }
    Connections {
        target: root.inputModel
        function onCameraDevicesChanged() {
            if (root.visible)
                root.busy = root.inputModel.camerasInUseElsewhere()
        }
    }

    component PageTitle: Text {
        color: Theme.textPrimary
        font.pixelSize: Theme.fontLarge
        font.bold: true
    }
    component Hint: Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.textDisabled
        font.pixelSize: Theme.fontSmall
    }
    component FieldLabel: Text {
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSmall
        Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
    }
    // A kind of input that is added with one click.
    component Card: Rectangle {
        id: card
        property string heading
        property string detail
        property bool available: true
        signal activated()

        Layout.fillWidth: true
        Layout.preferredHeight: 76
        radius: Theme.radius
        color: cardMouse.containsMouse && available ? Theme.surfaceHover : Theme.surfaceRaised
        border.color: activeFocus ? Theme.accent : Theme.border
        opacity: available ? 1 : 0.45
        activeFocusOnTab: available
        Keys.onReturnPressed: card.activated()
        Keys.onEnterPressed: card.activated()
        Keys.onSpacePressed: card.activated()

        Column {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 4
            Text {
                width: parent.width
                text: card.heading
                elide: Text.ElideRight
                color: Theme.textPrimary
                font.pixelSize: Theme.fontNormal
                font.bold: true
            }
            Text {
                width: parent.width
                text: card.detail
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
            }
        }
        MouseArea {
            id: cardMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: card.available ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: if (card.available) card.activated()
        }
    }
    // Devices or sources to choose from: name and a status line.
    component DeviceList: Rectangle {
        id: box
        property alias model: view.model
        property string chosen
        property string emptyText
        property var keyOf: d => d.id
        property var statusOf: d => ""
        property var unavailable: d => false
        signal picked(var device)
        signal confirmed(var device)

        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 120
        radius: Theme.radius
        color: Theme.background
        border.color: Theme.border

        ListView {
            id: view
            anchors.fill: parent
            anchors.margins: 1
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property bool chosen: box.keyOf(modelData) === box.chosen
                readonly property bool off: box.unavailable(modelData)
                readonly property string status: box.statusOf(modelData)
                width: view.width
                height: status.length > 0 ? 44 : 34
                // Chosen: a blue tint and a bar at the left, as the page list of the settings.
                color: chosen && !off ? Theme.tint(Theme.accent, 0.18) : rowMouse.containsMouse && !off ? Theme.surfaceHover : "transparent"

                Rectangle {
                    visible: row.chosen && !row.off
                    width: 3
                    height: parent.height - 10
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    radius: 1.5
                    color: Theme.accent
                }

                Column {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: row.modelData.name
                        textFormat: Text.PlainText
                        color: row.off ? Theme.textDisabled : Theme.textPrimary
                        font.bold: row.chosen && !row.off
                        font.pixelSize: Theme.fontNormal
                    }
                    Text {
                        width: parent.width
                        visible: row.status.length > 0
                        elide: Text.ElideRight
                        text: row.status
                        textFormat: Text.PlainText
                        color: row.off ? Theme.warning : Theme.textSecondary
                        font.pixelSize: Theme.fontSmall
                    }
                }
                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        if (!row.off)
                            box.picked(row.modelData)
                    }
                    onDoubleClicked: {
                        if (!row.off)
                            box.confirmed(row.modelData)
                    }
                }
            }
        }
        Text {
            anchors.centerIn: parent
            width: parent.width - 40
            visible: view.count === 0
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: box.emptyText
            color: Theme.textSecondary
            font.pixelSize: Theme.fontNormal
        }
    }
    // Two pages of one category (Web Page / Window, NDI / IP Camera).
    component PageTab: FlatButton {
        property bool current
        implicitHeight: 26
        checkedStyle: current
    }

    Item {
        id: keyCatcher
        anchors.fill: parent
        focus: true
        Keys.onReturnPressed: root.tryAccept()
        Keys.onEnterPressed: root.tryAccept()

        RowLayout {
            anchors.fill: parent
            spacing: 16

            // Categories.
            Rectangle {
                visible: !root.editing
                Layout.preferredWidth: 180
                Layout.fillHeight: true
                radius: Theme.radius
                color: Theme.background
                border.color: Theme.border

                Column {
                    anchors.fill: parent
                    anchors.margins: 6
                    spacing: 2
                    Repeater {
                        model: root.categories
                        delegate: Rectangle {
                            id: entry
                            required property var modelData
                            readonly property bool current: root.category === modelData.key
                            width: parent.width
                            height: 34
                            radius: Theme.radius
                            color: current ? Theme.tint(Theme.accent, 0.16) : entryMouse.containsMouse ? Theme.surfaceHover : "transparent"
                            Rectangle {
                                visible: entry.current
                                width: 3
                                height: parent.height - 10
                                anchors.left: parent.left
                                anchors.verticalCenter: parent.verticalCenter
                                radius: 1.5
                                color: Theme.accent
                            }
                            Text {
                                anchors.left: parent.left
                                anchors.leftMargin: 10
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                elide: Text.ElideRight
                                text: entry.modelData.text
                                color: entry.current ? Theme.textPrimary : Theme.textSecondary
                                font.pixelSize: Theme.fontNormal
                                font.bold: entry.current
                            }
                            MouseArea {
                                id: entryMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: root.show(entry.modelData.key)
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 10

                StackLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    currentIndex: root.categories.findIndex(c => c.key === root.category)

                    // Camera & Capture
                    ColumnLayout {
                        spacing: 10
                        RowLayout {
                            Layout.fillWidth: true
                            PageTitle {
                                Layout.fillWidth: true
                                text: qsTr("Cameras and capture devices")
                            }
                            FlatButton {
                                text: qsTr("Refresh")
                                implicitHeight: 26
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("List the devices again, also those plugged in just now")
                                onClicked: {
                                    root.inputModel.refreshDevices()
                                    root.busy = root.inputModel.camerasInUseElsewhere()
                                }
                            }
                        }
                        DeviceList {
                            model: root.inputModel.cameraDevices
                            chosen: root.cameraId
                            emptyText: qsTr("No cameras found. Plug one in, then press Refresh.")
                            unavailable: d => root.busy.indexOf(d.id) >= 0
                            statusOf: d => root.busy.indexOf(d.id) >= 0
                                           ? qsTr("In use by another app: close it there first")
                                           : d.sound.length > 0 ? qsTr("Video and sound (%1)").arg(d.sound)
                                                                : qsTr("Video only")
                            onPicked: d => root.chooseCamera(d)
                            onConfirmed: d => {
                                root.chooseCamera(d)
                                root.tryAccept()
                            }
                        }
                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 6
                            FieldLabel { text: qsTr("Name") }
                            FlatTextField {
                                id: cameraNameField
                                Layout.fillWidth: true
                                font.pixelSize: Theme.fontSmall
                                placeholderText: qsTr("The device's name")
                                onTextEdited: root.cameraNameOwn = text.length > 0
                                onAccepted: root.tryAccept()
                            }
                            FieldLabel { text: qsTr("Sound") }
                            FlatCombo {
                                id: soundCombo
                                Layout.fillWidth: true
                                textRole: "text"
                                model: [{ id: "", text: qsTr("No sound (video only)") }].concat(
                                           root.inputModel.audioDevices.map(d => ({ id: d.id, text: d.name })))
                                function bound() {
                                    return Qt.binding(() => Math.max(0, model.findIndex(m => m.id === root.cameraSoundId)))
                                }
                                Component.onCompleted: currentIndex = bound()
                                onActivated: index => {
                                    root.cameraSoundId = model[index].id
                                    currentIndex = bound()
                                }
                            }
                        }
                        Hint {
                            text: qsTr("A capture device or a camera with a microphone brings its own sound; it is chosen for you. "
                                       + "A device gives its picture to one application only.")
                        }
                    }

                    // Audio
                    ColumnLayout {
                        spacing: 10
                        RowLayout {
                            Layout.fillWidth: true
                            PageTitle {
                                Layout.fillWidth: true
                                text: qsTr("Microphones and audio interfaces")
                            }
                            FlatButton {
                                visible: !!root.asioModel && root.asioModel.available
                                enabled: visible && !root.asioModel.reading
                                text: qsTr("Read ASIO channels")
                                implicitHeight: 26
                                ToolTip.visible: hovered
                                ToolTip.delay: 500
                                ToolTip.text: qsTr("Lists each pair of channels of the sound cards' ASIO drivers (\"OTG Input 1/2\", \"Stream Out 1/2\"). "
                                                   + "The sound cards stop for a moment while their drivers are read.")
                                onClicked: root.asioModel.readChannels()
                            }
                            FlatButton {
                                text: qsTr("Refresh")
                                implicitHeight: 26
                                onClicked: root.inputModel.refreshDevices()
                            }
                        }
                        Hint {
                            visible: !!root.asioModel && root.asioModel.message !== ""
                            text: root.asioModel ? root.asioModel.message : ""
                        }
                        DeviceList {
                            model: root.inputModel.audioDevices
                            chosen: root.audioId
                            emptyText: qsTr("No audio inputs found. Plug one in, then press Refresh.")
                            onPicked: d => {
                                root.audioId = d.id
                                root.audioName = d.name
                            }
                            onConfirmed: d => {
                                root.audioId = d.id
                                root.audioName = d.name
                                root.tryAccept()
                            }
                        }
                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 12
                            FieldLabel { text: qsTr("Channels") }
                            FlatCombo {
                                id: sidesCombo
                                Layout.fillWidth: true
                                textRole: "text"
                                model: [
                                    { key: "stereo", text: qsTr("Stereo: one input") },
                                    { key: "left", text: qsTr("Input 1 only (left, mono)") },
                                    { key: "right", text: qsTr("Input 2 only (right, mono)") },
                                    { key: "both", text: qsTr("Inputs 1 and 2: two inputs (two microphones)") }
                                ]
                                function bound() {
                                    return Qt.binding(() => Math.max(0, model.findIndex(m => m.key === root.audioSides)))
                                }
                                Component.onCompleted: currentIndex = bound()
                                onActivated: index => {
                                    root.audioSides = model[index].key
                                    currentIndex = bound()
                                }
                            }
                        }
                        Hint {
                            text: qsTr("A sound card's stereo input (such as \"In 1/2\") carries two jacks: the first on the left, the second on the right. "
                                       + "For one microphone on a jack, choose that input; for two microphones, choose both: each gets its own channel.")
                        }
                        Hint {
                            text: qsTr("Each audio input is a channel in the mixer. For the sound of a camera, choose it on the camera's page or in the camera's menu (Camera Sound).")
                        }
                    }

                    // Files
                    ColumnLayout {
                        spacing: 10
                        PageTitle { text: qsTr("Files") }
                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 10
                            rowSpacing: 10
                            Card {
                                heading: qsTr("Video / Audio File")
                                detail: qsTr("Clips play when they go on air and pause when they leave")
                                onActivated: fileDialog.choose("video")
                            }
                            Card {
                                heading: qsTr("Image")
                                detail: qsTr("A picture, a logo or a background")
                                onActivated: fileDialog.choose("image")
                            }
                            Card {
                                heading: qsTr("Image Slideshow")
                                detail: qsTr("Pictures one after the other, with transitions")
                                onActivated: {
                                    root.close()
                                    root.slideshowRequested()
                                }
                            }
                            Card {
                                heading: qsTr("Audio Playlist")
                                detail: qsTr("Sound files one after the other, for music under the show")
                                onActivated: {
                                    root.close()
                                    root.playlistRequested()
                                }
                            }
                            Card {
                                heading: qsTr("PDF")
                                detail: qsTr("Pages shown one at a time, with a page bar")
                                onActivated: fileDialog.choose("pdf")
                            }
                            Card {
                                heading: qsTr("Presentation")
                                detail: qsTr("PowerPoint (PPTX), turned into pages")
                                onActivated: fileDialog.choose("presentation")
                            }
                        }
                        Hint { text: qsTr("Files can also be dropped on the Inputs panel.") }
                        Item { Layout.fillHeight: true }
                    }

                    // Web & Apps
                    ColumnLayout {
                        spacing: 10
                        RowLayout {
                            visible: !root.editing
                            spacing: 6
                            PageTab {
                                text: qsTr("Web Page")
                                current: root.webPage === "page"
                                onClicked: {
                                    root.webPage = "page"
                                    root.show("web")
                                }
                            }
                            PageTab {
                                visible: root.inputModel.canCaptureWindows
                                text: qsTr("Window of Another App")
                                current: root.webPage === "window"
                                onClicked: {
                                    root.webPage = "window"
                                    root.show("web")
                                }
                            }
                        }
                        StackLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            currentIndex: root.webPage === "window" ? 1 : 0
                            ColumnLayout {
                                BrowserForm {
                                    id: browserForm
                                    Layout.fillWidth: true
                                    inputModel: root.inputModel
                                    onSubmitRequested: root.tryAccept()
                                }
                                Item { Layout.fillHeight: true }
                            }
                            WindowCaptureForm {
                                id: windowForm
                                inputModel: root.inputModel
                                onSubmitRequested: root.tryAccept()
                            }
                        }
                    }

                    // Text & Graphics
                    ColumnLayout {
                        spacing: 10
                        PageTitle { text: qsTr("Text and graphics") }
                        GridLayout {
                            Layout.fillWidth: true
                            columns: 3
                            columnSpacing: 10
                            rowSpacing: 10
                            Repeater {
                                model: [
                                    { kind: "ticker", text: qsTr("Ticker"), detail: qsTr("Running text along the bottom") },
                                    { kind: "highlight", text: qsTr("Highlight"), detail: qsTr("A news box: headline and text") },
                                    { kind: "lower_third", text: qsTr("Lower Third"), detail: qsTr("Name and title of a speaker") },
                                    { kind: "plain", text: qsTr("Plain Text"), detail: qsTr("Text anywhere on the picture") },
                                    { kind: "timer", text: qsTr("Timer"), detail: qsTr("Counts the time from zero") },
                                    { kind: "countdown", text: qsTr("Countdown"), detail: qsTr("Counts down to zero") },
                                    { kind: "clock", text: qsTr("Clock"), detail: qsTr("The time of day") },
                                    { kind: "credits", text: qsTr("Credits"), detail: qsTr("Names rolling up over the closing video") }
                                ]
                                delegate: Card {
                                    required property var modelData
                                    heading: modelData.text
                                    detail: modelData.detail
                                    onActivated: {
                                        const id = root.inputModel.addText(modelData.kind)
                                        if (id.length > 0) {
                                            root.close()
                                            root.textAdded(id)
                                        } else {
                                            root.failed()
                                        }
                                    }
                                }
                            }
                        }
                        Hint { text: qsTr("The text editor opens after adding.") }
                        Item { Layout.fillHeight: true }
                    }

                    // Network
                    ColumnLayout {
                        spacing: 10
                        RowLayout {
                            visible: !root.editing
                            Layout.fillWidth: true
                            spacing: 6
                            PageTab {
                                text: qsTr("NDI Source")
                                current: root.networkPage === "ndi"
                                onClicked: {
                                    root.networkPage = "ndi"
                                    root.show("network")
                                }
                            }
                            PageTab {
                                text: qsTr("IP Camera (RTSP)")
                                current: root.networkPage === "ip"
                                onClicked: {
                                    root.networkPage = "ip"
                                    root.show("network")
                                }
                            }
                            PageTab {
                                text: qsTr("Remote Guest")
                                current: root.networkPage === "guest"
                                onClicked: {
                                    root.networkPage = "guest"
                                    root.show("network")
                                }
                            }
                            Item { Layout.fillWidth: true }
                            FlatButton {
                                visible: root.networkPage === "ndi"
                                text: qsTr("Refresh")
                                implicitHeight: 26
                                onClicked: root.inputModel.discoverNdiSources()
                            }
                        }
                        StackLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            currentIndex: root.networkPage === "ip" ? 1 : root.networkPage === "guest" ? 2 : 0
                            ColumnLayout {
                                spacing: 10
                                DeviceList {
                                    model: root.inputModel.ndiSources
                                    chosen: root.ndiName
                                    keyOf: d => d.name
                                    emptyText: root.inputModel.ndiStatus.length > 0 ? root.inputModel.ndiStatus
                                                                                    : qsTr("Searching the network…")
                                    onPicked: d => root.ndiName = d.name
                                    onConfirmed: d => {
                                        root.ndiName = d.name
                                        root.tryAccept()
                                    }
                                }
                                Hint { text: qsTr("NDI sources on the local network: other computers, cameras and apps that send NDI.") }
                                // The NDI runtime is NDI's own (free, not shipped with this
                                // application): its download opens in the browser.
                                FlatButton {
                                    visible: root.inputModel.ndiRuntimeMissing
                                    text: qsTr("Get NDI Runtime")
                                    implicitHeight: 26
                                    onClicked: root.inputModel.getNdiRuntime()
                                }
                            }
                            ColumnLayout {
                                IpCameraForm {
                                    id: ipForm
                                    Layout.fillWidth: true
                                    inputModel: root.inputModel
                                    onSubmitRequested: root.tryAccept()
                                }
                                Item { Layout.fillHeight: true }
                            }
                            ColumnLayout {
                                spacing: 10
                                Card {
                                    Layout.fillWidth: true
                                    heading: qsTr("Remote Guest")
                                    detail: qsTr("A guest joins from a browser (phone or computer) with camera and microphone, by a link")
                                    onActivated: {
                                        root.close()
                                        root.remoteGuestRequested()
                                    }
                                }
                                Hint { text: qsTr("The guest and this computer are on the same network (Wi-Fi or Ethernet). Guests over the internet come in a later version.") }
                                Item { Layout.fillHeight: true }
                            }
                        }
                    }

                    // Other
                    ColumnLayout {
                        spacing: 10
                        PageTitle { text: qsTr("Other") }
                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 10
                            rowSpacing: 10
                            Card {
                                heading: qsTr("Audio Visualizer")
                                detail: qsTr("Spectrum of a mixer bus (Master by default), transparent if wanted")
                                onActivated: {
                                    root.close()
                                    root.visualizerRequested()
                                }
                            }
                            Card {
                                heading: qsTr("Test Pattern")
                                detail: qsTr("Colour bars, with a test tone if wanted")
                                onActivated: root.added(root.inputModel.addTestPattern())
                            }
                            Card {
                                heading: qsTr("Instant Replay")
                                detail: available ? qsTr("Replays moments of the program; one per project")
                                                  : qsTr("The project already has one")
                                // count: asked again when inputs change
                                available: root.visible && root.inputModel.count >= 0 && !root.inputModel.hasReplay()
                                onActivated: root.added(root.inputModel.addReplay())
                            }
                        }
                        Item { Layout.fillHeight: true }
                    }
                }
                Text {
                    id: errorText
                    Layout.fillWidth: true
                    visible: text.length > 0
                    wrapMode: Text.WordWrap
                    color: Theme.warning
                    font.pixelSize: Theme.fontSmall
                }
            }
        }
    }

    FileDialog {
        id: fileDialog
        property string kind
        function choose(k) {
            kind = k
            currentFolder = root.defaultFolder
            open()
        }
        title: kind === "video" ? qsTr("Add Video or Audio File")
             : kind === "image" ? qsTr("Add Image")
             : kind === "pdf" ? qsTr("Add PDF") : qsTr("Add Presentation")
        nameFilters: {
            const all = qsTr("All files (*)")
            if (kind === "video") {
                const video = root.inputModel.filePatterns("video")
                const audio = root.inputModel.filePatterns("audio")
                return [qsTr("Video and audio files") + " (" + video + " " + audio + ")",
                        qsTr("Video files") + " (" + video + ")", qsTr("Audio files") + " (" + audio + ")", all]
            }
            if (kind === "image")
                return [qsTr("Images") + " (" + root.inputModel.filePatterns("image") + ")", all]
            const documents = root.inputModel.filePatterns("document").split(" ")
            if (kind === "pdf")
                return [qsTr("PDF documents") + " (" + documents.filter(p => p.endsWith(".pdf")).join(" ") + ")"]
            return [qsTr("Presentations") + " (" + documents.filter(p => !p.endsWith(".pdf")).join(" ") + ")"]
        }
        onAccepted: {
            const ok = kind === "video" ? root.inputModel.addVideoFile(selectedFile)
                     : kind === "image" ? root.inputModel.addImage(selectedFile)
                                        : root.inputModel.addDocument(selectedFile)
            root.added(ok)
        }
    }
}
