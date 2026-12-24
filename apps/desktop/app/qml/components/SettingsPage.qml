import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One page of the Settings window: a title and its SettingsGroups (each given the page's
// filter). Without what the page needs (e.g. an open project) it is shown dimmed with a note.
ColumnLayout {
    id: page

    // Name used by the Settings window to open the page ("app", "project", ...).
    property string pageId
    property string title
    // The settings window's search text.
    property string filter
    property bool unavailable: false
    property string unavailableText

    default property alias content: groups.data

    // Some group of the page holds the search text.
    readonly property bool matches: {
        for (let i = 0; i < groups.children.length; ++i) {
            if (groups.children[i].matches === true)
                return true
        }
        return false
    }

    Layout.fillWidth: true
    spacing: 14

    Text {
        Layout.fillWidth: true
        text: page.title
        color: Theme.textPrimary
        font.pixelSize: Theme.fontLarge + 2
        font.bold: true
    }
    Text {
        Layout.fillWidth: true
        visible: page.unavailable && page.unavailableText.length > 0
        wrapMode: Text.WordWrap
        text: page.unavailableText
        color: Theme.warning
        font.pixelSize: Theme.fontSmall
    }
    ColumnLayout {
        id: groups
        Layout.fillWidth: true
        spacing: 10
        enabled: !page.unavailable
        opacity: page.unavailable ? 0.45 : 1
    }
}
