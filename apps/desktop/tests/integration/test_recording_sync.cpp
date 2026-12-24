#include "gstreamer/gst_audio_engine.h"
#include "gstreamer/gst_output_sink.h"
#include "gstreamer/gst_program_output.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/sample_hub.h"

#include <QTemporaryDir>
#include <QTest>

#include <gst/app/gstappsink.h>
#include <gst/gst.h>

#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <iostream>

using namespace fusion;
using output::Container;
using output::SinkState;

namespace {

constexpr int kTimeoutMs = 15000;
constexpr gint64 kFlashUs = 200'000;

// Publishes a black picture as Program and silence as the master, like the program output
// and the audio engine do; during the flash window (monotonic time) the picture is white and
// the sound a loud square wave. Both are marked by the time they reach the hub, which is
// what the encoders go by: in the recording they must line up.
class MarkedProducers {
public:
    MarkedProducers(media::SampleHub& videoHub, media::SampleHub& audioHub)
    {
        m_video = launch("videotestsrc is-live=true pattern=black ! "
                         "video/x-raw,format=NV12,width=320,height=180,framerate=30/1 ! appsink name=out sync=false",
                         {&videoHub, media::GstProgramOutput::programId(), true, &m_flashFrom});
        m_audio = launch("audiotestsrc is-live=true wave=silence samplesperbuffer=480 ! "
                         "audio/x-raw,format=F32LE,layout=interleaved,channels=2,rate=48000 ! appsink name=out sync=false",
                         {&audioHub, media::GstAudioEngine::masterBusId(), false, &m_flashFrom});
    }
    ~MarkedProducers()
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

    void flashSoon(gint64 inUs) { m_flashFrom.store(g_get_monotonic_time() + inUs); }

private:
    struct Target {
        media::SampleHub* hub;
        QUuid id;
        bool video;
        std::atomic<gint64>* flashFrom;
    };

    static GstFlowReturn onSample(GstAppSink* sink, gpointer data)
    {
        auto* target = static_cast<Target*>(data);
        GstSample* sample = gst_app_sink_pull_sample(sink);
        if (!sample) {
            return GST_FLOW_OK;
        }
        const gint64 now = g_get_monotonic_time();
        const gint64 from = target->flashFrom->load();
        const bool flash = from > 0 && now >= from && now < from + kFlashUs;
        GstBuffer* buffer = gst_buffer_copy_deep(gst_sample_get_buffer(sample));
        GST_BUFFER_FLAG_UNSET(buffer, GST_BUFFER_FLAG_GAP); // silence is marked as a gap
        GstMapInfo map;
        if (gst_buffer_map(buffer, &map, GST_MAP_WRITE)) {
            if (target->video) {
                std::memset(map.data, flash ? 235 : 16, 320 * 180); // the luma plane
            } else {
                auto* samples = reinterpret_cast<float*>(map.data);
                const std::size_t count = map.size / sizeof(float);
                for (std::size_t i = 0; i < count; ++i) {
                    samples[i] = flash ? ((i / 40) % 2 ? 0.8F : -0.8F) : 0.0F;
                }
            }
            gst_buffer_unmap(buffer, &map);
        }
        GstSample* marked = gst_sample_new(buffer, gst_sample_get_caps(sample), gst_sample_get_segment(sample), nullptr);
        gst_buffer_unref(buffer);
        target->hub->publish(target->id, marked);
        gst_sample_unref(marked);
        gst_sample_unref(sample);
        return GST_FLOW_OK;
    }

    GstElement* launch(const char* description, Target target)
    {
        GError* error = nullptr;
        GstElement* pipeline = gst_parse_launch(description, &error);
        if (!pipeline) {
            g_clear_error(&error);
            return nullptr;
        }
        auto* owned = new Target(target);
        (target.video ? m_videoTarget : m_audioTarget) = owned;
        GstElement* sink = gst_bin_get_by_name(GST_BIN(pipeline), "out");
        GstAppSinkCallbacks callbacks{};
        callbacks.new_sample = &MarkedProducers::onSample;
        gst_app_sink_set_callbacks(GST_APP_SINK(sink), &callbacks, owned, nullptr);
        gst_object_unref(sink);
        gst_element_set_state(pipeline, GST_STATE_PLAYING);
        return pipeline;
    }

