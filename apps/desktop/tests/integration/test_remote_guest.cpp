// Remote guest input: the guest server (HTTPS, guest page, offers) and a guest's call into
// the input, on this computer only (loopback address). The "browser" is a GStreamer
// webrtcbin that sends a test picture (VP8) and a tone (Opus): no camera or microphone.

#include "application/input_definition.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/sample_hub.h"
#include "gstreamer/webrtc_guest.h"
#include "guest/guest_link.h"
#include "guest/guest_server.h"
#include "guest/self_signed_certificate.h"
#include "inputs/input_source.h"

#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#ifdef FUSION_HAS_WEBENGINE
#include <QWebEngineCertificateError>
#include <QWebEnginePage>
#include <QWebEnginePermission>
#include <QWebEngineProfile>
#endif

#define GST_USE_UNSTABLE_API
#include <gst/gst.h>
#include <gst/sdp/sdp.h>
#include <gst/webrtc/webrtc.h>
#include <gtest/gtest.h>

#include <atomic>
#include <memory>

using namespace fusion;
using application::InputType;
using inputs::InputStatus;
namespace keys = application::input_settings;

namespace {

constexpr int kTimeoutMs = 15000;

struct Response {
    int status = 0;
    QByteArray body;
    [[nodiscard]] QJsonObject json() const { return QJsonDocument::fromJson(body).object(); }
};

// One HTTPS request to the guest server, accepting its self-signed certificate.
Response request(QNetworkAccessManager& network, const QByteArray& method, const QString& url,
                 const QByteArray& body = {})
{
    QNetworkRequest req{QUrl(url)};
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    QNetworkReply* reply = network.sendCustomRequest(req, method, body);
    QObject::connect(reply, &QNetworkReply::sslErrors, reply, [reply](const QList<QSslError>&) { reply->ignoreSslErrors(); });
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(kTimeoutMs, &loop, &QEventLoop::quit);
    loop.exec();
    Response response;
    response.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    response.body = reply->readAll();
    reply->deleteLater();
    return response;
}

// The guest's side: a webrtcbin sending a test picture and a tone, as a browser would.
class FakeGuest {
public:
    // losesPackets: some of the picture's packets are lost on the way, once (as over Wi-Fi).
    explicit FakeGuest(bool losesPackets = false)
    {
        // As a browser's offer: the picture asks for lost packets again (NACK) and for keyframes (PLI).
        m_pipeline = gst_parse_launch(
            "webrtcbin name=w bundle-policy=max-bundle "
            "videotestsrc is-live=true pattern=ball ! video/x-raw,width=640,height=360,framerate=30/1 ! "
            "vp8enc name=enc deadline=1 keyframe-max-dist=100000 ! rtpvp8pay name=pay ! "
            "application/x-rtp,media=video,encoding-name=VP8,payload=96,"
            "rtcp-fb-nack=(boolean)true,rtcp-fb-nack-pli=(boolean)true ! w. "
            "audiotestsrc is-live=true wave=sine freq=440 ! audio/x-raw,rate=48000,channels=2 ! opusenc ! rtpopuspay ! "
            "application/x-rtp,media=audio,encoding-name=OPUS,payload=111 ! w.",
            nullptr);
        m_webrtc = gst_bin_get_by_name(GST_BIN(m_pipeline), "w");
        GstElement* encoder = gst_bin_get_by_name(GST_BIN(m_pipeline), "enc");
        GstPad* encoded = gst_element_get_static_pad(encoder, "src");
        gst_pad_add_probe(encoded, GST_PAD_PROBE_TYPE_EVENT_UPSTREAM, &FakeGuest::countKeyframeRequests, this, nullptr);
        gst_object_unref(encoded);
        gst_object_unref(encoder);
        if (losesPackets) {
            GstElement* payloader = gst_bin_get_by_name(GST_BIN(m_pipeline), "pay");
            GstPad* packets = gst_element_get_static_pad(payloader, "src");
            gst_pad_add_probe(packets, static_cast<GstPadProbeType>(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_BUFFER_LIST),
                              &FakeGuest::loseSomePackets, this, nullptr);
            gst_object_unref(packets);
            gst_object_unref(payloader);
        }
        GstWebRTCICE* ice = nullptr;
        g_object_get(m_webrtc, "ice-agent", &ice, nullptr);
        gboolean added = FALSE;
        g_signal_emit_by_name(ice, "add-local-ip-address", "127.0.0.1", &added);
        gst_object_unref(ice);
        gst_element_set_state(m_pipeline, GST_STATE_PLAYING);
    }
    ~FakeGuest()
    {
        gst_element_set_state(m_pipeline, GST_STATE_NULL);
        gst_object_unref(m_webrtc);
        gst_object_unref(m_pipeline);
    }
    FakeGuest(const FakeGuest&) = delete;
    FakeGuest& operator=(const FakeGuest&) = delete;

