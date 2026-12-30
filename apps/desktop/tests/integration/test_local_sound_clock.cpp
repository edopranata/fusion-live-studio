#include "application/input_definition.h"
#include "gstreamer/device_monitor.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_runtime.h"
#include "inputs/input_source.h"

#include <QJsonObject>
#include <QTest>

#include <gst/audio/audio.h>
#include <gst/gst.h>

#include <gtest/gtest.h>

#include <mutex>
#include <utility>
#include <vector>

using namespace fusion;
using application::InputType;
namespace keys = application::input_settings;

namespace {

// A sound card whose clock is 0.2 % slow: a live tone made at 47904 Hz that says 48000 Hz,
// as a USB device's sample clock that runs a little slow against the computer's (a camera's
// microphone 0.01 %, 2026-12-28; a USB sound card 0.009 %, 2026-12-29). More than they are,
// so a short test sees it, and less than the compensator's catch-up (0.3 %).
constexpr auto kSlowCardId = "fusion-slow-sound-card";
constexpr auto kSlowCardName = "Fusion Slow Sound Card";
constexpr int kTimeoutMs = 10000;
constexpr int kSampleRate = 48000;
constexpr double kSlowRate = 47904.0;
constexpr double kWindowSeconds = 10.0;

GstElement* createSlowCard(GstDevice*, const gchar* name)
{
    GError* error = nullptr;
    GstElement* bin = gst_parse_bin_from_description(
        "audiotestsrc is-live=true samplesperbuffer=480 ! audio/x-raw,format=F32LE,layout=interleaved,rate=47904,"
        "channels=2 ! rawaudioparse use-sink-caps=false format=pcm pcm-format=f32le sample-rate=48000 "
        "num-channels=2",
        TRUE, &error);
    if (error) {
        g_error_free(error);
        return nullptr;
    }
    gst_object_set_name(GST_OBJECT(bin), name);
    return bin;
}

GType slowCardType()
{
    static GType type = 0;
    if (!type) {
        type = g_type_register_static_simple(
            GST_TYPE_DEVICE, "FusionSlowSoundCardDevice", sizeof(GstDeviceClass),
            [](gpointer klass, gpointer) { GST_DEVICE_CLASS(klass)->create_element = createSlowCard; },
            sizeof(GstDevice), nullptr, GTypeFlags(0));
    }
    return type;
}

GList* probeSlowCard(GstDeviceProvider*)
{
    GstCaps* caps = gst_caps_from_string("audio/x-raw,rate=48000,channels=2");
    GstStructure* properties =
        gst_structure_new("fake-proplist", "device.path", G_TYPE_STRING, kSlowCardId, nullptr);
    auto* device = GST_DEVICE(g_object_new(slowCardType(), "display-name", kSlowCardName, "device-class",
                                           "Audio/Source", "caps", caps, "properties", properties, nullptr));
    gst_caps_unref(caps);
    gst_structure_free(properties);
    return g_list_append(nullptr, device);
}

GType slowCardProviderType()
{
    static GType type = 0;
    if (!type) {
        type = g_type_register_static_simple(
            GST_TYPE_DEVICE_PROVIDER, "FusionSlowSoundCardProvider", sizeof(GstDeviceProviderClass),
            [](gpointer klass, gpointer) {
                auto* provider = GST_DEVICE_PROVIDER_CLASS(klass);
                provider->probe = probeSlowCard;
                gst_device_provider_class_set_static_metadata(provider, "Slow sound card", "Source/Audio",
                                                              "A device for the tests", "Fusion Live Studio");
            },
            sizeof(GstDeviceProvider), nullptr, GTypeFlags(0));
    }
    return type;
}

gboolean registerSlowCard(GstPlugin* plugin)
{
    return gst_device_provider_register(plugin, "fusionslowsoundcardprovider", GST_RANK_PRIMARY,
                                        slowCardProviderType());
}

// Frames of one input's sound that reach the audio hub: the arrival time of each block and
// the frames that came before it.
struct SoundCount {
    std::mutex mutex;
    QUuid input;
    bool counting = false;
    quint64 frames = 0;
    std::vector<std::pair<double, double>> points; // (seconds, frames before the block)
};

// Frames per second: the slope of the least-squares line through the blocks' arrivals. A busy
// computer (the shared macOS CI runners) hands blocks on tens of milliseconds late now and
// then; the first and the last arrival alone moved the rate by up to 0.6 % in 10 s.
double framesPerSecond(const std::vector<std::pair<double, double>>& points)
{
    const auto n = static_cast<double>(points.size());
    double meanT = 0.0;
    double meanF = 0.0;
    for (const auto& [t, f] : points) {
        meanT += t / n;
        meanF += f / n;
    }
    double num = 0.0;
    double den = 0.0;
    for (const auto& [t, f] : points) {
        num += (t - meanT) * (f - meanF);
        den += (t - meanT) * (t - meanT);
    }
    return den > 0.0 ? num / den : 0.0;
}

} // namespace

