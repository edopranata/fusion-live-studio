#pragma once

#include "core/result.h"

#include <QList>
#include <QObject>
#include <QSize>
#include <QString>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

namespace fusion::media {

// A window of another application, for the window picker.
struct CapturableWindow {
    QString app;     // bundle id: what an input stores
    QString appName; // for people
    QString title;
    QSize size;
};

// Captures one window of another application, also while other windows cover it. The
// GStreamer side only sees this interface; the implementation for macOS (ScreenCaptureKit)
// lives in integrations/capture. UI thread, except for the two handlers.
class WindowCapturer : public QObject {
    Q_OBJECT

public:
    // NV12, BT.709 limited range; valid during the call only.
    struct Picture {
        const std::uint8_t* luma = nullptr;
        const std::uint8_t* chroma = nullptr;
        std::size_t lumaStride = 0;
        std::size_t chromaStride = 0;
        int width = 0;
        int height = 0;
    };
    // Called on a capture thread, only between start() and the return of stop(). Pictures
    // come when the window changes; its size may change too. Sound: 48 kHz stereo, interleaved.
    using PictureHandler = std::function<void(const Picture& picture)>;
    using SoundHandler = std::function<void(const float* samples, int frames)>;

    using QObject::QObject;
    ~WindowCapturer() override = default;

    virtual void start(PictureHandler pictures, SoundHandler sound) = 0;
    virtual void stop() = 0;

signals:
    // The window is not there (any more) or may not be captured. The capturer has stopped.
    void failed(const QString& message);
};

// What to capture. app and title name the window; see application::matchesWindow.
struct WindowCaptureRequest {
    QString app;
    QString title;
    QSize maxSize; // pictures are scaled down to fit
    int fps = 30;
    bool sound = false;
    bool cursor = false;
};

class WindowCaptureSystem {
public:
    using WindowList = std::function<void(core::Result<QList<CapturableWindow>>)>;

    virtual ~WindowCaptureSystem() = default;
    [[nodiscard]] virtual std::unique_ptr<WindowCapturer> create(const WindowCaptureRequest& request) = 0;
    // Asks for the system's permission if necessary, so call it on the user's request only.
    // Answers on the UI thread.
    virtual void listWindows(WindowList done) = 0;
};

} // namespace fusion::media
