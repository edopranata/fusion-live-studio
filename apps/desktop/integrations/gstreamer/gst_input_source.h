#pragma once

#include "application/input_definition.h"
#include "application/playlist.h"
#include "application/project.h"
#include "core/result.h"
#include "gstreamer/device_monitor.h"
#include "gstreamer/page_renderer.h"
#include "gstreamer/window_capture.h"
#include "guest/guest_server.h"
#include "inputs/input_source.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>

typedef struct _GstElement GstElement;
typedef struct _GstMessage GstMessage;

namespace fusion::core {
class SecretStore;
class SerialExecutor;
}

namespace fusion::media {

class SampleHub;

// InputSource backed by a GStreamer pipeline ending in an appsink.
//
// Threads:
// - UI thread: this object, status, frame delivery to sinks.
// - Pipeline executor (serial): all state changes and seeks, so they never block the UI
//   and never overtake each other.
// - GStreamer streaming threads: frame conversion (copy into QVideoFrame) and bus
//   messages, forwarded to the UI thread. Only the newest pending frame is kept, so a
//   slow UI drops frames instead of queueing them. Raw samples are also published to the
//   SampleHub (if any) on the streaming thread, for the program output and scenes.
// - Inputs with audio (application::hasAudio) also end in an audio appsink that publishes
//   interleaved F32 stereo samples to the audio SampleHub, for the audio engine. Audio
//   never passes the UI thread.
// - The replay input is a clip too: it plays part of a replay clip file (ReplayClip) at a
//   speed; below normal speed its audio is not published.
// - Video files are clips with a transport: they start paused on their first frame
//   (published like any frame, so Preview, Program and scenes show it) and play, pause
//   and seek on the pipeline executor. Without loop a clip stops on its last frame.
// - A camera can have the sound of an audio input (a capture device or a camera with a
//   microphone: settings audio_device_id / audio_device_name), opened in its pipeline.
// - NDI inputs receive a named source on the network (ndisrc); while the source is not
//   found or stops sending, the input is Disconnected and tries again every few seconds.
// - IP cameras play an RTSP URL (uridecodebin). The password is read from the credential
//   store (inputPasswordAccount) before each start and handed to rtspsrc; it is never
//   logged. An unreachable camera is Disconnected and tried again like an NDI source.
// - Browser inputs render a web page with a PageRenderer (UI thread) and push its frames
//   into an appsrc. A transparent page keeps its alpha (BGRA), so scenes can blend it as an
//   overlay; otherwise frames are converted like any input. While the page cannot be
//   loaded the input is Disconnected; the renderer tries again by itself.
// - Document inputs use the same way for the page of a PDF; frames have the shape of the page,
//   and another page (setting `page`) is drawn without a restart.
// - Remote guest inputs register their link (setting guest_token) with the GuestServer
//   while they run and wait for the guest (Disconnected). The guest's offer builds a
//   pipeline with webrtcbin; its streams are decoded like an IP camera's. When the guest
//   leaves, the connection is lost or the operator disconnects the guest, the pipeline goes
//   and the input waits again.
class GstInputSource : public inputs::InputSource, public guest::GuestEndpoint {
    Q_OBJECT

public:
    GstInputSource(application::InputDefinition definition, application::VideoFormat format,
                   DeviceMonitor* deviceMonitor, core::SerialExecutor& executor,
                   SampleHub* sampleHub = nullptr, SampleHub* audioHub = nullptr,
                   QObject* parent = nullptr);
    ~GstInputSource() override;

    void start() override;
    void stop() override;
    void stopBlocking() override;

    [[nodiscard]] bool hasPlayback() const override;
    // A video file or replay clip: its pipeline is paused and sought.
    [[nodiscard]] bool playsFile() const;
    // A credits roll or a slideshow: play, pause and seek go to its renderer.
    [[nodiscard]] bool transportInRenderer() const;
    void play() override;
    void pause() override;
    void seek(qint64 positionMs) override;
    bool updateDefinition(const application::InputDefinition& definition) override;
    void loadReplay(const inputs::ReplayClip& clip) override;
    void setPlaybackRate(double rate) override;