    std::atomic<gint64> m_flashFrom{0};
    GstElement* m_video = nullptr;
    GstElement* m_audio = nullptr;
    Target* m_videoTarget = nullptr;
    Target* m_audioTarget = nullptr;
};

struct Marks {
    std::atomic<gint64> picture{-1}; // stream time of the first white picture
    std::atomic<gint64> sound{-1};   // stream time of the first loud sample
};

void findPicture(GstElement*, GstBuffer* buffer, GstPad*, gpointer data)
{
    auto* marks = static_cast<Marks*>(data);
    GstMapInfo map;
    if (marks->picture.load() >= 0 || !GST_BUFFER_PTS_IS_VALID(buffer) || !gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        return;
    }
    long long sum = 0;
    for (gsize i = 0; i < map.size; ++i) {
        sum += map.data[i];
    }
    const bool white = map.size > 0 && sum / static_cast<long long>(map.size) > 128;
    gst_buffer_unmap(buffer, &map);
    if (white) {
        marks->picture.store(static_cast<gint64>(GST_BUFFER_PTS(buffer)));
    }
}

void findSound(GstElement*, GstBuffer* buffer, GstPad*, gpointer data)
{
    auto* marks = static_cast<Marks*>(data);
    GstMapInfo map;
    if (marks->sound.load() >= 0 || !GST_BUFFER_PTS_IS_VALID(buffer) || !gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        return;
    }
    const auto* samples = reinterpret_cast<const float*>(map.data);
    const std::size_t count = map.size / sizeof(float);
    for (std::size_t i = 0; i < count; ++i) {
        if (std::fabs(samples[i]) > 0.4F) {
            marks->sound.store(static_cast<gint64>(GST_BUFFER_PTS(buffer)) +
                               static_cast<gint64>(gst_util_uint64_scale(i, GST_SECOND, 48000)));
            break;
        }
    }
    gst_buffer_unmap(buffer, &map);
}

bool findMarks(const QString& path, Marks& marks)
{
    const QString description =
        QStringLiteral("filesrc location=\"%1\" ! decodebin name=d "
                       "d. ! queue ! videoconvert ! video/x-raw,format=GRAY8 ! fakesink name=v sync=false signal-handoffs=true "
                       "d. ! queue ! audioconvert ! audioresample ! audio/x-raw,format=F32LE,channels=1,rate=48000 ! "
                       "fakesink name=a sync=false signal-handoffs=true")
            .arg(path);
    GError* error = nullptr;
    GstElement* pipeline = gst_parse_launch(description.toUtf8().constData(), &error);
    if (!pipeline) {
        g_clear_error(&error);
        return false;
    }
    GstElement* v = gst_bin_get_by_name(GST_BIN(pipeline), "v");
    GstElement* a = gst_bin_get_by_name(GST_BIN(pipeline), "a");
    g_signal_connect(v, "handoff", G_CALLBACK(findPicture), &marks);
    g_signal_connect(a, "handoff", G_CALLBACK(findSound), &marks);
    gst_element_set_state(pipeline, GST_STATE_PLAYING);
    GstBus* bus = gst_element_get_bus(pipeline);
    GstMessage* message = gst_bus_timed_pop_filtered(bus, 20 * GST_SECOND,
                                                      static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR));
    const bool ended = message && GST_MESSAGE_TYPE(message) == GST_MESSAGE_EOS;
    if (message) {
        gst_message_unref(message);
    }
    gst_object_unref(bus);
    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_object_unref(v);
    gst_object_unref(a);
    gst_object_unref(pipeline);
    return ended;
}

class RecordingSyncTest : public ::testing::TestWithParam<application::VideoEncoderChoice> {};

} // namespace

// A Mac recording had a USB camera's sound about 170 ms after its picture, although both
// reached the application at once (timing log, 2026-12-23). Picture and sound that reach
// the hubs at the same moment must be at the same time in the file.
TEST_P(RecordingSyncTest, PictureAndSoundArrivingTogetherAreTogetherInTheFile)
{
    ASSERT_TRUE(media::initializeGStreamer());
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    media::SampleHub videoHub;
    media::SampleHub audioHub;
    MarkedProducers producers(videoHub, audioHub);
    const QString path = dir.filePath(QStringLiteral("sync.mkv"));

    media::GstOutputSink sink(videoHub, audioHub);
    output::OutputConfig c;
    c.name = QStringLiteral("test");
    c.video = {320, 180, {30, 1}};
    c.audioSampleRate = 48000;
    c.videoBitrateKbps = 1000;
    c.audioBitrateKbps = 128;
    c.container = Container::Matroska;
    c.target = path;
    c.displayTarget = path;
    c.encoder = GetParam();
    sink.start(c);
    ASSERT_TRUE(QTest::qWaitFor(
        [&]() { return sink.state() == SinkState::Running || sink.state() == SinkState::Failed; }, kTimeoutMs));
    ASSERT_EQ(sink.state(), SinkState::Running) << sink.lastError().toStdString();
    producers.flashSoon(1'500'000);
    QTest::qWait(3000);
    sink.stop();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return sink.state() == SinkState::Stopped; }, kTimeoutMs));

    Marks marks;
    ASSERT_TRUE(findMarks(path, marks));
    ASSERT_GE(marks.picture.load(), 0) << "the white picture is in the file";
    ASSERT_GE(marks.sound.load(), 0) << "the loud sound is in the file";
    const gint64 soundAfterPictureMs = (marks.sound.load() - marks.picture.load()) / 1'000'000;
    std::cout << "[ INFO     ] picture at " << marks.picture.load() / 1'000'000 << " ms, sound at "
              << marks.sound.load() / 1'000'000 << " ms: sound " << soundAfterPictureMs << " ms after the picture"
              << std::endl;
    // One frame (33 ms) of quantization plus scheduling.
    EXPECT_LT(std::llabs(soundAfterPictureMs), 45);
}

INSTANTIATE_TEST_SUITE_P(Encoders, RecordingSyncTest,
                         ::testing::Values(application::VideoEncoderChoice::Auto,
                                           application::VideoEncoderChoice::Software));
