#include "application/input_definition.h"
#include "audio/mix_state.h"
#include "gstreamer/device_monitor.h"
#include "gstreamer/gst_audio_engine.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_runtime.h"
#include "inputs/input_source.h"

#include <QJsonObject>
#include <QTest>

#include <gst/audio/audio.h>
#include <gst/base/gstbasesink.h>
#include <gst/gst.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <mutex>
#include <vector>

using namespace fusion;
using application::InputType;
namespace keys = application::input_settings;

namespace {

// A sound card that hears a click every half second: silence, and every 50th block of 10 ms
// starts with 1 ms at 0.9. Each click's capture time (its block's timestamp, on the
// computer's monotonic clock) is noted, and the test looks for the click in the audio hub
// (the input's sound), in the master and at the monitor's sink, which plays it then.
constexpr auto kClickCardId = "fusion-click-sound-card";
constexpr auto kClickCardName = "Fusion Click Sound Card";
constexpr int kTimeoutMs = 10000;
constexpr int kSampleRate = 48000;
constexpr int kClickEvery = 50; // blocks
constexpr int kClickFrames = kSampleRate / 1000;
constexpr float kClickLevel = 0.9F;
constexpr float kDetectLevel = 0.3F;

struct Clicks {
    std::mutex mutex;
    std::vector<gint64> capturedUs; // monotonic time of each click's first sample
    std::vector<gint64> hubUs;      // the input's sound in the audio hub
    std::vector<gint64> masterUs;   // the master in the audio hub
    std::vector<gint64> monitorUs;  // played by the monitor's sink
    std::vector<double> sourceLagMs; // block handed on this long after its timestamp
    int blocks = 0;
};

Clicks& clicks()
{
    static Clicks instance;
    return instance;
}

// Running time of the pad's clock now and of the buffer's timestamp; -1 when unknown.
bool runningTimes(GstPad* pad, GstBuffer* buffer, GstClockTime& now, GstClockTime& stamp)
{
    GstElement* element = gst_pad_get_parent_element(pad);
    if (!element) {
        return false;
    }
    GstClock* clock = gst_element_get_clock(element);
    GstEvent* event = gst_pad_get_sticky_event(pad, GST_EVENT_SEGMENT, 0);
    bool ok = false;
    if (clock && event && GST_BUFFER_PTS_IS_VALID(buffer)) {
        const GstSegment* segment = nullptr;
        gst_event_parse_segment(event, &segment);
        stamp = gst_segment_to_running_time(segment, GST_FORMAT_TIME, GST_BUFFER_PTS(buffer));
        now = gst_clock_get_time(clock) - gst_element_get_base_time(element);
        ok = GST_CLOCK_TIME_IS_VALID(stamp);
    }
    if (event) {
        gst_event_unref(event);
    }
    if (clock) {
        gst_object_unref(clock);
    }
    gst_object_unref(element);
    return ok;
}

GstPadProbeReturn onCardBlock(GstPad* pad, GstPadProbeInfo* info, gpointer)
{
    GstBuffer* buffer = GST_PAD_PROBE_INFO_BUFFER(info);
    if (!buffer) {
        return GST_PAD_PROBE_OK;
    }
    const gint64 nowUs = g_get_monotonic_time();
    GstClockTime now = 0;
    GstClockTime stamp = 0;
    const bool timed = runningTimes(pad, buffer, now, stamp);
    Clicks& c = clicks();
    std::lock_guard lock(c.mutex);
    if (timed) {
        c.sourceLagMs.push_back((static_cast<double>(now) - static_cast<double>(stamp)) / GST_MSECOND);
    }
    if (++c.blocks % kClickEvery != 0 || !timed) {
        return GST_PAD_PROBE_OK;
    }
    buffer = gst_buffer_make_writable(buffer);
    GST_PAD_PROBE_INFO_DATA(info) = buffer;
    GstMapInfo map;
    if (gst_buffer_map(buffer, &map, GST_MAP_WRITE)) {
        auto* samples = reinterpret_cast<float*>(map.data);
        const std::size_t frames = std::min<std::size_t>(kClickFrames, map.size / (2 * sizeof(float)));
        for (std::size_t i = 0; i < 2 * frames; ++i) {
            samples[i] = kClickLevel;
        }
        gst_buffer_unmap(buffer, &map);
        // Captured when its timestamp says: as a sound card stamps its blocks. Signed: a block can
        // be stamped a little after the clock's time (CI 2026-12-31, Windows: unsigned, that
        // made the capture 2^64 ns early and every delay 1.8e13 ms).
        c.capturedUs.push_back(nowUs - GST_CLOCK_DIFF(stamp, now) / static_cast<gint64>(GST_USECOND));
    }
    return GST_PAD_PROBE_OK;
}

GstElement* createClickCard(GstDevice*, const gchar* name)
{
    GError* error = nullptr;
    GstElement* bin = gst_parse_bin_from_description(
        "audiotestsrc is-live=true wave=silence samplesperbuffer=480 ! "
        "capsfilter caps=\"audio/x-raw,format=F32LE,layout=interleaved,rate=48000,channels=2\"",
        TRUE, &error);
    if (error) {
        g_error_free(error);
        return nullptr;
    }
    gst_object_set_name(GST_OBJECT(bin), name);
    GstPad* pad = gst_element_get_static_pad(bin, "src");
    gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, &onCardBlock, nullptr, nullptr);
    gst_object_unref(pad);
    return bin;
}

