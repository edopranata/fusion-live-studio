import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// Settings window page: settings of the application on this computer (not of a project).
// Applied with the window's OK.
SettingsPage {
    id: root

    required property AppSettingsModel settings
    required property DisplayOutputModel display

    // Output folder chosen on the page, applied with OK.
    property string chosenFolder

    // Another start mode was chosen: the window takes it at once.
    signal windowModeChosen(string mode)

    function load() {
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
        latencyBox.currentIndex = latencyBox.indexOfValue(root.settings.audioLatency)
        converterBox.currentIndex = converterBox.indexOfValue(root.settings.slideConverter)
        fontsCheck.checked = root.settings.downloadFonts
        awakeCheck.checked = root.display.keepDisplayAwake
        onTopCheck.checked = root.display.onTop
    }
    function apply() {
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
        root.settings.audioLatency = latencyBox.currentValue
        root.settings.slideConverter = converterBox.currentValue
        root.settings.downloadFonts = fontsCheck.checked
        root.display.setKeepDisplayAwake(awakeCheck.checked)
        root.display.setOnTop(onTopCheck.checked)
    }

    pageId: "app"
    title: qsTr("Application")

    SettingsGroup {
        title: qsTr("At start")
        keywords: qsTr("window startup scale")
        filter: root.filter
        SettingRow {
            label: qsTr("Open the window")
            FlatCombo {
                id: windowBox
                Layout.preferredWidth: 340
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
        SettingRow {
            label: qsTr("Interface size")
            FlatCombo {
                id: sizeBox
                Layout.preferredWidth: 340
                textRole: "label"
                valueRole: "value"
                model: [80, 90, 100, 110, 125, 150].map(v => ({ value: v, label: v === 100 ? qsTr("100% (normal)") : v + "%" }))
            }
        }
        SettingNote {
            text: qsTr("Larger for a big or distant screen, smaller for more room on a laptop. "
                       + "The pictures sent out (stream, recording, outputs) do not change.")
        }
    }

    SettingsGroup {
        title: qsTr("Project")
        keywords: qsTr("autosave recovery crash")
        filter: root.filter
        RowLayout {
            spacing: 2 * Theme.spacing
            SmallCheck {
                id: autosaveCheck
                text: qsTr("Keep a recovery copy of unsaved changes, every")
            }
            FlatCombo {
                id: autosaveBox
                Layout.preferredWidth: 160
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
        SettingNote {
            text: qsTr("If the application ends without saving (a crash, the computer switched off), "
                       + "the changes are offered when the project is opened again. The project file "
                       + "itself changes only when you save.")
        }
    }

    SettingsGroup {
        title: qsTr("Output folder")
        keywords: qsTr("recordings snapshots directory")
        filter: root.filter
        RowLayout {
            Layout.fillWidth: true
            Layout.maximumWidth: 640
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
        SettingNote {
            text: qsTr("Recordings, ISO files, MP4 copies and Program snapshots. A project can still "
                       + "choose its own recording folder on the Outputs page.")
        }
    }

    SettingsGroup {
        title: qsTr("Switching")
        keywords: qsTr("keyboard shortcuts cut auto")
        filter: root.filter
        SettingRow {
            label: qsTr("CUT and AUTO keys")
            FlatCombo {
                id: keysBox
                Layout.preferredWidth: 340
                textRole: "label"
                valueRole: "value"
                model: [
                    { value: "plain", label: qsTr("Enter / Space") },
                    { value: "shift", label: qsTr("Shift+Enter / Shift+Space (safer)") },
                    { value: "off", label: qsTr("Off: the buttons only") }
                ]
            }
        }
        SettingNote {
            text: qsTr("With Shift, a key pressed by mistake does not change what is on air. "
                       + "Keys 1–9 (put an input on Preview) work in every case.")
        }
    }

    SettingsGroup {
        title: qsTr("Going live")
        keywords: qsTr("pre-flight stream loudness LUFS")
        filter: root.filter
        SmallCheck {
            id: preflightCheck
            text: qsTr("Check the show before streaming starts")
        }
        SettingNote {
            text: qsTr("STREAM first checks the inputs, Program, sound, stream keys and servers, disk "
                       + "space and the computer. With nothing to report the stream starts at once. "
                       + "The Pre-flight Check page runs it at any time.")
        }
        SettingRow {
            label: qsTr("Loudness target")
            FlatCombo {
                id: loudnessBox
                Layout.preferredWidth: 340
                textRole: "label"
                valueRole: "value"
                model: [
                    { value: -14, label: qsTr("−14 LUFS (YouTube, Facebook, streaming)") },
                    { value: -16, label: qsTr("−16 LUFS (podcasts)") },
                    { value: -23, label: qsTr("−23 LUFS (broadcast, EBU R128)") }
                ]
            }
        }
        SettingNote {
            text: qsTr("The LUFS meter under the master shows how loud the stream sounds; platforms "
                       + "turn louder streams down and quieter ones sound weak. Aim for the target "
                       + "over the show (I), ±2 LU.")
        }
    }

    SettingsGroup {
        title: qsTr("Sound")
        keywords: qsTr("audio latency delay microphone monitor asio")
        filter: root.filter
        SettingRow {
            label: qsTr("Audio latency")
            FlatCombo {
                id: latencyBox
                Layout.preferredWidth: 340
                textRole: "label"
                valueRole: "value"
                model: [
                    { value: "normal", label: qsTr("Normal (about 55 ms)") },
                    { value: "low", label: qsTr("Low (about 35 ms)") },
                    { value: "lowest", label: qsTr("Lowest (about 15 ms, for ASIO)") }
                ]
            }
        }
        SettingNote {
            text: qsTr("How long the mix waits before the monitor and the master output play it. Low "
                       + "brings a microphone heard through Fusion back sooner: use it with a sound "
                       + "card's ASIO driver. A busy computer may crackle with it; then choose Normal. "
                       + "Lowest is for a sound card's ASIO driver: sound that comes in larger blocks "
                       + "(clips, other devices) is played a little later so it does not click; choose "
                       + "Low if you hear clicks. "
                       + "Sound from the network (NDI, IP cameras, remote guests) keeps its allowance. "
                       + "A change stops the sound for a moment. Without any delay: the sound card's "
                       + "direct monitoring.")
        }
    }

    SettingsGroup {
        title: qsTr("Performance")
        keywords: qsTr("tiles fps cpu")
        filter: root.filter
        SettingRow {
            label: qsTr("Tile pictures")
            FlatCombo {
                id: tileBox
                Layout.preferredWidth: 340
                textRole: "label"
                valueRole: "value"
                model: [
                    { value: 15, label: qsTr("Smooth (15 a second)") },
                    { value: 5, label: qsTr("Light (5 a second)") },
                    { value: 1, label: qsTr("Lightest (1 a second)") }
                ]
            }
        }
        SettingNote {
            text: qsTr("Fewer pictures in the Inputs panel's tiles: less work for the computer with "
                       + "many inputs. Preview, Program, Multiview and the outputs are not affected.")
        }
    }

    SettingsGroup {
        title: qsTr("PowerPoint files")
        keywords: qsTr("pptx slides presentation fonts")
        filter: root.filter
        SettingRow {
            label: qsTr("Convert with")
            FlatCombo {
                id: converterBox
                Layout.preferredWidth: 340
                textRole: "label"
                valueRole: "value"
                model: [
                    { value: "builtin", label: qsTr("Built-in (pptx-renderer)") },
                    { value: "powerpoint", label: qsTr("Microsoft PowerPoint (macOS)") }
                ]
            }
        }
        SettingNote {
            color: Theme.textSecondary
            text: converterBox.currentValue === "powerpoint"
                  ? qsTr("Closest to the original. Needs PowerPoint with a license on this computer.")
                  : qsTr("Needs no other application; .pptx only. Fonts and effects may differ a little: check the slides before the show.")
        }
        SmallCheck {
            id: fontsCheck
            enabled: converterBox.currentValue === "builtin"
            text: qsTr("Download missing fonts (free ones, from Google Fonts)")
        }
        SettingNote {
            color: Theme.textSecondary
            text: qsTr("For presentations already added, choose Reload Document in the input's menu.")
        }
    }

    SettingsGroup {
        title: qsTr("Displays")
        keywords: qsTr("screen sleep screensaver output fullscreen")
        filter: root.filter
        SmallCheck {
            id: awakeCheck
            text: qsTr("Keep the display awake while the application runs")
        }
        SmallCheck {
            id: onTopCheck
            text: qsTr("Keep the fullscreen output above other applications")
        }
    }

    FolderDialog {
        id: outputFolderDialog
        title: qsTr("Output Folder")
        currentFolder: root.settings.urlFromFolder(root.chosenFolder)
        onAccepted: root.chosenFolder = root.settings.folderFromUrl(selectedFolder)
    }
}