    // The offer with all candidates (non-trickle, as the guest page sends it).
    QString offer()
    {
        GstPromise* promise = gst_promise_new();
        g_signal_emit_by_name(m_webrtc, "create-offer", nullptr, promise);
        gst_promise_wait(promise);
        GstWebRTCSessionDescription* offer = nullptr;
        gst_structure_get(gst_promise_get_reply(promise), "offer", GST_TYPE_WEBRTC_SESSION_DESCRIPTION, &offer, nullptr);
        gst_promise_unref(promise);
        promise = gst_promise_new();
        g_signal_emit_by_name(m_webrtc, "set-local-description", offer, promise);
        gst_promise_wait(promise);
        gst_promise_unref(promise);
        gst_webrtc_session_description_free(offer);
        const bool gathered = QTest::qWaitFor([this] {
            GstWebRTCICEGatheringState state = GST_WEBRTC_ICE_GATHERING_STATE_NEW;
            g_object_get(m_webrtc, "ice-gathering-state", &state, nullptr);
            return state == GST_WEBRTC_ICE_GATHERING_STATE_COMPLETE;
        }, kTimeoutMs);
        EXPECT_TRUE(gathered);
        GstWebRTCSessionDescription* local = nullptr;
        g_object_get(m_webrtc, "local-description", &local, nullptr);
        gchar* text = gst_sdp_message_as_text(local->sdp);
        const QString sdp = QString::fromUtf8(text);
        g_free(text);
        gst_webrtc_session_description_free(local);
        return sdp;
    }

    bool takeAnswer(const QString& sdpText)
    {
        GstSDPMessage* sdp = nullptr;
        if (gst_sdp_message_new_from_text(sdpText.toUtf8().constData(), &sdp) != GST_SDP_OK) {
            return false;
        }
        GstWebRTCSessionDescription* answer = gst_webrtc_session_description_new(GST_WEBRTC_SDP_TYPE_ANSWER, sdp);
        GstPromise* promise = gst_promise_new();
        g_signal_emit_by_name(m_webrtc, "set-remote-description", answer, promise);
        gst_promise_wait(promise);
        gst_promise_unref(promise);
        gst_webrtc_session_description_free(answer);
        return true;
    }

    // Times the host asked this guest's encoder for a new keyframe (RTCP PLI).
    [[nodiscard]] int keyframeRequests() const { return m_keyframeRequests; }
    [[nodiscard]] int packetsSent() const { return m_packets; }

private:
    static GstPadProbeReturn countKeyframeRequests(GstPad*, GstPadProbeInfo* info, gpointer data)
    {
        if (gst_event_has_name(GST_PAD_PROBE_INFO_EVENT(info), "GstForceKeyUnit")) {
            ++static_cast<FakeGuest*>(data)->m_keyframeRequests;
        }
        return GST_PAD_PROBE_OK;
    }
    // After the call has started, 20 packets in a row never arrive. The payloader sends
    // packets one by one or in lists (several packets of one picture).
    [[nodiscard]] bool lost() { return isLost(++m_packets); }
    static bool isLost(int packet) { return packet > kFirstLostPacket && packet <= kFirstLostPacket + 20; }
    static GstPadProbeReturn loseSomePackets(GstPad*, GstPadProbeInfo* info, gpointer data)
    {
        auto* guest = static_cast<FakeGuest*>(data);
        if (GST_PAD_PROBE_INFO_TYPE(info) & GST_PAD_PROBE_TYPE_BUFFER_LIST) {
            GstBufferList* list = gst_buffer_list_make_writable(GST_PAD_PROBE_INFO_BUFFER_LIST(info));
            GST_PAD_PROBE_INFO_DATA(info) = list;
            for (guint i = 0; i < gst_buffer_list_length(list);) {
                if (guest->lost()) {
                    gst_buffer_list_remove(list, i, 1);
                } else {
                    ++i;
                }
            }
            return gst_buffer_list_length(list) == 0 ? GST_PAD_PROBE_DROP : GST_PAD_PROBE_OK;
        }
        return guest->lost() ? GST_PAD_PROBE_DROP : GST_PAD_PROBE_OK;
    }
    static constexpr int kFirstLostPacket = 100;

