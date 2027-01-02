import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// All settings in one window: the pages on the left (with a search box), the settings of the
// chosen page on the right. While searching, the right side shows every group of every page
// that holds the words. OK applies the Application, Project and Outputs pages; Cancel leaves
// them as they were. (MIDI, Cache and Logs act at once; the pre-flight check changes nothing.)
FlatDialog {
    id: root

    required property AppSettingsModel settings
    required property DisplayOutputModel display
    required property ProjectViewModel project
    required property OutputViewModel outputs
    required property NdiOutputModel ndi
    required property StorageModel storage
    required property PreflightModel preflight
    required property MidiModel midi

    // The page shown: "app", "project", "outputs", "midi", "storage" or "preflight".
    property string current: "app"
    readonly property string filter: searchField.text.trim()
    readonly property var pages: [appPage, projectPage, outputsPage, midiPage, storagePage, preflightPage]
    readonly property bool anyMatch: pages.some(p => p.matches)

    // Another start mode was chosen: the main window takes it at once.
    signal windowModeChosen(string mode)

    function openAt(pageId) {
        root.current = pageId
        open()
    }
    function shows(page) {
        return root.filter.length > 0 ? page.matches : page.pageId === root.current
    }
    function choose(page) {
        root.current = page.pageId
        if (root.filter.length > 0)
            scroller.contentItem.contentY = Math.max(0, Math.min(page.y, pageColumn.height - scroller.height))
        else
            scroller.contentItem.contentY = 0
        if (page === preflightPage)
            preflightPage.runOnce()
    }

    title: qsTr("Settings")
    modal: true
    width: Math.min(1080, (Overlay.overlay ? Overlay.overlay.width : 1080) - 64)
    height: Math.min(760, (Overlay.overlay ? Overlay.overlay.height : 760) - 48)
    anchors.centerIn: Overlay.overlay
    standardButtons: Dialog.Ok | Dialog.Cancel

    Component.onCompleted: standardButton(Dialog.Ok).enabled = Qt.binding(() => projectPage.valid)
    onAboutToShow: {
        searchField.text = ""
        for (const page of root.pages)
            page.load()
        scroller.contentItem.contentY = 0
    }
    onOpened: {
        searchField.forceActiveFocus()
        if (root.current === "preflight")
            preflightPage.runOnce()
    }
    onAccepted: {
        appPage.apply()
        projectPage.apply()
        outputsPage.apply()
    }
    onRejected: outputsPage.cancel()
    onClosed: root.midi.cancelLearn()

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // Pages and search.
        ColumnLayout {
            Layout.preferredWidth: 220
            Layout.fillHeight: true
            spacing: 6

            FlatTextField {
                id: searchField
                Layout.fillWidth: true
                placeholderText: qsTr("Search settings")
                Keys.onEscapePressed: event => {
                    if (text.length > 0) {
                        text = ""
                        event.accepted = true
                    } else {
                        event.accepted = false
                    }
                }
            }

            Repeater {
                model: root.pages
                delegate: Rectangle {
                    id: navItem
                    required property var modelData
                    readonly property bool selected: root.filter.length === 0 && root.current === modelData.pageId
                    readonly property bool found: root.filter.length === 0 || modelData.matches

                    Layout.fillWidth: true
                    implicitHeight: 30
                    radius: Theme.radius
                    color: navItem.selected ? Theme.tint(Theme.accent, 0.16)
                         : navHover.hovered ? Theme.surfaceRaised : "transparent"

                    Rectangle {
                        visible: navItem.selected
                        width: 3
                        height: parent.height - 10
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        radius: 1.5
                        color: Theme.accent
                    }
                    Text {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 8
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                        text: navItem.modelData.title
                        color: !navItem.found ? Theme.textDisabled
                             : navItem.selected ? Theme.textPrimary : Theme.textSecondary
                        font.pixelSize: Theme.fontNormal
                        font.bold: navItem.selected
                    }
                    HoverHandler { id: navHover }
                    TapHandler {
                        enabled: navItem.found
                        onTapped: root.choose(navItem.modelData)
                    }
                }
            }

            Item { Layout.fillHeight: true }
        }

        Rectangle {
            Layout.fillHeight: true
            Layout.leftMargin: 12
            implicitWidth: 1
            color: Theme.border
        }

        // The chosen page, or what the search found.
        ScrollView {
            id: scroller
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth

            ColumnLayout {
                id: pageColumn
                x: 24
                width: scroller.availableWidth - 40
                spacing: 32

                Text {
                    Layout.fillWidth: true
                    visible: root.filter.length > 0 && !root.anyMatch
                    text: qsTr("No settings found for \"%1\".").arg(root.filter)
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontNormal
                }

                AppSettingsPage {
                    id: appPage
                    visible: root.shows(appPage)
                    filter: root.filter
                    settings: root.settings
                    display: root.display
                    onWindowModeChosen: mode => root.windowModeChosen(mode)
                }
                ProjectSettingsPage {
                    id: projectPage
                    visible: root.shows(projectPage)
                    filter: root.filter
                    project: root.project
                }
                OutputSettingsPage {
                    id: outputsPage
                    visible: root.shows(outputsPage)
                    filter: root.filter
                    outputs: root.outputs
                    ndi: root.ndi
                    hasProject: root.project.hasProject
                }
                MidiPage {
                    id: midiPage
                    visible: root.shows(midiPage)
                    filter: root.filter
                    midi: root.midi
                }
                StoragePage {
                    id: storagePage
                    visible: root.shows(storagePage)
                    filter: root.filter
                    storage: root.storage
                }
                PreflightPage {
                    id: preflightPage
                    visible: root.shows(preflightPage)
                    filter: root.filter
                    preflight: root.preflight
                    hasProject: root.project.hasProject
                }
                Item { implicitHeight: 8 }
            }
        }
    }
}
