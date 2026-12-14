pragma Singleton

import QtQuick

// Central design tokens for the dark broadcast theme.
QtObject {
    readonly property color background: "#121418"
    readonly property color surface: "#1a1d22"
    readonly property color surfaceRaised: "#23272e"
    readonly property color surfaceHover: "#2c313a"
    readonly property color border: "#2f343d"
    readonly property color textPrimary: "#e6e8eb"
    readonly property color textSecondary: "#9aa1ac"
    readonly property color textDisabled: "#5c626d"
    readonly property color accent: "#3d8bfd"

    // Tally colours follow broadcast convention: green = preview, red = program.
    readonly property color previewTally: "#2fbf71"
    readonly property color programTally: "#e5383b"
    readonly property color warning: "#f4a261"
    readonly property color idle: "#4a505b"

    readonly property int spacing: 8
    readonly property int radius: 4
    readonly property int headerHeight: 28

    readonly property int fontSmall: 11
    readonly property int fontNormal: 13
    readonly property int fontLarge: 16
    readonly property int fontTitle: 22
}