// A sound device of this computer whose sample clock runs slow fell behind the mix: the
// audio engine follows the computer's clock, so the master's sound came later and later (up
// to 50 ms with a USB camera's microphone, 2026-12-28) and the device's sound jumped back
// every few minutes. Its sound now follows the computer's clock: it no longer falls behind
// the time that passes on the computer's clock.
TEST(LocalSoundClock, SlowSoundCardIsResampledToTheComputersClock)
{
    ASSERT_TRUE(media::initializeGStreamer());
    static const bool registered = gst_plugin_register_static(
        GST_VERSION_MAJOR, GST_VERSION_MINOR, "fusionslowsoundcard", "A slow sound card for the tests",
        registerSlowCard, "1.0", "LGPL", "fusion", "fusion", "https://example.invalid");
    ASSERT_TRUE(registered);

    media::DeviceMonitor cameras(media::DeviceMonitor::Kind::Camera);
    media::DeviceMonitor microphones(media::DeviceMonitor::Kind::AudioInput);
    ASSERT_TRUE(microphones.start());
    ASSERT_TRUE(QTest::qWaitFor(
        [&]() { return microphones.find(QLatin1String(kSlowCardId), QString()).has_value(); }, kTimeoutMs));
    media::GstInputSourceFactory factory(&cameras, &microphones);
    const application::InputDefinition input = application::makeInputDefinition(
        InputType::AudioDevice, QLatin1String(kSlowCardName),
        QJsonObject{{QLatin1String(keys::kDeviceId), QLatin1String(kSlowCardId)},
                    {QLatin1String(keys::kDeviceName), QLatin1String(kSlowCardName)}});

    SoundCount count;
    count.input = input.id;
    const auto consumer = factory.audioHub().addConsumer([&count](const QUuid& id, GstSample* sample) {
        GstBuffer* buffer = gst_sample_get_buffer(sample);
        if (id != count.input || !buffer) {
            return;
        }
        std::lock_guard lock(count.mutex);
        if (!count.counting) {
            return;
        }
        count.points.emplace_back(static_cast<double>(g_get_monotonic_time()) / 1e6,
                                  static_cast<double>(count.frames));
        count.frames += gst_buffer_get_size(buffer) / (2 * sizeof(float));
    });

    std::unique_ptr<inputs::InputSource> source = factory.create(input, {640, 360, {30, 1}});
    source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->status() == inputs::InputStatus::Running; }, kTimeoutMs))
        << source->statusMessage().toStdString();
    QTest::qWait(12000); // the clock measured (from 2 s, trusted after 10 s)
    {
        std::lock_guard lock(count.mutex);
        count.counting = true;
    }
    QTest::qWait(static_cast<int>(kWindowSeconds * 1000));
    double rate = 0.0;
    {
        std::lock_guard lock(count.mutex);
        count.counting = false;
        ASSERT_GT(count.points.size(), 100U);
        rate = framesPerSecond(count.points);
    }
    factory.audioHub().removeConsumer(consumer);
    source->stopBlocking();

    // Without it the sound falls behind by 0.2 %: 20 ms in these 10 s. With it, it keeps up
    // (or catches up on what it fell behind before the clock was measured, by at most 0.3 %).
    const double behindMs = (kSampleRate - rate) * kWindowSeconds * 1000.0 / kSampleRate;
    EXPECT_LT(behindMs, 5.0) << rate << " frames per second; the card makes " << kSlowRate;
    EXPECT_LT(rate, kSampleRate * 1.003) << "no more than the catch-up";
}
