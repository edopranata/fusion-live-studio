#include "gstreamer/gst_audio_engine.h"
#include "gstreamer/gst_output_sink.h"
#include "gstreamer/gst_program_output.h"
#include "gstreamer/gst_remuxer.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/sample_hub.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QSignalSpy>
#include <QProcess>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>

#include <gst/app/gstappsink.h>
#include <gst/gst.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <iostream>

using namespace fusion;
using output::Container;
using output::SinkState;

namespace {

constexpr int kTimeoutMs = 15000;

bool hasElement(const char* name)
{
    GstElementFactory* factory = gst_element_factory_find(name);
    if (factory) {
        gst_object_unref(factory);
    }
    return factory != nullptr;
}

// Publishes a live test pattern as the program and a live tone as the master mix, like
// the program output and the audio engine do.
class Producers {
public:
    Producers(media::SampleHub& videoHub, media::SampleHub& audioHub,
              const QUuid& videoId = media::GstProgramOutput::programId(),
              const QUuid& audioId = media::GstAudioEngine::masterBusId())
    {
        m_video = launch("videotestsrc is-live=true pattern=ball ! "
                         "video/x-raw,format=NV12,width=320,height=180,framerate=30/1 ! "
                         "appsink name=out sync=false",
                         &videoHub, videoId, true);
        m_audio = launch("audiotestsrc is-live=true freq=1000 samplesperbuffer=480 ! "
                         "audio/x-raw,format=F32LE,layout=interleaved,channels=2,rate=48000 ! "
                         "appsink name=out sync=false",
                         &audioHub, audioId, false);
    }
    ~Producers()
    {
        for (GstElement* pipeline : {m_video, m_audio}) {
            if (pipeline) {
                gst_element_set_state(pipeline, GST_STATE_NULL);
                gst_object_unref(pipeline);
            }
        }
        delete m_videoTarget;
        delete m_audioTarget;
    }

    // No more video from now on (a stalled source or encoder); the audio goes on.
    void pauseVideo()
    {
        if (m_video) {
            gst_element_set_state(m_video, GST_STATE_PAUSED);
        }
    }

private:
    struct Target {
        media::SampleHub* hub;
        QUuid id;
    };

    static GstFlowReturn onSample(GstAppSink* sink, gpointer data)
    {
        auto* target = static_cast<Target*>(data);
        GstSample* sample = gst_app_sink_pull_sample(sink);
        if (sample) {
            target->hub->publish(target->id, sample);
            gst_sample_unref(sample);
        }
        return GST_FLOW_OK;
    }

    GstElement* launch(const char* description, media::SampleHub* hub, const QUuid& id, bool video)
    {
        GError* error = nullptr;
        GstElement* pipeline = gst_parse_launch(description, &error);
        if (!pipeline) {
            g_clear_error(&error);
            return nullptr;
        }
        auto* target = new Target{hub, id};
        (video ? m_videoTarget : m_audioTarget) = target;
        GstElement* sink = gst_bin_get_by_name(GST_BIN(pipeline), "out");
        GstAppSinkCallbacks callbacks{};
        callbacks.new_sample = &Producers::onSample;
        gst_app_sink_set_callbacks(GST_APP_SINK(sink), &callbacks, target, nullptr);
        gst_object_unref(sink);
        gst_element_set_state(pipeline, GST_STATE_PLAYING);
        return pipeline;
    }

