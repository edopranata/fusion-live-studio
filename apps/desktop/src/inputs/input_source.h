#pragma once

#include "application/input_definition.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QRectF>
#include <QString>
#include <QTimer>
#include <QUuid>
#include <QVideoFrame>

class QEvent;
class QVideoSink;

namespace fusion::inputs {

enum class InputStatus {
    Stopped,      // Not running (disabled, or playback finished).
    Starting,     // Pipeline is being started.
    Running,      // Producing frames.
    Disconnected, // Device is unplugged; restarts automatically when it returns.
    Error,        // Failed; see statusMessage(). Use reconnect to retry.
};

[[nodiscard]] QString inputStatusName(InputStatus status);

// Transport of a clip (video file), and the length of a document. Live sources have none.
struct PlaybackState {
    bool playing = false;
    bool ended = false;       // stopped on the last frame (end without loop)
    qint64 positionMs = 0;
    qint64 durationMs = 0;    // 0 while unknown
    int pageCount = 0;        // document input: number of pages, 0 while unknown; slideshow: pictures; playlist: files
    int page = 0;             // slideshow: the picture shown, from 1; playlist: the file playing; 0 while unknown
    QString title;            // playlist: name of the file playing

    bool operator==(const PlaybackState&) const = default;
};

// What the replay input plays: part of a clip file cut from the replay buffer, at a speed.
// Positions of the replay input's transport are relative to startMs.
struct ReplayClip {
    QString path;
    qint64 startMs = 0; // in the file
    qint64 endMs = 0;   // in the file; 0 plays to the end
    double rate = 1.0;  // 1.0 normal speed; below 1 slow motion (audio is muted)

    bool operator==(const ReplayClip&) const = default;
};

// Runtime counterpart of an InputDefinition: produces video frames.
//
// Lives on the thread that created it (the UI thread). Implementations may produce frames
// on any thread but must call deliverFrame() / setStatus() on the object's own thread.
// Frames are delivered to every attached QVideoSink; QVideoFrame is implicitly shared,
// so fan-out does not copy pixel data.
class InputSource : public QObject {
    Q_OBJECT

public:
    explicit InputSource(QUuid inputId, QObject* parent = nullptr);
    ~InputSource() override;

    // Starts producing frames. Must not block; progress is reported through status.
    virtual void start() = 0;
    // Stops producing frames. Must not block.
    virtual void stop() = 0;
    // Stops and releases all resources before returning. Used at application shutdown.
    virtual void stopBlocking() { stop(); }

    [[nodiscard]] const QUuid& inputId() const { return m_inputId; }
    [[nodiscard]] InputStatus status() const { return m_status; }
    [[nodiscard]] const QString& statusMessage() const { return m_statusMessage; }
    [[nodiscard]] const QVideoFrame& lastFrame() const { return m_lastFrame; }
    [[nodiscard]] quint64 frameCount() const { return m_frameCount; }

    // Clip transport (application::hasPlayback). A clip starts paused on its first frame.
    // Calls on sources without playback are ignored. None of them block.
    [[nodiscard]] virtual bool hasPlayback() const { return false; }
    virtual void play() {}
    virtual void pause() {}
    virtual void seek(qint64 positionMs) { Q_UNUSED(positionMs) }
    // Pauses and returns to the first frame.
    void rewind()
    {
        pause();
        seek(0);
    }
    [[nodiscard]] const PlaybackState& playback() const { return m_playback; }

    // Replay input only: loads a clip (shown paused on its first frame), or changes the
    // playback speed, also while playing. Ignored by other sources.
    virtual void loadReplay(const ReplayClip& clip) { Q_UNUSED(clip) }
    virtual void setPlaybackRate(double rate) { Q_UNUSED(rate) }
    // Loads the source again where that means something (a browser input's page).
    virtual void reload() {}
    // Frozen on air (switcher::Switcher::setHeld holds the picture on Program): the input's
    // sound is kept out of the mix meanwhile; its pictures go on to its tile and Preview.
    // Not saved: a new source starts unfrozen.
    void setFrozen(bool frozen);
    [[nodiscard]] bool frozen() const { return m_frozen; }
    // Operating a browser input's page. The event is a mouse, wheel, key, focus or leave
    // event; positions are in page pixels (the size of the input's frames).
    virtual void interact(QEvent& event) { Q_UNUSED(event) }
    // Remote guest inputs: ends the guest's call (the input waits for the guest again).
    virtual void disconnectGuest() {}
    // Whether the input is on air now (Program, a visible layer, a running transition); told
    // by the PlaybackDirector. A remote guest's page shows it.
    virtual void setOnAir(bool onAir) { Q_UNUSED(onAir) }
    // Remote guest inputs: the name the guest entered (may be empty). Not part of the status
    // message, which is logged: a name a person typed stays out of the log.
    [[nodiscard]] virtual QString guestName() const { return {}; }
    enum class PageCommand { Back, Forward, Home /* the input's own address */ };
    virtual void pageCommand(PageCommand command) { Q_UNUSED(command) }
    // Text inputs: timer and countdown, and the animated way in and out.
    enum class TextCommand { Start, Pause, Reset, Show, Hide };
    virtual void textCommand(TextCommand command) { Q_UNUSED(command) }

    // Text inputs: where the text's box is, in fractions of the picture; empty while unknown.
    [[nodiscard]] const QRectF& contentBox() const { return m_contentBox; }

    // Applies a changed definition (same id and type) without restarting, if the source
    // can: e.g. a clip's loop and auto-play options. Returns false if it must be recreated.
    virtual bool updateDefinition(const application::InputDefinition& definition)
    {
        Q_UNUSED(definition)
        return false;
    }

    // Attaches a sink; it immediately receives the last frame, if any. A thumbnail sink gets
    // at most thumbnailFps() frames a second, but always the newest one in the end.
    enum class SinkKind { Full, Thumbnail };
    void addVideoSink(QVideoSink* sink, SinkKind kind = SinkKind::Full);
    void removeVideoSink(QVideoSink* sink);
    // Frames a second for thumbnail sinks (the tiles of the Inputs panel), 1 to 30.
    void setThumbnailFps(int fps);
    [[nodiscard]] int thumbnailFps() const { return 1000 / m_thumbnailTimer.interval(); }

signals:
    void statusChanged();
    void frameDelivered();
    void playbackChanged();

protected:
    void setStatus(InputStatus status, const QString& message = {});
    void deliverFrame(const QVideoFrame& frame);
    void setPlayback(const PlaybackState& playback);
    void setContentBox(const QRectF& box) { m_contentBox = box; }
    // Frozen: stop handing the source's sound on.
    virtual void applyFrozen(bool frozen) { Q_UNUSED(frozen) }

private:
    QUuid m_inputId;
    InputStatus m_status = InputStatus::Stopped;
    QString m_statusMessage;
    QVideoFrame m_lastFrame;
    quint64 m_frameCount = 0;
    PlaybackState m_playback;
    QRectF m_contentBox;
    bool m_frozen = false;
    void deliverThumbnails();

    QList<QPointer<QVideoSink>> m_sinks;
    QList<QPointer<QVideoSink>> m_thumbnailSinks;
    QTimer m_thumbnailTimer; // running: thumbnails have just been delivered
    bool m_thumbnailsStale = false;
};

// Uploading full-size pictures of every input for small tiles is expensive: tiles get at
// most this many frames a second, unless the application settings choose fewer.
inline constexpr int kThumbnailFps = 15;

} // namespace fusion::inputs