    // Credential store for IP camera passwords; without one the camera is opened without
    // a password. Not owned; must outlive this source.
    void setSecretStore(core::SecretStore* secrets) { m_secrets = secrets; }
    void setPageRendererFactory(PageRendererFactory factory) { m_pageRenderers = std::move(factory); }
    // Captures the windows of window inputs; not owned, must outlive this source.
    void setWindowCaptureSystem(WindowCaptureSystem* system) { m_windowSystem = system; }
    // Guest server of remote guest inputs; not owned, must outlive this source.
    void setGuestServer(guest::GuestServer* server) { m_guestServer = server; }
    void disconnectGuest() override;
    void offerFromGuest(const QString& sdp, const QString& guestName, AnswerCallback done) override;
    [[nodiscard]] bool guestSessionLive(const QString& session) const override;
    [[nodiscard]] bool guestCallActive() const override;
    [[nodiscard]] bool guestOnAir() const override { return m_onAir; }
    void guestLeft(const QString& session) override;
    void setOnAir(bool onAir) override { m_onAir = onAir; }
    [[nodiscard]] QString guestName() const override;
    // Audio inputs, for the sound of a camera (setting audio_device_id); not owned.
    void setAudioMonitor(DeviceMonitor* monitor);
    // NDI discovery (Kind::NdiSource), for NDI inputs: while their source is offline no
    // receiver is built for it, and the input connects as soon as discovery lists the
    // source again. Started by the input when it loses its source.
    void setNdiMonitor(DeviceMonitor* monitor);
    void reload() override;
    void interact(QEvent& event) override;
    void pageCommand(PageCommand command) override;
    void textCommand(TextCommand command) override;

    // Implementation details shared with the GStreamer callbacks (C functions).
    // handleFrame / handleBusMessage run on this object's thread.
    struct Bridge;
    // Told by the page while starting; stays when the input runs.
    [[nodiscard]] QString pageProblem() const;
    // Cameras: the running mode sends JPEG pictures (MJPEG), decoded here.
    [[nodiscard]] bool decodesJpeg() const { return m_decodesJpeg; }
    void handleFrame(const QVideoFrame& frame);
    void handleSteadySound();
    void handleBusMessage(GstMessage* message);
    // Playlist: the file prepared to follow is heard now.
    void onTrackStarted();

protected:
    void applyFrozen(bool frozen) override;

private:
    struct Pipeline {
        GstElement* pipeline = nullptr;  // floating reference, sunk by start()
        GstElement* appSink = nullptr;   // video; borrowed (owned by pipeline), null for audio-only
        GstElement* audioSink = nullptr; // audio; borrowed, null without audio
        GstElement* pageSrc = nullptr;   // browser, window: appsrc for the frames; borrowed
        GstElement* soundSrc = nullptr;  // window or web page with sound: appsrc for the sound; borrowed
        GstElement* busSoundSrc = nullptr; // visualizer: appsrc for the bus's sound from the audio hub; borrowed
        GstElement* webrtc = nullptr;      // remote guest: webrtcbin; borrowed
        GstElement* returnVideoSrc = nullptr; // remote guest: appsrc of Program sent back; borrowed, or null
        GstElement* returnAudioSrc = nullptr; // remote guest: appsrc of its mix-minus; borrowed, or null
    };

    // Adds an appsrc for sound the application pushes (soundSrc) and its audio tail.
    [[nodiscard]] bool addSoundSource(Pipeline& built);