GType clickCardType()
{
    static GType type = 0;
    if (!type) {
        type = g_type_register_static_simple(
            GST_TYPE_DEVICE, "FusionClickSoundCardDevice", sizeof(GstDeviceClass),
            [](gpointer klass, gpointer) { GST_DEVICE_CLASS(klass)->create_element = createClickCard; },
            sizeof(GstDevice), nullptr, GTypeFlags(0));
    }
    return type;
}

GList* probeClickCard(GstDeviceProvider*)
{
    GstCaps* caps = gst_caps_from_string("audio/x-raw,rate=48000,channels=2");
    GstStructure* properties =
        gst_structure_new("fake-proplist", "device.path", G_TYPE_STRING, kClickCardId, nullptr);
    auto* device = GST_DEVICE(g_object_new(clickCardType(), "display-name", kClickCardName, "device-class",
                                           "Audio/Source", "caps", caps, "properties", properties, nullptr));
    gst_caps_unref(caps);
    gst_structure_free(properties);
    return g_list_append(nullptr, device);
}

GType clickCardProviderType()
{
    static GType type = 0;
    if (!type) {
        type = g_type_register_static_simple(
            GST_TYPE_DEVICE_PROVIDER, "FusionClickSoundCardProvider", sizeof(GstDeviceProviderClass),
            [](gpointer klass, gpointer) {
                auto* provider = GST_DEVICE_PROVIDER_CLASS(klass);
                provider->probe = probeClickCard;
                gst_device_provider_class_set_static_metadata(provider, "Click sound card", "Source/Audio",
                                                              "A device for the tests", "Fusion Live Studio");
            },
            sizeof(GstDeviceProvider), nullptr, GTypeFlags(0));
    }
    return type;
}

gboolean registerClickCard(GstPlugin* plugin)
{
    return gst_device_provider_register(plugin, "fusionclicksoundcardprovider", GST_RANK_PRIMARY,
                                        clickCardProviderType());
}

// The click card's provider, registered once for all tests of the process.
bool registerClickCardOnce()
{
    static const bool registered = gst_plugin_register_static(
        GST_VERSION_MAJOR, GST_VERSION_MINOR, "fusionclicksoundcard", "A click sound card for the tests",
        registerClickCard, "1.0", "LGPL", "fusion", "fusion", "https://example.invalid");
    return registered;
}

// Monotonic time of the first click sample in an F32 stereo buffer that starts at startUs,
// or -1. Only the first loud sample after a quiet one counts (a click spans at most two
// blocks).
gint64 findClick(GstBuffer* buffer, gint64 startUs, bool& loud)
{
    GstMapInfo map;
    if (!buffer || !gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        return -1;
    }
    const auto* samples = reinterpret_cast<const float*>(map.data);
    const std::size_t frames = map.size / (2 * sizeof(float));
    gint64 found = -1;
    for (std::size_t i = 0; i < frames; ++i) {
        const bool now = std::max(std::fabs(samples[2 * i]), std::fabs(samples[2 * i + 1])) > kDetectLevel;
        if (now && !loud && found < 0) {
            found = startUs + static_cast<gint64>(i) * 1'000'000 / kSampleRate;
        }
        loud = now;
    }
    gst_buffer_unmap(buffer, &map);
    return found;
}

