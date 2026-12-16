import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Window
import QtMultimedia

// Edits a text input beside its live picture. Changes apply as they are made; while the
// text is on Program they wait for Apply (unless live editing is switched on), so viewers
// do not see half-typed words.
Window {
    id: root

    required property InputListModel inputModel
    property string inputId
    property var values: ({})
    property bool pending: false
    property string errorText
    readonly property string kind: values.kind ?? "plain"
    readonly property bool ticker: kind === "ticker"
    readonly property bool timed: kind === "timer" || kind === "countdown"
    readonly property bool twoLines: kind === "highlight" || kind === "lower_third"
    readonly property bool manual: values.position === "custom"
    readonly property bool credits: kind === "credits"
    // Guards the fields while they are filled from the model.
    property bool loading: false

    title: qsTr("Text Editor")
    width: 980
    height: 680
    minimumWidth: 760
    minimumHeight: 480
    color: Theme.background
    visible: false

    function edit(id) {
        if (visible) {
            if (pending)
                apply()
            hide()
        }
        loading = true
        inputId = id
        values = inputModel.textSettings(id)
        textArea.text = values.text ?? ""
        subtitleArea.text = values.subtitle ?? ""
        endField.text = values.end_text ?? ""
        separatorField.text = values.separator ?? ""
        targetField.text = values.target_time ?? ""
        if (credits)
            creditsArea.load(values.credits ?? [])
        pending = false
        discard = false
        errorText = ""
        liveCheck.checked = !inputModel.isOnAir(id)
        loading = false
        show()
        raise()
        requestActivate()
        inputModel.attachSink(id, picture.videoSink)
        inputModel.attachSink(id, positionOverlay.copySink)
        if (credits)
            creditsArea.focusText()
        else
            textArea.focusText()
    }
    function set(key, value) {
        if (loading || values[key] === value)
            return
        change({ [key]: value })
        if (liveCheck.checked)
            applyTimer.restart()
    }
    // While something is dragged: the picture follows instead of waiting for the end.
    function setMoving(changes) {
        change(changes)
        if (liveCheck.checked && !followTimer.running)
            followTimer.start()
    }
    function change(changes) {
        values = Object.assign({}, values, changes)
        pending = true
        discard = false
    }
    function apply() {
        applyTimer.stop()
        followTimer.stop()
        pending = false
        errorText = ""
        if (inputId.length > 0 && !inputModel.saveText(inputId, values)) {
            errorText = inputModel.lastError
            inputModel.clearError()
        }
    }

    // Changes that wait for Apply are not lost without a word.
    property bool discard: false
    onClosing: close => {
        if (pending && !liveCheck.checked && !discard && inputModel.hasInput(inputId)) {
            close.accepted = false
            discard = true
            errorText = qsTr("Some changes are not applied. Choose Apply, or Close again to drop them.")
        }
    }

    onVisibleChanged: {
        if (!visible && inputId.length > 0) {
            if (applyTimer.running || followTimer.running)
                apply()
            inputModel.detachSink(inputId, picture.videoSink)
            inputModel.detachSink(inputId, positionOverlay.copySink)
            inputId = ""
        }
    }

    Timer { id: applyTimer; interval: 150; onTriggered: root.apply() }
    Timer { id: followTimer; interval: 40; onTriggered: root.apply() }
    Connections {
        target: root.inputModel
        function onCountChanged() {
            if (root.visible && !root.inputModel.hasInput(root.inputId)) {
                applyTimer.stop()
                followTimer.stop()
                root.close()
            }
        }
    }

    component FieldLabel: Text {
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSmall
        Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
    }
    component Choice: FlatCombo {
        property string key
        Layout.fillWidth: true
        textRole: "text"
        valueRole: "value"
        function bound() { return Qt.binding(() => model.findIndex(m => m.value === root.values[key])) }
        Component.onCompleted: currentIndex = bound()
        // Choosing an entry replaces the binding: put it back, or the next text edited in
        // this window would show this one's value (also in the fields below).
        onActivated: {
            root.set(key, currentValue)
            currentIndex = bound()
        }
    }
    component Check: SmallCheck {
        property string key
        checked: root.values[key] ?? false
        onToggled: {
            root.set(key, checked)
            checked = Qt.binding(() => root.values[key] ?? false)
        }
    }
    component Number: Stepper {
        property string key
        Layout.preferredWidth: 130
        implicitHeight: 26
        value: root.values[key] ?? 0
        onEdited: v => root.set(key, v)
    }
    // Position in hundredths of a percent, shown in percent.
    component Place: Number {
        from: 0
        to: 10000
        stepSize: 50
        textFromValue: v => (v / 100).toFixed(1) + " %"
        valueFromText: t => parseFloat(t.replace(",", ".")) * 100
    }
    component ColorField: RowLayout {
        id: colorField
        property string key
        spacing: 4
        Rectangle {
            implicitWidth: 26
            implicitHeight: 26
            radius: Theme.radius
            color: root.values[colorField.key] ?? "black"
            border.color: Theme.border
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    colorDialog.key = colorField.key
                    colorDialog.selectedColor = root.values[colorField.key]
                    colorDialog.open()
                }
            }
        }
        FlatTextField {
            Layout.preferredWidth: 90
            font.pixelSize: Theme.fontSmall
            text: root.values[colorField.key] ?? ""
            validator: RegularExpressionValidator { regularExpression: /#[0-9a-fA-F]{6}/ }
            onEditingFinished: {
                root.set(colorField.key, text)
                text = Qt.binding(() => root.values[colorField.key] ?? "")
            }
        }
    }
    component Lines: ScrollView {
        id: lines
        property alias text: area.text
        property string key
        function focusText() { area.forceActiveFocus() }
        Layout.fillWidth: true
        Layout.preferredHeight: 76
        background: Rectangle {
            radius: Theme.radius
            color: Theme.surface
            border.color: area.activeFocus ? Theme.accent : Theme.border
        }
        TextArea {
            id: area
            color: Theme.textPrimary
            font.pixelSize: Theme.fontNormal
            wrapMode: TextArea.Wrap
            background: null
            onTextChanged: root.set(lines.key, text)
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 12

        ScrollView {
            id: formScroll
            Layout.preferredWidth: root.credits ? 500 : 400
            Layout.fillHeight: true
            contentWidth: availableWidth

            GridLayout {
                width: formScroll.availableWidth - 8
                columns: 2
                columnSpacing: 10
                rowSpacing: 7

                // Credits: the lines, as they will look.
                CreditsArea {
                    id: creditsArea
                    visible: root.credits
                    Layout.columnSpan: 2
                    Layout.fillWidth: true
                    Layout.preferredHeight: 320
                    onEdited: blocks => root.set("credits", blocks)
                }

                FieldLabel {
                    text: root.ticker ? qsTr("Items") : root.kind === "highlight" ? qsTr("Title")
                        : root.kind === "lower_third" ? qsTr("Name") : root.timed ? qsTr("Caption") : qsTr("Text")
                    visible: root.kind !== "clock" && !root.credits
                }
                Lines { id: textArea; key: "text"; visible: root.kind !== "clock" && !root.credits }
                Item { visible: root.ticker; implicitWidth: 1; implicitHeight: 1 }
                Text {
                    visible: root.ticker
                    text: qsTr("One item per line.")
                    color: Theme.textDisabled
                    font.pixelSize: Theme.fontSmall
                }
                FieldLabel { text: root.kind === "highlight" ? qsTr("Content") : qsTr("Second line"); visible: root.twoLines }
                Lines { id: subtitleArea; key: "subtitle"; visible: root.twoLines }

                // Ticker
                FieldLabel { text: qsTr("Between items"); visible: root.ticker }
                FlatTextField {
                    id: separatorField
                    visible: root.ticker
                    Layout.preferredWidth: 130
                    font.pixelSize: Theme.fontSmall
                    onTextEdited: root.set("separator", text)
                }
                FieldLabel { text: qsTr("Speed"); visible: root.ticker || root.credits }
                Number { key: "speed"; visible: root.ticker || root.credits; from: 20; to: 1500; stepSize: root.credits ? 10 : 20 }
                FieldLabel { text: qsTr("Column width"); visible: root.credits }
                Number { key: "width"; visible: root.credits; from: 20; to: 100; stepSize: 5; suffix: " %" }
                FieldLabel { text: qsTr("Column position"); visible: root.credits }
                Choice {
                    key: "column"
                    visible: root.credits
                    model: [{ value: "left", text: qsTr("Left") }, { value: "center", text: qsTr("Center") },
                            { value: "right", text: qsTr("Right") }]
                }
                FieldLabel { text: qsTr("Margin"); visible: root.credits && root.values.column !== "center" }
                Number {
                    key: "margin"
                    visible: root.credits && root.values.column !== "center"
                    from: 0; to: 500; stepSize: 10; suffix: " px"
                }
                FieldLabel { text: qsTr("Direction"); visible: root.ticker }
                Choice {
                    key: "direction"
                    visible: root.ticker
                    model: [{ value: "left", text: qsTr("To the left") }, { value: "right", text: qsTr("To the right") }]
                }

                // Countdown
                FieldLabel { text: qsTr("Count down"); visible: root.kind === "countdown" }
                Choice {
                    key: "count_to"
                    visible: root.kind === "countdown"
                    model: [{ value: "duration", text: qsTr("A duration") }, { value: "clock", text: qsTr("To a time of day") }]
                }
                FieldLabel { text: qsTr("Duration"); visible: root.kind === "countdown" && root.values.count_to === "duration" }
                Number {
                    key: "duration_s"
                    visible: root.kind === "countdown" && root.values.count_to === "duration"
                    from: 1
                    to: 359999
                    stepSize: 30
                    // h:mm:ss, mm:ss, or minutes
                    textFromValue: v => (v >= 3600 ? Math.floor(v / 3600) + ":" : "")
                        + String(Math.floor(v / 60) % 60).padStart(2, "0") + ":" + String(v % 60).padStart(2, "0")
                    valueFromText: t => {
                        const parts = t.split(":").map(p => parseInt(p))
                        if (parts.some(isNaN))
                            return value
                        return parts.length === 1 ? parts[0] * 60 : parts.reduce((sum, p) => sum * 60 + p, 0)
                    }
                }
                FieldLabel { text: qsTr("Time (24 h)"); visible: root.kind === "countdown" && root.values.count_to === "clock" }
                FlatTextField {
                    id: targetField
                    visible: root.kind === "countdown" && root.values.count_to === "clock"
                    Layout.preferredWidth: 130
                    font.pixelSize: Theme.fontSmall
                    placeholderText: "19:30"
                    validator: RegularExpressionValidator { regularExpression: /([01][0-9]|2[0-3]):[0-5][0-9]/ }
                    onEditingFinished: root.set("target_time", text)
                }
                FieldLabel { text: qsTr("Text at the end"); visible: root.kind === "countdown" }
                FlatTextField {
                    id: endField
                    visible: root.kind === "countdown"
                    Layout.fillWidth: true
                    font.pixelSize: Theme.fontSmall
                    placeholderText: "00:00"
                    onTextEdited: root.set("end_text", text)
                }

                // Clock
                FieldLabel { text: qsTr("Show"); visible: root.kind === "clock" }
                RowLayout {
                    visible: root.kind === "clock"
                    spacing: 12
                    Check { key: "show_seconds"; text: qsTr("Seconds") }
                    Check { key: "show_date"; text: qsTr("Date") }
                }

                FieldLabel { text: qsTr("Date language"); visible: root.kind === "clock" && (root.values.show_date ?? false) }
                Choice {
                    key: "date_language"
                    visible: root.kind === "clock" && (root.values.show_date ?? false)
                    model: [{ value: "system", text: qsTr("System") }, { value: "id", text: "Bahasa Indonesia" }, { value: "en", text: "English" }]
                }

                // Look
                FieldLabel { text: qsTr("Font") }
                FlatCombo {
                    id: fontCombo
                    Layout.fillWidth: true
                    model: [qsTr("System font")].concat(Qt.fontFamilies().filter(f => !f.startsWith(".")))
                    currentIndex: Math.max(0, model.indexOf(root.values.font ?? ""))
                    onActivated: {
                        root.set("font", currentIndex === 0 ? "" : currentText)
                        currentIndex = Qt.binding(() => Math.max(0, model.indexOf(root.values.font ?? "")))
                    }
                }
                FieldLabel { text: qsTr("Size") }
                Number { key: "size"; from: 12; to: 600; stepSize: 4; suffix: " px" }
                FieldLabel { text: qsTr("Style") }
                RowLayout {
                    spacing: 12
                    Check { key: "bold"; text: qsTr("Bold") }
                    Check { key: "shadow"; text: qsTr("Shadow") }
                }
                FieldLabel { text: qsTr("Text color") }
                ColorField { key: "color" }
                FieldLabel { text: root.kind === "highlight" ? qsTr("Title color") : qsTr("Stripe color"); visible: root.twoLines }
                ColorField { key: "accent"; visible: root.twoLines }
                FieldLabel { text: qsTr("Align"); visible: !root.ticker && !root.credits }
                Choice {
                    key: "align"
                    visible: !root.ticker && !root.credits
                    model: [{ value: "left", text: qsTr("Left") }, { value: "center", text: qsTr("Center") }, { value: "right", text: qsTr("Right") }]
                }

                FieldLabel { text: qsTr("Background") }
                Choice {
                    key: "background"
                    // Credits: a colour behind the column, as high as the picture.
                    model: root.credits
                        ? [{ value: "none", text: qsTr("None") }, { value: "color", text: qsTr("Color behind the column") }]
                        : [{ value: "none", text: qsTr("None") }, { value: "color", text: qsTr("Color") },
                           { value: "image", text: qsTr("Picture") }, { value: "video", text: qsTr("Video (no sound)") }]
                }
                FieldLabel { text: qsTr("File"); visible: (root.values.background === "image" || root.values.background === "video") && !root.credits }
                RowLayout {
                    visible: (root.values.background === "image" || root.values.background === "video") && !root.credits
                    Layout.fillWidth: true
                    spacing: 4
                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideMiddle
                        text: (root.values.back_file ?? "").length > 0 ? root.values.back_file.split("/").pop() : qsTr("No file chosen")
                        color: Theme.textPrimary
                        font.pixelSize: Theme.fontSmall
                    }
                    FlatButton { text: qsTr("Choose…"); implicitHeight: 26; onClicked: fileDialog.open() }
                }
                FieldLabel { text: qsTr("Back color"); visible: root.values.background !== "none" }
                RowLayout {
                    visible: root.values.background !== "none"
                    ColorField { key: "back_color" }
                }
                FieldLabel { text: qsTr("Opacity"); visible: root.values.background !== "none" }
                RowLayout {
                    visible: root.values.background !== "none"
                    Layout.fillWidth: true
                    spacing: 8
                    MiniSlider {
                        trackColor: Theme.border
                        Layout.fillWidth: true
                        from: 0
                        to: 100
                        stepSize: 1
                        value: root.values.back_opacity ?? 100
                        onMoved: {
                            root.setMoving({ back_opacity: Math.round(value) })
                            value = Qt.binding(() => root.values.back_opacity ?? 100)
                        }
                        onResetRequested: root.set("back_opacity", 100)
                        HoverHandler { id: opacityHover }
                        ToolTip.visible: opacityHover.hovered && !pressed
                        ToolTip.delay: 600
                        ToolTip.text: qsTr("0 % is transparent, 100 % hides what is behind. Double-click: 100 %")
                    }
                    Number { key: "back_opacity"; from: 0; to: 100; stepSize: 5; suffix: " %"; Layout.preferredWidth: 100 }
                }

                FieldLabel { text: qsTr("Position"); visible: !root.credits }
                RowLayout {
                    visible: !root.credits
                    Layout.fillWidth: true
                    spacing: 10
                    Grid {
                        columns: 3
                        spacing: 2
                        Repeater {
                            model: ["top-left", "top-center", "top-right", "middle-left", "middle-center", "middle-right",
                                    "bottom-left", "bottom-center", "bottom-right"]
                            delegate: Rectangle {
                                required property string modelData
                                readonly property bool usable: !root.ticker || modelData.endsWith("center")
                                width: 30
                                height: 18
                                radius: 2
                                opacity: usable ? 1 : 0.3
                                color: root.values.position === modelData ? Theme.accent : Theme.surface
                                border.color: Theme.border
                                MouseArea {
                                    anchors.fill: parent
                                    enabled: parent.usable
                                    onClicked: root.set("position", parent.modelData)
                                }
                            }
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        text: root.manual ? qsTr("Own position. Arrow keys move it, with Shift faster. Choose a cell to go back.")
                                          : qsTr("Or drag the text in the picture; after a click the arrow keys move it.")
                        wrapMode: Text.WordWrap
                        color: Theme.textDisabled
                        font.pixelSize: Theme.fontSmall
                    }
                }
                FieldLabel { text: qsTr("From the left"); visible: root.manual && !root.ticker && !root.credits }
                Place { key: "pos_x"; visible: root.manual && !root.ticker && !root.credits }
                FieldLabel { text: qsTr("From the top"); visible: root.manual && !root.credits }
                Place { key: "pos_y"; visible: root.manual && !root.credits }
                FieldLabel { text: qsTr("Margin"); visible: !root.manual && !root.credits }
                Number { key: "margin"; visible: !root.manual && !root.credits; from: 0; to: 500; stepSize: 10; suffix: " px" }
                FieldLabel { text: qsTr("Show / hide") }
                Choice {
                    key: "animation"
                    model: [{ value: "none", text: qsTr("At once") }, { value: "fade", text: qsTr("Fade") }, { value: "slide", text: qsTr("Slide") }]
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: "#3a3f47" // neutral grey: shows what is transparent
                border.color: Theme.border
                VideoOutput {
                    id: picture
                    anchors.fill: parent
                    anchors.margins: 1
                    fillMode: VideoOutput.PreserveAspectFit
                }
                TextPositionOverlay {
                    id: positionOverlay
                    visible: !root.credits
                    waiting: !liveCheck.checked
                    x: picture.x + picture.contentRect.x
                    y: picture.y + picture.contentRect.y
                    width: picture.contentRect.width
                    height: picture.contentRect.height
                    values: root.values
                    ticker: root.ticker
                    running: root.visible
                    readBox: () => root.inputModel.textBox(root.inputId)
                    onMoved: (x, y) => root.setMoving({ position: "custom", pos_x: x, pos_y: y })
                }
            }
            RowLayout {
                spacing: 4
                FlatButton { text: qsTr("Show"); implicitHeight: 28; onClicked: root.inputModel.textCommand(root.inputId, "show") }
                FlatButton { text: qsTr("Hide"); implicitHeight: 28; onClicked: root.inputModel.textCommand(root.inputId, "hide") }
                Item { implicitWidth: 12; visible: root.timed || root.credits }
                // Credits: try the roll here (it waits below the picture until played).
                FlatButton {
                    visible: root.credits
                    text: qsTr("Play / Pause")
                    implicitHeight: 28
                    accent: true
                    onClicked: root.inputModel.togglePlay(root.inputId)
                }
                FlatButton {
                    visible: root.credits
                    text: qsTr("To the start")
                    implicitHeight: 28
                    onClicked: root.inputModel.seek(root.inputId, 0)
                }
                FlatButton {
                    text: qsTr("Start")
                    visible: root.timed && !(root.kind === "countdown" && root.values.count_to === "clock")
                    implicitHeight: 28
                    accent: true
                    onClicked: root.inputModel.textCommand(root.inputId, "start")
                }
                FlatButton {
                    text: qsTr("Pause")
                    visible: root.timed && !(root.kind === "countdown" && root.values.count_to === "clock")
                    implicitHeight: 28
                    onClicked: root.inputModel.textCommand(root.inputId, "pause")
                }
                FlatButton {
                    text: qsTr("Reset")
                    visible: root.timed && !(root.kind === "countdown" && root.values.count_to === "clock")
                    implicitHeight: 28
                    onClicked: root.inputModel.textCommand(root.inputId, "reset")
                }
                Item { Layout.fillWidth: true }
            }
            Text {
                Layout.fillWidth: true
                visible: root.pending && !liveCheck.checked && root.errorText.length === 0
                text: qsTr("Viewers do not see these changes yet: choose Apply.")
                color: Theme.warning
                wrapMode: Text.WordWrap
                font.pixelSize: Theme.fontSmall
            }
            Text {
                Layout.fillWidth: true
                visible: root.errorText.length > 0
                text: root.errorText
                color: Theme.warning
                wrapMode: Text.WordWrap
                font.pixelSize: Theme.fontSmall
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                SmallCheck {
                    id: liveCheck
                    text: qsTr("Apply changes at once")
                    onCheckedChanged: if (checked && root.pending) root.apply()
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Off while the text is on Program, so viewers do not see you type")
                }
                Item { Layout.fillWidth: true }
                FlatButton {
                    text: qsTr("Apply")
                    implicitHeight: 28
                    accent: root.pending
                    enabled: root.pending
                    onClicked: root.apply()
                }
                FlatButton { text: qsTr("Close"); implicitHeight: 28; onClicked: root.close() }
            }
        }
    }

    ColorDialog {
        id: colorDialog
        property string key
        onAccepted: root.set(key, "#" + [selectedColor.r, selectedColor.g, selectedColor.b]
                                  .map(c => Math.round(c * 255).toString(16).padStart(2, "0")).join(""))
    }
    FileDialog {
        id: fileDialog
        title: root.values.background === "video" ? qsTr("Choose Background Video") : qsTr("Choose Background Picture")
        nameFilters: root.values.background === "video" ? [qsTr("Videos (*.mp4 *.m4v *.webm)"), qsTr("All files (*)")]
                                                        : [qsTr("Pictures (*.png *.jpg *.jpeg *.webp *.gif *.svg)"), qsTr("All files (*)")]
        onAccepted: root.set("back_file", root.inputModel.fileFromUrl(selectedFile))
    }
}
