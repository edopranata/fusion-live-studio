// Remote guest input: the guest server (HTTPS, guest page, offers) and a guest's call into
// the input, on this computer only (loopback address). The "browser" is a GStreamer
// webrtcbin that sends a test picture (VP8) and a tone (Opus): no camera or microphone; it
// takes the return feed (Program and the mix-minus) as the guest page does.

#include "application/audio_settings.h"
#include "application/input_definition.h"
#include "audio/mix_state.h"
#include "gstreamer/gst_audio_engine.h"
#include "gstreamer/gst_program_output.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/sample_hub.h"
#include "gstreamer/webrtc_guest.h"
#include "guest/guest_link.h"
#include "guest/guest_offer.h"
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
#include <QRegularExpression>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#ifdef FUSION_HAS_WEBENGINE
#include <QWebEngineCertificateError>
#include <QWebEnginePage>
#include <QWebEnginePermission>
#include <QWebEngineProfile>
#include <QWebEngineSettings>
#endif

#define GST_USE_UNSTABLE_API
#include <gst/gst.h>
#include <gst/sdp/sdp.h>
#include <gst/webrtc/webrtc.h>
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <iostream>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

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
// With takesReturn its streams are sendrecv (the guest page), else sendonly (the page of
// version 0.3); it counts the pictures and sound blocks it decodes from the host.
#define TWCC_EXTMAP "extmap-4=(string)http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01"

