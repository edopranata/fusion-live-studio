import QtQuick
import QtQuick.Layouts

// A labelled row of a settings page: the label in a column of its own, then the control(s).
RowLayout {
    id: row

    property string label
    property int labelWidth: 170

    default property alias content: controls.data

    spacing: 2 * Theme.spacing

    Text {
        Layout.preferredWidth: row.labelWidth
        Layout.alignment: Qt.AlignVCenter
        text: row.label
        wrapMode: Text.WordWrap
        color: Theme.textPrimary
        font.pixelSize: Theme.fontSmall
    }
    RowLayout {
        id: controls
        Layout.fillWidth: true
        spacing: 4
    }
}
