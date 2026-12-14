#pragma once

#include "application/output_settings.h"
#include "application/project.h"

#include <QObject>
#include <QString>
#include <QUuid>

#include <cstdint>
#include <memory>
#include <optional>

namespace fusion::output {

// Container of an encoded output.
enum class Container {
    Flv,      // RTMP / RTMPS
    MpegTs,   // SRT
    Matroska, // recording (.mkv)
    Mp4,      // recording (.mp4)
    // Rolling MPEG-TS segments (instant replay buffer). target is a file pattern with one
    // printf-style %05d for the segment number; old segments are deleted.
    SegmentedTs,
    // NDI on the local network, uncompressed (no encoder). target is the NDI source name.
    Ndi,
};

// What one output does: encode the program video and the master audio (or one
// input's video and audio, for ISO recording), mux them and send the result to a URL or a
// file.
struct OutputConfig {
    QString name; // "stream" or "recording", for logs
    application::VideoFormat video;
    int audioSampleRate = 48000;
    application::VideoEncoderChoice encoder = application::VideoEncoderChoice::Auto;
    int videoBitrateKbps = 6000;
    int audioBitrateKbps = 160;
    int keyframeIntervalSec = 2;
    Container container = Container::Matroska;
    // Stream URL (contains the stream key) or file path. Never log it: use displayTarget.
    QString target;
    QString displayTarget;
    // Video source: null for the program output, else an input id.
    QUuid videoSourceId;
    // Audio source: unset for the master mix, an input id, or a null id for silence.
    std::optional<QUuid> audioSourceId;
    // SegmentedTs only: length of one segment and how many are kept on disk.
    int segmentSeconds = 2;
    int maxSegments = 32;
};

enum class SinkState {
    Stopped,
    Starting, // pipeline starting, no data has left the muxer yet
    Running,  // data is being written / sent
    Stopping, // finishing the file or the connection
    Failed,
};

[[nodiscard]] QString sinkStateName(SinkState state);

struct SinkStats {
    std::uint64_t bytesWritten = 0;  // bytes that left the muxer
    std::uint64_t videoFrames = 0;   // frames handed to the encoder
    std::uint64_t droppedFrames = 0; // frames dropped because the output could not keep up
    QString videoEncoder;            // element actually used, e.g. "vtenc_h264_hw"
};

// One encoder pipeline (stream or recording). Implemented with GStreamer in
// integrations/gstreamer; tests use a fake. All methods are called on the UI thread;
// stateChanged() is emitted there.
class OutputSink : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;

    // Starts encoding with the configuration. Ends in Running, or Failed with an error.
    virtual void start(const OutputConfig& config) = 0;
    // Finishes the output cleanly (writes the file index, closes the connection), then
    // goes to Stopped.
    virtual void stop() = 0;
    // Like stop(), but waits until the output is finished or the timeout has passed.
    // Used when the application quits.
    virtual void stopBlocking(int timeoutMs) = 0;

    [[nodiscard]] virtual SinkStats stats() const = 0;
    // Running time of the encoder now, in the time base of segmentOpened(); -1 when not
    // running. Thread: UI.
    [[nodiscard]] virtual qint64 runningTimeNs() const { return -1; }

    [[nodiscard]] SinkState state() const { return m_state; }
    // User-facing description of the last failure.
    [[nodiscard]] const QString& lastError() const { return m_lastError; }

signals:
    void stateChanged(fusion::output::SinkState state);
    // SegmentedTs: a new segment file was opened; its first frame is at startNs (running
    // time, see runningTimeNs()).
    void segmentOpened(const QString& path, qint64 startNs);

protected:
    void setState(SinkState state, const QString& error = {});

private:
    SinkState m_state = SinkState::Stopped;
    QString m_lastError;
};

class OutputSinkFactory {
public:
    virtual ~OutputSinkFactory() = default;
    [[nodiscard]] virtual std::unique_ptr<OutputSink> create() = 0;
};

} // namespace fusion::output
