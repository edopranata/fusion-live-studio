// gio (pulled in by the RTSP server) has a member named "signals", which Qt defines as a
// macro: include it before any Qt header.
#if defined(FUSION_HAS_RTSP_SERVER)
#include <gst/rtsp-server/rtsp-server.h>
#endif

#include "application/project.h"
#include "core/secret_store.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_runtime.h"
#include "inputs/input_source.h"

#include <QJsonObject>
#include <QTcpServer>
#include <QTest>

#include <gst/gst.h>

#include <gtest/gtest.h>

#include <atomic>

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

application::InputDefinition ipCamera(const QString& url, const QString& user)
{
    return application::makeInputDefinition(
        InputType::IpCamera, QStringLiteral("PTZ video"),
        QJsonObject{{QLatin1String(keys::kUrl), url}, {QLatin1String(keys::kUsername), user}});
}

class IpCameraTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        auto initialized = media::initializeGStreamer();
        ASSERT_TRUE(initialized) << initialized.error().toString().toStdString();
        m_factory.setSecretStore(&m_secrets);
    }

    void storePassword(const application::InputDefinition& input, const QString& password)
    {
        m_secrets.writeSecret(application::inputPasswordAccount(input.id), password,
                              [](core::Result<void> result) { ASSERT_TRUE(result); });
    }

    core::MemorySecretStore m_secrets;
    media::GstInputSourceFactory m_factory{nullptr};
};

#if defined(FUSION_HAS_RTSP_SERVER)
// RTSP server on localhost serving a test pattern with tone, with basic authentication.
constexpr auto kEndlessStream =
    "( videotestsrc is-live=true ! video/x-raw,width=320,height=180,framerate=30/1 "
    "! x264enc tune=zerolatency speed-preset=ultrafast key-int-max=30 "
    "! rtph264pay name=pay0 pt=96 "
    "audiotestsrc is-live=true ! audioconvert ! opusenc ! rtpopuspay name=pay1 pt=97 )";

class RtspServer {
public:
    // launch: the media of each connection; shared: one media for every connection.
    explicit RtspServer(const char* launch = kEndlessStream, bool shared = true)
    {
        m_context = g_main_context_new();
        m_loop = g_main_loop_new(m_context, FALSE);
        m_server = gst_rtsp_server_new();
        gst_rtsp_server_set_address(m_server, "127.0.0.1");
        gst_rtsp_server_set_service(m_server, "0"); // any free port

        GstRTSPMediaFactory* factory = gst_rtsp_media_factory_new();
        gst_rtsp_media_factory_set_launch(factory, launch);
        gst_rtsp_media_factory_set_shared(factory, shared ? TRUE : FALSE);

        GstRTSPAuth* auth = gst_rtsp_auth_new();
        GstRTSPToken* token = gst_rtsp_token_new(GST_RTSP_TOKEN_MEDIA_FACTORY_ROLE, G_TYPE_STRING, "user", nullptr);
        gchar* basic = gst_rtsp_auth_make_basic("operator", "pa55word");
        gst_rtsp_auth_add_basic(auth, basic, token);
        g_free(basic);
        gst_rtsp_token_unref(token);
        gst_rtsp_server_set_auth(m_server, auth);
        g_object_unref(auth);
        gst_rtsp_media_factory_add_role(factory, "user", GST_RTSP_PERM_MEDIA_FACTORY_ACCESS, G_TYPE_BOOLEAN,
                                        TRUE, GST_RTSP_PERM_MEDIA_FACTORY_CONSTRUCT, G_TYPE_BOOLEAN, TRUE,
                                        nullptr);

        GstRTSPMountPoints* mounts = gst_rtsp_server_get_mount_points(m_server);
        gst_rtsp_mount_points_add_factory(mounts, "/stream1", factory);
        g_object_unref(mounts);

        m_sourceId = gst_rtsp_server_attach(m_server, m_context);
        m_port = gst_rtsp_server_get_bound_port(m_server);
        m_thread = g_thread_new("rtsp-server", [](gpointer loop) -> gpointer {
            g_main_loop_run(static_cast<GMainLoop*>(loop));
            return nullptr;
        }, m_loop);
    }

