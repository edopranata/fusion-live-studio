import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// Settings window page: stream and recording settings of the project, with up to four
// additional stream destinations (Milestone 7f), and the NDI output. Stream keys are entered
// here but never shown again: they go to the system keychain. Applied with the window's OK,
// only when something changed.
SettingsPage {
    id: root

    required property OutputViewModel outputs
    required property NdiOutputModel ndi
    // Stream and recording settings belong to the open project.
    property bool hasProject: false

    // Edited copy of outputs.settings; written back on OK.
    property var values: ({})
    // The settings as loaded, to see whether they changed.
    property string loadedJson

    readonly property var protocols: [
        { value: "rtmp", text: "RTMP" },
        { value: "rtmps", text: "RTMPS" },
        { value: "srt", text: "SRT" }
    ]
    readonly property var audioBuses: [
        { value: "master", text: qsTr("Master") },
        { value: "bus_a", text: qsTr("Bus A") },
        { value: "bus_b", text: qsTr("Bus B") }
    ]
    readonly property var encoders: [
        { value: "auto", text: root.outputs.autoEncoderName.length > 0
                               ? qsTr("Automatic (%1)").arg(root.outputs.autoEncoderName)
                               : qsTr("Automatic") },
        { value: "hardware", text: qsTr("Hardware only") },
        { value: "x264", text: qsTr("Software (x264)") }
    ]
    readonly property var formats: [
        { value: "mkv", text: qsTr("MKV (safe if interrupted)") },
        { value: "mp4", text: qsTr("MP4") }
    ]
    readonly property var audioRates: [96, 128, 160, 192, 256, 320].map(r => ({ value: r, text: r + " kbps" }))

    function load() {
        values = Object.assign({}, outputs.settings)
        values.isoSelected = (values.isoInputs ?? []).filter(i => i.iso).map(i => i.id)
        keyField.text = ""
        keyField.echoMode = TextInput.Password
        ndiNameField.text = ndi.name
        extraModel.clear()
        if (root.unavailable) {
            loadedJson = ""
            return
        }
        for (const d of (values.extraStreams ?? []))
            extraModel.append({ destId: d.id, name: d.name, active: d.enabled, protocol: d.protocol,
                                serverUrl: d.serverUrl, videoKbps: d.videoKbps, audioKbps: d.audioKbps,
                                encoder: d.encoder, keyframeSec: d.keyframeSec, audioBus: d.audioBus,
                                key: "" })
        loadedJson = JSON.stringify(edited())
    }
    // The settings as edited on the page (keys left out).
    function edited() {
        const copy = Object.assign({}, values)
        copy.extraStreams = extraStreams()
        return copy
    }
    function changed() {
        if (keyField.text.length > 0 || ndiNameField.text.trim() !== ndi.name)
            return true
        for (let i = 0; i < extraModel.count; ++i) {
            if (extraModel.get(i).key.length > 0)
                return true
        }
        return JSON.stringify(edited()) !== loadedJson
    }
    function apply() {
        if (root.unavailable || !changed()) {
            cancel()
            return
        }
        if (keyField.text.length > 0)
            outputs.setStreamKey(keyField.text)
        keyField.text = ""
        const keys = []
        for (let i = 0; i < extraModel.count; ++i) {
            const d = extraModel.get(i)
            if (d.key.length > 0)
                keys.push({ id: d.destId, key: d.key })
        }
        if (outputs.saveSettings(edited())) {
            for (const k of keys)
                outputs.setDestinationKey(k.id, k.key)
        }
        extraModel.clear()
        if (ndiNameField.text.trim() !== ndi.name)
            ndi.setName(ndiNameField.text)
    }
    // Typed keys are forgotten, whatever happens.
    function cancel() {
        keyField.text = ""
        extraModel.clear()
    }
    // Additional destinations as edited in extraModel (keys left out: they go to the keychain).
    function extraStreams() {
        const list = []
        for (let i = 0; i < extraModel.count; ++i) {
            const d = extraModel.get(i)
            list.push({ id: d.destId, name: d.name, enabled: d.active, protocol: d.protocol,
                        serverUrl: d.serverUrl, videoKbps: d.videoKbps, audioKbps: d.audioKbps,
                        encoder: d.encoder, keyframeSec: d.keyframeSec, audioBus: d.audioBus })
        }
        return list
    }
    function addExtra() {
        extraModel.append({
            destId: outputs.newDestinationId(),
            name: qsTr("Destination %1").arg(extraModel.count + 2),
            active: true,
            protocol: "rtmp",
            serverUrl: "",
            videoKbps: values.streamVideoKbps ?? 6000,
            audioKbps: values.streamAudioKbps ?? 160,
            encoder: values.streamEncoder ?? "auto",
            keyframeSec: values.keyframeSec ?? 2,
            audioBus: values.streamAudioBus ?? "master",
            key: ""
        })
    }
    function destinationHasKey(id) {
        const d = outputs.destinations.find(x => x.id === id)
        return d ? d.hasKey : false
    }
    function protocolOf(url, fallback) {
        const scheme = url.trim().toLowerCase().split("://")[0]
        return ["rtmp", "rtmps", "srt"].indexOf(scheme) >= 0 ? scheme : fallback
    }
    function setIso(id, on) {
        const selected = (values.isoSelected ?? []).filter(i => i !== id)
        if (on)
            selected.push(id)
        setValue("isoSelected", selected)
    }
    function setValue(key, value) {
        const copy = Object.assign({}, values)
        copy[key] = value
        values = copy
    }

    pageId: "outputs"
    title: qsTr("Outputs")
    unavailable: !root.hasProject
    unavailableText: qsTr("Open or create a project to change its stream and recording settings.")

    ListModel { id: extraModel }

    SettingsGroup {
        title: qsTr("Stream")
        keywords: qsTr("rtmp srt server key bitrate encoder keyframe youtube")
        filter: root.filter
        GridLayout {
            Layout.fillWidth: true
            Layout.maximumWidth: 680
            columns: 2
            columnSpacing: 12
            rowSpacing: 6

            FieldLabel { text: qsTr("Protocol") }
            FlatCombo {
                Layout.fillWidth: true
                model: root.protocols
                textRole: "text"
                valueRole: "value"
                currentIndex: indexOfValue(root.values.protocol)
                onActivated: root.setValue("protocol", currentValue)
            }

            FieldLabel { text: qsTr("Server") }
            FlatTextField {
                Layout.fillWidth: true
                font.pixelSize: Theme.fontSmall
                text: root.values.serverUrl ?? ""
                placeholderText: root.values.protocol === "srt" ? "srt://ingest.example.com:9000"
                                                                 : root.values.protocol + "://live.example.com/app"
                onTextEdited: root.setValue("serverUrl", text)
            }

            FieldLabel { text: qsTr("Stream key") }
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                FlatTextField {
                    id: keyField
                    Layout.fillWidth: true
                    font.pixelSize: Theme.fontSmall
                    echoMode: TextInput.Password
                    placeholderText: root.outputs.hasStreamKey
                                     ? qsTr("Saved in the system keychain — type to replace")
                                     : qsTr("Paste the key from your streaming service")
                }
                FlatButton {
                    implicitHeight: 28
                    text: keyField.echoMode === TextInput.Password ? qsTr("Show") : qsTr("Hide")
                    enabled: keyField.text.length > 0
                    onClicked: keyField.echoMode = keyField.echoMode === TextInput.Password
                               ? TextInput.Normal : TextInput.Password
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Show or hide the key you are typing")
                }
                FlatButton {
                    text: qsTr("Remove")
                    implicitHeight: 28
                    visible: root.outputs.hasStreamKey
                    onClicked: root.outputs.setStreamKey("")
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Delete the saved key from the keychain")
                }
            }
            Item { implicitWidth: 1 }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: root.outputs.streamKeysPersistent ? Theme.textDisabled : Theme.warning
                font.pixelSize: 10
                text: root.outputs.streamKeysPersistent
                      ? qsTr("The key is kept in the system keychain, not in the project file.")
                      : qsTr("No system keychain in this build: the key is kept until the app closes.")
            }

            FieldLabel { text: qsTr("Video bitrate") }
            Stepper {
                Layout.preferredWidth: 150
                implicitHeight: 26
                from: 500
                to: 100000
                stepSize: 500
                suffix: " kbps"
                value: root.values.streamVideoKbps ?? 6000
                onEdited: v => root.setValue("streamVideoKbps", v)
            }

            FieldLabel { text: qsTr("Audio bitrate") }
            FlatCombo {
                Layout.preferredWidth: 150
                model: root.audioRates
                textRole: "text"
                valueRole: "value"
                currentIndex: indexOfValue(root.values.streamAudioKbps)
                onActivated: root.setValue("streamAudioKbps", currentValue)
            }

            FieldLabel { text: qsTr("Audio source") }
            FlatCombo {
                Layout.preferredWidth: 150
                model: root.audioBuses
                textRole: "text"
                valueRole: "value"
                currentIndex: Math.max(0, indexOfValue(root.values.streamAudioBus ?? "master"))
                onActivated: root.setValue("streamAudioBus", currentValue)
            }

            FieldLabel { text: qsTr("Encoder") }
            FlatCombo {
                Layout.fillWidth: true
                model: root.encoders
                textRole: "text"
                valueRole: "value"
                currentIndex: indexOfValue(root.values.streamEncoder)
                onActivated: root.setValue("streamEncoder", currentValue)
            }

            FieldLabel { text: qsTr("Keyframe every") }
            Stepper {
                Layout.preferredWidth: 150
                implicitHeight: 26
                from: 1
                to: 10
                suffix: " s"
                value: root.values.keyframeSec ?? 2
                onEdited: v => root.setValue("keyframeSec", v)
            }
        }
    }

    SettingsGroup {
        title: qsTr("Additional destinations")
        keywords: qsTr("multistream facebook twitch")
        filter: root.filter
        FlatButton {
            Layout.alignment: Qt.AlignLeft
            text: qsTr("+ Add Destination")
            implicitHeight: 24
            enabled: extraModel.count < root.outputs.maxExtraStreams
            onClicked: root.addExtra()
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Stream to up to %1 more services at the same time").arg(root.outputs.maxExtraStreams)
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textDisabled
            font.pixelSize: 10
            text: extraModel.count === 0
                  ? qsTr("Stream to more services at the same time (for example YouTube above, Facebook and Twitch here). Each destination has its own encoder: check that the computer and the upload speed can carry all of them.")
                  : qsTr("Each destination has its own encoder and reconnects on its own. Encoder and audio bitrate follow the main stream when added. Upload needed: the sum of all video bitrates.")
        }
        Repeater {
            model: extraModel
            delegate: Rectangle {
                id: extra
                required property int index
                required property string destId
                required property string name
                required property bool active
                required property string protocol
                required property string serverUrl
                required property int videoKbps
                required property string audioBus
                required property string key

                Layout.fillWidth: true
                implicitHeight: extraColumn.implicitHeight + 12
                radius: 4
                color: "transparent"
                border.color: Theme.border

                ColumnLayout {
                    id: extraColumn
                    anchors.fill: parent
                    anchors.margins: 6
                    spacing: 4

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        SmallCheck {
                            checked: extra.active
                            onToggled: extraModel.setProperty(extra.index, "active", checked)
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Start this destination with the STREAM button")
                        }
                        FlatTextField {
                            Layout.preferredWidth: 120
                            font.pixelSize: Theme.fontSmall
                            maximumLength: 50
                            text: extra.name
                            placeholderText: qsTr("Name")
                            onTextEdited: extraModel.setProperty(extra.index, "name", text)
                        }
                        FlatCombo {
                            Layout.preferredWidth: 86
                            model: root.protocols
                            textRole: "text"
                            valueRole: "value"
                            currentIndex: root.protocols.findIndex(p => p.value === extra.protocol)
                            onActivated: extraModel.setProperty(extra.index, "protocol", currentValue)
                        }
                        FlatTextField {
                            Layout.fillWidth: true
                            font.pixelSize: Theme.fontSmall
                            text: extra.serverUrl
                            placeholderText: extra.protocol === "srt" ? "srt://ingest.example.com:9000"
                                                                      : extra.protocol + "://live.example.com/app"
                            onTextEdited: {
                                extraModel.setProperty(extra.index, "serverUrl", text)
                                extraModel.setProperty(extra.index, "protocol", root.protocolOf(text, extra.protocol))
                            }
                        }
                        FlatButton {
                            iconName: "x"
                            implicitHeight: 26
                            implicitWidth: 26
                            onClicked: extraModel.remove(extra.index)
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Remove this destination (its saved key stays in the keychain; use Remove Key first to delete it)")
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        FlatTextField {
                            Layout.fillWidth: true
                            font.pixelSize: Theme.fontSmall
                            echoMode: TextInput.Password
                            text: extra.key
                            placeholderText: root.destinationHasKey(extra.destId)
                                             ? qsTr("Key saved in the keychain — type to replace")
                                             : qsTr("Stream key")
                            onTextEdited: extraModel.setProperty(extra.index, "key", text)
                        }
                        FlatButton {
                            text: qsTr("Remove Key")
                            implicitHeight: 26
                            visible: root.destinationHasKey(extra.destId)
                            onClicked: root.outputs.setDestinationKey(extra.destId, "")
                        }
                        Stepper {
                            Layout.preferredWidth: 130
                            implicitHeight: 26
                            from: 500
                            to: 100000
                            stepSize: 500
                            suffix: " kbps"
                            value: extra.videoKbps
                            onEdited: v => extraModel.setProperty(extra.index, "videoKbps", v)
                        }
                        FlatCombo {
                            Layout.preferredWidth: 90
                            model: root.audioBuses
                            textRole: "text"
                            valueRole: "value"
                            currentIndex: Math.max(0, root.audioBuses.findIndex(b => b.value === extra.audioBus))
                            onActivated: extraModel.setProperty(extra.index, "audioBus", currentValue)
                        }
                    }
                }
            }
        }
    }

    SettingsGroup {
        title: qsTr("Recording")
        keywords: qsTr("mkv mp4 iso folder file")
        filter: root.filter
        GridLayout {
            Layout.fillWidth: true
            Layout.maximumWidth: 680
            columns: 2
            columnSpacing: 12
            rowSpacing: 6

            FieldLabel { text: qsTr("Format") }
            FlatCombo {
                Layout.fillWidth: true
                model: root.formats
                textRole: "text"
                valueRole: "value"
                currentIndex: indexOfValue(root.values.recordFormat)
                onActivated: root.setValue("recordFormat", currentValue)
            }

            FieldLabel { text: qsTr("Folder") }
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                FlatTextField {
                    Layout.fillWidth: true
                    font.pixelSize: Theme.fontSmall
                    text: root.values.recordDirectory ?? ""
                    placeholderText: root.outputs.defaultRecordingDirectory
                    onTextEdited: root.setValue("recordDirectory", text)
                }
                FlatButton {
                    text: qsTr("Browse…")
                    implicitHeight: 28
                    onClicked: folderDialog.open()
                }
            }

            FieldLabel { text: qsTr("Video bitrate") }
            Stepper {
                Layout.preferredWidth: 150
                implicitHeight: 26
                from: 500
                to: 100000
                stepSize: 1000
                suffix: " kbps"
                value: root.values.recordVideoKbps ?? 20000
                onEdited: v => root.setValue("recordVideoKbps", v)
            }

            FieldLabel { text: qsTr("Audio bitrate") }
            FlatCombo {
                Layout.preferredWidth: 150
                model: root.audioRates
                textRole: "text"
                valueRole: "value"
                currentIndex: indexOfValue(root.values.recordAudioKbps)
                onActivated: root.setValue("recordAudioKbps", currentValue)
            }

            FieldLabel { text: qsTr("Audio source") }
            FlatCombo {
                Layout.preferredWidth: 150
                model: root.audioBuses
                textRole: "text"
                valueRole: "value"
                currentIndex: Math.max(0, indexOfValue(root.values.recordAudioBus ?? "master"))
                onActivated: root.setValue("recordAudioBus", currentValue)
            }

            FieldLabel { text: qsTr("Encoder") }
            FlatCombo {
                Layout.fillWidth: true
                model: root.encoders
                textRole: "text"
                valueRole: "value"
                currentIndex: indexOfValue(root.values.recordEncoder)
                onActivated: root.setValue("recordEncoder", currentValue)
            }

            FieldLabel { text: qsTr("MP4 copy") }
            SmallCheck {
                text: qsTr("Also write an MP4 when the recording stops (no new encoding)")
                enabled: root.values.recordFormat === "mkv"
                checked: (root.values.convertToMp4 ?? false) && root.values.recordFormat === "mkv"
                onToggled: root.setValue("convertToMp4", checked)
            }

            FieldLabel {
                text: qsTr("ISO recording")
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 2
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Text {
                    Layout.fillWidth: true
            wrapMode: Text.WordWrap
                    color: Theme.textDisabled
                    font.pixelSize: 10
                    text: (root.values.isoInputs ?? []).length > 0
                          ? qsTr("Record these inputs to their own files as well, with the same settings:")
                          : qsTr("Add a camera, clip or test pattern to record it to its own file.")
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 10
                    Repeater {
                        model: root.values.isoInputs ?? []
                        delegate: SmallCheck {
                            required property var modelData
                            text: modelData.name
                            checked: (root.values.isoSelected ?? []).indexOf(modelData.id) >= 0
                            onToggled: root.setIso(modelData.id, checked)
                        }
                    }
                }
            }
        }
    }

    SettingsGroup {
        title: qsTr("NDI output")
        keywords: qsTr("network ndi")
        filter: root.filter
        GridLayout {
            Layout.fillWidth: true
            Layout.maximumWidth: 680
            columns: 2
            columnSpacing: 12
            rowSpacing: 6

            FieldLabel { text: qsTr("Name") }
            FlatTextField {
                id: ndiNameField
                Layout.fillWidth: true
                font.pixelSize: Theme.fontSmall
                maximumLength: root.ndi.maxNameLength
                placeholderText: "Fusion Live Studio"
            }
            Item { implicitWidth: 1 }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textDisabled
                font.pixelSize: 10
                text: qsTr("Receivers list it as \"COMPUTER (name)\". Sends Program video and master audio, uncompressed: use a wired network. Needs the NDI Runtime or NDI Tools (ndi.video). Start it with the NDI button.")
            }
            Item { implicitWidth: 1; visible: root.ndi.runtimeMissing }
            RowLayout {
                visible: root.ndi.runtimeMissing
                spacing: 8
                // The NDI runtime is NDI's own (free, not shipped with this application).
                FlatButton {
                    text: qsTr("Get NDI Runtime")
                    implicitHeight: 26
                    onClicked: root.ndi.getRuntime()
                }
                Text {
                    color: Theme.warning
                    font.pixelSize: 10
                    text: qsTr("Not installed on this computer; restart Fusion Live Studio after installing it.")
                }
            }
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textDisabled
            font.pixelSize: 10
            text: qsTr("Changes apply the next time streaming or recording starts. Output uses the project resolution and frame rate.")
        }
    }

    FolderDialog {
        id: folderDialog
        title: qsTr("Recording Folder")
        onAccepted: root.setValue("recordDirectory", root.outputs.folderFromUrl(selectedFolder))
    }

    component FieldLabel: Text {
        Layout.preferredWidth: 130
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSmall
    }
}
