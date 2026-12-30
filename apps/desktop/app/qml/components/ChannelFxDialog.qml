import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Processing of one mixer channel: input channels (stereo, left or right only), noise gate,
// 3-band EQ, compressor and delay (lip-sync).
// Changes apply at once (like the faders); Close only closes the dialog.
FlatDialog {
    id: root

    required property AudioMixerModel mixer
    property string inputId
    property string channelName
    // Current settings, read when the dialog opens.
    property var filters: ({})

    title: qsTr("Audio FX — %1").arg(channelName)
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 460
    standardButtons: Dialog.Close

    function openFor(id, name) {
        inputId = id
        channelName = name
        filters = mixer.channelFilters(id)
        channelsBox.currentIndex = Math.max(0, channelsBox.indexOfValue(filters.channels || "stereo"))
        open()
    }

    // Applies one changed group (e.g. {eq: {...}}) and keeps the local copy in step.
    function apply(change) {
        mixer.setChannelFilters(inputId, change)
        filters = mixer.channelFilters(inputId)
    }

    component SectionTitle: Text {
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSmall
        font.bold: true
        font.letterSpacing: 1
    }

    // Label, slider and value of one parameter.
    component Param: RowLayout {
        id: param
        property string label
        property real from
        property real to
        property real stepSize: 0.5
        property real value
        property real resetValue: 0
        property string unit: " dB"
        property int decimals: 1
        property bool bipolar: false
        signal moved(real value)
        Layout.fillWidth: true
        spacing: 8
        Text {
            Layout.preferredWidth: 92
            text: param.label
            color: Theme.textPrimary
            font.pixelSize: Theme.fontSmall
        }
        MiniSlider {
            id: slider
            Layout.fillWidth: true
            from: param.from
            to: param.to
            stepSize: param.stepSize
            bipolar: param.bipolar
            resetValue: param.resetValue
            value: param.value
            onMoved: param.moved(value)
            onResetRequested: param.moved(param.resetValue)
        }
        Text {
            Layout.preferredWidth: 58
            horizontalAlignment: Text.AlignRight
            text: (param.bipolar && slider.value > 0 ? "+" : "") + slider.value.toFixed(param.decimals) + param.unit
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSmall
        }
    }

    ColumnLayout {
        width: root.availableWidth
        spacing: 10

        // Input channels
        RowLayout {
            Layout.fillWidth: true
            SectionTitle { text: qsTr("INPUT CHANNELS"); Layout.fillWidth: true }
            FlatCombo {
                id: channelsBox
                Layout.preferredWidth: 170
                textRole: "label"
                valueRole: "value"
                model: [
                    {label: qsTr("Stereo"), value: "stereo"},
                    {label: qsTr("Left only (mono)"), value: "left"},
                    {label: qsTr("Right only (mono)"), value: "right"}
                ]
                onActivated: root.apply({channels: currentValue})
            }
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("A microphone on one jack of a stereo sound card is heard on one side only: take that side, and it plays on both.")
            color: Theme.textDisabled
            font.pixelSize: 10
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }

        // Gate
        RowLayout {
            SectionTitle { text: qsTr("NOISE GATE"); Layout.fillWidth: true }
            SmallCheck {
                text: qsTr("On")
                checked: root.filters.gate ? root.filters.gate.enabled : false
                onToggled: root.apply({gate: {enabled: checked}})
            }
        }
        Param {
            label: qsTr("Threshold")
            from: -80; to: 0; resetValue: -50
            value: root.filters.gate ? root.filters.gate.thresholdDb : -50
            enabled: root.filters.gate ? root.filters.gate.enabled : false
            onMoved: v => root.apply({gate: {thresholdDb: v}})
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }

        // EQ
        RowLayout {
            SectionTitle { text: qsTr("EQUALIZER"); Layout.fillWidth: true }
            SmallCheck {
                text: qsTr("On")
                checked: root.filters.eq ? root.filters.eq.enabled : false
                onToggled: root.apply({eq: {enabled: checked}})
            }
        }
        Param {
            label: qsTr("Low (120 Hz)")
            from: -15; to: 15; bipolar: true
            value: root.filters.eq ? root.filters.eq.lowDb : 0
            enabled: root.filters.eq ? root.filters.eq.enabled : false
            onMoved: v => root.apply({eq: {lowDb: v}})
        }
        Param {
            label: qsTr("Mid (1 kHz)")
            from: -15; to: 15; bipolar: true
            value: root.filters.eq ? root.filters.eq.midDb : 0
            enabled: root.filters.eq ? root.filters.eq.enabled : false
            onMoved: v => root.apply({eq: {midDb: v}})
        }
        Param {
            label: qsTr("High (8 kHz)")
            from: -15; to: 15; bipolar: true
            value: root.filters.eq ? root.filters.eq.highDb : 0
            enabled: root.filters.eq ? root.filters.eq.enabled : false
            onMoved: v => root.apply({eq: {highDb: v}})
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }

        // Compressor
        RowLayout {
            SectionTitle { text: qsTr("COMPRESSOR"); Layout.fillWidth: true }
            SmallCheck {
                text: qsTr("On")
                checked: root.filters.compressor ? root.filters.compressor.enabled : false
                onToggled: root.apply({compressor: {enabled: checked}})
            }
        }
        Param {
            label: qsTr("Threshold")
            from: -60; to: 0; resetValue: -18
            value: root.filters.compressor ? root.filters.compressor.thresholdDb : -18
            enabled: root.filters.compressor ? root.filters.compressor.enabled : false
            onMoved: v => root.apply({compressor: {thresholdDb: v}})
        }
        Param {
            label: qsTr("Ratio")
            from: 1; to: 20; stepSize: 0.5; resetValue: 4; unit: ":1"
            value: root.filters.compressor ? root.filters.compressor.ratio : 4
            enabled: root.filters.compressor ? root.filters.compressor.enabled : false
            onMoved: v => root.apply({compressor: {ratio: v}})
        }
        Param {
            label: qsTr("Make-up")
            from: 0; to: 24; resetValue: 0
            value: root.filters.compressor ? root.filters.compressor.makeupDb : 0
            enabled: root.filters.compressor ? root.filters.compressor.enabled : false
            onMoved: v => root.apply({compressor: {makeupDb: v}})
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }

        // Delay
        RowLayout {
            Layout.fillWidth: true
            SectionTitle { text: qsTr("DELAY (LIP-SYNC)"); Layout.fillWidth: true }
            Stepper {
                from: 0
                to: root.mixer.maxDelayMs
                stepSize: 10
                suffix: " ms"
                value: root.filters.delayMs !== undefined ? root.filters.delayMs : 0
                onEdited: v => root.apply({delayMs: v})
            }
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Delays this channel's audio so it matches a late camera picture. Order: input channels, gate, EQ, compressor, then pan and fader.")
            color: Theme.textDisabled
            font.pixelSize: 10
        }
    }
}
