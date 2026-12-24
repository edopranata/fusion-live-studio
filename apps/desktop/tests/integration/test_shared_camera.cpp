#include "application/input_definition.h"
#include "gstreamer/device_monitor.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_runtime.h"
#include "inputs/input_source.h"

#include <QJsonObject>
#include <QTest>

#include <gst/gst.h>

#include <gtest/gtest.h>

#include <atomic>

using namespace fusion;
using application::InputType;
namespace keys = application::input_settings;

namespace {

// A camera made for the tests: a device provider whose one device gives a test pattern,
// so camera inputs can be run without a camera. Counts how often it is opened.
std::atomic<int> g_opens{0};
constexpr auto kFakeId = "fusion-fake-camera-1";
constexpr auto kFakeName = "Fusion Fake Camera";

GstElement* createFakeElement(GstDevice*, const gchar* name)
{
    ++g_opens;
    GstElement* source = gst_element_factory_make("videotestsrc", name);
    g_object_set(source, "is-live", TRUE, nullptr);
    return source;
}

GType fakeDeviceType()
{
    static GType type = 0;
    if (!type) {
        type = g_type_register_static_simple(
            GST_TYPE_DEVICE, "FusionFakeCameraDevice", sizeof(GstDeviceClass),
            [](gpointer klass, gpointer) { GST_DEVICE_CLASS(klass)->create_element = createFakeElement; },
            sizeof(GstDevice), nullptr, GTypeFlags(0));
    }
    return type;
}

GList* probeFake(GstDeviceProvider*)
{
    GstCaps* caps = gst_caps_from_string("video/x-raw,width=640,height=360,framerate=30/1");
    GstStructure* properties = gst_structure_new("fake-proplist", "device.path", G_TYPE_STRING, kFakeId, nullptr);
    GstDevice* device = GST_DEVICE(g_object_new(fakeDeviceType(), "display-name", kFakeName, "device-class",
                                                "Video/Source", "caps", caps, "properties", properties, nullptr));
    gst_caps_unref(caps);
    gst_structure_free(properties);
    return g_list_append(nullptr, device);
}

GType fakeProviderType()
{
    static GType type = 0;
    if (!type) {
        type = g_type_register_static_simple(
            GST_TYPE_DEVICE_PROVIDER, "FusionFakeCameraProvider", sizeof(GstDeviceProviderClass),
            [](gpointer klass, gpointer) {
                auto* provider = GST_DEVICE_PROVIDER_CLASS(klass);
                provider->probe = probeFake;
                gst_device_provider_class_set_static_metadata(provider, "Fake camera", "Source/Video",
                                                              "A test pattern as a camera", "Fusion Live Studio");
            },
            sizeof(GstDeviceProvider), nullptr, GTypeFlags(0));
    }
    return type;
}

gboolean registerFake(GstPlugin* plugin)
{
    return gst_device_provider_register(plugin, "fusionfakecameraprovider", GST_RANK_PRIMARY, fakeProviderType());
}

class SharedCameraTest : public ::testing::Test {
protected:
    static void SetUpTestSuite()
    {
        ASSERT_TRUE(media::initializeGStreamer());
        static const bool registered = gst_plugin_register_static(
            GST_VERSION_MAJOR, GST_VERSION_MINOR, "fusionfakecamera", "A camera for the tests", registerFake, "1.0",
            "LGPL", "fusion", "fusion", "https://example.invalid");
        ASSERT_TRUE(registered);
    }

    void SetUp() override
    {
        g_opens = 0;
        ASSERT_TRUE(m_cameras.start());
        ASSERT_TRUE(QTest::qWaitFor([&]() { return m_cameras.find(QLatin1String(kFakeId), QString()).has_value(); }, 10000))
            << "the fake camera is listed";
    }

    void TearDown() override
    {
        for (auto& source : m_sources) {
            source->stopBlocking();
        }
    }

    static application::InputDefinition camera(const char* name)
    {
        return application::makeInputDefinition(
            InputType::Camera, QLatin1String(name),
            QJsonObject{{QLatin1String(keys::kDeviceId), QLatin1String(kFakeId)},
                        {QLatin1String(keys::kDeviceName), QLatin1String(kFakeName)}});
    }