    GstElement* m_video = nullptr;
    GstElement* m_audio = nullptr;
    Target* m_videoTarget = nullptr;
    Target* m_audioTarget = nullptr;
};

struct Playback {
    bool reachedEnd = false;
    QString error;
    int videoFrames = 0;
    int audioBuffers = 0;
    gint64 durationNs = -1;
    // Stream time of the first buffer and end of the last buffer of each track.
    gint64 videoStart = -1;
    gint64 videoEnd = -1;
    gint64 audioStart = -1;
    gint64 audioEnd = -1;
};

void countHandoff(GstElement*, GstBuffer*, GstPad*, gpointer data)
{
    static_cast<std::atomic<int>*>(data)->fetch_add(1);
}

struct TrackSpan {
    std::atomic<int> buffers{0};
    std::atomic<gint64> start{-1};
    std::atomic<gint64> end{-1};
};

void recordSpan(GstElement*, GstBuffer* buffer, GstPad*, gpointer data)
{
    auto* span = static_cast<TrackSpan*>(data);
    span->buffers.fetch_add(1);
    if (!GST_BUFFER_PTS_IS_VALID(buffer)) {
        return;
    }
    const auto pts = static_cast<gint64>(GST_BUFFER_PTS(buffer));
    gint64 expected = -1;
    span->start.compare_exchange_strong(expected, pts);
    const gint64 duration = GST_BUFFER_DURATION_IS_VALID(buffer) ? static_cast<gint64>(GST_BUFFER_DURATION(buffer)) : 0;
    span->end.store(std::max(span->end.load(), pts + duration));
}

// Decodes the whole file as fast as possible, counting decoded video frames and audio
// buffers.
Playback play(const QString& path)
{
    Playback result;
    const QString description = QStringLiteral(
        "filesrc location=\"%1\" ! decodebin name=d "
        "d. ! queue ! videoconvert ! fakesink name=v sync=false signal-handoffs=true "
        "d. ! queue ! audioconvert ! fakesink name=a sync=false signal-handoffs=true")
                                    .arg(path);
    GError* error = nullptr;
    GstElement* pipeline = gst_parse_launch(description.toUtf8().constData(), &error);
    if (!pipeline) {
        result.error = QString::fromUtf8(error ? error->message : "parse failed");
        g_clear_error(&error);
        return result;
    }
    TrackSpan video;
    TrackSpan audio;
    GstElement* videoSink = gst_bin_get_by_name(GST_BIN(pipeline), "v");
    GstElement* audioSink = gst_bin_get_by_name(GST_BIN(pipeline), "a");
    g_signal_connect(videoSink, "handoff", G_CALLBACK(recordSpan), &video);
    g_signal_connect(audioSink, "handoff", G_CALLBACK(recordSpan), &audio);
    gst_element_set_state(pipeline, GST_STATE_PLAYING);

    GstBus* bus = gst_element_get_bus(pipeline);
    GstMessage* message = gst_bus_timed_pop_filtered(
        bus, 20 * GST_SECOND, static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR));
    if (message && GST_MESSAGE_TYPE(message) == GST_MESSAGE_EOS) {
        result.reachedEnd = true;
        gst_element_query_duration(pipeline, GST_FORMAT_TIME, &result.durationNs);
    } else if (message) {
        GError* playError = nullptr;
        gst_message_parse_error(message, &playError, nullptr);
        result.error = QString::fromUtf8(playError ? playError->message : "error");
        g_clear_error(&playError);
    } else {
        result.error = QStringLiteral("timeout");
    }
    if (message) {
        gst_message_unref(message);
    }
    gst_object_unref(bus);
    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_object_unref(videoSink);
    gst_object_unref(audioSink);
    gst_object_unref(pipeline);
    result.videoFrames = video.buffers.load();
    result.audioBuffers = audio.buffers.load();
    result.videoStart = video.start.load();
    result.videoEnd = video.end.load();
    result.audioStart = audio.start.load();
    result.audioEnd = audio.end.load();
    return result;
}

class OutputSinkTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        auto initialized = media::initializeGStreamer();
        ASSERT_TRUE(initialized) << initialized.error().toString().toStdString();
        ASSERT_TRUE(m_dir.isValid());
    }

    output::OutputConfig config(Container container, const QString& target)
    {
        output::OutputConfig c;
        c.name = QStringLiteral("test");
        c.video = {320, 180, {30, 1}};
        c.audioSampleRate = 48000;
        c.videoBitrateKbps = 1000;
        c.audioBitrateKbps = 128;
        c.container = container;
        c.target = target;
        c.displayTarget = target;
        return c;
    }

    // Records about two seconds and checks the file plays back with video and audio.
    void recordAndPlay(Container container, const QString& extension,
                       application::VideoEncoderChoice encoder)
    {
        media::SampleHub videoHub;
        media::SampleHub audioHub;
        Producers producers(videoHub, audioHub);
        const QString path = m_dir.filePath(QStringLiteral("rec.") + extension);

        media::GstOutputSink sink(videoHub, audioHub);
        auto c = config(container, path);
        c.encoder = encoder;
        sink.start(c);
        ASSERT_TRUE(QTest::qWaitFor([&]() { return sink.state() == SinkState::Running ||
                                                   sink.state() == SinkState::Failed; },
                                    kTimeoutMs));
        ASSERT_EQ(sink.state(), SinkState::Running) << sink.lastError().toStdString();
        QTest::qWait(2000);
        sink.stop();
        ASSERT_TRUE(QTest::qWaitFor([&]() { return sink.state() == SinkState::Stopped; }, kTimeoutMs));
        EXPECT_GT(sink.stats().videoFrames, 40u);
        EXPECT_EQ(sink.stats().droppedFrames, 0u);

        ASSERT_GT(QFileInfo(path).size(), 10000);
        const Playback playback = play(path);
        EXPECT_TRUE(playback.reachedEnd) << playback.error.toStdString();
        EXPECT_GT(playback.videoFrames, 40);
        EXPECT_GT(playback.audioBuffers, 20);
        EXPECT_GT(playback.durationNs, static_cast<gint64>(1500 * GST_MSECOND));
        // A/V alignment: the tracks start and end together (the producers start together).
        std::cout << "[ INFO     ] video " << playback.videoStart / 1000000 << "–"
                  << playback.videoEnd / 1000000 << " ms, audio " << playback.audioStart / 1000000
                  << "–" << playback.audioEnd / 1000000 << " ms" << std::endl;
        constexpr gint64 kTolerance = 100 * GST_MSECOND;
        EXPECT_LT(std::llabs(playback.videoStart - playback.audioStart), kTolerance);
        EXPECT_LT(std::llabs(playback.videoEnd - playback.audioEnd), kTolerance);
    }

    QTemporaryDir m_dir;
};

} // namespace

// Streams get a constant bitrate on VideoToolbox (YouTube warned of 0.7 of 6 Mbps for a still
// picture); files and the replay buffer keep the average one.
TEST(OutputEncoderSettings, StreamsUseAConstantBitrate)
{
    const auto rateControl = [](output::Container container) {
        output::OutputConfig config;
        config.container = container;
        config.video = {1920, 1080, {60, 1}};
        QString value;
        for (const auto& [name, setting] : media::videoEncoderSettings(QStringLiteral("vtenc_h264_hw"), config)) {
            if (name == QLatin1String("rate-control")) {
                value = setting;
            }
        }
        return value.toStdString();
    };
    EXPECT_EQ(rateControl(output::Container::Flv), "cbr");
    EXPECT_EQ(rateControl(output::Container::MpegTs), "cbr");
    EXPECT_EQ(rateControl(output::Container::Matroska), "");
    EXPECT_EQ(rateControl(output::Container::Mp4), "");
    EXPECT_EQ(rateControl(output::Container::SegmentedTs), "");
}

TEST_F(OutputSinkTest, EncoderSelectionFindsAnEncoder)
{
    const auto encoder = media::GstOutputSink::selectVideoEncoder(application::VideoEncoderChoice::Auto);
    ASSERT_TRUE(encoder) << encoder.error().toString().toStdString();
    std::cout << "[ INFO     ] Auto encoder: " << encoder.value().toStdString() << std::endl;
}

TEST_F(OutputSinkTest, RecordsPlayableMatroska)
{
    recordAndPlay(Container::Matroska, QStringLiteral("mkv"), application::VideoEncoderChoice::Auto);
}