struct MonitorWatch {
    bool loud = false;
};

void onMonitorHandoff(GstElement*, GstBuffer* buffer, GstPad*, gpointer data)
{
    auto* watch = static_cast<MonitorWatch*>(data);
    const gint64 at = findClick(buffer, g_get_monotonic_time(), watch->loud);
    if (at >= 0) {
        Clicks& c = clicks();
        std::lock_guard lock(c.mutex);
        c.monitorUs.push_back(at);
    }
}

// Delay of each arrival after the latest click captured before it (clicks are 500 ms apart).
std::vector<double> delaysMs(const std::vector<gint64>& captured, const std::vector<gint64>& arrived)
{
    std::vector<double> delays;
    for (gint64 at : arrived) {
        auto it = std::upper_bound(captured.begin(), captured.end(), at);
        if (it != captured.begin()) {
            delays.push_back(static_cast<double>(at - *(it - 1)) / 1000.0);
        }
    }
    return delays;
}

double median(std::vector<double> values)
{
    if (values.empty()) {
        return -1.0;
    }
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

void report(const char* stage, const std::vector<double>& delays)
{
    if (delays.empty()) {
        std::cout << "  " << stage << ": no click\n";
        return;
    }
    std::cout << "  " << stage << ": median " << median(delays) << " ms, min "
              << *std::min_element(delays.begin(), delays.end()) << ", max "
              << *std::max_element(delays.begin(), delays.end()) << " (" << delays.size() << " clicks)\n";
}

} // namespace

