#include "application/input_definition.h"
#include "gstreamer/device_monitor.h"
#include "gstreamer/gst_input_source.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_runtime.h"
#include "inputs/input_source.h"

#include <QJsonObject>
#include <QTest>

#include <gst/gst.h>

#include <gtest/gtest.h>

using namespace fusion;
using application::InputType;
namespace keys = application::input_settings;

namespace {

// A camera and its microphone made for the tests. The microphone is listed only when a test
// adds it, as at the start of the application on a Mac (2026-12-23): the cameras were
// listed a moment before the audio inputs, and the camera opened without its sound.
constexpr auto kCameraId = "fusion-fake-sound-camera";
constexpr auto kCameraName = "Fusion Fake Camera With Sound";
constexpr auto kMicrophoneId = "fusion-fake-camera-microphone";
constexpr auto kMicrophoneName = "Fusion Fake Camera Microphone";
constexpr int kTimeoutMs = 10000;

GstElement* createElement(GstDevice* device, const gchar* name)
{
    gchar* deviceName = gst_device_get_display_name(device);
    const bool camera = g_strcmp0(deviceName, kCameraName) == 0;
    g_free(deviceName);
    const char* description =
        camera ? "videotestsrc is-live=true ! capsfilter caps=video/x-raw,width=640,height=360,framerate=30/1"
               : "audiotestsrc is-live=true ! capsfilter caps=audio/x-raw,rate=48000,channels=2";
    GError* error = nullptr;
    GstElement* bin = gst_parse_bin_from_description(description, TRUE, &error);
    if (error) {
        g_error_free(error);
        return nullptr;
    }
    gst_object_set_name(GST_OBJECT(bin), name);
    return bin;
}

GType fakeDeviceType()
{
    static GType type = 0;
    if (!type) {
        type = g_type_register_static_simple(
            GST_TYPE_DEVICE, "FusionFakeSoundCameraDevice", sizeof(GstDeviceClass),
            [](gpointer klass, gpointer) { GST_DEVICE_CLASS(klass)->create_element = createElement; },
            sizeof(GstDevice), nullptr, GTypeFlags(0));
    }
    return type;
}

// A floating reference, as every new GstObject.
GstDevice* makeDevice(const char* id, const char* name, const char* deviceClass, const char* caps)
{
    GstCaps* deviceCaps = gst_caps_from_string(caps);
    GstStructure* properties = gst_structure_new("fake-proplist", "device.path", G_TYPE_STRING, id, nullptr);
    auto* device = GST_DEVICE(g_object_new(fakeDeviceType(), "display-name", name, "device-class", deviceClass,
                                           "caps", deviceCaps, "properties", properties, nullptr));
    gst_caps_unref(deviceCaps);
    gst_structure_free(properties);
    return device;
}

GList* probeCameras(GstDeviceProvider*)
{
    return g_list_append(nullptr, makeDevice(kCameraId, kCameraName, "Video/Source",
                                             "video/x-raw,width=640,height=360,framerate=30/1"));
}

GList* probeNothing(GstDeviceProvider*)
{
    return nullptr;
}

// The device monitor asks only providers whose class names its kind of device.
template <GList* (*Probe)(GstDeviceProvider*), bool Video>
GType providerType(const char* typeName)
{
    static GType type = 0;
    if (!type) {
        type = g_type_register_static_simple(
            GST_TYPE_DEVICE_PROVIDER, typeName, sizeof(GstDeviceProviderClass),
            [](gpointer klass, gpointer) {
                auto* provider = GST_DEVICE_PROVIDER_CLASS(klass);
                provider->probe = Probe;
                gst_device_provider_class_set_static_metadata(provider, "Fake camera with sound",
                                                              Video ? "Source/Video" : "Source/Audio",
                                                              "Devices for the tests", "Fusion Live Studio");
            },
            sizeof(GstDeviceProvider), nullptr, GTypeFlags(0));
    }
    return type;
}

gboolean registerFakes(GstPlugin* plugin)
{
    return gst_device_provider_register(plugin, "fusionfakesoundcameraprovider", GST_RANK_PRIMARY,
                                        providerType<probeCameras, true>("FusionFakeSoundCameraProvider")) &&
           gst_device_provider_register(plugin, "fusionfakecameramicprovider", GST_RANK_PRIMARY,
                                        providerType<probeNothing, false>("FusionFakeCameraMicProvider"));
}

class CameraSoundTest : public ::testing::Test {
protected:
    static void SetUpTestSuite()
    {
        ASSERT_TRUE(media::initializeGStreamer());
        static const bool registered = gst_plugin_register_static(
            GST_VERSION_MAJOR, GST_VERSION_MINOR, "fusionfakesoundcamera", "A camera with sound for the tests",
            registerFakes, "1.0", "LGPL", "fusion", "fusion", "https://example.invalid");
        ASSERT_TRUE(registered);
    }