    inputs::InputSource& add(const char* name) { return add(camera(name)); }

    inputs::InputSource& add(const application::InputDefinition& input)
    {
        m_sources.push_back(m_factory.create(input, {640, 360, {30, 1}}));
        return *m_sources.back();
    }

    static bool runsWithPictures(const inputs::InputSource& source)
    {
        return QTest::qWaitFor([&]() { return source.status() == inputs::InputStatus::Running && source.frameCount() > 5; },
                               10000);
    }

    media::DeviceMonitor m_cameras{media::DeviceMonitor::Kind::Camera};
    media::GstInputSourceFactory m_factory{&m_cameras};
    std::vector<std::unique_ptr<inputs::InputSource>> m_sources;
};

} // namespace

// Windows gives a camera to one opener only: two inputs of one camera fought over it, each
// taking it from the other every 3 s (user's log, 2026-12-16).
TEST_F(SharedCameraTest, SecondInputOfACameraSharesItsPicture)
{
    inputs::InputSource& first = add("Camera");
    first.start();
    ASSERT_TRUE(runsWithPictures(first));
    inputs::InputSource& second = add("Camera 2");
    second.start();
    ASSERT_TRUE(runsWithPictures(second)) << "the second input gets the pictures of the first";
    EXPECT_EQ(g_opens.load(), 1) << "the camera is opened once";
    const quint64 before = first.frameCount();
    QTest::qWait(500);
    EXPECT_GT(first.frameCount(), before) << "the first input keeps its pictures";
}

TEST_F(SharedCameraTest, AnotherInputTakesTheCameraOverWhenTheFirstStops)
{
    inputs::InputSource& first = add("Camera");
    first.start();
    ASSERT_TRUE(runsWithPictures(first));
    inputs::InputSource& second = add("Camera 2");
    second.start();
    ASSERT_TRUE(runsWithPictures(second));

    first.stop();
    const quint64 before = second.frameCount();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return second.frameCount() > before + 10; }, 10000))
        << "the second input opens the camera itself";
    EXPECT_EQ(g_opens.load(), 2);
    EXPECT_EQ(second.status(), inputs::InputStatus::Running);

    first.start();
    EXPECT_TRUE(runsWithPictures(first)) << "the first input now follows the second";
    EXPECT_EQ(g_opens.load(), 2);
}

// A delay is the camera's (set on each of its inputs): the follower shows the first input's
// pictures, held back by its queue, and is not opened again (user's check on Windows,
// 2026-12-23: the follower restarted and followed with pictures that were not delayed).
TEST_F(SharedCameraTest, DelayOfTheCameraHoldsTheFollowersPicturesTooWithoutOpeningIt)
{
    auto firstDefinition = camera("Camera");
    auto secondDefinition = camera("Camera 2");
    inputs::InputSource& first = add(firstDefinition);
    first.start();
    ASSERT_TRUE(runsWithPictures(first));
    inputs::InputSource& second = add(secondDefinition);
    second.start();
    ASSERT_TRUE(runsWithPictures(second));

    for (auto* definition : {&firstDefinition, &secondDefinition}) {
        definition->settings.insert(QLatin1String(keys::kPictureDelay), 400);
    }
    ASSERT_TRUE(second.updateDefinition(secondDefinition)) << "the follower takes it without a restart";
    ASSERT_TRUE(first.updateDefinition(firstDefinition)) << "the first input changes its queue";
    QTest::qWait(50); // a picture already on its way
    const quint64 held = second.frameCount();
    QTest::qWait(250);
    EXPECT_LE(second.frameCount() - held, 1U) << "the follower's pictures wait in the first input's queue";
    EXPECT_TRUE(QTest::qWaitFor([&]() { return second.frameCount() > held + 10; }, 10000)) << "and come again";
    EXPECT_EQ(second.status(), inputs::InputStatus::Running);
    EXPECT_EQ(g_opens.load(), 1) << "the camera was not opened again";
}
