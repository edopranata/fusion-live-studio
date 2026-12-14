import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// Settings of the application on this computer (not of a project). Applied with OK.
FlatDialog {
    id: root

    required property AppSettingsModel settings
    required property DisplayOutputModel display

    // Output folder chosen in the dialog, applied with OK.
    property string chosenFolder

    // Another start mode was chosen: the window takes it at once.
    signal windowModeChosen(string mode)

    title: qsTr("Application Settings")
    modal: true
    width: 460
    height: Math.min(implicitHeight, Overlay.overlay ? Overlay.overlay.height - 32 : implicitHeight)
    anchors.centerIn: Overlay.overlay
    standardButtons: Dialog.Ok | Dialog.Cancel

    onAboutToShow: {
        windowBox.currentIndex = windowBox.indexOfValue(root.settings.windowMode)
        sizeBox.currentIndex = sizeBox.indexOfValue(root.settings.uiScale)
        root.chosenFolder = root.settings.outputFolder
        lastProjectCheck.checked = root.settings.openLastProject
        autosaveCheck.checked = root.settings.autosave
        autosaveBox.currentIndex = autosaveBox.indexOfValue(root.settings.autosaveSeconds)
        keysBox.currentIndex = keysBox.indexOfValue(root.settings.switcherKeys)
        tileBox.currentIndex = tileBox.indexOfValue(root.settings.tileFps)
        preflightCheck.checked = root.settings.preflightOnStream
        loudnessBox.currentIndex = loudnessBox.indexOfValue(root.settings.loudnessTarget)
        converterBox.currentIndex = converterBox.indexOfValue(root.settings.slideConverter)
        fontsCheck.checked = root.settings.downloadFonts
        awakeCheck.checked = root.display.keepDisplayAwake
        onTopCheck.checked = root.display.onTop
    }
    onAccepted: {
        if (root.settings.windowMode !== windowBox.currentValue) {
            root.settings.windowMode = windowBox.currentValue
            root.windowModeChosen(windowBox.currentValue)
        }
        root.settings.uiScale = sizeBox.currentValue
        root.settings.outputFolder = root.chosenFolder
        root.settings.openLastProject = lastProjectCheck.checked
        root.settings.autosave = autosaveCheck.checked
        root.settings.autosaveSeconds = autosaveBox.currentValue
        root.settings.switcherKeys = keysBox.currentValue
        root.settings.tileFps = tileBox.currentValue
        root.settings.preflightOnStream = preflightCheck.checked
        root.settings.loudnessTarget = loudnessBox.currentValue
        root.settings.slideConverter = converterBox.currentValue
        root.settings.downloadFonts = fontsCheck.checked
        root.display.setKeepDisplayAwake(awakeCheck.checked)
        root.display.setOnTop(onTopCheck.checked)
    }

    // Scrolls when the window is lower than the settings.
    ScrollView {
        id: scroller
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth

        ColumnLayout {
            width: scroller.availableWidth
            spacing: 12

            SectionLabel { text: qsTr("At start") }
            RowLayout {
                Layout.fillWidth: true
                spacing: 2 * Theme.spacing
                Text {
                    text: qsTr("Open the window")
                    color: Theme.textPrimary
                    font.pixelSize: Theme.fontSmall
                }
                FlatCombo {
                    id: windowBox
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { value: "windowed", label: qsTr("Windowed") },
                        { value: "maximized", label: qsTr("Maximized") },
                        { value: "fullscreen", label: qsTr("Fullscreen") }
                    ]
                }
            }
            SmallCheck {
                id: lastProjectCheck
                text: qsTr("Open the last project")
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 2 * Theme.spacing
                Text {
                    text: qsTr("Interface size")
                    color: Theme.textPrimary
                    font.pixelSize: Theme.fontSmall
                }
                FlatCombo {
                    id: sizeBox
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [80, 90, 100, 110, 125, 150].map(v => ({ value: v, label: v === 100 ? qsTr("100% (normal)") : v + "%" }))
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("Larger for a big or distant screen, smaller for more room on a laptop. "
                           + "The pictures sent out (stream, recording, outputs) do not change.")
                color: Theme.textDisabled
                font.pixelSize: Theme.fontSmall
            }

            SectionLabel { text: qsTr("Project") }
            RowLayout {
                Layout.fillWidth: true
                spacing: 2 * Theme.spacing
                SmallCheck {
                    id: autosaveCheck
                    text: qsTr("Keep a recovery copy of unsaved changes, every")
                }
                FlatCombo {
                    id: autosaveBox
                    Layout.fillWidth: true
                    enabled: autosaveCheck.checked
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { value: 15, label: qsTr("15 seconds") },
                        { value: 30, label: qsTr("30 seconds") },
                        { value: 60, label: qsTr("1 minute") },
                        { value: 120, label: qsTr("2 minutes") },
                        { value: 300, label: qsTr("5 minutes") }
                    ]
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("If the application ends without saving (a crash, the computer switched off), "
                           + "the changes are offered when the project is opened again. The project file "
                           + "itself changes only when you save.")
                color: Theme.textDisabled
                font.pixelSize: Theme.fontSmall
            }

            SectionLabel { text: qsTr("Output folder") }
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                FlatTextField {
                    Layout.fillWidth: true
                    readOnly: true
                    font.pixelSize: Theme.fontSmall
                    text: root.chosenFolder
                }
                FlatButton {
                    implicitHeight: 28
                    text: qsTr("Choose…")
                    onClicked: outputFolderDialog.open()
                }
                FlatButton {
                    implicitHeight: 28
                    text: qsTr("Default")
                    enabled: root.chosenFolder !== root.settings.defaultOutputFolder
                    onClicked: root.chosenFolder = root.settings.defaultOutputFolder
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("Recordings, ISO files, MP4 copies and Program snapshots. A project can still "
                           + "choose its own recording folder in Output Settings.")
                color: Theme.textDisabled
                font.pixelSize: Theme.fontSmall
            }

            SectionLabel { text: qsTr("Switching") }
            RowLayout {
                Layout.fillWidth: true
                spacing: 2 * Theme.spacing
                Text {
                    text: qsTr("CUT and AUTO keys")
                    color: Theme.textPrimary
                    font.pixelSize: Theme.fontSmall
                }
                FlatCombo {
                    id: keysBox
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { value: "plain", label: qsTr("Enter / Space") },
                        { value: "shift", label: qsTr("Shift+Enter / Shift+Space (safer)") },
                        { value: "off", label: qsTr("Off: the buttons only") }
                    ]
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("With Shift, a key pressed by mistake does not change what is on air. "
                           + "Keys 1–9 (put an input on Preview) work in every case.")
                color: Theme.textDisabled
                font.pixelSize: Theme.fontSmall
            }

            SectionLabel { text: qsTr("Going live") }
            SmallCheck {
                id: preflightCheck
                text: qsTr("Check the show before streaming starts")
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("STREAM first checks the inputs, Program, sound, stream keys and servers, disk "
                           + "space and the computer. With nothing to report the stream starts at once. "
                           + "Settings › Pre-flight Check runs it at any time.")
                color: Theme.textDisabled
                font.pixelSize: Theme.fontSmall
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 2 * Theme.spacing
                Text {
                    text: qsTr("Loudness target")
                    color: Theme.textPrimary
                    font.pixelSize: Theme.fontSmall
                }
                FlatCombo {
                    id: loudnessBox
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { value: -14, label: qsTr("−14 LUFS (YouTube, Facebook, streaming)") },
                        { value: -16, label: qsTr("−16 LUFS (podcasts)") },
                        { value: -23, label: qsTr("−23 LUFS (broadcast, EBU R128)") }
                    ]
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("The LUFS meter under the master shows how loud the stream sounds; platforms "
                           + "turn louder streams down and quieter ones sound weak. Aim for the target "
                           + "over the show (I), ±2 LU.")
                color: Theme.textDisabled
                font.pixelSize: Theme.fontSmall
            }

            SectionLabel { text: qsTr("Performance") }
            RowLayout {
                Layout.fillWidth: true
                spacing: 2 * Theme.spacing
                Text {
                    text: qsTr("Tile pictures")
                    color: Theme.textPrimary
                    font.pixelSize: Theme.fontSmall
                }
                FlatCombo {
                    id: tileBox
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { value: 15, label: qsTr("Smooth (15 a second)") },
                        { value: 5, label: qsTr("Light (5 a second)") },
                        { value: 1, label: qsTr("Lightest (1 a second)") }
                    ]
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("Fewer pictures in the Inputs panel's tiles: less work for the computer with "
                           + "many inputs. Preview, Program, Multiview and the outputs are not affected.")
                color: Theme.textDisabled
                font.pixelSize: Theme.fontSmall
            }

            SectionLabel {
                Layout.topMargin: Theme.spacing
                text: qsTr("PowerPoint files")
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 2 * Theme.spacing
                Text {
                    text: qsTr("Convert with")
                    color: Theme.textPrimary
                    font.pixelSize: Theme.fontSmall
                }
                FlatCombo {
                    id: converterBox
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { value: "builtin", label: qsTr("Built-in (pptx-renderer)") },
                        { value: "powerpoint", label: qsTr("Microsoft PowerPoint (macOS)") }
                    ]
                }
            }
            Text {
                Layout.fillWidth: true
                text: converterBox.currentValue === "powerpoint"
                      ? qsTr("Closest to the original. Needs PowerPoint with a license on this computer.")
                      : qsTr("Needs no other application; .pptx only. Fonts and effects may differ a little: check the slides before the show.")
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.WordWrap
            }
            SmallCheck {
                id: fontsCheck
                enabled: converterBox.currentValue === "builtin"
                text: qsTr("Download missing fonts (free ones, from Google Fonts)")
            }
            Text {
                Layout.fillWidth: true
                text: qsTr("For presentations already added, choose Reload Document in the input's menu.")
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.WordWrap
            }

            SectionLabel {
                Layout.topMargin: Theme.spacing
                text: qsTr("Displays")
            }
            SmallCheck {
                id: awakeCheck
                text: qsTr("Keep the display awake while the application runs")
            }
            SmallCheck {
                id: onTopCheck
                text: qsTr("Keep the fullscreen output above other applications")
            }
        }
    }

    FolderDialog {
        id: outputFolderDialog
        title: qsTr("Output Folder")
        currentFolder: root.settings.urlFromFolder(root.chosenFolder)
        onAccepted: root.chosenFolder = root.settings.folderFromUrl(selectedFolder)
    }
}