class FakeGuest {
public:
    // losesPackets: some of the picture's packets are lost on the way, once (as over Wi-Fi).
    // missesFirstPicture: the first packets of the picture, its first keyframe among them,
    // never arrive (sent before the host listened, or lost), so no loss shows at the host.
    // sendsNoSound: the sound is offered but never sent (a phone whose microphone does not
    // record). clockSkewPpm: the guest's clock runs this much fast (or slow, below 0), as a
    // phone's sample clock against the computer's. losesSoundPackets: every tenth packet of
    // the sound never arrives (Wi-Fi). sendsH264: the picture is H.264 and the offer names H.264
    // before VP8, as a phone with a hardware H.264 encoder (VP8 stays for the return feed).
    explicit FakeGuest(bool takesReturn = true, bool losesPackets = false, bool missesFirstPicture = false,
                       bool sendsNoSound = false, int clockSkewPpm = 0, bool losesSoundPackets = false,
                       bool sendsH264 = false)
        : m_missesFirstPicture(missesFirstPicture), m_sendsH264(sendsH264)
    {
        // As a browser's offer: the picture asks for lost packets again (NACK) and for keyframes (PLI);
        // picture and sound offer transport-wide congestion control (TWCC).
        const QByteArray picture =
            sendsH264 ? QByteArrayLiteral(
                            "videoconvert ! video/x-raw,format=I420 ! "
                            "x264enc name=enc tune=zerolatency speed-preset=ultrafast key-int-max=100000 ! "
                            "video/x-h264,profile=constrained-baseline ! "
                            "rtph264pay name=pay config-interval=-1 aggregate-mode=zero-latency ! "
                            "application/x-rtp,media=video,encoding-name=H264,payload=102,"
                            "packetization-mode=(string)1,")
                      : QByteArrayLiteral("vp8enc name=enc deadline=1 keyframe-max-dist=100000 ! rtpvp8pay name=pay ! "
                                          "application/x-rtp,media=video,encoding-name=VP8,payload=96,");
        m_pipeline = gst_parse_launch(
            ("webrtcbin name=w bundle-policy=max-bundle "
             "videotestsrc is-live=true pattern=ball ! video/x-raw,width=640,height=360,framerate=30/1 ! " +
             picture +
             "rtcp-fb-nack=(boolean)true,rtcp-fb-nack-pli=(boolean)true,rtcp-fb-transport-cc=(boolean)true," TWCC_EXTMAP " ! w. "
             "audiotestsrc is-live=true wave=sine freq=440 ! audio/x-raw,rate=48000,channels=2 ! opusenc ! rtpopuspay name=soundpay ! "
             "application/x-rtp,media=audio,encoding-name=OPUS,payload=111,rtcp-fb-transport-cc=(boolean)true," TWCC_EXTMAP " ! w.")
                .constData(),
            nullptr);
        m_webrtc = gst_bin_get_by_name(GST_BIN(m_pipeline), "w");
        GstElement* encoder = gst_bin_get_by_name(GST_BIN(m_pipeline), "enc");
        GstPad* encoded = gst_element_get_static_pad(encoder, "src");
        gst_pad_add_probe(encoded, GST_PAD_PROBE_TYPE_EVENT_UPSTREAM, &FakeGuest::countKeyframeRequests, this, nullptr);
        gst_object_unref(encoded);
        gst_object_unref(encoder);
        if (losesPackets || missesFirstPicture) {
            GstElement* payloader = gst_bin_get_by_name(GST_BIN(m_pipeline), "pay");
            GstPad* packets = gst_element_get_static_pad(payloader, "src");
            gst_pad_add_probe(packets, static_cast<GstPadProbeType>(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_BUFFER_LIST),
                              &FakeGuest::loseSomePackets, this, nullptr);
            gst_object_unref(packets);
            gst_object_unref(payloader);
        }
        if (losesSoundPackets) {
            GstElement* payloader = gst_bin_get_by_name(GST_BIN(m_pipeline), "soundpay");
            GstPad* packets = gst_element_get_static_pad(payloader, "src");
            gst_pad_add_probe(packets, GST_PAD_PROBE_TYPE_BUFFER,
                              [](GstPad*, GstPadProbeInfo*, gpointer data) {
                                  auto* count = static_cast<std::atomic<int>*>(data);
                                  return count->fetch_add(1) % 10 == 9 ? GST_PAD_PROBE_DROP : GST_PAD_PROBE_OK;
                              },
                              &m_soundPackets, nullptr);
            gst_object_unref(packets);
            gst_object_unref(payloader);
        }
        if (sendsNoSound) {
            GstElement* payloader = gst_bin_get_by_name(GST_BIN(m_pipeline), "soundpay");
            GstPad* packets = gst_element_get_static_pad(payloader, "src");
            gst_pad_add_probe(packets, static_cast<GstPadProbeType>(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_BUFFER_LIST),
                              [](GstPad*, GstPadProbeInfo*, gpointer) { return GST_PAD_PROBE_DROP; }, nullptr, nullptr);
            gst_object_unref(packets);
            gst_object_unref(payloader);
        }
        GstWebRTCICE* ice = nullptr;
        g_object_get(m_webrtc, "ice-agent", &ice, nullptr);
        gboolean added = FALSE;
        g_signal_emit_by_name(ice, "add-local-ip-address", "127.0.0.1", &added);
        gst_object_unref(ice);
        GArray* transceivers = nullptr;
        g_signal_emit_by_name(m_webrtc, "get-transceivers", &transceivers);
        for (guint i = 0; i < transceivers->len; ++i) {
            g_object_set(g_array_index(transceivers, GstWebRTCRTPTransceiver*, i), "direction",
                         takesReturn ? GST_WEBRTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV
                                     : GST_WEBRTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY,
                         nullptr);
        }
        g_array_unref(transceivers);
        g_signal_connect(m_webrtc, "pad-added", G_CALLBACK(&FakeGuest::onStream), this);
        if (clockSkewPpm != 0) {
            GstClock* clock = GST_CLOCK(g_object_new(GST_TYPE_SYSTEM_CLOCK, nullptr));
            const GstClockTime now = gst_clock_get_internal_time(clock);
            gst_clock_set_calibration(clock, now, now, static_cast<GstClockTime>(1'000'000 + clockSkewPpm), 1'000'000);
            gst_pipeline_use_clock(GST_PIPELINE(m_pipeline), clock);
            gst_object_unref(clock);
        }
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
        if (m_sendsH264) {
            offerVp8Too(offer->sdp);
        }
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

    // As a phone's offer: H.264 first (what it sends), then VP8 (what it can also decode). The
    // offer of webrtcbin names only the codec of its sending pad.
    static void offerVp8Too(GstSDPMessage* sdp)
    {
        for (guint i = 0; i < gst_sdp_message_medias_len(sdp); ++i) {
            auto* media = const_cast<GstSDPMedia*>(gst_sdp_message_get_media(sdp, i));
            if (g_strcmp0(gst_sdp_media_get_media(media), "video") != 0) {
                continue;
            }
            gst_sdp_media_add_format(media, "96");
            gst_sdp_media_add_attribute(media, "rtpmap", "96 VP8/90000");
            for (const char* feedback : {"96 nack", "96 nack pli", "96 transport-cc"}) {
                gst_sdp_media_add_attribute(media, "rtcp-fb", feedback);
            }
        }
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

    std::atomic<int> returnFrames{0};
    std::atomic<int> returnSounds{0};
    std::atomic<int> returnWidth{0};
    // Decoded sound blocks that do not start where the one before ended (more than 5 ms
    // apart: a gap or an overlap the guest hears as a break).
    std::atomic<int> soundBreaks{0};

    // Times the host asked this guest's encoder for a new keyframe (RTCP PLI).
    [[nodiscard]] int keyframeRequests() const { return m_keyframeRequests; }
    [[nodiscard]] int packetsSent() const { return m_packets; }

private:
    // A stream from the host: decoded into a fakesink that counts it.
    static void onStream(GstElement* webrtc, GstPad* pad, gpointer data)
    {
        if (GST_PAD_DIRECTION(pad) != GST_PAD_SRC) {
            return;
        }
        auto* self = static_cast<FakeGuest*>(data);
        GstElement* decoder = gst_element_factory_make("decodebin", nullptr);
        g_signal_connect(decoder, "pad-added", G_CALLBACK(&FakeGuest::onDecoded), self);
        GstObject* parent = gst_element_get_parent(webrtc);
        gst_bin_add(GST_BIN(parent), decoder);
        gst_object_unref(parent);
        gst_element_sync_state_with_parent(decoder);
        GstPad* sink = gst_element_get_static_pad(decoder, "sink");
        gst_pad_link(pad, sink);
        gst_object_unref(sink);
    }
    static void onDecoded(GstElement* decoder, GstPad* pad, gpointer data)
    {
        GstCaps* caps = gst_pad_get_current_caps(pad);
        if (!caps) {
            caps = gst_pad_query_caps(pad, nullptr);
        }
        const GstStructure* structure = gst_caps_get_structure(caps, 0);
        const bool video = g_str_has_prefix(gst_structure_get_name(structure), "video");
        gst_caps_unref(caps);
        GstElement* sink = gst_element_factory_make("fakesink", nullptr);
        g_object_set(sink, "sync", FALSE, nullptr);
        GstObject* parent = gst_element_get_parent(decoder);
        gst_bin_add(GST_BIN(parent), sink);
        gst_object_unref(parent);
        gst_element_sync_state_with_parent(sink);
        GstPad* sinkPad = gst_element_get_static_pad(sink, "sink");
        gst_pad_link(pad, sinkPad);
        gst_pad_add_probe(sinkPad, GST_PAD_PROBE_TYPE_BUFFER,
                          video ? &FakeGuest::countFrame : &FakeGuest::countSound, data, nullptr);
        gst_object_unref(sinkPad);
    }
    static GstPadProbeReturn countFrame(GstPad* pad, GstPadProbeInfo*, gpointer data)
    {
        auto* self = static_cast<FakeGuest*>(data);
        if (GstCaps* caps = gst_pad_get_current_caps(pad)) {
            gint width = 0;
            gst_structure_get_int(gst_caps_get_structure(caps, 0), "width", &width);
            self->returnWidth = width;
            gst_caps_unref(caps);
        }
        ++self->returnFrames;
        return GST_PAD_PROBE_OK;
    }
    static GstPadProbeReturn countSound(GstPad*, GstPadProbeInfo* info, gpointer data)
    {
        auto* self = static_cast<FakeGuest*>(data);
        GstBuffer* buffer = GST_PAD_PROBE_INFO_BUFFER(info);
        if (buffer && GST_BUFFER_PTS_IS_VALID(buffer) && GST_BUFFER_DURATION_IS_VALID(buffer)) {
            const auto pts = static_cast<gint64>(GST_BUFFER_PTS(buffer));
            if (self->m_soundEnd >= 0 && std::abs(pts - self->m_soundEnd) > 5 * GST_MSECOND) {
                ++self->soundBreaks;
            }
            self->m_soundEnd = pts + static_cast<gint64>(GST_BUFFER_DURATION(buffer));
        }
        ++self->returnSounds;
        return GST_PAD_PROBE_OK;
    }

    static GstPadProbeReturn countKeyframeRequests(GstPad*, GstPadProbeInfo* info, gpointer data)
    {
        if (gst_event_has_name(GST_PAD_PROBE_INFO_EVENT(info), "GstForceKeyUnit")) {
            ++static_cast<FakeGuest*>(data)->m_keyframeRequests;
        }
        return GST_PAD_PROBE_OK;
    }
    // After the call has started, 20 packets in a row never arrive. The payloader sends
    // packets one by one or in lists (several packets of one picture).
    [[nodiscard]] bool lost()
    {
        const int packet = ++m_packets;
        return m_missesFirstPicture ? packet <= kMissedFirstPackets : isLost(packet);
    }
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
    static constexpr int kMissedFirstPackets = 40;

    GstElement* m_pipeline = nullptr;
    GstElement* m_webrtc = nullptr;
    gint64 m_soundEnd = -1; // streaming thread only
    std::atomic<int> m_keyframeRequests{0};
    std::atomic<int> m_packets{0};
    std::atomic<int> m_soundPackets{0};
    bool m_missesFirstPicture = false;
    bool m_sendsH264 = false;
};

// Publishes Program (grey 1280×720 NV12 at 30 fps) to the video hub and a mix-minus (10 ms
// blocks of a 1 kHz square) to the audio hub, as the program output and the audio engine
// do, until destroyed: timestamped evenly, but they arrive in bursts (four sound blocks every
// 40 ms), as the engine's do.
class ReturnFeedSource {
public:
    ReturnFeedSource(media::SampleHub& video, media::SampleHub& audio, const QUuid& guestInput)
    {
        m_thread = std::thread([this, &video, &audio, guestInput] {
            GstCaps* videoCaps = gst_caps_from_string("video/x-raw,format=NV12,width=1280,height=720,framerate=30/1");
            GstCaps* audioCaps = gst_caps_from_string("audio/x-raw,format=F32LE,layout=interleaved,channels=2,rate=48000");
            auto next = std::chrono::steady_clock::now();
            for (int tick = 0; m_running; ++tick) {
                const auto pts = static_cast<GstClockTime>(tick) * 10 * GST_MSECOND;
                if (tick % 3 == 0) {
                    GstBuffer* frame = gst_buffer_new_allocate(nullptr, 1280 * 720 * 3 / 2, nullptr);
                    gst_buffer_memset(frame, 0, 0x80, 1280 * 720 * 3 / 2);
                    GST_BUFFER_PTS(frame) = pts;
                    GST_BUFFER_DURATION(frame) = GST_SECOND / 30;
                    GstSample* sample = gst_sample_new(frame, videoCaps, nullptr, nullptr);
                    video.publish(media::GstProgramOutput::programId(), sample);
                    gst_sample_unref(sample);
                    gst_buffer_unref(frame);
                }
                GstBuffer* block = gst_buffer_new_allocate(nullptr, 480 * 2 * sizeof(float), nullptr);
                GstMapInfo map;
                gst_buffer_map(block, &map, GST_MAP_WRITE);
                for (gsize i = 0; i < 480 * 2; ++i) {
                    reinterpret_cast<float*>(map.data)[i] = (i / 2) % 48 < 24 ? 0.1F : -0.1F; // 1 kHz square
                }
                gst_buffer_unmap(block, &map);
                GST_BUFFER_PTS(block) = pts;
                GST_BUFFER_DURATION(block) = 10 * GST_MSECOND;
                GstSample* sample = gst_sample_new(block, audioCaps, nullptr, nullptr);
                audio.publish(application::mixMinusHubId(guestInput), sample);
                gst_sample_unref(sample);
                gst_buffer_unref(block);
                if (tick % 4 == 3) {
                    next += std::chrono::milliseconds(40);
                    std::this_thread::sleep_until(next);
                }
            }
            gst_caps_unref(videoCaps);
            gst_caps_unref(audioCaps);
        });
    }
    ~ReturnFeedSource()
    {
        m_running = false;
        m_thread.join();
    }
    ReturnFeedSource(const ReturnFeedSource&) = delete;
    ReturnFeedSource& operator=(const ReturnFeedSource&) = delete;

private:
    std::atomic<bool> m_running{true};
    std::thread m_thread;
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

    void startInput(const QString& quality = {})
    {
        m_token = guest::makeGuestToken();
        QJsonObject settings{{QLatin1String(keys::kGuestToken), m_token}};
        if (!quality.isEmpty()) {
            settings.insert(QLatin1String(keys::kGuestQuality), quality);
        }
        const auto input = application::makeInputDefinition(InputType::RemoteGuest, QStringLiteral("Guest"), settings);
        m_source = m_factory.create(input, {1280, 720, {30, 1}});
        m_inputId = m_source->inputId();
        m_source->start();
    }
    // A guest whose clock runs skewPpm fast (or slow): its sound reaches the audio hub on an
    // even timeline that follows the computer's clock: each block's time stamp is where the
    // previous blocks' lengths end (the audio engine starts a sound anew 30 ms off). Time
    // stamps, not arrival times: a busy machine (the macOS CI runners) hands blocks on in
    // bunches either way.
    void expectSoundAtItsPace(int skewPpm)
    {
        startInput();
        std::mutex mutex;
        std::vector<std::pair<qint64, qint64>> blocks; // time stamp, length (µs)
        const auto consumer = m_factory.audioHub().addConsumer([&](const QUuid& from, GstSample* sample) {
            if (from == m_inputId) {
                GstBuffer* buffer = gst_sample_get_buffer(sample);
                std::lock_guard lock(mutex);
                blocks.emplace_back(static_cast<qint64>(GST_BUFFER_PTS(buffer) / 1000),
                                    static_cast<qint64>(GST_BUFFER_DURATION(buffer) / 1000));
            }
        });
        FakeGuest fake(true, false, false, false, skewPpm);
        ASSERT_FALSE(join(fake).isEmpty());
        ASSERT_TRUE(QTest::qWaitFor([this] { return m_sounds > 30; }, kTimeoutMs));
        QTest::qWait(2000); // the clocks are compared first
        {
            std::lock_guard lock(mutex);
            blocks.clear();
        }
        QTest::qWait(6000);
        m_factory.audioHub().removeConsumer(consumer);
        std::lock_guard lock(mutex);
        ASSERT_GT(blocks.size(), 250U);
        qint64 lengths = 0;
        qint64 largest = 0;
        for (std::size_t i = 1; i < blocks.size(); ++i) {
            lengths += blocks[i - 1].second;
            largest = std::max(largest, std::abs(blocks[i].first - blocks.front().first - lengths));
        }
        std::cout << "[guest] clock " << skewPpm / 10'000.0 << " %: time stamps at most " << largest / 1000
                  << " ms off the blocks' lengths\n";
        // Following the guest's clock instead, they drifted 35-40 ms off in 6 s.
        EXPECT_LT(largest, 10'000);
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
        m_lastAnswer = answer.json();
        return answer.json().value(QStringLiteral("session")).toString();
    }
    QJsonObject status(const QString& session)
    {
        return request(m_network, "GET", link(QStringLiteral("status?session=") + session)).json();
    }
    bool live(const QString& session) { return status(session).value(QStringLiteral("live")).toBool(); }

    QTemporaryDir m_folder;
    std::unique_ptr<guest::GuestServer> m_server;
    media::GstInputSourceFactory m_factory{nullptr, nullptr};
    std::unique_ptr<inputs::InputSource> m_source;
    QUuid m_inputId;
    QString m_token;
    QString m_answer; // the host's last answer (SDP)
    QNetworkAccessManager m_network;
    QJsonObject m_lastAnswer;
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

// The guest learns its bandwidth from the host's reports of when its packets arrived
// (transport-wide congestion control): the answer takes the offer's header extension for it,
// on picture and sound. Before, the answer had "transport-cc" but no extmap, and a phone at
// 1080p sent 320x180 for half a minute (user's check 2026-12-28).
TEST_F(RemoteGuestTest, AnswerTakesTheGuestsCongestionControlExtension)
{
    startInput();
    FakeGuest fake;
    ASSERT_FALSE(join(fake).isEmpty());
    const QString extmap =
        QStringLiteral("a=extmap:4 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01");
    const QStringList sections = m_answer.split(QStringLiteral("m="));
    int withExtension = 0;
    for (const QString& section : sections.mid(1)) {
        EXPECT_TRUE(section.contains(extmap)) << section.left(40).toStdString();
        EXPECT_TRUE(section.contains(QStringLiteral(" transport-cc"))) << section.left(40).toStdString();
        withExtension += section.contains(extmap) ? 1 : 0;
    }
    EXPECT_EQ(withExtension, 2) << "picture and sound";
    EXPECT_TRUE(m_answer.contains(QStringLiteral("VP8/90000"))) << "the codec chosen stays as before";
    ASSERT_TRUE(QTest::qWaitFor([this] { return m_frames > 30 && m_sounds > 30; }, kTimeoutMs))
        << "frames " << m_frames << ", sound blocks " << m_sounds;
    m_source->stop();
    m_factory.waitIdle();
}

// A phone's sample clock runs a little fast or slow against the computer's. The guest's
// sound follows the computer's clock (as an IP camera's): its blocks keep coming at the pace
// of their length, so the mix never finds them ahead or behind. Before, the sound jumped
// back into step every few seconds (user's log 2026-12-27: "broke … largest jump 31 ms").
TEST_F(RemoteGuestTest, GuestWhoseClockRunsFastIsHeardWithoutJumps)
{
    expectSoundAtItsPace(10'000);
}

TEST_F(RemoteGuestTest, GuestWhoseClockRunsSlowIsHeardWithoutJumps)
{
    expectSoundAtItsPace(-10'000);
}

// Packets of the guest that the network lost or brought too late are in the log with its
// sound every 10 s, as an IP camera's (webrtcbin's jitter buffers). Before, the guest's line
// always said 0 (user's log 2026-12-27, while its sound jumped by hundreds of ms).
TEST_F(RemoteGuestTest, LostSoundPacketsOfTheGuestAreInTheLog)
{
    static std::mutex mutex;
    static QStringList messages;
    {
        std::lock_guard lock(mutex);
        messages.clear();
    }
    const QtMessageHandler previous = qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString& text) {
        std::lock_guard lock(mutex);
        messages.append(text);
    });
    const auto soundLine = [] {
        std::lock_guard lock(mutex);
        for (const QString& text : messages) {
            if (text.startsWith(QLatin1String("Remote guest Guest sound in the last"))) {
                return text;
            }
        }
        return QString();
    };
    startInput();
    FakeGuest fake(true, false, false, false, 0, true);
    ASSERT_FALSE(join(fake).isEmpty());
    const bool reported = QTest::qWaitFor([&] { return !soundLine().isEmpty(); }, 20'000);
    qInstallMessageHandler(previous);
    ASSERT_TRUE(reported) << "a line on the guest's sound every 10 s";
    const QString line = soundLine();
    std::cout << "[guest] " << line.toStdString() << "\n";
    const QRegularExpressionMatch lost =
        QRegularExpression(QStringLiteral("network: (\\d+) packet\\(s\\) lost")).match(line);
    ASSERT_TRUE(lost.hasMatch()) << line.toStdString();
    EXPECT_GT(lost.captured(1).toInt(), 20) << "every tenth packet of 10 s of sound";
    std::lock_guard lock(mutex);
    EXPECT_TRUE(messages.contains(QStringLiteral("Remote guest Guest sends its sound as OPUS at 48000 Hz")))
        << "the codec, from the payload type's caps";
    m_source->stop();
    m_factory.waitIdle();
}

// What the guest's picture is like, in the log: its size as decoded when it first comes (and
// whenever it changes), then pictures per second and the bit rate of its packets. Asked for
// on 2026-12-28 to tell 720p from 1080p in the user's log.
TEST_F(RemoteGuestTest, GuestPictureSizeRateAndBitRateAreInTheLog)
{
    static std::mutex mutex;
    static QStringList messages;
    {
        std::lock_guard lock(mutex);
        messages.clear();
    }
    const QtMessageHandler previous = qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString& text) {
        std::lock_guard lock(mutex);
        messages.append(text);
    });
    const auto lineStartingWith = [](const QString& start) {
        std::lock_guard lock(mutex);
        for (const QString& text : messages) {
            if (text.startsWith(start)) {
                return text;
            }
        }
        return QString();
    };
    const QString rateStart = QStringLiteral("Remote guest Guest picture in the last 10 s: 640x360,");
    startInput();
    FakeGuest fake;
    ASSERT_FALSE(join(fake).isEmpty());
    const bool reported = QTest::qWaitFor([&] { return !lineStartingWith(rateStart).isEmpty(); }, 20'000);
    qInstallMessageHandler(previous);
    EXPECT_EQ(lineStartingWith(QStringLiteral("Remote guest Guest picture is now")),
              QStringLiteral("Remote guest Guest picture is now 640x360"));
    ASSERT_TRUE(reported) << "a line on the guest's picture 10 s after its first picture";
    const QString line = lineStartingWith(rateStart);
    std::cout << "[guest] " << line.toStdString() << "\n";
    const QRegularExpressionMatch match =
        QRegularExpression(QStringLiteral("([\\d.]+) pictures/s, (\\d+) kbit/s$")).match(line);
    ASSERT_TRUE(match.hasMatch()) << line.toStdString();
    EXPECT_GT(match.captured(1).toDouble(), 20.0) << "the fake guest sends 30 pictures/s";
    EXPECT_GT(match.captured(2).toInt(), 50) << "VP8 at 640x360";
    m_source->stop();
    m_factory.waitIdle();
}

// A phone whose hardware encodes H.264 but not VP8 (MediaTek: "c2.mtk.avc.encoder") offers H.264
// first: its picture is decoded as H.264, and Program still goes back to it as VP8. With VP8
// in software the phone lowered its picture to 270x480 within 10 s at 1080p (2026-12-28).
TEST_F(RemoteGuestTest, GuestSendingH264IsDecodedAndStillSeesProgram)
{
    for (const char* element : {"x264enc", "rtph264pay", "rtph264depay", "h264parse"}) {
        if (GstElementFactory* factory = gst_element_factory_find(element)) {
            gst_object_unref(factory);
        } else {
            GTEST_SKIP() << element << " not available";
        }
    }
    {
        // Without a decoder the host answers VP8 (its own check, the same).
        GList* decoders = gst_element_factory_list_get_elements(GST_ELEMENT_FACTORY_TYPE_DECODER, GST_RANK_MARGINAL);
        GstCaps* h264 = gst_caps_from_string("video/x-h264");
        bool found = false;
        for (GList* item = decoders; item && !found; item = item->next) {
            found = gst_element_factory_can_sink_any_caps(GST_ELEMENT_FACTORY(item->data), h264);
        }
        gst_caps_unref(h264);
        gst_plugin_feature_list_free(decoders);
        if (!found) {
            GTEST_SKIP() << "no H.264 decoder";
        }
    }
    static std::mutex mutex;
    static QStringList messages;
    {
        std::lock_guard lock(mutex);
        messages.clear();
    }
    const QtMessageHandler previous = qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString& text) {
        std::lock_guard lock(mutex);
        messages.append(text);
    });
    startInput();
    ReturnFeedSource feed(m_factory.sampleHub(), m_factory.audioHub(), m_inputId);
    FakeGuest fake(true, false, false, false, 0, false, true);
    ASSERT_FALSE(join(fake).isEmpty());
    // H.264 first (what the guest sends), VP8 after it (what the host sends back).
    EXPECT_TRUE(m_answer.contains(QStringLiteral("m=video 9 UDP/TLS/RTP/SAVPF 102 96"))) << m_answer.toStdString();
    EXPECT_TRUE(m_answer.contains(QStringLiteral("a=rtpmap:102 H264/90000"))) << m_answer.toStdString();
    const bool pictures = QTest::qWaitFor([this] { return m_frames > 30; }, kTimeoutMs);
    const bool returned = QTest::qWaitFor([&] { return fake.returnFrames > 20; }, kTimeoutMs);
    qInstallMessageHandler(previous);
    ASSERT_TRUE(pictures) << "frames " << m_frames << "; answer:\n" << m_answer.toStdString();
    EXPECT_TRUE(returned) << "return pictures " << fake.returnFrames;
    QString decoder;
    {
        std::lock_guard lock(mutex);
        for (const QString& text : messages) {
            if (text.startsWith(QStringLiteral("Remote guest decodes its picture with"))) {
                decoder = text;
            }
        }
    }
    std::cout << "[guest] " << decoder.toStdString() << "\n";
    EXPECT_FALSE(decoder.contains(QStringLiteral("vp8"))) << decoder.toStdString();
    m_source->stop();
    m_factory.waitIdle();
}

TEST_F(RemoteGuestTest, GuestSeesProgramAndHearsItsMixMinus)
{
    startInput(QStringLiteral("480p"));
    ReturnFeedSource feed(m_factory.sampleHub(), m_factory.audioHub(), m_inputId);
    FakeGuest fake;
    const QString session = join(fake);
    ASSERT_FALSE(session.isEmpty());
    const QJsonObject video = m_lastAnswer.value(QStringLiteral("video")).toObject();
    EXPECT_EQ(video.value(QStringLiteral("height")).toInt(), 480) << "the host's quality for the guest's camera";
    EXPECT_EQ(video.value(QStringLiteral("maxBitrate")).toInt(), 1'200'000);
    ASSERT_TRUE(QTest::qWaitFor([this] { return m_frames > 10; }, kTimeoutMs)) << "the guest's own picture";
    EXPECT_TRUE(QTest::qWaitFor([&] { return fake.returnFrames > 20 && fake.returnSounds > 20; }, kTimeoutMs))
        << "return pictures " << fake.returnFrames << ", sound blocks " << fake.returnSounds
        << "; the answer sends video " << guest::readGuestAnswer(m_answer.toUtf8()).sendsVideo << ", audio "
        << guest::readGuestAnswer(m_answer.toUtf8()).sendsAudio << ":\n"
        << m_answer.toStdString();
    EXPECT_EQ(fake.returnWidth, 640) << "Program is sent back small";
    // The sound arrives in bursts, but the guest hears it without breaks.
    const int sounds = fake.returnSounds;
    const int breaks = fake.soundBreaks;
    QTest::qWait(2000);
    EXPECT_GT(fake.returnSounds - sounds, 50);
    // A busy CI runner can break it a few times (3 of about 100 blocks on all three systems,
    // 2026-12-30/31); before the return feed kept the samples' spacing, every block broke.
    EXPECT_LE(fake.soundBreaks - breaks, 5) << "of " << fake.returnSounds - sounds << " sound blocks";

    // The guest's page shows when it is on air.
    EXPECT_FALSE(status(session).value(QStringLiteral("onAir")).toBool());
    m_source->setOnAir(true);
    EXPECT_TRUE(status(session).value(QStringLiteral("onAir")).toBool());
    m_source->setOnAir(false);
    EXPECT_FALSE(status(session).value(QStringLiteral("onAir")).toBool());
}

TEST_F(RemoteGuestTest, TwoGuestsAtOnceEachInTheirOwnInput)
{
    startInput();
    // A second guest input on the same server, with its own link.
    const QString secondToken = guest::makeGuestToken();
    const auto secondInput = application::makeInputDefinition(
        InputType::RemoteGuest, QStringLiteral("Guest 2"), QJsonObject{{QLatin1String(keys::kGuestToken), secondToken}});
    auto second = m_factory.create(secondInput, {1280, 720, {30, 1}});
    std::atomic<int> secondFrames{0};
    const auto consumer = m_factory.sampleHub().addConsumer([&](const QUuid& from, GstSample*) {
        if (from == secondInput.id) {
            ++secondFrames;
        }
    });
    second->start();
    ASSERT_EQ(m_server->links(secondToken).size(), 1);

    ReturnFeedSource firstFeed(m_factory.sampleHub(), m_factory.audioHub(), m_inputId);
    ReturnFeedSource secondFeed(m_factory.sampleHub(), m_factory.audioHub(), secondInput.id);
    FakeGuest ann;
    FakeGuest ben;
    const QString annSession = join(ann);
    const QString secondLink = guest::guestLink(QStringLiteral("127.0.0.1"), m_server->port(), secondToken);
    const QByteArray body = QJsonDocument(QJsonObject{{QStringLiteral("sdp"), ben.offer()},
                                                      {QStringLiteral("name"), QStringLiteral("Ben")}})
                                .toJson(QJsonDocument::Compact);
    const Response answer = request(m_network, "POST", secondLink + QStringLiteral("/offer"), body);
    ASSERT_EQ(answer.status, 200) << answer.body.constData();
    ASSERT_TRUE(ben.takeAnswer(answer.json().value(QStringLiteral("sdp")).toString()));

    EXPECT_TRUE(QTest::qWaitFor([&] { return m_frames > 30 && secondFrames > 30; }, kTimeoutMs))
        << "frames " << m_frames << " and " << secondFrames;
    EXPECT_TRUE(QTest::qWaitFor([&] { return ann.returnFrames > 20 && ben.returnFrames > 20 &&
                                             ann.returnSounds > 20 && ben.returnSounds > 20; },
                                kTimeoutMs));
    EXPECT_EQ(m_source->guestName(), QStringLiteral("Ann"));
    EXPECT_EQ(second->guestName(), QStringLiteral("Ben"));
    EXPECT_TRUE(live(annSession));

    // One guest leaves: the other's call goes on.
    second->disconnectGuest();
    EXPECT_TRUE(live(annSession));
    const int frames = m_frames;
    EXPECT_TRUE(QTest::qWaitFor([&] { return m_frames > frames + 10; }, kTimeoutMs));
    second->stopBlocking();
    m_factory.sampleHub().removeConsumer(consumer);
    EXPECT_TRUE(m_server->isListening()) << "the first guest input still runs";
}

// As in the app (2026-12-27 with a phone): the audio engine makes the guest's mix-minus; the
// master output is switched off and on, the guest input is removed during the call and a
// new one added; the next guest brings picture and sound and hears its mix-minus.
TEST_F(RemoteGuestTest, NewGuestInputAfterARemovedOneGetsPictureAndMixMinusFromTheEngine)
{
    media::GstAudioEngine engine(m_factory.audioHub(), nullptr, QStringLiteral("fakesink"));
    const auto stateWith = [](const QUuid& guest) {
        audio::MixState state;
        audio::ChannelMix channel;
        channel.id = guest;
        state.channels.push_back(channel);
        state.onAir.push_back(guest);
        state.mixMinus = {guest};
        return state;
    };
    // Program back to the guests (its mix-minus id is nobody's: the engine makes the real one).
    ReturnFeedSource program(m_factory.sampleHub(), m_factory.audioHub(), QUuid::createUuid());
    engine.start(48000);
    engine.setMonitor({false, {}, 1.0});
    engine.setMasterOutput({true, {}, 1.0});

    startInput();
    engine.setState(stateWith(m_inputId));
    FakeGuest first;
    ASSERT_FALSE(join(first).isEmpty());
    ASSERT_TRUE(QTest::qWaitFor([&] { return m_frames > 30 && first.returnSounds > 20; }, kTimeoutMs))
        << "frames " << m_frames << ", return sound blocks " << first.returnSounds;

    engine.setMasterOutput({false, {}, 1.0});
    engine.setMasterOutput({true, {}, 1.0});
    const int frames = m_frames;
    EXPECT_TRUE(QTest::qWaitFor([&] { return m_frames > frames + 30; }, kTimeoutMs)) << "after the master output";

    // Removed as the input manager does: stopped, not waited for.
    m_source->stop();
    m_source.reset();
    engine.setState({});
    m_frames = 0;
    m_sounds = 0;
    startInput();
    engine.setState(stateWith(m_inputId));
    FakeGuest next;
    ASSERT_FALSE(join(next).isEmpty());
    EXPECT_TRUE(QTest::qWaitFor([this] { return m_frames > 30 && m_sounds > 30; }, kTimeoutMs))
        << "frames " << m_frames << ", sound blocks " << m_sounds;
    EXPECT_EQ(m_source->status(), InputStatus::Running) << m_source->statusMessage().toStdString();
    EXPECT_TRUE(QTest::qWaitFor([&] { return next.returnFrames > 20 && next.returnSounds > 20; }, kTimeoutMs))
        << "return pictures " << next.returnFrames << ", sound blocks " << next.returnSounds;
    m_source->stopBlocking();
    engine.stopBlocking();
}

// Seen 2026-12-27: a phone whose microphone sent nothing; its picture must come anyway.
TEST_F(RemoteGuestTest, GuestWithoutSoundStillBringsItsPicture)
{
    startInput();
    ReturnFeedSource feed(m_factory.sampleHub(), m_factory.audioHub(), m_inputId);
    FakeGuest silent(true, false, false, true);
    ASSERT_FALSE(join(silent).isEmpty());
    EXPECT_TRUE(QTest::qWaitFor([this] { return m_frames > 30; }, kTimeoutMs)) << "frames " << m_frames;
    EXPECT_EQ(m_source->status(), InputStatus::Running) << m_source->statusMessage().toStdString();
    EXPECT_EQ(m_sounds, 0);
    EXPECT_TRUE(QTest::qWaitFor([&] { return silent.returnFrames > 20 && silent.returnSounds > 20; }, kTimeoutMs))
        << "return pictures " << silent.returnFrames << ", sound blocks " << silent.returnSounds;
}

TEST_F(RemoteGuestTest, GuestWhoLeavesCanJoinAgain)
{
    startInput();
    {
        FakeGuest first{false}; // the page of version 0.3 sends only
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
    EXPECT_TRUE(status(session).value(QStringLiteral("replaced")).toBool())
        << "the page of the first device says that the link was opened on another one";
    EXPECT_TRUE(live(next));
    EXPECT_FALSE(status(next).value(QStringLiteral("replaced")).toBool());

    m_source->disconnectGuest();
    EXPECT_FALSE(status(next).value(QStringLiteral("replaced")).toBool()) << "the host ended this call";
}

TEST_F(RemoteGuestTest, LostPacketsAreAskedForAgainAndBringANewKeyframe)
{
    startInput();
    FakeGuest fake(true, true); // takes the return feed, loses packets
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

TEST_F(RemoteGuestTest, MissedFirstKeyframeIsAskedForUntilThePictureComes)
{
    startInput();
    FakeGuest fake(true, false, true); // its first keyframe never arrives; it makes no other by itself
    join(fake);
    // Nothing looks lost at the host (the first packets it sees follow each other). A keyframe
    // is asked for because no picture has come yet: by the depayloader (GStreamer 1.28 asks
    // when the first packets are no keyframe) or by the host after a second. Seen with a
    // phone that left and joined again: 76 s without a picture.
    ASSERT_TRUE(QTest::qWaitFor([&fake] { return fake.keyframeRequests() > 0; }, kTimeoutMs))
        << "packets " << fake.packetsSent();
    ASSERT_TRUE(QTest::qWaitFor([this] { return m_frames > 10; }, kTimeoutMs)) << "the picture comes";
    EXPECT_EQ(m_source->status(), InputStatus::Running);
    // Once the picture is there, the host stops asking.
    const int asked = fake.keyframeRequests();
    QTest::qWait(2500);
    EXPECT_LE(fake.keyframeRequests(), asked + 1);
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
    ReturnFeedSource feed(m_factory.sampleHub(), m_factory.audioHub(), m_inputId);
    QWebEngineProfile profile; // off the record: nothing is kept
    QWebEnginePage page(&profile);
    page.settings()->setAttribute(QWebEngineSettings::PlaybackRequiresUserGesture, false);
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

    // The show comes back to the page, and the page shows when the guest is on air.
    int programWidth = 0;
    EXPECT_TRUE(QTest::qWaitFor([&] {
        page.runJavaScript(QStringLiteral("window.fusionGuest.programWidth()"),
                           [&programWidth](const QVariant& value) { programWidth = value.toInt(); });
        return programWidth == 640;
    }, kTimeoutMs)) << "program width " << programWidth;
    m_source->setOnAir(true);
    bool onAir = false;
    EXPECT_TRUE(QTest::qWaitFor([&] {
        page.runJavaScript(QStringLiteral("window.fusionGuest.onAir()"),
                           [&onAir](const QVariant& value) { onAir = value.toBool(); });
        return onAir;
    }, kTimeoutMs));

    page.runJavaScript(QStringLiteral("window.fusionGuest.leave()"));
    ASSERT_TRUE(QTest::qWaitFor([this] { return m_source->status() == InputStatus::Disconnected; }, kTimeoutMs));
}
#endif
