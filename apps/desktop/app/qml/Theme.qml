pragma Singleton

import QtQuick

// Central design tokens for the dark broadcast theme: flat surfaces with a cool tint, thin
// borders, rounded corners, and colour only where it means something (tally, mute, solo,
// active sends).
QtObject {
    readonly property color background: "#0e1115"
    readonly property color surface: "#151920"
    readonly property color surfaceRaised: "#1c2129"
    readonly property color surfaceHover: "#262c36"
    readonly property color border: "#29303a"
    readonly property color textPrimary: "#e8ebef"
    readonly property color textSecondary: "#97a0ad"
    readonly property color textDisabled: "#58606d"
    readonly property color accent: "#3b82f6"
    // Text and icons on a coloured fill (accent, tally, mute).
    readonly property color onColor: "#ffffff"

    // Tally colours follow broadcast convention: green = preview, red = program.
    readonly property color previewTally: "#22c55e"
    readonly property color programTally: "#ef4444"
    readonly property color warning: "#f59e0b"
    readonly property color idle: "#4a5260"
    // Solo (listen to one channel), amber like most desks.
    readonly property color solo: "#facc15"

    // Sound meters: the unlit part, and the scale (green, yellow from −12 dB, red from −3 dB).
    readonly property color meterTrack: "#0a0c0f"
    readonly property color meterLow: "#16a34a"
    readonly property color meterMid: "#facc15"
    readonly property color meterHigh: "#ef4444"

    readonly property int spacing: 8
    readonly property int radius: 5
    // Panels, strips and dialogs.
    readonly property int radiusLarge: 8
    readonly property int headerHeight: 28

    readonly property int fontSmall: 11
    readonly property int fontNormal: 13
    readonly property int fontLarge: 16
    readonly property int fontTitle: 22

    // Monospaced font for times and levels that change while shown (clock, timers, LUFS):
    // every digit has the same width, so the numbers do not jiggle. Menlo exists only on macOS.
    readonly property string monoFont: Qt.platform.os === "windows" ? "Consolas"
                                     : Qt.platform.os === "osx" ? "Menlo" : "DejaVu Sans Mono"

    // A colour over a surface at the given strength (0–1): tinted strips and panels.
    function tint(color, strength) {
        return Qt.rgba(color.r, color.g, color.b, strength)
    }
}
