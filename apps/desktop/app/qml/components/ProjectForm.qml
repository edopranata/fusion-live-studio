import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The project name and output format, as edited for "New Project" (ProjectSettingsDialog)
// and on the Project page of the Settings window; validation is repeated in the application
// layer.
GridLayout {
    id: root

    property alias projectName: nameField.text
    property int videoWidth: 1920
    property int videoHeight: 1080
    property int frameRate: 30
    readonly property bool valid: nameField.text.trim().length > 0

    readonly property var resolutions: [
        { label: "1280 × 720 (HD)", width: 1280, height: 720 },
        { label: "1920 × 1080 (Full HD)", width: 1920, height: 1080 },
        { label: "3840 × 2160 (4K UHD)", width: 3840, height: 2160 }
    ]
    readonly property var frameRates: [24, 25, 30, 50, 60]

    // Shows the given values; unknown ones fall back to 1080p30.
    function load(name, width, height, fps) {
        projectName = name
        let resolutionIndex = resolutions.findIndex(r => r.width === width && r.height === height)
        if (resolutionIndex < 0)
            resolutionIndex = 1
        resolutionBox.currentIndex = resolutionIndex
        videoWidth = resolutions[resolutionIndex].width
        videoHeight = resolutions[resolutionIndex].height

        let rateIndex = frameRates.indexOf(fps)
        if (rateIndex < 0)
            rateIndex = frameRates.indexOf(30)
        frameRateBox.currentIndex = rateIndex
        frameRate = frameRates[rateIndex]
    }
    function focusName() {
        nameField.forceActiveFocus()
    }

    columns: 2
    columnSpacing: 2 * Theme.spacing
    rowSpacing: Theme.spacing

    Label { text: qsTr("Name"); color: Theme.textSecondary; font.pixelSize: Theme.fontSmall }
    FlatTextField {
        id: nameField
        Layout.fillWidth: true
        placeholderText: qsTr("Live Production")
        maximumLength: 200
    }

    Label { text: qsTr("Resolution"); color: Theme.textSecondary; font.pixelSize: Theme.fontSmall }
    FlatCombo {
        id: resolutionBox
        Layout.fillWidth: true
        model: root.resolutions
        textRole: "label"
        onActivated: index => {
            root.videoWidth = root.resolutions[index].width
            root.videoHeight = root.resolutions[index].height
        }
    }

    Label { text: qsTr("Frame rate"); color: Theme.textSecondary; font.pixelSize: Theme.fontSmall }
    FlatCombo {
        id: frameRateBox
        Layout.fillWidth: true
        model: root.frameRates.map(rate => rate + " fps")
        onActivated: index => root.frameRate = root.frameRates[index]
    }

    Label {
        Layout.columnSpan: 2
        Layout.fillWidth: true
        visible: root.videoWidth >= 3840
        wrapMode: Text.WordWrap
        color: Theme.warning
        font.pixelSize: Theme.fontSmall
        text: qsTr("4K output requires capable hardware; sustained 4K60 is not guaranteed on every system.")
    }
}
