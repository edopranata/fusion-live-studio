#include "application/project.h"
#include "gstreamer/device_monitor.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_ndi.h"
#include "gstreamer/gst_output_sink.h"
#include "gstreamer/gst_runtime.h"
#include "inputs/input_source.h"
#include "output/output_sink.h"

#include <QJsonObject>
#include <QTest>
#include <QUuid>

#include <gst/gst.h>

#include <gtest/gtest.h>

using namespace fusion;
using application::InputType;
using inputs::InputStatus;
namespace keys = application::input_settings;

namespace {

constexpr int kTimeoutMs = 15000;

application::VideoFormat smallFormat()
{
    return {320, 180, {30, 1}};
}

class NdiTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        auto initialized = media::initializeGStreamer();
        ASSERT_TRUE(initialized) << initialized.error().toString().toStdString();
    }

    static bool ndiAvailable() { return static_cast<bool>(media::ndiAvailability()); }

    // NDI announces itself on the local network: only with FUSION_TEST_NDI=1.
    static bool loopbackAllowed() { return qEnvironmentVariableIntValue("FUSION_TEST_NDI") == 1; }

    output::OutputConfig ndiConfig(const QString& name) const
    {
        output::OutputConfig config;
        config.name = QStringLiteral("NDI");
        config.video = smallFormat();
        config.container = output::Container::Ndi;
        config.target = name;
        config.displayTarget = name;
        return config;
    }

    media::GstInputSourceFactory m_factory{nullptr};
};

} // namespace

TEST_F(NdiTest, ProviderIsKeptOutOfGenericDeviceMonitors)
{
    GstPluginFeature* feature = gst_registry_lookup_feature(gst_registry_get(), "ndideviceprovider");
    if (!feature) {
        GTEST_SKIP() << "GStreamer NDI plugin is not installed";
    }
    EXPECT_EQ(gst_plugin_feature_get_rank(feature), static_cast<guint>(GST_RANK_NONE));
    gst_object_unref(feature);

    GstDeviceMonitor* monitor = gst_device_monitor_new();
    gst_device_monitor_add_filter(monitor, "Video/Source", nullptr);
    gchar** providers = gst_device_monitor_get_providers(monitor);
    for (gchar** provider = providers; provider && *provider; ++provider) {
        EXPECT_STRNE(*provider, "ndideviceprovider");
    }
    g_strfreev(providers);
    gst_object_unref(monitor);
}

TEST_F(NdiTest, TheRuntimeDownloadIsOfferedOnlyWhenTheRuntimeIsMissing)
{
    // A link to NDI's own download over HTTPS; the runtime itself is never shipped.
    EXPECT_TRUE(media::ndiRuntimeDownloadUrl().startsWith(QStringLiteral("https://")));

    if (ndiAvailable()) {
        EXPECT_FALSE(media::ndiRuntimeMissing());
        EXPECT_FALSE(media::ndiRuntimePath().isEmpty());
        return;
    }
    GstElementFactory* plugin = gst_element_factory_find("ndisrc");
    if (!plugin) {
        // Without the GStreamer plugin a runtime would not help: nothing to download.
        EXPECT_FALSE(media::ndiRuntimeMissing());
        return;
    }
    gst_object_unref(plugin);
    EXPECT_TRUE(media::ndiRuntimeMissing());
    EXPECT_TRUE(media::ndiAvailability().error().recoverySuggestion.contains(QStringLiteral("Get NDI Runtime")));
}