TEST_F(OutputSinkTest, RecordsPlayableMp4)
{
    recordAndPlay(Container::Mp4, QStringLiteral("mp4"), application::VideoEncoderChoice::Auto);
}

TEST_F(OutputSinkTest, RecordsWithSoftwareEncoder)
{
    if (!hasElement("x264enc")) {
        GTEST_SKIP() << "x264enc is not installed";
    }
    recordAndPlay(Container::Matroska, QStringLiteral("mkv"), application::VideoEncoderChoice::Software);
}

TEST_F(OutputSinkTest, StreamsOverSrtToLocalListener)
{
#ifdef Q_OS_WIN
    // The test passes, then the process ends with 0xc0000409 (fast fail) on exit, after SRT
    // was used (GStreamer 1.28.9 MSVC, CI). To be looked at on a Windows PC: docs/WINDOWS_PORT.md.
    GTEST_SKIP() << "SRT: the process crashes on exit on Windows (open, see docs/WINDOWS_PORT.md)";
#endif
    if (!hasElement("srtsrc") || !hasElement("srtsink")) {
        GTEST_SKIP() << "SRT elements are not installed";
    }
    QTcpServer portFinder; // SRT uses UDP; a free TCP port number is very likely free on UDP too
    ASSERT_TRUE(portFinder.listen(QHostAddress::LocalHost));
    const quint16 port = portFinder.serverPort();
    portFinder.close();

    // The sound is received too: if it comes before the first picture and leads nowhere,
    // the receiver stops (not-linked).
    const QString receiverDescription =
        QStringLiteral("srtsrc uri=\"srt://127.0.0.1:%1?mode=listener\" ! tsdemux name=d "
                       "d. ! h264parse ! fakesink name=v signal-handoffs=true sync=false "
                       "d. ! aacparse ! fakesink sync=false async=false")
            .arg(port);
    GError* error = nullptr;
    GstElement* receiver = gst_parse_launch(receiverDescription.toUtf8().constData(), &error);
    ASSERT_NE(receiver, nullptr) << (error ? error->message : "");
    std::atomic<int> received{0};
    GstElement* fakeSink = gst_bin_get_by_name(GST_BIN(receiver), "v");
    g_signal_connect(fakeSink, "handoff", G_CALLBACK(countHandoff), &received);
    gst_element_set_state(receiver, GST_STATE_PLAYING);
    // The listener binds on its own thread; a caller that comes too early is refused and
    // srtsink does not retry, so give it a moment.
    gst_element_get_state(receiver, nullptr, nullptr, 2 * GST_SECOND);
    QTest::qWait(300);

    media::SampleHub videoHub;
    media::SampleHub audioHub;
    Producers producers(videoHub, audioHub);
    media::GstOutputSink sink(videoHub, audioHub);
    sink.start(config(Container::MpegTs,
                      QStringLiteral("srt://127.0.0.1:%1?streamid=testkey").arg(port)));

    EXPECT_TRUE(QTest::qWaitFor([&]() { return received.load() > 30; }, kTimeoutMs))
        << "received " << received.load() << " video frames; sink: "
        << output::sinkStateName(sink.state()).toStdString() << " " << sink.lastError().toStdString();
    EXPECT_EQ(sink.state(), SinkState::Running);
    sink.stop();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return sink.state() == SinkState::Stopped; }, kTimeoutMs));

    gst_element_set_state(receiver, GST_STATE_NULL);
    gst_object_unref(fakeSink);
    gst_object_unref(receiver);
}

