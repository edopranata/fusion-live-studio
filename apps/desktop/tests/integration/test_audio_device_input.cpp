#include "application/input_definition.h"
#include "gstreamer/device_monitor.h"
#include "gstreamer/gst_input_source.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_runtime.h"
#include "inputs/input_source.h"

#include <QJsonObject>
#include <QTest>

#include <gst/gst.h>

#include <atomic>

#include <gtest/gtest.h>

using namespace fusion;
using application::InputType;
namespace keys = application::input_settings;

namespace {

// A sound card made for the tests: its element is a live tone. The test makes it fail as a
// sound card does on Windows ("Failed to read from device") through the newest element.
constexpr auto kSoundCardId = "fusion-fake-sound-card";
constexpr auto kSoundCardName = "Fusion Fake Sound Card";
constexpr int kTimeoutMs = 10000;

GWeakRef& newestSource()
{
    static GWeakRef ref;
    static const bool initialized = [] {
        g_weak_ref_init(&ref, nullptr);
        return true;
    }();
    Q_UNUSED(initialized);
    return ref;
}

// While set, the sound card cannot be opened (another program holds it): its element fails
// when it starts, as wasapi2src does ("Could not open resource for reading").
std::atomic<bool> g_soundCardTaken{false};

GstElement* createElement(GstDevice*, const gchar* name)
{
    GError* error = nullptr;
    GstElement* bin = gst_parse_bin_from_description(
        g_soundCardTaken.load()
            ? "filesrc location=fusion-sound-card-taken.raw ! rawaudioparse use-sink-caps=false format=pcm "
              "pcm-format=f32le sample-rate=48000 num-channels=2"
            : "audiotestsrc is-live=true ! capsfilter caps=audio/x-raw,rate=48000,channels=2",
        TRUE, &error);
    if (error) {
        g_error_free(error);
        return nullptr;
    }
    gst_object_set_name(GST_OBJECT(bin), name);
    g_weak_ref_set(&newestSource(), bin);
    return bin;
}

GType fakeDeviceType()
{
    static GType type = 0;
    if (!type) {
        type = g_type_register_static_simple(
            GST_TYPE_DEVICE, "FusionFakeSoundCardDevice", sizeof(GstDeviceClass),
            [](gpointer klass, gpointer) { GST_DEVICE_CLASS(klass)->create_element = createElement; },
            sizeof(GstDevice), nullptr, GTypeFlags(0));
    }
    return type;
}

GList* probeSoundCard(GstDeviceProvider*)
{
    GstCaps* caps = gst_caps_from_string("audio/x-raw,rate=48000,channels=2");
    GstStructure* properties =
        gst_structure_new("fake-proplist", "device.path", G_TYPE_STRING, kSoundCardId, nullptr);
    auto* device = GST_DEVICE(g_object_new(fakeDeviceType(), "display-name", kSoundCardName, "device-class",
                                           "Audio/Source", "caps", caps, "properties", properties, nullptr));
    gst_caps_unref(caps);
    gst_structure_free(properties);
    return g_list_append(nullptr, device);
}

GType providerType()
{
    static GType type = 0;
    if (!type) {
        type = g_type_register_static_simple(
            GST_TYPE_DEVICE_PROVIDER, "FusionFakeSoundCardProvider", sizeof(GstDeviceProviderClass),
            [](gpointer klass, gpointer) {
                auto* provider = GST_DEVICE_PROVIDER_CLASS(klass);
                provider->probe = probeSoundCard;
                gst_device_provider_class_set_static_metadata(provider, "Fake sound card", "Source/Audio",
                                                              "Devices for the tests", "Fusion Live Studio");
            },
            sizeof(GstDeviceProvider), nullptr, GTypeFlags(0));
    }
    return type;
}

gboolean registerFakes(GstPlugin* plugin)
{
    return gst_device_provider_register(plugin, "fusionfakesoundcardprovider", GST_RANK_PRIMARY, providerType());
}

class AudioDeviceInputTest : public ::testing::Test {
protected:
    static void SetUpTestSuite()
    {
        ASSERT_TRUE(media::initializeGStreamer());
        static const bool registered = gst_plugin_register_static(
            GST_VERSION_MAJOR, GST_VERSION_MINOR, "fusionfakesoundcard", "A sound card for the tests",
            registerFakes, "1.0", "LGPL", "fusion", "fusion", "https://example.invalid");
        ASSERT_TRUE(registered);
    }

