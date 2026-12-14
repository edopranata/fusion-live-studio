#pragma once

#include "core/result.h"
#include "core/serial_executor.h"
#include "gstreamer/sample_hub.h"
#include "output/output_sink.h"

#include <QTimer>

#include <memory>
#include <mutex>

typedef struct _GstElement GstElement;
typedef struct _GstMessage GstMessage;

namespace fusion::media {

// Encoder pipeline of one output (stream or recording):
//
//   appsrc (program video) ─ queue ─ videoconvert ─ videoscale ─ caps ─ H.264 encoder
//                          ─ h264parse ─ queue ───────────────────────────────────┐
//   appsrc (master audio) ─ audioconvert ─ audioresample ─ caps ─┐                 ├ mux ─ sink
//   audiotestsrc (silence, live) ─────────────────────────────── audiomixer ─ AAC ─┘
//
// Program frames come from the video hub (GstProgramOutput::programId()), the master mix
// from the audio hub (GstAudioEngine::masterBusId()), on the producers' streaming threads;
// an ISO recording takes one input's samples instead (OutputConfig source ids).
// Their timestamps are mapped into this pipeline's running time (output::TimestampMapper),
// so both keep their spacing and A/V stay aligned to their arrival. The silent live source
// keeps the audio track continuous while the audio engine rebuilds.
//
// Containers and sinks: FLV → rtmp2sink (RTMP, RTMPS), MPEG-TS → srtsink (SRT),
// Matroska / MP4 → filesink, rolling MPEG-TS segments → splitmuxsink (instant replay).
// stop() sends end-of-stream so muxers finish the file (MP4 index, Matroska cues) before
// the pipeline is shut down.
//
// The video encoder is the first available of the hardware encoders (VideoToolbox,
// NVENC, Quick Sync, AMF, VA, Media Foundation) or x264, according to the choice.
// Frames are dropped (and counted) when the output cannot keep up for about a second.
//
// Threads: UI thread (this object), the output executor (state changes), the producers'
// streaming threads (pushing), and this pipeline's streaming threads.
// Properties set on a video encoder element for an output (name, value in string form),
// where the element has them. Streams get a constant bitrate on VideoToolbox.
[[nodiscard]] std::vector<std::pair<QString, QString>> videoEncoderSettings(const QString& factory,
                                                                            const output::OutputConfig& config);

class GstOutputSink final : public output::OutputSink {
    Q_OBJECT

public:
    GstOutputSink(SampleHub& videoHub, SampleHub& audioHub, QObject* parent = nullptr);
    ~GstOutputSink() override;

    void start(const output::OutputConfig& config) override;
    void stop() override;
    void stopBlocking(int timeoutMs) override;
    [[nodiscard]] output::SinkStats stats() const override;
    [[nodiscard]] qint64 runningTimeNs() const override;

    // Element factory used for the encoder choice, or an error if none is installed.
    [[nodiscard]] static core::Result<QString>
    selectVideoEncoder(application::VideoEncoderChoice choice);

    // Implementation details shared with the GStreamer callbacks (C functions).
    struct Shared;
    void handleBusMessage(GstMessage* message);
    void handleFirstBytes();

private:
    void teardown();
    void finishStopped();
    void failWith(const QString& message);

    SampleHub& m_videoHub;
    SampleHub& m_audioHub;
    SampleHub::ConsumerId m_videoConsumer = 0;
    SampleHub::ConsumerId m_audioConsumer = 0;
    core::SerialExecutor m_executor{"fusion-output"};
    GstElement* m_pipeline = nullptr;
    output::OutputConfig m_config;
    QString m_encoder;
    QTimer m_stopTimeout;

    mutable std::mutex m_sharedMutex;
    std::shared_ptr<Shared> m_shared;
    output::SinkStats m_finalStats; // guarded by m_sharedMutex
};

class GstOutputSinkFactory final : public output::OutputSinkFactory {
public:
    GstOutputSinkFactory(SampleHub& videoHub, SampleHub& audioHub)
        : m_videoHub(videoHub), m_audioHub(audioHub)
    {
    }
    [[nodiscard]] std::unique_ptr<output::OutputSink> create() override
    {
        return std::make_unique<GstOutputSink>(m_videoHub, m_audioHub);
    }

private:
    SampleHub& m_videoHub;
    SampleHub& m_audioHub;
};

} // namespace fusion::media