TEST_F(OutputSinkTest, StreamsOverRtmpToLocalServer)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty() || !hasElement("rtmp2sink")) {
        GTEST_SKIP() << "needs ffmpeg (as RTMP server) and rtmp2sink";
    }
    QTcpServer portFinder;
    ASSERT_TRUE(portFinder.listen(QHostAddress::LocalHost));
    const quint16 port = portFinder.serverPort();
    portFinder.close();

    // ffmpeg as a one-shot RTMP server that copies the received stream into a file.
    const QString received = m_dir.filePath(QStringLiteral("received.flv"));
    QProcess server;
    server.setProcessChannelMode(QProcess::MergedChannels);
    server.start(ffmpeg, {QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"),
                          QStringLiteral("error"), QStringLiteral("-listen"), QStringLiteral("1"),
                          QStringLiteral("-i"),
                          QStringLiteral("rtmp://127.0.0.1:%1/live/testkey").arg(port),
                          QStringLiteral("-c"), QStringLiteral("copy"), received});
    ASSERT_TRUE(server.waitForStarted(5000));
    QTest::qWait(500); // let ffmpeg open its listening socket

    media::SampleHub videoHub;
    media::SampleHub audioHub;
    Producers producers(videoHub, audioHub);
    media::GstOutputSink sink(videoHub, audioHub);
    sink.start(config(Container::Flv, QStringLiteral("rtmp://127.0.0.1:%1/live/testkey").arg(port)));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return sink.state() == SinkState::Running ||
                                               sink.state() == SinkState::Failed; },
                                kTimeoutMs));
    ASSERT_EQ(sink.state(), SinkState::Running) << sink.lastError().toStdString();
    QTest::qWait(2000);
    sink.stop();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return sink.state() == SinkState::Stopped; }, kTimeoutMs));
    EXPECT_TRUE(server.waitForFinished(10000)) << server.readAll().toStdString();

    const Playback playback = play(received);
    EXPECT_TRUE(playback.reachedEnd) << playback.error.toStdString();
    EXPECT_GT(playback.videoFrames, 30);
    EXPECT_GT(playback.audioBuffers, 10);
}

TEST_F(OutputSinkTest, FailedConnectionReportsErrorWithoutStreamKey)
{
    if (!hasElement("rtmp2sink")) {
        GTEST_SKIP() << "rtmp2sink is not installed";
    }
    QTcpServer portFinder; // a port nobody listens on
    ASSERT_TRUE(portFinder.listen(QHostAddress::LocalHost));
    const quint16 port = portFinder.serverPort();
    portFinder.close();

    media::SampleHub videoHub;
    media::SampleHub audioHub;
    Producers producers(videoHub, audioHub);
    media::GstOutputSink sink(videoHub, audioHub);
    auto c = config(Container::Flv, QStringLiteral("rtmp://127.0.0.1:%1/live/supersecretkey").arg(port));
    c.displayTarget = QStringLiteral("rtmp://127.0.0.1:%1/live").arg(port);
    sink.start(c);
    ASSERT_TRUE(QTest::qWaitFor([&]() { return sink.state() == SinkState::Failed; }, kTimeoutMs))
        << output::sinkStateName(sink.state()).toStdString();
    EXPECT_FALSE(sink.lastError().isEmpty());
    EXPECT_FALSE(sink.lastError().contains(QStringLiteral("supersecretkey")))
        << sink.lastError().toStdString();
}

TEST_F(OutputSinkTest, IsoRecordingTakesTheInputsSamples)
{
    // The producers publish as one input; nothing is published as program or master.
    const QUuid inputId = QUuid::createUuid();
    media::SampleHub videoHub;
    media::SampleHub audioHub;
    Producers producers(videoHub, audioHub, inputId, inputId);
    const QString path = m_dir.filePath(QStringLiteral("iso.mkv"));

    media::GstOutputSink sink(videoHub, audioHub);
    auto c = config(Container::Matroska, path);
    c.videoSourceId = inputId;
    c.audioSourceId = inputId;
    sink.start(c);
    ASSERT_TRUE(QTest::qWaitFor([&]() { return sink.state() == SinkState::Running ||
                                               sink.state() == SinkState::Failed; },
                                kTimeoutMs));
    ASSERT_EQ(sink.state(), SinkState::Running) << sink.lastError().toStdString();
    QTest::qWait(2000);
    sink.stop();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return sink.state() == SinkState::Stopped; }, kTimeoutMs));
    EXPECT_GT(sink.stats().videoFrames, 40u);

    const Playback playback = play(path);
    EXPECT_TRUE(playback.reachedEnd) << playback.error.toStdString();
    EXPECT_GT(playback.videoFrames, 40);
    EXPECT_GT(playback.audioBuffers, 20);
}