    void SetUp() override
    {
        ASSERT_TRUE(m_microphones.start());
        ASSERT_TRUE(QTest::qWaitFor(
            [&]() { return m_microphones.find(QLatin1String(kSoundCardId), QString()).has_value(); }, kTimeoutMs))
            << "the fake sound card is listed";
    }

    void TearDown() override
    {
        g_soundCardTaken = false;
        if (m_source) {
            m_source->stopBlocking();
        }
    }

    quint64 soundBlocks() { return m_factory.audioHub().publishCounts().value(m_input.id); }

    // The sound card stops taking part, as wasapi2src reports it.
    static void failSoundCard()
    {
        auto* source = static_cast<GstElement*>(g_weak_ref_get(&newestSource()));
        ASSERT_NE(source, nullptr);
        gst_element_post_message(source, gst_message_new_error(GST_OBJECT(source),
                                                               g_error_new_literal(GST_RESOURCE_ERROR,
                                                                                   GST_RESOURCE_ERROR_READ,
                                                                                   "Failed to read from device"),
                                                               "test: device invalidated"));
        gst_object_unref(source);
    }

    media::DeviceMonitor m_cameras{media::DeviceMonitor::Kind::Camera};
    media::DeviceMonitor m_microphones{media::DeviceMonitor::Kind::AudioInput};
    media::GstInputSourceFactory m_factory{&m_cameras, &m_microphones};
    application::InputDefinition m_input = application::makeInputDefinition(
        InputType::AudioDevice, QLatin1String(kSoundCardName),
        QJsonObject{{QLatin1String(keys::kDeviceId), QLatin1String(kSoundCardId)},
                    {QLatin1String(keys::kDeviceName), QLatin1String(kSoundCardName)}});
    std::unique_ptr<inputs::InputSource> m_source;
};

} // namespace

// A sound card that drops out now and then in a long session (another program taking its
// driver, its software rearranging its devices) comes back every time: once its sound has
// kept coming, its tries after an error start from the first again. Before, only a picture
// did that, so an audio input was given up for good at its sixth drop-out (user's log
// 2026-12-29: "tries again ... 4 of 5" after minutes of sound).
TEST_F(AudioDeviceInputTest, SoundCardThatDropsOutAgainAndAgainComesBackEveryTime)
{
    m_source = m_factory.create(m_input, {640, 360, {30, 1}});
    m_source->start();
    constexpr int kDropOuts = 7; // more than the tries after an error (5)
    for (int k = 1; k <= kDropOuts; ++k) {
        ASSERT_TRUE(QTest::qWaitFor([&]() { return m_source->status() == inputs::InputStatus::Running; },
                                    kTimeoutMs))
            << "back after drop-out " << k - 1 << ": " << m_source->statusMessage().toStdString();
        const quint64 before = soundBlocks();
        QTest::qWait(2500); // the sound keeps coming
        ASSERT_GT(soundBlocks(), before + 100) << "sound before drop-out " << k;
        failSoundCard();
        ASSERT_TRUE(QTest::qWaitFor([&]() { return m_source->status() != inputs::InputStatus::Running; },
                                    kTimeoutMs))
            << "drop-out " << k << " seen";
    }
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_source->status() == inputs::InputStatus::Running; }, kTimeoutMs))
        << "back after the last drop-out: " << m_source->statusMessage().toStdString();
    const quint64 before = soundBlocks();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return soundBlocks() > before + 50; }, kTimeoutMs)) << "its sound comes";
}

// A sound card that another program keeps (an ASIO driver that opens the computer's devices
// exclusively, user's log 2026-12-29) cannot be opened for longer than the quick tries: the
// input waits, tried again every 10 s, and comes back by itself once the card is free.
// Before, it stayed in error until a Reconnect.
TEST_F(AudioDeviceInputTest, SoundCardTakenByAnotherProgramComesBackOnceFree)
{
    m_source = m_factory.create(m_input, {640, 360, {30, 1}});
    m_source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_source->status() == inputs::InputStatus::Running; }, kTimeoutMs))
        << m_source->statusMessage().toStdString();
    g_soundCardTaken = true;
    failSoundCard();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_source->statusMessage().contains(QLatin1String("every 10 s")); },
                                30000))
        << "past the quick tries: " << m_source->statusMessage().toStdString();
    EXPECT_EQ(m_source->status(), inputs::InputStatus::Disconnected) << "waits, not in error";
    QTest::qWait(1000);

    g_soundCardTaken = false;
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_source->status() == inputs::InputStatus::Running; }, 15000))
        << "back once free: " << m_source->statusMessage().toStdString();
    const quint64 before = soundBlocks();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return soundBlocks() > before + 50; }, kTimeoutMs)) << "its sound comes";
}
