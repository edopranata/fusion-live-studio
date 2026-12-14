#pragma once

#include "gstreamer/window_capture.h"

namespace fusion::capture {

// Captures windows with ScreenCaptureKit (macOS 13 and later). Needs the user's permission
// (System Settings › Privacy & Security › Screen & System Audio Recording); it is only asked
// for by listWindows, never by starting an input of an opened project.
class ScreenCaptureKit final : public media::WindowCaptureSystem {
public:
    [[nodiscard]] std::unique_ptr<media::WindowCapturer> create(const media::WindowCaptureRequest& request) override;
    void listWindows(WindowList done) override;
};

} // namespace fusion::capture