TEST_F(OutputSinkTest, SilentAudioTrackWhenTheSourceHasNoAudio)
{
    const QUuid inputId = QUuid::createUuid();
    media::SampleHub videoHub;
    media::SampleHub audioHub;
    Producers producers(videoHub, audioHub, inputId, QUuid::createUuid());
    const QString path = m_dir.filePath(QStringLiteral("iso-silent.mkv"));

    media::GstOutputSink sink(videoHub, audioHub);
    auto c = config(Container::Matroska, path);
    c.videoSourceId = inputId;
    c.audioSourceId = QUuid(); // silence only
    sink.start(c);
    ASSERT_TRUE(QTest::qWaitFor([&]() { return sink.state() == SinkState::Running ||
                                               sink.state() == SinkState::Failed; },
                                kTimeoutMs));
    ASSERT_EQ(sink.state(), SinkState::Running) << sink.lastError().toStdString();
    QTest::qWait(1500);
    sink.stop();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return sink.state() == SinkState::Stopped; }, kTimeoutMs));

    const Playback playback = play(path);
    EXPECT_TRUE(playback.reachedEnd) << playback.error.toStdString();
    EXPECT_GT(playback.videoFrames, 30);
    EXPECT_GT(playback.audioBuffers, 10);
}

TEST_F(OutputSinkTest, RollingSegmentsJoinIntoAPlayableClip)
{
    if (!hasElement("splitmuxsink")) {
        GTEST_SKIP() << "splitmuxsink is not installed";
    }
    media::SampleHub videoHub;
    media::SampleHub audioHub;
    Producers producers(videoHub, audioHub);
    const QString pattern = m_dir.filePath(QStringLiteral("seg%05d.ts"));

    media::GstOutputSink sink(videoHub, audioHub);
    QSignalSpy segments(&sink, &output::OutputSink::segmentOpened);
    auto c = config(Container::SegmentedTs, pattern);
    c.keyframeIntervalSec = 1;
    c.segmentSeconds = 1;
    c.maxSegments = 4;
    sink.start(c);
    ASSERT_TRUE(QTest::qWaitFor([&]() { return sink.state() == SinkState::Running ||
                                               sink.state() == SinkState::Failed; },
                                kTimeoutMs));
    ASSERT_EQ(sink.state(), SinkState::Running) << sink.lastError().toStdString();
    QTest::qWait(5000);
    EXPECT_GT(sink.runningTimeNs(), static_cast<qint64>(4 * GST_SECOND));

    // Old segments are deleted; start times increase.
    ASSERT_GE(segments.count(), 4);
    qint64 previous = -1;
    QStringList paths;
    for (const QList<QVariant>& args : segments) {
        const qint64 start = args.at(1).toLongLong();
        EXPECT_GT(start, previous);
        previous = start;
        paths << args.at(0).toString();
    }
    const QStringList onDisk = QDir(m_dir.path()).entryList({QStringLiteral("seg*.ts")}, QDir::Files);
    EXPECT_LE(onDisk.size(), 4) << onDisk.join(QLatin1Char(' ')).toStdString();

    // The newest closed segment and the one being written join into one clip (older ones
    // may be deleted at any moment by the rolling buffer).
    const QStringList last = paths.mid(paths.size() - 2);
    const QString clip = m_dir.filePath(QStringLiteral("clip.mkv"));
    const auto remuxed = media::GstRemuxer::remuxNow(last, clip, Container::Matroska);
    ASSERT_TRUE(remuxed) << remuxed.error().toString().toStdString();
    sink.stop();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return sink.state() == SinkState::Stopped; }, kTimeoutMs));

    const Playback playback = play(clip);
    EXPECT_TRUE(playback.reachedEnd) << playback.error.toStdString();
    EXPECT_GT(playback.videoFrames, 25); // at least about one second at 30 fps
    EXPECT_GT(playback.audioBuffers, 10);
    std::cout << "[ INFO     ] clip: " << playback.videoFrames << " frames, video "
              << playback.videoStart / 1000000 << "–" << playback.videoEnd / 1000000 << " ms" << std::endl;
}

