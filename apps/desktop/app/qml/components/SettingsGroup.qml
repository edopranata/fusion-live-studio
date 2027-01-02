import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One group of settings on a page of the Settings window: a card with a heading and its
// rows. Hidden while the search text is found neither in its heading nor in its labels,
// options and notes.
Rectangle {
    id: group

    property string title
    // The settings window's search text (empty: shown).
    property string filter
    // More words to find it by (e.g. "LUFS" for loudness).
    property string keywords

    default property alias content: body.data

    readonly property bool matches: {
        const words = group.filter.trim().toLowerCase().split(/\s+/).filter(w => w.length > 0)
        if (words.length === 0)
            return true
        const haystack = (group.title + " " + group.keywords + " " + group.searchText(body)).toLowerCase()
        return words.every(w => haystack.indexOf(w) >= 0)
    }

    // The words of the group's rows: texts of labels, check boxes and buttons, the options of
    // combo boxes and the hints of text fields (never what is typed in a field: it may be a key).
    function searchText(item) {
        let out = ""
        if (!item)
            return out
        if (typeof item.placeholderText === "string")
            out += " " + item.placeholderText
        else if (typeof item.text === "string")
            out += " " + item.text
        if (Array.isArray(item.model)) {
            for (const option of item.model)
                out += " " + (typeof option === "object" ? (option.label ?? option.text ?? "") : option)
        }
        for (let i = 0; i < item.children.length; ++i)
            out += group.searchText(item.children[i])
        return out
    }

    readonly property int inset: 16

    visible: matches
    Layout.fillWidth: true
    implicitHeight: column.implicitHeight + 2 * inset
    radius: Theme.radiusLarge
    color: Theme.surfaceRaised
    border.color: Theme.border

    ColumnLayout {
        id: column
        x: group.inset
        y: group.inset
        width: group.width - 2 * group.inset
        spacing: 12

        // Heading over a thin line.
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 8
            Text {
                Layout.fillWidth: true
                text: group.title.toUpperCase()
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
                font.bold: true
                font.letterSpacing: 1
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: Theme.border
            }
        }
        ColumnLayout {
            id: body
            Layout.fillWidth: true
            spacing: 10
        }
    }
}