// How long a sound card's sound takes to be heard on the monitor: from the time its block
// was captured (its timestamp) to the moment the monitor's sink plays it, with the steps
// between (the input's sound in the audio hub, the master). The devices' own buffers
// (capture period, the output device's buffer) come on top on a real computer: a microphone
// on a USB sound card was heard on the monitor about 110 ms late on Windows (2026-12-29).
TEST(MonitorLatency, SoundCardToMonitor)
{
    ASSERT_TRUE(media::initializeGStreamer());
    ASSERT_TRUE(registerClickCardOnce());

    media::DeviceMonitor cameras(media::DeviceMonitor::Kind::Camera);
    media::DeviceMonitor microphones(media::DeviceMonitor::Kind::AudioInput);
    ASSERT_TRUE(microphones.start());
    ASSERT_TRUE(QTest::qWaitFor(
        [&]() { return microphones.find(QLatin1String(kClickCardId), QString()).has_value(); }, kTimeoutMs));
    media::GstInputSourceFactory factory(&cameras, &microphones);
    const application::InputDefinition input = application::makeInputDefinition(
        InputType::AudioDevice, QLatin1String(kClickCardName),
        QJsonObject{{QLatin1String(keys::kDeviceId), QLatin1String(kClickCardId)},
                    {QLatin1String(keys::kDeviceName), QLatin1String(kClickCardName)}});

    MonitorWatch monitorWatch;
    bool hubLoud = false;
    bool masterLoud = false;
    const auto consumer = factory.audioHub().addConsumer([&](const QUuid& id, GstSample* sample) {
        const gint64 now = g_get_monotonic_time();
        GstBuffer* buffer = gst_sample_get_buffer(sample);
        Clicks& c = clicks();
        if (id == input.id) {
            // Available from now on (the card hands its blocks on as they start, see sourceLagMs).
            const gint64 at = findClick(buffer, now, hubLoud);
            if (at >= 0) {
                std::lock_guard lock(c.mutex);
                c.hubUs.push_back(at);
            }
        } else if (id == media::GstAudioEngine::masterBusId()) {
            const gint64 at = findClick(buffer, now, masterLoud);
            if (at >= 0) {
                std::lock_guard lock(c.mutex);
                c.masterUs.push_back(at);
            }
        }
    });

    media::GstAudioEngine engine(factory.audioHub(), nullptr, QStringLiteral("fakesink"));
    std::unique_ptr<inputs::InputSource> source = factory.create(input, {640, 360, {30, 1}});
    source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->status() == inputs::InputStatus::Running; }, kTimeoutMs))
        << source->statusMessage().toStdString();
    engine.start(kSampleRate);
    audio::MixState state;
    audio::ChannelMix channel;
    channel.id = input.id;
    state.channels.push_back(channel);
    state.onAir.push_back(input.id);
    engine.setState(state);
    engine.setMonitor({true, {}, 1.0});
    ASSERT_TRUE(QTest::qWaitFor([&]() { return engine.monitorActive(); }, kTimeoutMs));
    GstElement* sink = engine.monitorSinkForTests();
    ASSERT_NE(sink, nullptr);
    g_object_set(sink, "signal-handoffs", TRUE, nullptr);
    const gulong handler = g_signal_connect(sink, "handoff", G_CALLBACK(onMonitorHandoff), &monitorWatch);

    QTest::qWait(3000); // settle
    {
        Clicks& c = clicks();
        std::lock_guard lock(c.mutex);
        c.capturedUs.clear();
        c.hubUs.clear();
        c.masterUs.clear();
        c.monitorUs.clear();
        c.sourceLagMs.clear();
    }
    QTest::qWait(10000);

    GstClockTime latency = GST_CLOCK_TIME_NONE;
    if (GstObject* pipeline = gst_element_get_parent(sink)) {
        GstQuery* query = gst_query_new_latency();
        if (gst_element_query(GST_ELEMENT(pipeline), query)) {
            gboolean live = FALSE;
            gst_query_parse_latency(query, &live, &latency, nullptr);
        }
        gst_query_unref(query);
        gst_object_unref(pipeline);
    }
    g_signal_handler_disconnect(sink, handler);
    engine.stopBlocking();
    factory.audioHub().removeConsumer(consumer);
    source->stopBlocking();

    Clicks& c = clicks();
    std::lock_guard lock(c.mutex);
    const auto hub = delaysMs(c.capturedUs, c.hubUs);
    const auto master = delaysMs(c.capturedUs, c.masterUs);
    const auto monitor = delaysMs(c.capturedUs, c.monitorUs);
    std::cout << "Sound card to monitor (" << c.capturedUs.size() << " clicks captured; the card hands its "
              << "blocks on " << median(c.sourceLagMs) << " ms after their timestamp):\n";
    report("input in the audio hub", hub);
    report("master in the audio hub", master);
    report("played by the monitor's sink", monitor);
    std::cout << "  audio pipeline latency: "
              << (GST_CLOCK_TIME_IS_VALID(latency) ? static_cast<double>(latency) / GST_MSECOND : -1.0) << " ms\n";

    ASSERT_GE(c.capturedUs.size(), 15U);
    // A busy computer (the shared macOS CI runners) delays the last clicks past the end of the
    // measurement: every click is required only when measuring on request (FUSION_PERF=1).
    const bool measuring = qEnvironmentVariableIntValue("FUSION_PERF") == 1;
    EXPECT_GE(monitor.size(), measuring ? c.capturedUs.size() - 2 : c.capturedUs.size() / 2)
        << "the clicks are heard on the monitor";
    // The monitor plays at the pipeline's latency: 80 ms until 2026-12-29 (40 ms of mixer
    // latency, 20 ms of sink deadline, 10 ms blocks of the silence source), now 55 ms (30 ms
    // of mixer latency, see kResyncThreshold).
    ASSERT_TRUE(GST_CLOCK_TIME_IS_VALID(latency));
    EXPECT_LE(latency, 60 * GST_MSECOND);
    EXPECT_LT(median(master), median(monitor)) << "the mix is ready before the monitor plays it";
    // When the monitor plays depends on how busy the computer is (shared CI runners play it
    // 20-30 ms later than an idle laptop): measured on request only.
    if (measuring) {
        EXPECT_LT(median(monitor), static_cast<double>(latency) / GST_MSECOND + 15.0);
    }
}

