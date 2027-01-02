import QtQuick
import QtQuick.Layouts

// Labelled slider; percent shows the value as a percentage of 1. Double-click on the
// slider resets it to resetValue.
RowLayout {
    id: propertySlider
    property string label
    property real value
    property real from: 0
    property real to: 1
    property real stepSize: 0.01
    property bool percent: true
    property real resetValue: from
    signal moved(real value)

    Layout.fillWidth: true
    spacing: Theme.spacing
    opacity: enabled ? 1 : 0.5

    Text {
        Layout.preferredWidth: 64
        text: propertySlider.label
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSmall
        elide: Text.ElideRight
    }
    MiniSlider {
        Layout.fillWidth: true
        from: propertySlider.from
        to: propertySlider.to
        stepSize: propertySlider.stepSize
        value: propertySlider.value
        onMoved: propertySlider.moved(value)
        onResetRequested: propertySlider.moved(propertySlider.resetValue)
    }
    Text {
        Layout.preferredWidth: 34
        horizontalAlignment: Text.AlignRight
        text: propertySlider.percent ? Math.round(propertySlider.value * 100) + "%"
                                     : propertySlider.value.toFixed(propertySlider.stepSize < 1 ? 1 : 0)
        color: Theme.textPrimary
        font.pixelSize: Theme.fontSmall
        font.family: Theme.monoFont
    }
}