    void SetUp() override
    {
        ASSERT_TRUE(m_cameras.start());
        ASSERT_TRUE(m_microphones.start());
        ASSERT_TRUE(QTest::qWaitFor(
            [&]() { return m_cameras.find(QLatin1String(kCameraId), QString()).has_value(); }, kTimeoutMs))
            << "the fake camera is listed";
    }

    void TearDown() override
    {
        if (m_source) {
            m_source->stopBlocking();
        }
    }

    quint64 soundBlocks() { return m_factory.audioHub().publishCounts().value(m_input.id); }

    media::DeviceMonitor m_cameras{media::DeviceMonitor::Kind::Camera};
    media::DeviceMonitor m_microphones{media::DeviceMonitor::Kind::AudioInput};
    media::GstInputSourceFactory m_factory{&m_cameras, &m_microphones};
    application::InputDefinition m_input = application::makeInputDefinition(
        InputType::Camera, QLatin1String(kCameraName),
        QJsonObject{{QLatin1String(keys::kDeviceId), QLatin1String(kCameraId)},
                    {QLatin1String(keys::kDeviceName), QLatin1String(kCameraName)},
                    {QLatin1String(keys::kAudioDeviceId), QLatin1String(kMicrophoneId)},
                    {QLatin1String(keys::kAudioDeviceName), QLatin1String(kMicrophoneName)}});
    std::unique_ptr<inputs::InputSource> m_source;
};

} // namespace

TEST_F(CameraSoundTest, SoundListedAfterTheCameraOpenedJoinsIt)
{
    m_source = m_factory.create(m_input, {640, 360, {30, 1}});
    m_source->start();
    ASSERT_TRUE(QTest::qWaitFor(
        [&]() { return m_source->status() == inputs::InputStatus::Running && m_source->frameCount() > 5; },
        kTimeoutMs))
        << m_source->statusMessage().toStdString();
    QTest::qWait(300);
    EXPECT_EQ(soundBlocks(), 0u) << "no sound while the microphone is not listed";

    GstDeviceProvider* provider = gst_device_provider_factory_get_by_name("fusionfakecameramicprovider");
    ASSERT_NE(provider, nullptr);
    // The test keeps its own reference: the provider drops its reference when the device is
    // removed, and the device must outlive that for the unref at the end.
    GstDevice* microphone = GST_DEVICE(gst_object_ref_sink(
        makeDevice(kMicrophoneId, kMicrophoneName, "Audio/Source", "audio/x-raw,rate=48000,channels=2")));
    gst_device_provider_device_add(provider, microphone);

    EXPECT_TRUE(QTest::qWaitFor([&]() { return soundBlocks() > 10; }, kTimeoutMs))
        << "the camera was opened again with its sound";
    EXPECT_TRUE(QTest::qWaitFor(
        [&]() { return m_source->status() == inputs::InputStatus::Running; }, kTimeoutMs));
    const quint64 frames = m_source->frameCount();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_source->frameCount() > frames + 5; }, kTimeoutMs))
        << "the picture goes on";

    // Listed again (a rescan) opens nothing again: the camera keeps running with its sound.
    const quint64 before = m_source->frameCount();
    emit m_microphones.deviceAdded(*m_microphones.find(QLatin1String(kMicrophoneId), QString()));
    QTest::qWait(300);
    EXPECT_GT(m_source->frameCount(), before);
    EXPECT_EQ(m_source->status(), inputs::InputStatus::Running);

    m_source->stopBlocking();
    m_source.reset();
    gst_device_provider_device_remove(provider, microphone);
    gst_object_unref(microphone);
    gst_object_unref(provider);
}