// An output switched on while another device already plays gets the latency of its own path
// (the mix and its deadline), not the pipeline's, which includes the other device's buffer:
// an audio sink adds its ring buffer (osxaudiosink on macOS: 200 ms) to the latency it
// reports. Before, the second output played that much later, and kept doing so after the
// first was switched off (user's check 2027-01-01, Maono P2: master out and monitor on the
// same card, the monitor's sound about 200 ms behind; the log gave it 255 ms of latency).
TEST(MonitorLatency, OutputSwitchedOnBesideAnotherDeviceIsNotLate)
{
    ASSERT_TRUE(media::initializeGStreamer());
    ASSERT_TRUE(registerClickCardOnce());

    media::DeviceMonitor cameras(media::DeviceMonitor::Kind::Camera);
    media::DeviceMonitor microphones(media::DeviceMonitor::Kind::AudioInput);
    ASSERT_TRUE(microphones.start());
    ASSERT_TRUE(QTest::qWaitFor(
        [&]() { return microphones.find(QLatin1String(kClickCardId), QString()).has_value(); }, kTimeoutMs));
    media::GstInputSourceFactory factory(&cameras, &microphones);
    const application::InputDefinition input = application::makeInputDefinition(
        InputType::AudioDevice, QLatin1String(kClickCardName),
        QJsonObject{{QLatin1String(keys::kDeviceId), QLatin1String(kClickCardId)},
                    {QLatin1String(keys::kDeviceName), QLatin1String(kClickCardName)}});

    media::GstAudioEngine engine(factory.audioHub(), nullptr, QStringLiteral("fakesink"));
    std::unique_ptr<inputs::InputSource> source = factory.create(input, {640, 360, {30, 1}});
    source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->status() == inputs::InputStatus::Running; }, kTimeoutMs))
        << source->statusMessage().toStdString();
    engine.start(kSampleRate);
    audio::MixState state;
    audio::ChannelMix channel;
    channel.id = input.id;
    state.channels.push_back(channel);
    state.onAir.push_back(input.id);
    engine.setState(state);

    // The first device: it reports a 200 ms buffer, as an audio sink does (basesink adds its
    // render delay to the latency it answers).
    engine.setMasterOutput({true, {}, 1.0});
    ASSERT_TRUE(QTest::qWaitFor([&]() { return engine.masterOutputActive(); }, kTimeoutMs));
    GstElement* first = engine.masterOutputSinkForTests();
    ASSERT_NE(first, nullptr);
    g_object_set(first, "render-delay", static_cast<guint64>(200 * GST_MSECOND), nullptr);
    QTest::qWait(1000);

    // The second device joins beside it.
    engine.setMonitor({true, {}, 1.0});
    ASSERT_TRUE(QTest::qWaitFor([&]() { return engine.monitorActive(); }, kTimeoutMs));
    GstElement* sink = engine.monitorSinkForTests();
    ASSERT_NE(sink, nullptr);
    MonitorWatch monitorWatch;
    g_object_set(sink, "signal-handoffs", TRUE, nullptr);
    const gulong handler = g_signal_connect(sink, "handoff", G_CALLBACK(onMonitorHandoff), &monitorWatch);

    QTest::qWait(2000); // settle
    {
        Clicks& c = clicks();
        std::lock_guard lock(c.mutex);
        c.capturedUs.clear();
        c.monitorUs.clear();
    }
    QTest::qWait(6000);
    const GstClockTime given = GST_IS_BASE_SINK(sink) ? gst_base_sink_get_latency(GST_BASE_SINK(sink)) : GST_CLOCK_TIME_NONE;
    g_signal_handler_disconnect(sink, handler);
    engine.stopBlocking();
    source->stopBlocking();

    Clicks& c = clicks();
    std::lock_guard lock(c.mutex);
    const auto monitor = delaysMs(c.capturedUs, c.monitorUs);
    std::cout << "Monitor switched on beside a device with a 200 ms buffer (" << c.capturedUs.size()
              << " clicks captured):\n";
    report("played by the monitor's sink", monitor);
    std::cout << "  latency given to the monitor's sink: " << static_cast<double>(given) / GST_MSECOND << " ms\n";
    // Its own path's latency (55 ms); with the other device's buffer it was 255 ms.
    ASSERT_TRUE(GST_CLOCK_TIME_IS_VALID(given));
    EXPECT_LE(given, 60 * GST_MSECOND);
    EXPECT_GE(monitor.size(), 3U) << "the clicks are heard on the monitor";
    // When it plays depends on how busy the computer is (the shared macOS CI runners gave
    // 107-358 ms): measured on request only. It played at 261 ms before, at 60 ms now.
    if (qEnvironmentVariableIntValue("FUSION_PERF") == 1) {
        EXPECT_LT(median(monitor), 100.0);
    }
}