    [[nodiscard]] core::Result<Pipeline> buildPipeline();
    [[nodiscard]] core::Result<Pipeline> buildTestPattern();
    [[nodiscard]] core::Result<Pipeline> buildCamera();
    // The camera's sound (setting audio_device_id) added to its pipeline: the audio appsink,
    // or null without sound.
    [[nodiscard]] GstElement* addCameraSound(GstBin* bin);
    [[nodiscard]] core::Result<Pipeline> buildVideoFile(const QString& path);
    // Frame rate kept by videorate (the visualizer input: one stream of the bus's sound) or
    // by FramePace (playbin's vis branch, whose next file starts again at 0 without a flush).
    enum class FrameRateKeeper { Videorate, Pace };
    [[nodiscard]] GstElement* makeSoundPictureBin(FrameRateKeeper keeper) const;
    [[nodiscard]] core::Result<Pipeline> buildVisualizer();
    void followBusSound(GstElement* busSoundSrc); // audio hub → the visualizer's appsrc
    void stopBusSound();
    // Remote guest: the branches that send Program and the guest's mix-minus back to it
    // (as far as its offer takes them).
    [[nodiscard]] bool addGuestReturn(GstBin* bin, GstElement* webrtc, Pipeline& built);
    void followGuestReturn(const Pipeline& built); // hubs → the return appsrcs
    void stopGuestReturn();
    void applySoundPicture(); // the definition's SoundPicture to the running picture
    [[nodiscard]] core::Result<Pipeline> buildImage();
    [[nodiscard]] core::Result<Pipeline> buildAudioDevice();
    [[nodiscard]] core::Result<Pipeline> buildNdi();
    [[nodiscard]] core::Result<Pipeline> buildIpCamera();
    [[nodiscard]] core::Result<Pipeline> buildBrowser();
    [[nodiscard]] core::Result<Pipeline> buildWindow();
    [[nodiscard]] core::Result<Pipeline> buildRemoteGuest();
    // Remote guest: registers the link and waits for the guest; answers the guest's offer
    // (pipeline executor); ends the call and waits again (or not, when stopped).
    void waitForGuest();
    void answerGuest();
    void checkGuestAnswer(const QString& answerSdp) const;
    void endGuestCall(const QString& reason);
    void unregisterGuest();
    void onGuestConnection(int state); // GuestConnection, from webrtcbin
    void startWindowCapture();
    void startPageRenderer();
    void pushPageFrame(const QImage& frame);
    void onRollChanged(qint64 positionMs, qint64 durationMs, bool ended);
    void pushOpaquePage(const QImage& frame);
    [[nodiscard]] bool retriesWhenUnavailable() const;
    // IP camera or NDI source lost (error or end of its stream): tries again 3 times every
    // 3 s, then every 30 s ("offline") until it is back or Reconnect starts it again.
    void retryNetworkSource(const QString& reason);
    void watchNdiDiscovery();
    // An offline NDI source that discovery does not list: the next try waits for it.
    [[nodiscard]] bool waitsForNdiSource() const;
    void onNdiSourceAdded(const MediaDevice& device);

    void teardown(bool blocking);
    // Camera opened once for several inputs: its key (device id, else name), following an
    // input that has it open, leaving it, handing it on when this input lets it go.
    [[nodiscard]] QString cameraKey() const;
    bool followSharedCamera();
    void unfollowSharedCamera();
    void releaseSharedCamera();
    void restartAfterSharedCamera();
    void postState(int state);
    void updatePosition();
    // Playlist: the cursor moved to the first playable file from where it is (moving with
    // move while the file is missing); none if no file of the list is there.
    template <typename Move>
    [[nodiscard]] std::optional<application::PlaylistCursor> playable(application::PlaylistCursor cursor,
                                                                      Move move) const;
    // Playlist: prepares the file that follows the playing one (m_playlistNext and the
    // bridge's next address).
    void preparePlaylistNext();
    // Playlist: plays the cursor's file at once (previous, next, from the start).
    void selectTrack(const application::PlaylistCursor& cursor, bool play);
    // Playlist: track number, count and name in the playback state; position 0 for a new file.
    void showTrack(bool newFile);
    void checkCameraPicture();
    // Remembers that the chosen mode's size gives at most maxFps (frames per second).
    void markCaptureModeSlow(double maxFps);
    void onDeviceAdded(const MediaDevice& device);
    // Camera inputs: the camera's sound device listed after the camera was opened without it.
    void onAudioDeviceAdded(const MediaDevice& device);
    void onAudioDeviceRemoved(const MediaDevice& device);
    void onDeviceRemoved(const MediaDevice& device);
    [[nodiscard]] bool matchesDevice(const MediaDevice& device) const;
    [[nodiscard]] bool usesDevice() const;

