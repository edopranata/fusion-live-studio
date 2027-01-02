import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// Adds or changes an image slideshow: its pictures in order (added as files or a whole
// folder, moved up and down), the chosen one shown as it goes on air, each with the default
// time or its own and the default place in the frame or its own (fit, fill, stretch, box and
// crop, as on the Picture panel); the time a picture is shown, the transition from one
// picture to the next and its time, loop and shuffle. A running slideshow changes without
// starting again.
FlatDialog {
    id: root

    required property InputListModel inputModel
    property url defaultFolder

    property string editId // empty: adding
    readonly property bool editing: editId.length > 0
    property int selected: -1
    // The chosen picture's own time (0: the default) and the length of the whole slideshow,
    // kept up to date by refresh(): bindings do not see changes inside the list.
    property int selectedOwnMs: 0
    property real totalMs: 0
    // The chosen picture: its file and own placement (JSON text, empty: the default).
    property string selectedFile
    property string selectedPicture
    property int page: 0 // 0: this picture, 1: the slideshow
    readonly property string defaultFit: ["fit", "fill", "custom"][fitCombo.currentIndex] || "fit"
    readonly property var placement: selectedFile.length > 0
        ? inputModel.slidePlacement(selectedFile, selectedPicture, defaultFit)
        : ({ own: false, fit: "fit", x: 0, y: 0, width: 1, height: 1,
             cropLeft: 0, cropRight: 0, cropTop: 0, cropBottom: 0 })

    // Seconds, in tenths, for the steppers.
    readonly property var secondsText: v => (v / 10).toFixed(1) + " s"
    readonly property var secondsValue: t => Math.round(parseFloat(t.replace(",", ".")) * 10)

    title: editing ? qsTr("Slideshow Settings") : qsTr("Add Slideshow")
    modal: true
    width: Math.min(1080, parent ? parent.width - 48 : 1080)
    height: Math.min(720, parent ? parent.height - 48 : 720)
    standardButtons: Dialog.Ok | Dialog.Cancel

    Component.onCompleted: {
        const ok = standardButton(Dialog.Ok)
        ok.text = Qt.binding(() => root.editing ? qsTr("Save") : qsTr("Add"))
        ok.enabled = Qt.binding(() => slides.count > 0)
    }

    function load(inputId) {
        editId = inputId
        const s = inputModel.slideshowSettings(inputId)
        nameField.text = s.name
        slides.clear()
        for (const slide of s.slides)
            slides.append(slide)
        selected = -1 // refresh() on the next line's change, also when it was 0 before
        selected = slides.count > 0 ? 0 : -1
        defaultTime.value = Math.round(s.defaultMs / 100)
        transitionCombo.currentIndex = Math.max(0, transitionCombo.indexOfValue(s.transition))
        transitionTime.value = Math.round(s.transitionMs / 100)
        fitCombo.currentIndex = s.fit === "fill" ? 1 : s.fit === "custom" ? 2 : 0
        page = 0
        loopCheck.checked = s.loop
        shuffleCheck.checked = s.shuffle
        errorText.text = ""
        refresh()
    }
    function openAdd() {
        load("")
        open()
    }
    function openEdit(inputId) {
        load(inputId)
        open()
    }
    function addEntries(entries) {
        for (const entry of entries)
            slides.append(entry)
        if (entries.length > 0)
            selected = slides.count - entries.length
        else
            errorText.text = qsTr("No pictures found there (PNG, JPEG, GIF, BMP, TIFF or WebP).")
    }
    function move(from, to) {
        if (from < 0 || to < 0 || from >= slides.count || to >= slides.count)
            return
        slides.move(from, to, 1)
        selected = to
        list.positionViewAtIndex(to, ListView.Contain)
    }
    function refresh() {
        let total = 0
        for (let i = 0; i < slides.count; ++i) {
            const own = slides.get(i).durationMs
            total += own > 0 ? own : defaultTime.value * 100
        }
        totalMs = total
        const chosen = selected >= 0 && selected < slides.count ? slides.get(selected) : null
        selectedOwnMs = chosen ? chosen.durationMs : 0
        selectedFile = chosen ? chosen.file : ""
        selectedPicture = chosen ? chosen.picture : ""
    }
    // An edit of the chosen picture's place, see InputListModel::editSlidePlacement.
    function editPicture(edit, a, b, c, d) {
        if (selected < 0 || selected >= slides.count)
            return
        slides.setProperty(selected, "picture",
                           inputModel.editSlidePlacement(selectedFile, selectedPicture, defaultFit, edit,
                                                         a || 0, b || 0, c || 0, d || 0))
        refresh()
    }
    function placeForAll() {
        for (let i = 0; i < slides.count; ++i)
            slides.setProperty(i, "picture", selectedPicture)
        refresh()
    }
    function setOwnTime(ms) {
        if (selected >= 0 && selected < slides.count)
            slides.setProperty(selected, "durationMs", ms)
        refresh()
    }
    onSelectedChanged: refresh()
    function timeText(ms) {
        const seconds = Math.round(ms / 1000)
        return Math.floor(seconds / 60) + ":" + String(seconds % 60).padStart(2, "0")
    }

    onAccepted: {
        const entries = []
        for (let i = 0; i < slides.count; ++i)
            entries.push({ file: slides.get(i).file, durationMs: slides.get(i).durationMs,
                           picture: slides.get(i).picture })
        const ok = inputModel.saveSlideshow(editId, {
            name: nameField.text,
            slides: entries,
            defaultMs: defaultTime.value * 100,
            transition: transitionCombo.currentValue,
            transitionMs: transitionTime.value * 100,
            fit: root.defaultFit,
            loop: loopCheck.checked,
            shuffle: shuffleCheck.checked
        })
        if (!ok) {
            errorText.text = inputModel.lastError
            Qt.callLater(root.open)
        }
    }

    ListModel { id: slides }
    Connections {
        target: slides
        function onCountChanged() { root.refresh() }
        function onDataChanged() { root.refresh() }
    }

    component FieldLabel: Text {
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSmall
        Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
    }
    component PageTab: Item {
        id: pageTab
        required property int index
        required property string title
        readonly property bool current: root.page === index
        implicitWidth: tabLabel.implicitWidth + 2 * Theme.spacing
        implicitHeight: 28
        Text {
            id: tabLabel
            anchors.centerIn: parent
            text: pageTab.title.toUpperCase()
            color: pageTab.current ? Theme.textPrimary : (tabHover.hovered ? Theme.textSecondary : Theme.textDisabled)
            font.pixelSize: Theme.fontSmall
            font.bold: true
            font.letterSpacing: 1
        }
        Rectangle {
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: 2
            visible: pageTab.current
            color: Theme.accent
        }
        HoverHandler { id: tabHover }
        TapHandler { onTapped: root.page = pageTab.index }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 16

        // Pictures, in the order they are shown.
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: 1 // takes what the options leave
            spacing: 8

            RowLayout {
                spacing: 6
                FieldLabel { text: qsTr("Name") }
                FlatTextField {
                    id: nameField
                    Layout.fillWidth: true
                    maximumLength: 100
                }
            }
            RowLayout {
                spacing: 6
                FlatButton {
                    text: qsTr("Add Pictures…")
                    iconName: "image-plus"
                    onClicked: {
                        errorText.text = ""
                        pictureDialog.currentFolder = root.defaultFolder
                        pictureDialog.open()
                    }
                }
                FlatButton {
                    text: qsTr("Add Folder…")
                    iconName: "folder-open"
                    onClicked: {
                        errorText.text = ""
                        folderDialog.currentFolder = root.defaultFolder
                        folderDialog.open()
                    }
                }
                Item { Layout.fillWidth: true }
                FlatButton {
                    iconName: "arrow-up"
                    enabled: root.selected > 0
                    onClicked: root.move(root.selected, root.selected - 1)
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Show earlier")
                }
                FlatButton {
                    iconName: "arrow-down"
                    enabled: root.selected >= 0 && root.selected < slides.count - 1
                    onClicked: root.move(root.selected, root.selected + 1)
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Show later")
                }
                FlatButton {
                    iconName: "trash-2"
                    enabled: root.selected >= 0
                    onClicked: {
                        slides.remove(root.selected, 1)
                        root.selected = Math.min(root.selected, slides.count - 1)
                        root.refresh()
                    }
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Remove from the slideshow")
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: Theme.radius
                color: Theme.background
                border.color: Theme.border

                ListView {
                    id: list
                    anchors.fill: parent
                    anchors.margins: 1
                    clip: true
                    model: slides
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}

                    delegate: Rectangle {
                        id: row
                        required property int index
                        required property string name
                        required property string file
                        required property string picture
                        required property int durationMs
                        readonly property bool chosen: index === root.selected
                        width: list.width
                        height: 48
                        color: chosen ? Theme.tint(Theme.accent, 0.18) : rowMouse.containsMouse ? Theme.surfaceHover : "transparent"

                        // Chosen: a blue tint and a bar at the left, as in Add Input and the settings' page list.
                        Rectangle {
                            visible: row.chosen
                            width: 3
                            height: parent.height - 10
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            radius: 1.5
                            color: Theme.accent
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 10
                            spacing: 10
                            Text {
                                text: row.index + 1
                                color: Theme.textSecondary
                                font.pixelSize: Theme.fontSmall
                                font.family: Theme.monoFont
                                Layout.preferredWidth: 24
                                horizontalAlignment: Text.AlignRight
                            }
                            Rectangle {
                                Layout.preferredWidth: 64
                                Layout.preferredHeight: 36
                                color: "black"
                                Image {
                                    anchors.fill: parent
                                    source: root.inputModel.slidePreview(row.file, row.picture, root.defaultFit)
                                    sourceSize: Qt.size(128, 72)
                                    fillMode: Image.PreserveAspectFit
                                    asynchronous: true
                                    retainWhileLoading: true
                                }
                            }
                            Text {
                                Layout.fillWidth: true
                                text: row.name
                                textFormat: Text.PlainText
                                elide: Text.ElideMiddle
                                color: Theme.textPrimary
                                font.pixelSize: Theme.fontNormal
                                font.bold: row.chosen
                            }
                            Icon {
                                visible: row.picture.length > 0
                                name: "sliders-horizontal"
                                size: 12
                                color: Theme.textSecondary
                                HoverHandler { id: placedHover }
                                ToolTip.visible: placedHover.hovered
                                ToolTip.delay: 400
                                ToolTip.text: qsTr("Own place in the frame")
                            }
                            Text {
                                text: row.durationMs > 0 ? root.secondsText(Math.round(row.durationMs / 100))
                                                         : qsTr("default")
                                color: row.durationMs > 0 ? Theme.textPrimary : Theme.textSecondary
                                font.pixelSize: Theme.fontSmall
                            }
                        }
                        MouseArea {
                            id: rowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: root.selected = row.index
                        }
                    }

                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 40
                        visible: slides.count === 0
                        text: qsTr("No pictures yet. Add pictures or a whole folder; they are shown in this order.")
                        wrapMode: Text.WordWrap
                        horizontalAlignment: Text.AlignHCenter
                        color: Theme.textSecondary
                        font.pixelSize: Theme.fontSmall
                    }
                }
            }
            Text {
                Layout.alignment: Qt.AlignRight
                text: qsTr("%n picture(s)", "", slides.count) + " · " + root.timeText(root.totalMs)
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
            }
        }

        // The chosen picture as it goes on air, its own settings and the slideshow's.
        ColumnLayout {
            Layout.fillHeight: true
            Layout.minimumWidth: 440
            Layout.preferredWidth: 440
            Layout.maximumWidth: 440
            spacing: 8

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.round(width * 9 / 16)
                color: "black"
                border.color: Theme.border

                Image {
                    anchors.fill: parent
                    anchors.margins: 1
                    visible: root.selectedFile.length > 0
                    source: visible ? root.inputModel.slidePreview(root.selectedFile, root.selectedPicture, root.defaultFit) : ""
                    sourceSize: Qt.size(Math.round(width * 2), Math.round(height * 2))
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    retainWhileLoading: true
                    cache: false
                }
                Text {
                    anchors.centerIn: parent
                    visible: root.selectedFile.length === 0
                    text: qsTr("Choose a picture to see it as it is shown")
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                }
            }

            RowLayout {
                spacing: 0
                PageTab { index: 0; title: qsTr("This Picture") }
                PageTab { index: 1; title: qsTr("Slideshow") }
                Item { Layout.fillWidth: true }
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: root.page

                // The chosen picture's own time and place in the frame.
                ColumnLayout {
                    enabled: root.selected >= 0
                    spacing: 8

                    RowLayout {
                        spacing: 8
                        SmallCheck {
                            id: ownTime
                            text: qsTr("Own time")
                            checked: root.selectedOwnMs > 0
                            onToggled: root.setOwnTime(checked ? defaultTime.value * 100 : 0)
                        }
                        Stepper {
                            enabled: ownTime.checked
                            from: 10
                            to: 36000
                            stepSize: 5
                            value: root.selectedOwnMs > 0 ? Math.round(root.selectedOwnMs / 100) : defaultTime.value
                            textFromValue: root.secondsText
                            valueFromText: root.secondsValue
                            onEdited: v => root.setOwnTime(v * 100)
                        }
                        Item { Layout.fillWidth: true }
                    }

                    SectionLabel { text: qsTr("PLACE IN THE FRAME") }
                    RowLayout {
                        spacing: 4
                        Repeater {
                            model: [
                                { edit: "default", label: qsTr("Default"), tip: qsTr("As set for the whole slideshow (Slideshow tab)") },
                                { edit: "fit", label: qsTr("Fit"), tip: qsTr("The whole picture, with black bars if its shape differs") },
                                { edit: "fill", label: qsTr("Fill"), tip: qsTr("No bars and no distortion: the overhanging edges are cut off") },
                                { edit: "stretch", label: qsTr("Stretch"), tip: qsTr("The whole picture pulled over the whole frame") }
                            ]
                            delegate: FlatButton {
                                required property var modelData
                                text: modelData.label
                                accent: modelData.edit === "default" ? !root.placement.own
                                        : root.placement.own && root.placement.fit === (modelData.edit === "stretch" ? "custom" : modelData.edit)
                                implicitWidth: 64
                                implicitHeight: 24
                                leftPadding: 4
                                rightPadding: 4
                                onClicked: root.editPicture(modelData.edit)
                                ToolTip.visible: hovered
                                ToolTip.delay: 600
                                ToolTip.text: modelData.tip
                            }
                        }
                        Item { Layout.fillWidth: true }
                        FlatButton {
                            text: qsTr("Use for All")
                            iconName: "copy"
                            implicitHeight: 24
                            enabled: slides.count > 1
                            onClicked: root.placeForAll()
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                            ToolTip.text: qsTr("Gives every picture of the slideshow this place in the frame")
                        }
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: Theme.spacing
                        rowSpacing: 4
                        PercentField { label: "X"; value: root.placement.x; from: -200; to: 300; onEdited: v => root.editPicture("box", v, root.placement.y, root.placement.width, root.placement.height) }
                        PercentField { label: "Y"; value: root.placement.y; from: -200; to: 300; onEdited: v => root.editPicture("box", root.placement.x, v, root.placement.width, root.placement.height) }
                        PercentField { label: qsTr("W"); value: root.placement.width; from: 1; to: 400; onEdited: v => root.editPicture("box", root.placement.x, root.placement.y, v, root.placement.height) }
                        PercentField { label: qsTr("H"); value: root.placement.height; from: 1; to: 400; onEdited: v => root.editPicture("box", root.placement.x, root.placement.y, root.placement.width, v) }
                    }

                    SectionLabel { text: qsTr("CROP") }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 16
                        rowSpacing: 4
                        PropertySlider { label: qsTr("Left"); to: 0.95; value: root.placement.cropLeft; onMoved: v => root.editPicture("crop_left", v) }
                        PropertySlider { label: qsTr("Right"); to: 0.95; value: root.placement.cropRight; onMoved: v => root.editPicture("crop_right", v) }
                        PropertySlider { label: qsTr("Top"); to: 0.95; value: root.placement.cropTop; onMoved: v => root.editPicture("crop_top", v) }
                        PropertySlider { label: qsTr("Bottom"); to: 0.95; value: root.placement.cropBottom; onMoved: v => root.editPicture("crop_bottom", v) }
                    }
                    Item { Layout.fillHeight: true }
                }

                // Options of the whole slideshow.
                GridLayout {
                    Layout.alignment: Qt.AlignTop
                    columns: 2
                    columnSpacing: 8
                    rowSpacing: 10

                    FieldLabel { text: qsTr("Each picture") }
                    Stepper {
                        id: defaultTime
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        from: 10
                        to: 36000
                        stepSize: 5
                        value: 50
                        textFromValue: root.secondsText
                        valueFromText: root.secondsValue
                        onEdited: v => value = v
                        onValueChanged: root.refresh()
                    }
                    FieldLabel { text: qsTr("Transition") }
                    FlatCombo {
                        id: transitionCombo
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        textRole: "text"
                        valueRole: "value"
                        model: [
                            { value: "cut", text: qsTr("Cut") },
                            { value: "fade", text: qsTr("Fade") },
                            { value: "fade_black", text: qsTr("Fade through black") },
                            { value: "push_left", text: qsTr("Push to the left") },
                            { value: "push_right", text: qsTr("Push to the right") },
                            { value: "push_up", text: qsTr("Push up") },
                            { value: "push_down", text: qsTr("Push down") },
                            { value: "wipe_left", text: qsTr("Wipe to the left") },
                            { value: "wipe_right", text: qsTr("Wipe to the right") },
                            { value: "zoom_in", text: qsTr("Zoom in") },
                            { value: "random", text: qsTr("Random") }
                        ]
                    }
                    FieldLabel { text: qsTr("Transition time") }
                    Stepper {
                        id: transitionTime
                        Layout.fillWidth: true
                        enabled: transitionCombo.currentValue !== "cut"
                        from: 1
                        to: 50
                        stepSize: 1
                        value: 8
                        textFromValue: root.secondsText
                        valueFromText: root.secondsValue
                        onEdited: v => value = v
                    }
                    FieldLabel { text: qsTr("Place") }
                    FlatCombo {
                        id: fitCombo
                        Layout.fillWidth: true
                        model: [qsTr("Whole picture (black bars)"), qsTr("Fill the frame (cropped)"), qsTr("Stretched over the frame")]
                    }
                    Item { implicitWidth: 1 }
                    SmallCheck {
                        id: loopCheck
                        text: qsTr("Loop: start again after the last picture")
                        checked: true
                    }
                    Item { implicitWidth: 1 }
                    SmallCheck {
                        id: shuffleCheck
                        text: qsTr("Shuffle: a new order every round")
                    }
                    Text {
                        Layout.columnSpan: 2
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1 // wraps at the column's width
                        Layout.topMargin: 6
                        text: qsTr("The slideshow plays when it goes on air and pauses when it leaves (AUTO under Preview and Program). A transition takes at most half a picture's time. Pictures with their own place (This Picture tab) keep it.")
                        wrapMode: Text.WordWrap
                        color: Theme.textSecondary
                        font.pixelSize: Theme.fontSmall
                    }
                    Item { Layout.columnSpan: 2; Layout.fillHeight: true }
                }
            }

            Text {
                id: errorText
                Layout.fillWidth: true
                Layout.preferredWidth: 1 // wraps at the column's width
                visible: text.length > 0
                wrapMode: Text.WordWrap
                color: Theme.warning
                font.pixelSize: Theme.fontSmall
            }
        }
    }

    FileDialog {
        id: pictureDialog
        title: qsTr("Add Pictures")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("Images") + " (" + root.inputModel.filePatterns("image") + ")", qsTr("All files (*)")]
        onAccepted: root.addEntries(root.inputModel.slidesFromFiles(selectedFiles))
    }
    FolderDialog {
        id: folderDialog
        title: qsTr("Add the Pictures of a Folder")
        onAccepted: root.addEntries(root.inputModel.slidesFromFolder(selectedFolder))
    }
}
