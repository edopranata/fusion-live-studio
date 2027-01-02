#pragma once

#include "audio/stream_mixer.h"
#include "browser/page_sound_server.h"
#include "gstreamer/page_renderer.h"

#include <QElapsedTimer>
#include <QImage>
#include <QPointer>
#include <QPointingDevice>
#include <QSet>
#include <QSize>
#include <QTimer>

#include <atomic>
#include <memory>
#include <mutex>

class QQmlEngine;
class QQuickItem;
class QQuickWindow;

namespace fusion::browser {

// Call before the QGuiApplication is created (Qt WebEngine needs it to share graphics
// contexts and set up its processes).
void initializeBeforeApplication();

// Renders a browser input's page with Qt WebEngine (Chromium) for a GstInputSource.
//
// The page lives in a QQuickWindow that never becomes a window of the system: a
// QQuickRenderControl renders it into a texture that a timer reads back at the input's
// frame rate (PageSurface). The graphics device stays the same for the life of the page.
// This matters: QQuickWindow::grabWindow of a hidden window builds a new device for every
// grab, which Qt WebEngine answered with empty pictures and, in the end, a crash.
//
// With Qt Quick's software renderer (offscreen platform, machines without a GPU) there is
// no render control for Qt WebEngine; then the window is shown outside every screen,
// transparent and without input, and grabbed, which is cheap there.
//
// - Page size is in CSS pixels; on high-density screens the window is smaller and the
//   page zoomed out, so the grabbed frame has the page size in device pixels.
// - Transparent pages: the window and the page background are transparent, and the body
//   background is cleared with CSS (like other live production tools); frames keep alpha.
// - Custom CSS is added after every load. The page is muted. With the page's sound
//   (browser inputs, setting page_audio), page_sound.js captures it inside the page and
//   sends it to a PageSoundServer of the renderer (a WebSocket on its own thread), or as
//   console messages where the site does not allow that; it leaves as soundReady, on the
//   server's thread or the UI thread.
// - The operator can use the page (interact): events go straight to the hidden window, so
//   neither the cursor nor the size of the control window reaches the frames. Links that
//   ask for a new window open in the page itself; there is no context menu.
// - A text input loads the template text_page.html; text and look change through
//   updateInput. A still text is only grabbed when it changed and once a second.
// - A grab without any page in it (before the first picture) is dropped; the last picture
//   stays.
// - A page that fails to load is loaded again every 5 seconds.
// The URL is never logged in full (access tokens); see application::browserUrlForLog.
class WebPageRenderer final : public media::PageRenderer {
    Q_OBJECT

public:
    WebPageRenderer(QQmlEngine& engine, application::InputDefinition input, QSize pageSize, int fps,
                    QObject* parent = nullptr);
    ~WebPageRenderer() override;

    void start() override;
    void stop() override;
    void reload() override;
    void interact(QEvent& event) override;
    void pageCommand(inputs::InputSource::PageCommand command) override;
    void updateInput(const application::InputDefinition& input) override;
    void textCommand(inputs::InputSource::TextCommand command) override;
    void textSeek(qint64 positionMs) override;

    [[nodiscard]] QSize pageSize() const { return m_pageSize; }

private slots:
    void onLoadFinished(bool ok, const QString& error);
    void onTitleChanged();
    void onSoundBlock(const QString& message);

private:
    void grab();
    void applyCss();
    void loadPage();
    void runScript(const QString& script);
    void applyText();
    void onFirstPicture();
    void sendToPage(QEvent&& event);
    // A block of the page's sound from either way; any thread.
    void deliverSound(const QString& stream, const float* samples, std::size_t frames);

    QQmlEngine& m_engine;
    application::InputDefinition m_input;
    QSize m_pageSize;
    int m_fps = 30;
    struct PageSurface;
    std::unique_ptr<PageSurface> m_surface; // null: software renderer, see above
    std::unique_ptr<QQuickWindow> m_window;
    QPointer<QQuickItem> m_view;
    // Own device for forwarded events: the control window is still handling the same click
    // with the system mouse, and Qt keeps the grab state per device.
    QPointingDevice m_mouse;
    QTimer m_frameTimer;
    QTimer m_retryTimer;
    bool m_loaded = false;
    // Text inputs: the page says in its title whether the picture moves, and where its box is.
    bool m_moving = true;
    bool m_pictured = false; // something of the page has been seen since it was loaded
    // The page's sound is passed on (from its first picture); read on the sound threads.
    std::atomic<bool> m_soundOpen{false};
    QElapsedTimer m_sinceLoad;
    QElapsedTimer m_sinceChange;
    QElapsedTimer m_sinceGrab;
    qreal m_dpr = 1.0; // page pixels per window unit
    std::mutex m_soundMutex;
    audio::StreamMixer m_soundMixer; // the page's frames each send their own sound; m_soundMutex
    std::unique_ptr<PageSoundServer> m_soundServer; // with the page's sound
    bool m_consoleSoundLogged = false;
    QSet<QString> m_soundWays; // ways of sending the page's sound already logged
    // Credits: rolling, and a seek asked before the page was loaded (-1: none).
    bool m_rolling = false;
    qint64 m_rollSeekMs = -1;
};

// Creates WebPageRenderers; shares one QML engine among them. Use from the UI thread.
class WebPageRendererFactory {
public:
    WebPageRendererFactory();
    ~WebPageRendererFactory();

    [[nodiscard]] media::PageRendererFactory function();

private:
    std::unique_ptr<QQmlEngine> m_engine;
};

} // namespace fusion::browser