#ifdef __APPLE__
// macOS only, as the engine's own latency calculation (onDoLatency).
// A sink like osxaudiosink: its answer to a latency query adds a 200 ms ring buffer, which
// is not a delay of its sound (an audio sink writes each block at its own place in the ring).
gboolean (*g_fakeSinkQuery)(GstElement*, GstQuery*) = nullptr;

gboolean slowSinkQuery(GstElement* sink, GstQuery* query)
{
    if (!g_fakeSinkQuery(sink, query)) {
        return FALSE;
    }
    if (GST_QUERY_TYPE(query) == GST_QUERY_LATENCY) {
        gboolean live = FALSE;
        GstClockTime min = 0;
        GstClockTime max = 0;
        gst_query_parse_latency(query, &live, &min, &max);
        gst_query_set_latency(query, live, min + 200 * GST_MSECOND, max);
    }
    return TRUE;
}

void slowSinkClassInit(gpointer klass, gpointer)
{
    GstElementClass* element = GST_ELEMENT_CLASS(klass);
    g_fakeSinkQuery = element->query;
    element->query = slowSinkQuery;
}

bool registerSlowSinkOnce()
{
    static const bool registered = []() {
        GstElementFactory* fake = gst_element_factory_find("fakesink");
        if (!fake) {
            return false;
        }
        GstPluginFeature* loaded = gst_plugin_feature_load(GST_PLUGIN_FEATURE(fake));
        gst_object_unref(fake);
        if (!loaded) {
            return false;
        }
        const GType parent = gst_element_factory_get_element_type(GST_ELEMENT_FACTORY(loaded));
        gst_object_unref(loaded);
        GTypeQuery query;
        g_type_query(parent, &query);
        const GType type = g_type_register_static_simple(parent, "FusionTestSlowSink", query.class_size, slowSinkClassInit,
                                                         query.instance_size, nullptr, GTypeFlags(0));
        return gst_element_register(nullptr, "fusiontestslowsink", GST_RANK_NONE, type) == TRUE;
    }();
    return registered;
}

// Outputs whose devices report a long buffer (osxaudiosink: 200 ms) must not play that much
// later when the engine is built with them in it: on a rebuild (a latency setting changed,
// user's check 2027-01-02 on a Maono P2 and the MacBook's speakers: the sound came late).
TEST(MonitorLatency, DevicesWithLongBuffersAreNotLateAfterARebuild)
{
    ASSERT_TRUE(media::initializeGStreamer());
    ASSERT_TRUE(registerSlowSinkOnce());
    media::DeviceMonitor cameras(media::DeviceMonitor::Kind::Camera);
    media::DeviceMonitor microphones(media::DeviceMonitor::Kind::AudioInput);
    media::GstInputSourceFactory factory(&cameras, &microphones);
    media::GstAudioEngine engine(factory.audioHub(), nullptr, QStringLiteral("fusiontestslowsink"));
    engine.start(kSampleRate);
    engine.setMasterOutput({true, {}, 1.0});
    engine.setMonitor({true, {}, 1.0});
    ASSERT_TRUE(QTest::qWaitFor([&]() { return engine.masterOutputActive() && engine.monitorActive(); }, kTimeoutMs));

    engine.setLatency(audio::Latency::Low); // builds the engine anew, both outputs in it
    ASSERT_TRUE(QTest::qWaitFor([&]() { return engine.masterOutputActive() && engine.monitorActive(); }, kTimeoutMs));
    QTest::qWait(1000);

    for (GstElement* sink : {engine.masterOutputSinkForTests(), engine.monitorSinkForTests()}) {
        ASSERT_NE(sink, nullptr);
        const GstClockTime given = gst_base_sink_get_latency(GST_BASE_SINK(sink));
        std::cout << "  latency given to " << GST_OBJECT_NAME(sink) << " after a rebuild on Low: "
                  << static_cast<double>(given) / GST_MSECOND << " ms\n";
        gst_object_unref(sink);
        ASSERT_TRUE(GST_CLOCK_TIME_IS_VALID(given));
        EXPECT_LE(given, 40 * GST_MSECOND); // Low: 35 ms; with the devices' buffers 235 ms
    }
    engine.stopBlocking();
}
#endif