    ~RtspServer()
    {
        g_main_loop_quit(m_loop);
        g_thread_join(m_thread);
        if (GSource* source = g_main_context_find_source_by_id(m_context, m_sourceId)) {
            g_source_destroy(source);
        }
        g_object_unref(m_server);
        g_main_loop_unref(m_loop);
        g_main_context_unref(m_context);
    }

    [[nodiscard]] QString url() const { return QStringLiteral("rtsp://127.0.0.1:%1/stream1").arg(m_port); }

private:
    GMainContext* m_context = nullptr;
    GMainLoop* m_loop = nullptr;
    GstRTSPServer* m_server = nullptr;
    GThread* m_thread = nullptr;
    guint m_sourceId = 0;
    int m_port = 0;
};
#endif

} // namespace

TEST_F(IpCameraTest, UnreachableCameraIsDisconnectedAndRetried)
{
    quint16 port = 0;
    {
        QTcpServer probe;
        ASSERT_TRUE(probe.listen(QHostAddress::LocalHost));
        port = probe.serverPort();
    } // nothing listens on the port any more
    const auto definition = ipCamera(QStringLiteral("rtsp://127.0.0.1:%1/stream1").arg(port), QStringLiteral("u"));
    storePassword(definition, QStringLiteral("p"));
    auto source = m_factory.create(definition, smallFormat());
    source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->status() == InputStatus::Disconnected; }, kTimeoutMs))
        << inputs::inputStatusName(source->status()).toStdString();
    EXPECT_TRUE(source->statusMessage().contains(QStringLiteral("trying again")))
        << source->statusMessage().toStdString();
    EXPECT_FALSE(source->statusMessage().contains(QStringLiteral("p@"))); // no credentials shown
    // It tries again by itself (Starting, then Disconnected again).
    EXPECT_TRUE(QTest::qWaitFor([&]() { return source->status() == InputStatus::Starting; }, kTimeoutMs));
    source->stopBlocking();
    EXPECT_EQ(source->status(), InputStatus::Stopped);
    m_factory.waitIdle();
}

TEST_F(IpCameraTest, UnreachableCameraIsOfflineAfterThreeTriesAndReconnectTriesQuicklyAgain)
{
    quint16 port = 0;
    {
        QTcpServer probe;
        ASSERT_TRUE(probe.listen(QHostAddress::LocalHost));
        port = probe.serverPort();
    }
    const auto definition = ipCamera(QStringLiteral("rtsp://127.0.0.1:%1/stream1").arg(port), QStringLiteral("u"));
    storePassword(definition, QStringLiteral("p"));
    auto source = m_factory.create(definition, smallFormat());
    source->start();
    // Three quick tries, counted in the status...
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->statusMessage().contains(QStringLiteral("(1 of 3)")); },
                                kTimeoutMs))
        << source->statusMessage().toStdString();
    // ...then offline, trying only every 30 s.
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->statusMessage().contains(QStringLiteral("offline")); },
                                30000))
        << source->statusMessage().toStdString();
    EXPECT_EQ(source->status(), InputStatus::Disconnected);
    EXPECT_FALSE(QTest::qWaitFor([&]() { return source->status() == InputStatus::Starting; }, 6000))
        << "an offline camera is not tried every few seconds";
    // Reconnect (stop, start) begins with quick tries again.
    source->stop();
    source->start();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return source->statusMessage().contains(QStringLiteral("(1 of 3)")); },
                                kTimeoutMs))
        << source->statusMessage().toStdString();
    source->stopBlocking();
    m_factory.waitIdle();
}

