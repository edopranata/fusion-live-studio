#pragma once

#include "gstreamer/window_capture.h"

#include <QList>
#include <QSize>
#include <QString>

#include <cstdint>

namespace fusion::capture {

// Captures windows on Windows: the picture with Windows Graphics Capture (Windows 10 1903
// and later) through GStreamer's d3d11screencapturesrc, also while other windows cover it;
// the sound of the window's application with WASAPI process loopback (wasapi2src, Windows
// 10 2004 and later). Windows asks for no permission; while a window is captured it shows
// a yellow border around it on Windows 10 (Windows 11 may leave it out).
class WindowsCapture final : public media::WindowCaptureSystem {
public:
    [[nodiscard]] std::unique_ptr<media::WindowCapturer> create(const media::WindowCaptureRequest& request) override;
    void listWindows(WindowList done) override;
};

// A top-level window of an application, as the window picker lists it.
struct TopLevelWindow {
    std::uintptr_t handle = 0; // HWND
    std::uint32_t processId = 0;
    QString app;     // file name of the program, lower case ("ms-teams.exe"): what an input stores
    QString appName; // the program's description, else its file name without extension
    QString title;
    QSize size;      // of the window's content, in pixels
};

// The ordinary windows open now: visible or minimized, with a title, not a tool window and
// not smaller than 100 × 60. ownProcess: also the windows of this process.
[[nodiscard]] QList<TopLevelWindow> topLevelWindows(bool ownProcess = false);

// The window an input chose (application and title, see application::matchesWindowTitle):
// an exact title first. Nothing found: handle 0.
[[nodiscard]] TopLevelWindow findWindow(const QList<TopLevelWindow>& windows, const QString& app,
                                        const QString& title);

} // namespace fusion::capture