    GstElement* m_pipeline = nullptr;
    GstElement* m_webrtc = nullptr;
    std::atomic<int> m_keyframeRequests{0};
    std::atomic<int> m_packets{0};
};

class RemoteGuestTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        ASSERT_TRUE(media::initializeGStreamer());
        if (!media::webrtcAvailability()) {
            GTEST_SKIP() << "GStreamer WebRTC (webrtcbin, libnice) not available";
        }
        ASSERT_TRUE(m_folder.isValid());
        if (!guest::makeSelfSignedPem()) {
            GTEST_SKIP() << "This build cannot make the guest server's certificate (OpenSSL)";
        }
        m_server = std::make_unique<guest::GuestServer>(certificateFile(), &guest::makeSelfSignedPem);
        m_server->setBindAddress(QHostAddress::LocalHost);
        m_server->setPort(0); // any free port
        m_factory.setGuestServer(m_server.get());
        m_videoConsumer = m_factory.sampleHub().addConsumer([this](const QUuid& from, GstSample*) {
            if (from == m_inputId) {
                ++m_frames;
            }
        });
        m_audioConsumer = m_factory.audioHub().addConsumer([this](const QUuid& from, GstSample*) {
            if (from == m_inputId) {
                ++m_sounds;
            }
        });
    }
    void TearDown() override
    {
        if (m_source) {
            m_source->stopBlocking();
        }
        m_factory.sampleHub().removeConsumer(m_videoConsumer);
        m_factory.audioHub().removeConsumer(m_audioConsumer);
        m_factory.waitIdle();
    }

    [[nodiscard]] QString certificateFile() const { return m_folder.filePath(QStringLiteral("guest/certificate.pem")); }

    void startInput()
    {
        m_token = guest::makeGuestToken();
        const auto input = application::makeInputDefinition(InputType::RemoteGuest, QStringLiteral("Guest"),
                                                            QJsonObject{{QLatin1String(keys::kGuestToken), m_token}});
        m_source = m_factory.create(input, {1280, 720, {30, 1}});
        m_inputId = m_source->inputId();
        m_source->start();
    }
    [[nodiscard]] QString link(const QString& action = {}) const
    {
        const QString base = guest::guestLink(QStringLiteral("127.0.0.1"), m_server->port(), m_token);
        return action.isEmpty() ? base : base + QLatin1Char('/') + action;
    }
    // The guest joins: offer, answer; returns the session.
    QString join(FakeGuest& fake)
    {
        const QByteArray body = QJsonDocument(QJsonObject{{QStringLiteral("sdp"), fake.offer()},
                                                          {QStringLiteral("name"), QStringLiteral("Ann")}})
                                    .toJson(QJsonDocument::Compact);
        const Response answer = request(m_network, "POST", link(QStringLiteral("offer")), body);
        EXPECT_EQ(answer.status, 200) << answer.body.constData();
        m_answer = answer.json().value(QStringLiteral("sdp")).toString();
        EXPECT_TRUE(fake.takeAnswer(m_answer));
        return answer.json().value(QStringLiteral("session")).toString();
    }
    bool live(const QString& session)
    {
        return request(m_network, "GET", link(QStringLiteral("status?session=") + session))
            .json()
            .value(QStringLiteral("live"))
            .toBool();
    }

    QTemporaryDir m_folder;
    std::unique_ptr<guest::GuestServer> m_server;
    media::GstInputSourceFactory m_factory{nullptr, nullptr};
    std::unique_ptr<inputs::InputSource> m_source;
    QUuid m_inputId;
    QString m_token;
    QString m_answer; // the host's last answer (SDP)
    QNetworkAccessManager m_network;
    media::SampleHub::ConsumerId m_videoConsumer = 0;
    media::SampleHub::ConsumerId m_audioConsumer = 0;
    std::atomic<int> m_frames{0};
    std::atomic<int> m_sounds{0};
};

} // namespace

