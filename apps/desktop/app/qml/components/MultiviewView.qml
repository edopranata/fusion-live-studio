import QtQuick

// Multiview: Preview, Program and every input on one screen, with labels, tally borders
// (red Program, green Preview), audio meters and connection status.
//  - "standard": Preview and Program large on top, inputs in rows below.
//  - "grid": Preview, Program and the inputs as equal tiles.
Rectangle {
    id: root

    required property SwitcherViewModel switcher
    required property InputListModel inputs
    required property AudioMixerModel mixer
    required property PictureEditorModel picture
    property string layout: "standard"
    property real aspectRatio: 16 / 9

    readonly property int gap: 4
    readonly property int inputCount: inputs.count
    readonly property bool grid: layout === "grid"

    // Standard layout: size of the top row tiles and of the input tiles.
    readonly property real topWidth: (width - gap) / 2
    readonly property real topHeight: grid ? 0 : Math.min(topWidth / aspectRatio, height * 0.6)
    readonly property int inputColumns: grid ? gridColumns : Math.max(4, Math.ceil(inputCount / 2))
    readonly property int inputRows: Math.max(1, Math.ceil(inputCount / inputColumns))
    readonly property real inputCellWidth: {
        if (grid) {
            return gridCell
        }
        const byWidth = (width - gap * (inputColumns - 1)) / inputColumns
        const available = height - topHeight - gap
        const byHeight = (available - gap * (inputRows - 1)) / inputRows * aspectRatio
        return Math.max(0, Math.min(byWidth, byHeight))
    }
    readonly property real inputCellHeight: inputCellWidth / aspectRatio

    // Grid layout: Preview + Program + inputs in a near-square grid.
    readonly property int gridCount: inputCount + 2
    readonly property int gridColumns: Math.max(2, Math.ceil(Math.sqrt(gridCount * (width / Math.max(1, height)) / aspectRatio)))
    readonly property int gridRows: Math.ceil(gridCount / gridColumns)
    readonly property real gridCell: Math.max(0, Math.min((width - gap * (gridColumns - 1)) / gridColumns,
                                                          (height - gap * (gridRows - 1)) / gridRows * aspectRatio))

    // Position of grid cell n (grid layout), centred.
    function gridX(n) {
        const used = gridColumns * gridCell + gap * (gridColumns - 1)
        return (width - used) / 2 + (n % gridColumns) * (gridCell + gap)
    }
    function gridY(n) {
        const used = gridRows * (gridCell / aspectRatio) + gap * (gridRows - 1)
        return (height - used) / 2 + Math.floor(n / gridColumns) * (gridCell / aspectRatio + gap)
    }
    // Position of input n below the top row (standard layout), centred.
    function inputX(n) {
        const columnsUsed = Math.min(inputColumns, inputCount)
        const used = columnsUsed * inputCellWidth + gap * (columnsUsed - 1)
        return (width - used) / 2 + (n % inputColumns) * (inputCellWidth + gap)
    }
    function inputY(n) {
        return topHeight + gap + Math.floor(n / inputColumns) * (inputCellHeight + gap)
    }

    function peakOf(inputId) {
        return mixer.peakOf(inputId)
    }

    color: "black"

    MultiviewTile {
        id: previewTile
        x: root.grid ? root.gridX(0) : 0
        y: root.grid ? root.gridY(0) : 0
        width: root.grid ? root.gridCell : root.topWidth
        height: root.grid ? root.gridCell / root.aspectRatio : root.topHeight
        tally: "preview"
        label: root.switcher.previewInputName.length > 0
               ? qsTr("PREVIEW — %1").arg(root.switcher.previewInputName) : qsTr("PREVIEW")
        hasSource: root.switcher.previewInputId.length > 0
        placement: root.picture.placement
        statusText: qsTr("No source")
        Component.onCompleted: root.switcher.addPreviewSink(videoSink)
        Component.onDestruction: root.switcher.removePreviewSink(videoSink)
    }

    MultiviewTile {
        id: programTile
        x: root.grid ? root.gridX(1) : root.topWidth + root.gap
        y: root.grid ? root.gridY(1) : 0
        width: previewTile.width
        height: previewTile.height
        tally: "program"
        label: root.switcher.programInputName.length > 0
               ? qsTr("PROGRAM — %1").arg(root.switcher.programInputName) : qsTr("PROGRAM")
        hasSource: root.switcher.outputStatus === "running"
        statusText: root.switcher.outputStatus === "error" ? root.switcher.outputMessage
                                                          : qsTr("Output stopped")
        statusIsError: root.switcher.outputStatus === "error"
        peakDb: Math.max(root.mixer.masterPeakLeft, root.mixer.masterPeakRight)
        Component.onCompleted: root.switcher.addProgramSink(videoSink)
        Component.onDestruction: root.switcher.removeProgramSink(videoSink)
    }

    Repeater {
        model: root.inputs

        delegate: MultiviewTile {
            id: tile

            required property int index
            required property string inputId
            required property string name
            required property string status
            required property string statusMessage
            required property bool isPreview
            required property bool isProgram
            required property bool hasVideo
            required property bool hasAudio

            x: root.grid ? root.gridX(index + 2) : root.inputX(index)
            y: root.grid ? root.gridY(index + 2) : root.inputY(index)
            width: root.inputCellWidth
            height: root.inputCellHeight
            tally: isProgram ? "program" : (isPreview ? "preview" : "")
            label: name
            hasSource: status === "running" && hasVideo
            statusIsError: status === "error"
            statusText: {
                switch (status) {
                case "running": return qsTr("Audio only")
                case "disabled": return qsTr("Disabled")
                case "starting": return qsTr("Starting…")
                case "disconnected": return qsTr("Disconnected")
                case "error": return statusMessage.split("\n")[0]
                default: return statusMessage.length > 0 ? statusMessage : qsTr("Stopped")
                }
            }
            peakDb: hasAudio ? root.peakOf(inputId) : NaN

            Connections {
                target: root.mixer
                enabled: tile.hasAudio
                function onChannelLevelsChanged() { tile.peakDb = root.peakOf(tile.inputId) }
            }

            Component.onCompleted: root.inputs.attachSink(inputId, videoSink)
            Component.onDestruction: root.inputs.detachSink(inputId, videoSink)
        }
    }
}
