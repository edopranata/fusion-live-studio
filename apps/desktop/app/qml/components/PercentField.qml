import QtQuick
import QtQuick.Layouts

// Canvas fraction edited as a whole percentage with a − / + stepper.
RowLayout {
    id: percentField
    property string label
    property real value
    property int from: 0
    property int to: 100
    signal edited(real value)

    Layout.fillWidth: true
    spacing: 6

    Text {
        Layout.preferredWidth: 12
        text: percentField.label
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSmall
        font.bold: true
    }
    Stepper {
        Layout.fillWidth: true
        from: percentField.from
        to: percentField.to
        suffix: "%"
        value: Math.round(percentField.value * 100)
        onEdited: v => percentField.edited(v / 100)
    }
}