    application::InputDefinition m_definition;
    application::VideoFormat m_format;
    QPointer<DeviceMonitor> m_deviceMonitor; // cameras or audio inputs, by input type
    QPointer<DeviceMonitor> m_audioMonitor;  // camera inputs: the sound of the camera
    QPointer<DeviceMonitor> m_ndiMonitor;    // NDI inputs: discovery of their source
    int m_ndiUnlistedTries = 0;              // slow tries skipped while discovery missed the source
    // The camera was opened without its sound because its sound device was not listed (at
    // the start the cameras can be listed before the audio inputs).
    bool m_soundWaiting = false;
    bool m_deviceBusy = false;               // camera open in another application (retried)
    core::SerialExecutor& m_executor;
    SampleHub* m_sampleHub = nullptr;
    SampleHub* m_audioHub = nullptr;
    GstElement* m_pipeline = nullptr;
    std::shared_ptr<Bridge> m_bridge;
    // Camera shared with another input that opened it (see Bridge::followers): its bridge.
    std::shared_ptr<Bridge> m_following;
    std::optional<MediaDevice> m_device;
    bool m_wantRunning = false;
    QTimer m_positionTimer; // while a clip plays
    QTimer m_retryTimer;    // NDI, IP camera: tries again while the source is not reachable
    // Cameras: starts the camera again when its picture stops (an HDMI capture device that
    // loses the signal freezes) or never comes.
    QTimer m_stallTimer;
    QElapsedTimer m_sinceFrame; // since the last frame, or since the start
    bool m_framesSeen = false;  // a frame came since the start
    int m_stallRestarts = 0;    // restarts in a row without a frame (longer waits)
    int m_captureChoice = 0;    // cameras: which of the capture modes (0 = best; see cameraCapsChoices)
    bool m_lastCaptureChoice = true;
    double m_captureFps = 0.0;  // frame rate of the chosen mode, 0 if open
    QString m_captureSize;      // size of the chosen mode, "1920x1080" ("1920x1080 MJPEG")
    bool m_decodesJpeg = false; // cameras: the chosen mode sends JPEG pictures (MJPEG)
    int m_networkRetries = 0;   // IP cameras, NDI: tries since the last picture (or Reconnect)
    int m_errorRetries = 0;     // cameras, audio devices: tries after an error, until a picture
    bool m_modeProven = false;  // the camera ran at its mode's rate for a whole check window
    bool m_slowWarned = false;  // logged that a proven mode slowed down
    QElapsedTimer m_rateWindow; // frame rate check
    quint64 m_rateWindowSamples = 0;
    core::SecretStore* m_secrets = nullptr;
    WindowCaptureSystem* m_windowSystem = nullptr;
    std::unique_ptr<WindowCapturer> m_windowCapturer; // window input, while running
    int m_soundJitterMs = 0; // PageRenderer::soundJitterChanged; kept for a new bridge
    GstElement* m_soundSrc = nullptr;                 // window input: owned reference
    quint64 m_busSoundConsumer = 0;                    // visualizer: audio hub consumer; 0: none
    quint64 m_returnVideoConsumer = 0; // remote guest: video hub consumer (Program); 0: none
    quint64 m_returnAudioConsumer = 0; // remote guest: audio hub consumer (mix-minus); 0: none
    QPointer<guest::GuestServer> m_guestServer;        // remote guest
    QString m_guestToken;      // remote guest: the token registered with the server; empty: none
    QString m_guestSession;    // the guest's call (offer taken); empty: waiting
    QByteArray m_guestOffer;   // the guest's offer, until the call ends
    QString m_guestName;       // as the guest entered it (may be empty)
    AnswerCallback m_guestAnswer; // the guest's page waits for the answer
    bool m_guestConnected = false; // the guest's connection was up
    bool m_onAir = false;          // told by the PlaybackDirector (remote guest: its page shows it)
    GstElement* m_webrtc = nullptr; // remote guest: webrtcbin while the call runs (owned reference)
    QTimer m_guestLostTimer;   // the guest's connection dropped: ends the call unless it comes back
    struct WindowFeed;
    std::shared_ptr<WindowFeed> m_windowFeed; // window input: shared with the capture thread
    QTimer m_windowRepeatTimer;               // repeats the picture of a still window
    PageRendererFactory m_pageRenderers;
    std::unique_ptr<PageRenderer> m_pageRenderer; // browser input, while running
    GstElement* m_pageSrc = nullptr;              // browser input: appsrc (owned reference)
    // Fixed while the page renderer runs; pushPageFrame uses them on its thread.
    QSize m_pageSize; // empty: frames of any size (documents)
    bool m_pageOpaque = false;
    QSize m_pageFrameSize; // only used by pushPageFrame: size of the caps of m_pageSrc
    bool m_readingPassword = false; // IP camera: waiting for the credential store
    bool m_passwordReady = false;   // IP camera: m_password holds the stored password
    QString m_password;             // IP camera; never logged
    bool m_seekBeforePlay = false; // the clip ended: play() starts from the beginning
    // Playlist: the file playing, and the cursor at the file prepared to follow it without a
    // gap (given to playbin on "about-to-finish"); none at the end of a list that does not loop.
    application::PlaylistCursor m_playlist;
    std::optional<application::PlaylistCursor> m_playlistNext;
    std::optional<inputs::ReplayClip> m_replay; // replay input: the loaded clip

    // Seeks a clip to a position of its transport (replay: relative to the clip start,
    // with the clip's speed and end). Runs on the pipeline executor.
    [[nodiscard]] std::function<void(GstElement*)> seekTask(qint64 positionMs) const;
};

} // namespace fusion::media