TEST_F(OutputSinkTest, FinishesWhenTheVideoStopsComingAndTheAudioQueueIsFull)
{
    // The replay buffer hung at shutdown while the encoders were overloaded: the muxer waited
    // for video, the audio queue before it was full, and the end-of-stream, sent through the
    // pipeline, waited forever for the live audio mixer's streaming thread before it reached
    // the video source. A stalled video source leads to the same state without any load.
    for (const Container container : {Container::SegmentedTs, Container::Matroska}) {
        if (container == Container::SegmentedTs && !hasElement("splitmuxsink")) {
            continue;
        }
        SCOPED_TRACE(container == Container::SegmentedTs ? "segments" : "matroska");
        media::SampleHub videoHub;
        media::SampleHub audioHub;
        Producers producers(videoHub, audioHub);
        media::GstOutputSink sink(videoHub, audioHub);
        const QString target = m_dir.filePath(container == Container::SegmentedTs ? QStringLiteral("stall-%05d.ts")
                                                                                  : QStringLiteral("stall.mkv"));
        auto c = config(container, target);
        c.keyframeIntervalSec = 1;
        c.segmentSeconds = 1;
        sink.start(c);
        ASSERT_TRUE(QTest::qWaitFor([&]() { return sink.state() == SinkState::Running; }, kTimeoutMs))
            << sink.lastError().toStdString();
        QTest::qWait(1000);
        producers.pauseVideo();
        QTest::qWait(4000); // the audio fills the queues while the muxer waits for video

        QElapsedTimer timer;
        timer.start();
        sink.stopBlocking(2000);
        EXPECT_LT(timer.elapsed(), 4000) << "the output did not stop";
        EXPECT_EQ(sink.state(), SinkState::Stopped);
    }
}

TEST_F(OutputSinkTest, RemuxesMatroskaToMp4)
{
    media::SampleHub videoHub;
    media::SampleHub audioHub;
    Producers producers(videoHub, audioHub);
    const QString mkv = m_dir.filePath(QStringLiteral("source.mkv"));
    media::GstOutputSink sink(videoHub, audioHub);
    sink.start(config(Container::Matroska, mkv));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return sink.state() == SinkState::Running ||
                                               sink.state() == SinkState::Failed; },
                                kTimeoutMs));
    QTest::qWait(2000);
    sink.stop();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return sink.state() == SinkState::Stopped; }, kTimeoutMs));

    media::GstRemuxer remuxer;
    const QString mp4 = m_dir.filePath(QStringLiteral("converted.mp4"));
    std::optional<core::Result<void>> result;
    QObject context;
    remuxer.remux({mkv}, mp4, Container::Mp4, &context, [&](core::Result<void> r) { result = r; });
    ASSERT_TRUE(QTest::qWaitFor([&]() { return result.has_value(); }, kTimeoutMs));
    ASSERT_TRUE(*result) << result->error().toString().toStdString();

    const Playback original = play(mkv);
    const Playback converted = play(mp4);
    EXPECT_TRUE(converted.reachedEnd) << converted.error.toStdString();
    EXPECT_EQ(converted.videoFrames, original.videoFrames);
    EXPECT_GT(converted.audioBuffers, 20);
}

TEST_F(OutputSinkTest, RemuxReportsAMissingFile)
{
    const auto result = media::GstRemuxer::remuxNow({m_dir.filePath(QStringLiteral("missing.mkv"))},
                                                    m_dir.filePath(QStringLiteral("out.mp4")), Container::Mp4);
    EXPECT_FALSE(result);
    EXPECT_FALSE(QFileInfo::exists(m_dir.filePath(QStringLiteral("out.mp4"))));
}