TEST_F(RemoteGuestTest, WaitingInputServesItsPageOnlyAtItsLink)
{
    startInput();
    EXPECT_EQ(m_source->status(), InputStatus::Disconnected) << m_source->statusMessage().toStdString();
    ASSERT_TRUE(m_server->isListening());
    ASSERT_EQ(m_server->links(m_token), QStringList{link()});

    const Response page = request(m_network, "GET", link());
    EXPECT_EQ(page.status, 200);
    EXPECT_TRUE(page.body.contains("Join the show as a guest"));

    const QString other = guest::guestLink(QStringLiteral("127.0.0.1"), m_server->port(), guest::makeGuestToken());
    EXPECT_EQ(request(m_network, "GET", other).status, 404);
    EXPECT_EQ(request(m_network, "GET", QStringLiteral("https://127.0.0.1:%1/").arg(m_server->port())).status, 404);
    EXPECT_EQ(request(m_network, "POST", link(QStringLiteral("offer")), "{}").status, 400);
    EXPECT_FALSE(live(QStringLiteral("nothing")));

    // The certificate is kept, readable only by the user (on Windows Qt does not read the
    // NTFS rights; the file is in the user's own AppData there).
    QFile certificate(certificateFile());
    ASSERT_TRUE(certificate.exists());
#ifndef Q_OS_WIN
    EXPECT_EQ(certificate.permissions() & (QFileDevice::ReadGroup | QFileDevice::ReadOther), QFileDevice::Permissions());
#endif

    // Stopped: the link is gone, and with the last guest input the server stops listening.
    m_source->stop();
    EXPECT_FALSE(m_server->isListening());
}

TEST_F(RemoteGuestTest, GuestCallBringsPictureAndSoundUntilTheHostDisconnects)
{
    startInput();
    FakeGuest fake;
    const QString session = join(fake);
    ASSERT_FALSE(session.isEmpty());

    ASSERT_TRUE(QTest::qWaitFor([this] { return m_frames > 30 && m_sounds > 30; }, kTimeoutMs))
        << "frames " << m_frames << ", sound blocks " << m_sounds;
    EXPECT_EQ(m_source->status(), InputStatus::Running);
    EXPECT_EQ(m_source->statusMessage(), QStringLiteral("The guest is connected.")) << "no name in the log";
    EXPECT_EQ(m_source->guestName(), QStringLiteral("Ann"));
    EXPECT_TRUE(live(session));
    // The guest's own size, like an IP camera's; Program and scenes place it.
    EXPECT_EQ(m_source->lastFrame().size(), QSize(640, 360));

    m_source->disconnectGuest();
    EXPECT_FALSE(live(session)) << "the guest's page learns that the call ended";
    EXPECT_EQ(m_source->status(), InputStatus::Disconnected);
    EXPECT_TRUE(m_server->isListening()) << "the input waits for its guest again";
    m_factory.waitIdle();
    const int frames = m_frames;
    QTest::qWait(500);
    EXPECT_LE(m_frames - frames, 1);
}

TEST_F(RemoteGuestTest, GuestWhoLeavesCanJoinAgain)
{
    startInput();
    {
        FakeGuest first;
        const QString session = join(first);
        ASSERT_TRUE(QTest::qWaitFor([this] { return m_frames > 10; }, kTimeoutMs));
        const QByteArray leave = QJsonDocument(QJsonObject{{QStringLiteral("session"), session}}).toJson();
        EXPECT_EQ(request(m_network, "POST", link(QStringLiteral("leave")), leave).status, 200);
        EXPECT_FALSE(live(session));
        EXPECT_EQ(m_source->status(), InputStatus::Disconnected);
    }
    m_factory.waitIdle();
    m_frames = 0;
    FakeGuest second;
    const QString session = join(second);
    ASSERT_TRUE(QTest::qWaitFor([this] { return m_frames > 10; }, kTimeoutMs));
    EXPECT_TRUE(live(session));

    // Joining again while in the call (a reloaded page) takes the call's place.
    FakeGuest reloaded;
    const QString next = join(reloaded);
    EXPECT_NE(next, session);
    EXPECT_FALSE(live(session));
    EXPECT_TRUE(live(next));
}

