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

// Cameras made for the tests: one that offers its 720p mode as MJPEG and uncompressed (as
// most USB cameras do on Windows and Linux), and one that sends uncompressed pictures only
// (as an HDMI capture device).
constexpr auto kMjpegId = "fusion-fake-mjpeg-camera";
constexpr auto kMjpegName = "Fusion Fake MJPEG Camera";
constexpr auto kRawId = "fusion-fake-raw-camera";
constexpr auto kRawName = "Fusion Fake Raw Camera";
constexpr auto kMode = "width=1280,height=720,framerate=30/1";

GstElement* createCamera(GstDevice* device, const gchar* name)
{
    gchar* deviceName = gst_device_get_display_name(device);
    const bool mjpeg = g_strcmp0(deviceName, kMjpegName) == 0;
    g_free(deviceName);
    const QString description = QStringLiteral("videotestsrc is-live=true ! capsfilter caps=video/x-raw,%1%2")
                                    .arg(QLatin1String(kMode), mjpeg ? QStringLiteral(" ! jpegenc") : QString());
    GError* error = nullptr;
    GstElement* bin = gst_parse_bin_from_description(description.toUtf8().constData(), TRUE, &error);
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
            GST_TYPE_DEVICE, "FusionFakeMjpegCameraDevice", sizeof(GstDeviceClass),
            [](gpointer klass, gpointer) { GST_DEVICE_CLASS(klass)->create_element = createCamera; },
            sizeof(GstDevice), nullptr, GTypeFlags(0));
    }
    return type;
}

GstDevice* makeCamera(const char* id, const char* name, bool mjpeg)
{
    const QString capsText = (mjpeg ? QStringLiteral("image/jpeg,%1; ") : QString()) + QStringLiteral("video/x-raw,%1");
    GstCaps* caps = gst_caps_from_string(capsText.arg(QLatin1String(kMode)).toUtf8().constData());
    GstStructure* properties = gst_structure_new("fake-proplist", "device.path", G_TYPE_STRING, id, nullptr);
    auto* device = GST_DEVICE(g_object_new(fakeDeviceType(), "display-name", name, "device-class", "Video/Source",
                                           "caps", caps, "properties", properties, nullptr));
    gst_caps_unref(caps);
    gst_structure_free(properties);
    return device;
}

GList* probeFake(GstDeviceProvider*)
{
    GList* devices = g_list_append(nullptr, makeCamera(kMjpegId, kMjpegName, true));
    return g_list_append(devices, makeCamera(kRawId, kRawName, false));
}

GType fakeProviderType()
{
    static GType type = 0;
    if (!type) {
        type = g_type_register_static_simple(
            GST_TYPE_DEVICE_PROVIDER, "FusionFakeMjpegCameraProvider", sizeof(GstDeviceProviderClass),
            [](gpointer klass, gpointer) {
                auto* provider = GST_DEVICE_PROVIDER_CLASS(klass);
                provider->probe = probeFake;
                gst_device_provider_class_set_static_metadata(provider, "Fake MJPEG cameras", "Source/Video",
                                                              "Test patterns as cameras", "Fusion Live Studio");
            },
            sizeof(GstDeviceProvider), nullptr, GTypeFlags(0));
    }
    return type;
}

gboolean registerFake(GstPlugin* plugin)
{
    return gst_device_provider_register(plugin, "fusionfakemjpegcameraprovider", GST_RANK_PRIMARY,
                                        fakeProviderType());
}

class CameraMjpegTest : public ::testing::Test {
protected:
    static void SetUpTestSuite()
    {
        ASSERT_TRUE(media::initializeGStreamer());
        static const bool registered = gst_plugin_register_static(
            GST_VERSION_MAJOR, GST_VERSION_MINOR, "fusionfakemjpegcamera", "Cameras for the tests", registerFake,
            "1.0", "LGPL", "fusion", "fusion", "https://example.invalid");
        ASSERT_TRUE(registered);
    }

    void SetUp() override
    {
        ASSERT_TRUE(m_cameras.start());
        ASSERT_TRUE(QTest::qWaitFor(
            [&]() { return m_cameras.find(QLatin1String(kMjpegId), QString()).has_value(); }, 10000))
            << "the fake cameras are listed";
    }

    void TearDown() override
    {
        if (m_source) {
            m_source->stopBlocking();
        }
    }

    media::GstInputSource& start(const char* id, const char* name)
    {
        const auto input = application::makeInputDefinition(
            InputType::Camera, QLatin1String(name),
            QJsonObject{{QLatin1String(keys::kDeviceId), QLatin1String(id)},
                        {QLatin1String(keys::kDeviceName), QLatin1String(name)}});
        m_source = m_factory.create(input, {1280, 720, {30, 1}});
        m_source->start();
        auto* source = dynamic_cast<media::GstInputSource*>(m_source.get());
        EXPECT_NE(source, nullptr);
        return *source;
    }

    static bool runsWithPictures(const inputs::InputSource& source)
    {
        return QTest::qWaitFor(
            [&]() { return source.status() == inputs::InputStatus::Running && source.frameCount() > 5; }, 10000);
    }

    media::DeviceMonitor m_cameras{media::DeviceMonitor::Kind::Camera};
    media::GstInputSourceFactory m_factory{&m_cameras};
    std::unique_ptr<inputs::InputSource> m_source;
};

} // namespace

// Two uncompressed 1080p cameras on one USB controller starved one another (Windows,
// 2026-12-17): a mode the camera also offers as MJPEG is asked for that way.
TEST_F(CameraMjpegTest, CameraOfferingMjpegSendsJpegPictures)
{
    media::GstInputSource& source = start(kMjpegId, kMjpegName);
    ASSERT_TRUE(runsWithPictures(source)) << source.statusMessage().toStdString();
    EXPECT_TRUE(source.decodesJpeg());
}

TEST_F(CameraMjpegTest, CameraWithoutMjpegStaysUncompressed)
{
    media::GstInputSource& source = start(kRawId, kRawName);
    ASSERT_TRUE(runsWithPictures(source)) << source.statusMessage().toStdString();
    EXPECT_FALSE(source.decodesJpeg());
}
