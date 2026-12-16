import QtQuick
import QtQuick.Window
import QtMultimedia

// Display output window: the Program picture or the Multiview, fullscreen on the screen
// chosen in DisplayOutputModel or as a normal window. Esc (or closing the window) closes it.
// The content is only loaded while the window is open, so its video sinks only take
// frames while they are shown.
Window {
    id: root

    required property DisplayOutputModel display
    required property SwitcherViewModel switcher
    required property InputListModel inputs
    required property AudioMixerModel mixer
    required property PictureEditorModel picture
    property real aspectRatio: 16 / 9
    property string projectName

    title: display.content === "multiview"
           ? qsTr("Multiview — %1").arg(projectName)
           : qsTr("Program Output — %1").arg(projectName)
    color: "black"
    width: 1280
    height: 720
    minimumWidth: 320
    minimumHeight: 180
    visible: false

    // Screen for the windowed mode (the main window's screen); set by the owner.
    property var homeScreen: null
    // Independent top-level window: a transient child of the main window would be
    // centred over it and, on macOS, could not become a fullscreen window of its own.
    transientParent: null

    // What apply() last did, so content or layout changes do not re-show the window.
    property string appliedState: ""
    // Step run by stepTimer: leaving native fullscreen (macOS animates it) must finish
    // before the window is moved or hidden, and the window must be shown on the target
    // display before it goes fullscreen there.
    property var pendingStep: null

    function later(delayMs, step) {
        pendingStep = step
        stepTimer.interval = delayMs
        stepTimer.restart()
    }

    Timer {
        id: stepTimer
        repeat: false
        onTriggered: {
            const step = root.pendingStep
            root.pendingStep = null
            if (step) {
                step()
            }
        }
    }

    function isFullScreen() {
        return visible && visibility === Window.FullScreen
    }

    // On top: a frameless window that covers the display, above every other window. Native
    // fullscreen would be a space of its own, which macOS leaves as soon as another
    // application opens a window on that display.
    property bool covering: false
    function setCovering(on) {
        if (covering === on)
            return
        covering = on
        visible = false
        flags = on ? Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint : Qt.Window
        if (!on)
            display.applyLevel(root, false)
    }

    // Leave fullscreen first (if needed), then run next.
    function leaveFullScreenThen(next) {
        if (isFullScreen()) {
            showNormal()
            later(Qt.platform.os === "osx" ? 800 : 100, next)
        } else {
            next()
        }
    }

    // Window.screen takes an entry of Qt.application.screens, not a QScreen from C++:
    // look it up by name.
    function screenInfo(qscreen) {
        if (!qscreen) {
            return null
        }
        const all = Qt.application.screens
        for (let i = 0; i < all.length; ++i) {
            if (all[i].name === qscreen.name) {
                return all[i]
            }
        }
        return null
    }

    function placeOn(target, w, h) {
        screen = target
        width = w
        height = h
        x = target.virtualX + Math.max(0, (target.width - w) / 2)
        y = target.virtualY + Math.max(0, (target.height - h) / 2)
    }

    function enterFullScreen() {
        const target = screenInfo(display.screen)
        if (!display.active || !display.fullscreen || !target) {
            return
        }
        // Never over the main window's own display: it would cover everything the user needs.
        if (display.onTop && !(homeScreen && homeScreen.name === target.name)) {
            setCovering(true)
            display.placeOnScreen(root, false)
            display.applyLevel(root, true)
            requestActivate() // Esc closes it
            later(500, () => root.checkPlacement())
            return
        }
        setCovering(false)
        // Cover the target display as a normal window first, so the window lives on
        // that display; then make it fullscreen there.
        display.placeOnScreen(root, false)
        later(150, () => {
            if (root.display.active && root.display.fullscreen) {
                root.display.placeOnScreen(root, true)
                root.raise()
                root.requestActivate()
                root.later(Qt.platform.os === "osx" ? 1000 : 500, () => root.checkPlacement())
            }
        })
    }

    // The window manager may still have put the window elsewhere: check once, and log
    // where it is (the display model places it again if needed).
    function checkPlacement() {
        if (display.active && display.fullscreen && !display.checkScreen(root) && covering) {
            display.applyLevel(root, true)
        }
    }

    function enterWindow() {
        if (!display.active || display.fullscreen) {
            return
        }
        setCovering(false)
        if (homeScreen) {
            placeOn(homeScreen, Math.min(1280, homeScreen.width * 0.8),
                    Math.min(720, homeScreen.height * 0.8))
        }
        showNormal()
        raise()
        requestActivate()
    }

    // Show, move or hide when the model says so.
    function apply() {
        const state = !display.active ? "" : display.fullscreen ? (display.onTop ? "top:" : "full:") + display.screenLabel : "window"
        if (state === appliedState) {
            return
        }
        appliedState = state
        if (!display.active) {
            leaveFullScreenThen(() => { if (!root.display.active) root.visible = false })
        } else if (display.fullscreen) {
            leaveFullScreenThen(() => root.enterFullScreen())
        } else {
            leaveFullScreenThen(() => root.enterWindow())
        }
    }

    Connections {
        target: root.display
        function onChanged() { root.apply() }
        function onOnTopChanged() { root.apply() }
    }

    // Closing the window by the window manager closes the output.
    onClosing: root.display.close()

    Shortcut {
        sequence: "Esc"
        onActivated: root.display.close()
    }

    Loader {
        anchors.fill: parent
        active: root.display.active && root.display.content === "program"
        sourceComponent: Item {
            VideoOutput {
                id: program
                anchors.fill: parent
                fillMode: VideoOutput.PreserveAspectFit
                visible: root.switcher.outputStatus === "running"
                Component.onCompleted: root.switcher.addProgramSink(videoSink)
                Component.onDestruction: root.switcher.removeProgramSink(videoSink)
            }
        }
    }

    Loader {
        anchors.fill: parent
        active: root.display.active && root.display.content === "multiview"
        sourceComponent: MultiviewView {
            switcher: root.switcher
            inputs: root.inputs
            mixer: root.mixer
            picture: root.picture
            layout: root.display.layout
            aspectRatio: root.aspectRatio
        }
    }

    // Hint for a moment after opening on a fullscreen display.
    Rectangle {
        id: hint
        anchors.top: parent.top
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.topMargin: 16
        width: hintText.implicitWidth + 24
        height: hintText.implicitHeight + 12
        radius: 4
        color: "#c0000000"
        opacity: 0
        visible: opacity > 0

        Text {
            id: hintText
            anchors.centerIn: parent
            text: qsTr("Press Esc to close the output")
            color: "white"
            font.pixelSize: 14
        }

        SequentialAnimation {
            id: hintAnimation
            PropertyAction { target: hint; property: "opacity"; value: 1 }
            PauseAnimation { duration: 2500 }
            NumberAnimation { target: hint; property: "opacity"; to: 0; duration: 500 }
        }
    }

    // Qt may set the level again when the window is activated.
    onActiveChanged: if (covering && visible) display.applyLevel(root, true)
    onVisibleChanged: if (visible && display.fullscreen) hintAnimation.restart()
}