TEST_F(RemoteGuestTest, LostPacketsAreAskedForAgainAndBringANewKeyframe)
{
    startInput();
    FakeGuest fake(true);
    join(fake);
    // The host asks for lost packets again (NACK) on the picture.
    EXPECT_TRUE(m_answer.contains(QStringLiteral("a=rtcp-fb:96 nack\r\n")) ||
                m_answer.contains(QStringLiteral("a=rtcp-fb:96 nack\n")))
        << m_answer.toStdString();

    ASSERT_TRUE(QTest::qWaitFor([&fake] { return fake.packetsSent() > 130; }, kTimeoutMs))
        << "packets " << fake.packetsSent();
    // Packets lost for good: the host does not show the damaged pictures but asks the guest
    // for a keyframe at once (the guest's encoder makes none by itself here), and goes on.
    ASSERT_TRUE(QTest::qWaitFor([&fake] { return fake.keyframeRequests() > 0; }, kTimeoutMs));
    const int frames = m_frames;
    ASSERT_TRUE(QTest::qWaitFor([this, frames] { return m_frames > frames + 30; }, kTimeoutMs))
        << "the picture goes on after the keyframe";
    EXPECT_EQ(m_source->status(), InputStatus::Running);
}

TEST_F(RemoteGuestTest, CertificateIsKeptForTheNextStart)
{
    startInput();
    ASSERT_TRUE(m_server->isListening());
    m_source->stop();
    QFile file(certificateFile());
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QByteArray pem = file.readAll();
    EXPECT_FALSE(guest::privateKeyFromPem(pem).isNull());

    // A server that could not make one uses the kept certificate.
    guest::GuestServer again(certificateFile(), [] {
        return core::Result<QByteArray>(core::makeError(core::ErrorCode::Unknown, QStringLiteral("test"), QStringLiteral("no")));
    });
    again.setBindAddress(QHostAddress::LocalHost);
    again.setPort(0);
    struct Nobody : guest::GuestEndpoint {
        void offerFromGuest(const QString&, const QString&, AnswerCallback done) override { done(Answer{}); }
        bool guestSessionLive(const QString&) const override { return false; }
        void guestLeft(const QString&) override {}
    } nobody;
    const QString token = guest::makeGuestToken();
    ASSERT_TRUE(again.addGuest(token, &nobody));
    EXPECT_EQ(request(m_network, "GET", guest::guestLink(QStringLiteral("127.0.0.1"), again.port(), token)).status, 200);
    again.removeGuest(token, &nobody);
    EXPECT_FALSE(again.isListening());
}

#ifdef FUSION_HAS_WEBENGINE
// The guest page in Chromium: its offer (Chromium's codecs, RTX, FEC), the camera and
// microphone (Chromium's test devices), the self-signed certificate accepted as a guest
// would, and Leave.
TEST_F(RemoteGuestTest, BrowserGuestJoinsAndLeavesFromTheGuestPage)
{
    startInput();
    QWebEngineProfile profile; // off the record: nothing is kept
    QWebEnginePage page(&profile);
    QObject::connect(&page, &QWebEnginePage::certificateError,
                     [](QWebEngineCertificateError error) { error.acceptCertificate(); });
    QObject::connect(&page, &QWebEnginePage::permissionRequested,
                     [](QWebEnginePermission permission) { permission.grant(); });
    bool loaded = false;
    QObject::connect(&page, &QWebEnginePage::loadFinished, [&loaded](bool ok) { loaded = ok; });
    page.load(QUrl(link()));
    ASSERT_TRUE(QTest::qWaitFor([&loaded] { return loaded; }, kTimeoutMs));

    page.runJavaScript(QStringLiteral("window.fusionGuest.join()"));
    ASSERT_TRUE(QTest::qWaitFor([this] { return m_frames > 30 && m_sounds > 30; }, 30000))
        << "frames " << m_frames << ", sound blocks " << m_sounds << "; " << m_source->statusMessage().toStdString();
    EXPECT_EQ(m_source->status(), InputStatus::Running);
    QString state;
    ASSERT_TRUE(QTest::qWaitFor([&] {
        page.runJavaScript(QStringLiteral("window.fusionGuest.state()"),
                           [&state](const QVariant& value) { state = value.toString(); });
        return state == QLatin1String("live");
    }, kTimeoutMs)) << state.toStdString();

    page.runJavaScript(QStringLiteral("window.fusionGuest.leave()"));
    ASSERT_TRUE(QTest::qWaitFor([this] { return m_source->status() == InputStatus::Disconnected; }, kTimeoutMs));
}
#endif