TEST_F(IpCameraTest, ReceivesVideoAndAudioWithThePasswordFromTheCredentialStore)
{
#if !defined(FUSION_HAS_RTSP_SERVER)
    GTEST_SKIP() << "gst-rtsp-server is not installed";
#else
    if (!gst_registry_check_feature_version(gst_registry_get(), "x264enc", 1, 0, 0) ||
        !gst_registry_check_feature_version(gst_registry_get(), "opusenc", 1, 0, 0)) {
        GTEST_SKIP() << "x264enc or opusenc is not installed";
    }
    RtspServer server;
    const auto definition = ipCamera(server.url(), QStringLiteral("operator"));
    storePassword(definition, QStringLiteral("pa55word"));
    auto source = m_factory.create(definition, smallFormat());
    std::atomic<int> audioBlocks{0};
    const QUuid id = source->inputId();
    const auto consumer = m_factory.audioHub().addConsumer([&](const QUuid& from, GstSample*) {
        if (from == id) {
            audioBlocks.fetch_add(1);
        }
    });
    source->start();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return source->frameCount() >= 10; }, kTimeoutMs))
        << inputs::inputStatusName(source->status()).toStdString() << " "
        << source->statusMessage().toStdString();
    EXPECT_EQ(source->status(), InputStatus::Running);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return audioBlocks.load() >= 10; }, kTimeoutMs));
    m_factory.audioHub().removeConsumer(consumer);
    source->stopBlocking();
    m_factory.waitIdle();
#endif
}

TEST_F(IpCameraTest, WrongPasswordIsNotConnected)
{
#if !defined(FUSION_HAS_RTSP_SERVER)
    GTEST_SKIP() << "gst-rtsp-server is not installed";
#else
    if (!gst_registry_check_feature_version(gst_registry_get(), "x264enc", 1, 0, 0)) {
        GTEST_SKIP() << "x264enc is not installed";
    }
    RtspServer server;
    const auto definition = ipCamera(server.url(), QStringLiteral("operator"));
    storePassword(definition, QStringLiteral("wrong"));
    auto source = m_factory.create(definition, smallFormat());
    source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->status() == InputStatus::Disconnected; }, kTimeoutMs))
        << inputs::inputStatusName(source->status()).toStdString();
    EXPECT_EQ(source->frameCount(), 0u);
    EXPECT_FALSE(source->statusMessage().contains(QStringLiteral("wrong")));
    source->stopBlocking();
    m_factory.waitIdle();
#endif
}

TEST_F(IpCameraTest, CameraThatEndsItsStreamIsConnectedAgain)
{
#if !defined(FUSION_HAS_RTSP_SERVER)
    GTEST_SKIP() << "gst-rtsp-server is not installed";
#else
    if (!gst_registry_check_feature_version(gst_registry_get(), "x264enc", 1, 0, 0)) {
        GTEST_SKIP() << "x264enc is not installed";
    }
    // Every connection gets about 4 s of picture and sound, then the stream ends (as a
    // camera that closes its stream after a network drop or a restart).
    RtspServer server("( videotestsrc is-live=true num-buffers=120 "
                      "! video/x-raw,width=320,height=180,framerate=30/1 "
                      "! x264enc tune=zerolatency speed-preset=ultrafast key-int-max=30 "
                      "! rtph264pay name=pay0 pt=96 "
                      "audiotestsrc is-live=true num-buffers=170 ! audioconvert ! opusenc "
                      "! rtpopuspay name=pay1 pt=97 )",
                      false);
    const auto definition = ipCamera(server.url(), QStringLiteral("operator"));
    storePassword(definition, QStringLiteral("pa55word"));
    auto source = m_factory.create(definition, smallFormat());
    source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->frameCount() >= 10; }, kTimeoutMs))
        << inputs::inputStatusName(source->status()).toStdString() << " "
        << source->statusMessage().toStdString();
    // The end of the stream is a disconnection, not the end of a clip.
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->status() == InputStatus::Disconnected; }, kTimeoutMs))
        << inputs::inputStatusName(source->status()).toStdString() << " "
        << source->statusMessage().toStdString();
    EXPECT_TRUE(source->statusMessage().contains(QStringLiteral("trying again")))
        << source->statusMessage().toStdString();
    // It connects again by itself and pictures arrive again.
    const auto before = source->frameCount();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return source->frameCount() >= before + 10; }, kTimeoutMs))
        << inputs::inputStatusName(source->status()).toStdString() << " "
        << source->statusMessage().toStdString();
    source->stopBlocking();
    EXPECT_EQ(source->status(), InputStatus::Stopped);
    m_factory.waitIdle();
#endif
}