TEST_F(NdiTest, WithoutTheRuntimeInputsOutputsAndDiscoveryExplainWhatToInstall)
{
    if (ndiAvailable()) {
        GTEST_SKIP() << "NDI runtime is installed: " << media::ndiRuntimePath().toStdString();
    }
    const QString reason = media::ndiAvailability().error().userMessage();
    EXPECT_FALSE(reason.isEmpty());

    media::DeviceMonitor monitor(media::DeviceMonitor::Kind::NdiSource);
    auto started = monitor.start();
    ASSERT_FALSE(started);
    EXPECT_EQ(started.error().userMessage(), reason);
    EXPECT_FALSE(monitor.isStarted());

    auto source = m_factory.create(
        application::makeInputDefinition(InputType::Ndi, QStringLiteral("Studio"),
                                         QJsonObject{{QLatin1String(keys::kNdiName), QStringLiteral("PC (OBS)")}}),
        smallFormat());
    source->start();
    EXPECT_EQ(source->status(), InputStatus::Error);
    EXPECT_EQ(source->statusMessage(), reason);

    media::GstOutputSink sink(m_factory.sampleHub(), m_factory.audioHub());
    sink.start(ndiConfig(QStringLiteral("Fusion test")));
    EXPECT_TRUE(QTest::qWaitFor([&]() { return sink.state() == output::SinkState::Failed; }, kTimeoutMs));
    EXPECT_EQ(sink.lastError(), reason);
}

// Sends a test pattern with tone as NDI and receives it with an NDI input, found through
// discovery: output, discovery and input together.
TEST_F(NdiTest, LoopbackSendsAndReceivesVideoAndAudio)
{
    if (!ndiAvailable()) {
        GTEST_SKIP() << "NDI runtime is not installed";
    }
    if (!loopbackAllowed()) {
        GTEST_SKIP() << "announces an NDI source on the network; set FUSION_TEST_NDI=1";
    }
    // Sender: a test pattern with tone, taken from the hubs like an ISO recording.
    auto pattern = m_factory.create(
        application::makeInputDefinition(InputType::TestPattern, QStringLiteral("Bars"),
                                         QJsonObject{{QLatin1String(keys::kTone), true}}),
        smallFormat());
    pattern->start();
    const QString name = QStringLiteral("Fusion test %1").arg(QUuid::createUuid().toString(QUuid::Id128).left(8));
    output::OutputConfig config = ndiConfig(name);
    config.videoSourceId = pattern->inputId();
    config.audioSourceId = pattern->inputId();
    media::GstOutputSink sink(m_factory.sampleHub(), m_factory.audioHub());
    sink.start(config);
    ASSERT_TRUE(QTest::qWaitFor([&]() { return sink.state() == output::SinkState::Running; }, kTimeoutMs))
        << output::sinkStateName(sink.state()).toStdString() << " " << sink.lastError().toStdString();

    // Discovery lists it as "MACHINE (name)".
    media::DeviceMonitor monitor(media::DeviceMonitor::Kind::NdiSource);
    ASSERT_TRUE(monitor.start());
    QString fullName;
    ASSERT_TRUE(QTest::qWaitFor(
        [&]() {
            for (const media::MediaDevice& device : monitor.devices()) {
                if (device.displayName.contains(name)) {
                    fullName = device.displayName;
                    return true;
                }
            }
            return false;
        },
        kTimeoutMs));

    // Receiver.
    auto receiver = m_factory.create(
        application::makeInputDefinition(InputType::Ndi, QStringLiteral("Loopback"),
                                         QJsonObject{{QLatin1String(keys::kNdiName), fullName}}),
        smallFormat());
    std::atomic<int> audioBlocks{0};
    const QUuid receiverId = receiver->inputId();
    const auto consumer = m_factory.audioHub().addConsumer([&](const QUuid& id, GstSample*) {
        if (id == receiverId) {
            audioBlocks.fetch_add(1);
        }
    });
    receiver->start();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return receiver->frameCount() >= 10; }, kTimeoutMs))
        << inputs::inputStatusName(receiver->status()).toStdString() << " "
        << receiver->statusMessage().toStdString();
    EXPECT_EQ(receiver->status(), InputStatus::Running);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return audioBlocks.load() >= 10; }, kTimeoutMs));
    m_factory.audioHub().removeConsumer(consumer);

    receiver->stopBlocking();
    sink.stopBlocking(3000);
    pattern->stopBlocking();
    m_factory.waitIdle();
}
