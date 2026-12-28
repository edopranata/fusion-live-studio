#include "gstreamer/webrtc_guest.h"

#include "core/logging.h"
#include "gstreamer/gst_runtime.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QThread>

#include <algorithm>
#include <vector>

#include <gst/gst.h>

#if FUSION_HAS_WEBRTC
#define GST_USE_UNSTABLE_API
#include <gst/sdp/sdp.h>
#include <gst/webrtc/webrtc.h>
#endif

namespace fusion::media {

namespace {

constexpr auto kModule = "media.guest";

core::Error guestError(const QString& description, const QString& suggestion = {})
{
    return core::makeError(core::ErrorCode::NotFound, QString::fromLatin1(kModule), description, suggestion);
}

QString tr(const char* text)
{
    return QCoreApplication::translate("fusion::media::WebRtcGuest", text);
}

#if FUSION_HAS_WEBRTC

bool hasElement(const char* name)
{
    GstElementFactory* factory = gst_element_factory_find(name);
    if (!factory) {
        return false;
    }
    gst_object_unref(factory);
    return true;
}

void onConnectionState(GObject* webrtc, GParamSpec*, gpointer)
{
    gint state = 0;
    g_object_get(webrtc, "connection-state", &state, nullptr);
    gst_element_post_message(GST_ELEMENT(webrtc),
                             gst_message_new_application(GST_OBJECT(webrtc),
                                                         gst_structure_new(kGuestConnectionMessage, "state",
                                                                           G_TYPE_INT, state, nullptr)));
}

// Waits for a promise of webrtcbin and takes its reply (null if it has none: a description
// that was set replies without one).
const GstStructure* waitFor(GstPromise* promise, bool* replied = nullptr)
{
    const bool ok = gst_promise_wait(promise) == GST_PROMISE_RESULT_REPLIED;
    if (replied) {
        *replied = ok;
    }
    return ok ? gst_promise_get_reply(promise) : nullptr;
}

// Why a promise that should only be done failed: empty if it was replied without an error.
QString promiseError(GstPromise* promise)
{
    bool replied = false;
    const GstStructure* reply = waitFor(promise, &replied);
    if (!replied) {
        return QStringLiteral("no reply");
    }
    if (!reply) {
        return QString();
    }
    GError* error = nullptr;
    if (gst_structure_get(reply, "error", G_TYPE_ERROR, &error, nullptr) && error) {
        const QString text = QString::fromUtf8(error->message);
        g_error_free(error);
        return text;
    }
    return QString();
}

// The guest's picture asks again for packets lost on the way (RTCP NACK; the browser
// offers it and resends them): over Wi-Fi a lost packet otherwise damages the picture
// until the next keyframe. Set on every new transceiver (its kind is mostly not known yet;
// with GStreamer 1.24 the offer's sections get transceivers of their own), then taken off
// again once the offer is read on those of its sound sections: browsers do not resend
// sound, and NACK on the sound's transceiver broke the return sound (the mix-minus) now
// and then.
void askForLostPackets(GstElement*, GstWebRTCRTPTransceiver* transceiver, gpointer)
{
    GstWebRTCKind kind = GST_WEBRTC_KIND_UNKNOWN;
    g_object_get(transceiver, "kind", &kind, nullptr);
    g_object_set(transceiver, "do-nack", kind != GST_WEBRTC_KIND_AUDIO, nullptr);
}

void noNackForSound(GstElement* webrtcbin, const GstSDPMessage* offer)
{
    GArray* transceivers = nullptr;
    g_signal_emit_by_name(webrtcbin, "get-transceivers", &transceivers);
    if (!transceivers) {
        return;
    }
    for (guint i = 0; i < transceivers->len; ++i) {
        GstWebRTCRTPTransceiver* transceiver = g_array_index(transceivers, GstWebRTCRTPTransceiver*, i);
        guint mline = G_MAXUINT;
        g_object_get(transceiver, "mlineindex", &mline, nullptr);
        if (mline >= gst_sdp_message_medias_len(offer)) {
            continue;
        }
        const GstSDPMedia* media = gst_sdp_message_get_media(offer, mline);
        if (g_strcmp0(gst_sdp_media_get_media(media), "audio") == 0) {
            g_object_set(transceiver, "do-nack", FALSE, nullptr);
        }
    }
    g_array_unref(transceivers);
}

constexpr const char* kTransportWideCc = "http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01";

// The id the offer gives the transport-wide congestion control header extension in this
// section ("a=extmap:4 http://…transport-wide-cc…", maybe "4/sendrecv"), or -1.
int transportWideCcId(const GstSDPMedia* media)
{
    for (guint i = 0; i < gst_sdp_media_attributes_len(media); ++i) {
        const GstSDPAttribute* attribute = gst_sdp_media_get_attribute(media, i);
        if (g_strcmp0(attribute->key, "extmap") != 0 || !attribute->value) {
            continue;
        }
        const QString value = QString::fromUtf8(attribute->value);
        if (value.section(QLatin1Char(' '), 1, 1) == QLatin1String(kTransportWideCc)) {
            bool ok = false;
            const int id = value.section(QLatin1Char(' '), 0, 0).section(QLatin1Char('/'), 0, 0).toInt(&ok);
            return ok ? id : -1;
        }
    }
    return -1;
}

// The guest tells its bandwidth from the host's reports of when each packet arrived
// (transport-wide congestion control). webrtcbin answers a header extension only when the
// transceiver's codec preferences name it, so the answer had "transport-cc" but no extmap:
// the guest numbered no packets, got no reports and raised its bit rate only from losses.
// A phone at 1080p sent 320x180 for half a minute and 1920x1080 only after a minute
// (2026-12-28); with the extension it sent its full 4.5 Mbit/s from the first seconds.
// The preferences are the offer's own codecs of each section, plus that extension: the
// codec chosen stays as before.
void acceptCongestionFeedback(GstElement* webrtcbin, const GstSDPMessage* offer)
{
    GArray* transceivers = nullptr;
    g_signal_emit_by_name(webrtcbin, "get-transceivers", &transceivers);
    if (!transceivers) {
        return;
    }
    for (guint i = 0; i < transceivers->len; ++i) {
        GstWebRTCRTPTransceiver* transceiver = g_array_index(transceivers, GstWebRTCRTPTransceiver*, i);
        guint mline = G_MAXUINT;
        g_object_get(transceiver, "mlineindex", &mline, nullptr);
        if (mline >= gst_sdp_message_medias_len(offer)) {
            continue;
        }
        const GstSDPMedia* media = gst_sdp_message_get_media(offer, mline);
        const int id = transportWideCcId(media);
        if (id <= 0) {
            continue;
        }
        const QByteArray field = QByteArrayLiteral("extmap-") + QByteArray::number(id);
        GstCaps* preferences = gst_caps_new_empty();
        for (guint f = 0; f < gst_sdp_media_formats_len(media); ++f) {
            bool ok = false;
            const int payload = QByteArray(gst_sdp_media_get_format(media, f)).toInt(&ok);
            GstCaps* caps = ok ? gst_sdp_media_get_caps_from_media(media, payload) : nullptr;
            if (!caps) {
                continue;
            }
            caps = gst_caps_make_writable(caps);
            GstStructure* structure = gst_caps_get_structure(caps, 0);
            gst_structure_set_name(structure, "application/x-rtp");
            gst_structure_set(structure, "media", G_TYPE_STRING, gst_sdp_media_get_media(media), field.constData(),
                              G_TYPE_STRING, kTransportWideCc, nullptr);
            gst_caps_append(preferences, caps);
        }
        if (!gst_caps_is_empty(preferences)) {
            g_object_set(transceiver, "codec-preferences", preferences, nullptr);
        }
        gst_caps_unref(preferences);
    }
    g_array_unref(transceivers);
}

// Some versions of webrtcbin (1.24 on the Linux CI; 1.28 does not) leave the extension out of
// the answer even with the codec preferences above: each section of the answer gets it here,
// under the offer's id (`offerIds`, one per section of the offer, -1 without it).
void answerCongestionFeedback(GstSDPMessage* answer, const std::vector<int>& offerIds)
{
    const guint sections = std::min<guint>(gst_sdp_message_medias_len(answer), guint(offerIds.size()));
    for (guint i = 0; i < sections; ++i) {
        auto* media = const_cast<GstSDPMedia*>(gst_sdp_message_get_media(answer, i));
        if (offerIds[i] > 0 && transportWideCcId(media) < 0) {
            const QByteArray value = QByteArray::number(offerIds[i]) + ' ' + kTransportWideCc;
            gst_sdp_media_add_attribute(media, "extmap", value.constData());
        }
    }
}

#endif

} // namespace

core::Result<void> webrtcAvailability()
{
#if FUSION_HAS_WEBRTC
    if (auto initialized = initializeGStreamer(); !initialized) {
        return initialized.error();
    }
    if (!hasElement("webrtcbin") || !hasElement("nicesrc") || !hasElement("dtlssrtpdec")) {
        return guestError(tr("Remote guests need GStreamer's WebRTC plugins (webrtcbin, libnice), which are not installed."),
                          tr("Install the GStreamer WebRTC and libnice plugins (macOS: brew install libnice-gstreamer)."));
    }
    return {};
#else
    return guestError(tr("This build of Fusion Live Studio cannot receive remote guests (built without GStreamer WebRTC)."));
#endif
}

GstElement* makeGuestWebRtc(bool loopbackOnly)
{
#if FUSION_HAS_WEBRTC
    GstElement* webrtc = gst_element_factory_make("webrtcbin", nullptr);
    if (!webrtc) {
        return nullptr;
    }
    gst_util_set_object_arg(G_OBJECT(webrtc), "bundle-policy", "max-bundle");
    g_signal_connect(webrtc, "on-new-transceiver", G_CALLBACK(askForLostPackets), nullptr);
    if (loopbackOnly) {
        // Candidates of the loopback address only: the media never leave this computer.
        GstWebRTCICE* ice = nullptr;
        g_object_get(webrtc, "ice-agent", &ice, nullptr);
        if (ice) {
            gboolean added = FALSE;
            g_signal_emit_by_name(ice, "add-local-ip-address", "127.0.0.1", &added);
            gst_object_unref(ice);
        }
    }
    g_signal_connect(webrtc, "notify::connection-state", G_CALLBACK(onConnectionState), nullptr);
    return webrtc;
#else
    Q_UNUSED(loopbackOnly)
    return nullptr;
#endif
}

core::Result<QString> answerGuestOffer(GstElement* webrtcbin, const QByteArray& offerSdp, int timeoutMs)
{
#if FUSION_HAS_WEBRTC
    const auto failed = [](const QString& step, const QString& reason) {
        return core::makeError(core::ErrorCode::InvalidData, QString::fromLatin1(kModule),
                               tr("The guest's call could not be set up (%1: %2).").arg(step, reason),
                               tr("Ask the guest to join again, in an up-to-date browser."));
    };
    GstSDPMessage* sdp = nullptr;
    if (gst_sdp_message_new_from_text(offerSdp.constData(), &sdp) != GST_SDP_OK || !sdp) {
        return failed(QStringLiteral("offer"), QStringLiteral("unreadable"));
    }
    GstWebRTCSessionDescription* offer = gst_webrtc_session_description_new(GST_WEBRTC_SDP_TYPE_OFFER, sdp);
    GstPromise* promise = gst_promise_new();
    g_signal_emit_by_name(webrtcbin, "set-remote-description", offer, promise);
    QString problem = promiseError(promise);
    gst_promise_unref(promise);
    std::vector<int> congestionFeedbackIds;
    if (problem.isEmpty()) {
        noNackForSound(webrtcbin, offer->sdp);
        acceptCongestionFeedback(webrtcbin, offer->sdp);
        for (guint i = 0; i < gst_sdp_message_medias_len(offer->sdp); ++i) {
            congestionFeedbackIds.push_back(transportWideCcId(gst_sdp_message_get_media(offer->sdp, i)));
        }
    }
    gst_webrtc_session_description_free(offer);
    if (!problem.isEmpty()) {
        return failed(QStringLiteral("offer"), problem);
    }

    promise = gst_promise_new();
    g_signal_emit_by_name(webrtcbin, "create-answer", nullptr, promise);
    const GstStructure* reply = waitFor(promise);
    GstWebRTCSessionDescription* answer = nullptr;
    if (!reply || !gst_structure_get(reply, "answer", GST_TYPE_WEBRTC_SESSION_DESCRIPTION, &answer, nullptr) ||
        !answer) {
        GError* error = nullptr;
        if (reply && gst_structure_get(reply, "error", G_TYPE_ERROR, &error, nullptr) && error) {
            problem = QString::fromUtf8(error->message);
            g_error_free(error);
        }
        gst_promise_unref(promise);
        return failed(QStringLiteral("answer"), problem.isEmpty() ? QStringLiteral("none") : problem);
    }
    gst_promise_unref(promise);
    answerCongestionFeedback(answer->sdp, congestionFeedbackIds);
    promise = gst_promise_new();
    g_signal_emit_by_name(webrtcbin, "set-local-description", answer, promise);
    problem = promiseError(promise);
    gst_promise_unref(promise);
    gst_webrtc_session_description_free(answer);
    if (!problem.isEmpty()) {
        return failed(QStringLiteral("answer"), problem);
    }

    // Non-trickle: the answer goes back with every candidate of this side.
    QElapsedTimer waited;
    waited.start();
    GstWebRTCICEGatheringState gathering = GST_WEBRTC_ICE_GATHERING_STATE_NEW;
    while (true) {
        g_object_get(webrtcbin, "ice-gathering-state", &gathering, nullptr);
        if (gathering == GST_WEBRTC_ICE_GATHERING_STATE_COMPLETE || waited.elapsed() >= timeoutMs) {
            break;
        }
        QThread::msleep(10);
    }
    if (gathering != GST_WEBRTC_ICE_GATHERING_STATE_COMPLETE) {
        qCWarning(lcGuest) << "ICE gathering not complete after" << timeoutMs << "ms; answering with what was found";
    }
    GstWebRTCSessionDescription* local = nullptr;
    g_object_get(webrtcbin, "local-description", &local, nullptr);
    if (!local) {
        return failed(QStringLiteral("answer"), QStringLiteral("none"));
    }
    gchar* text = gst_sdp_message_as_text(local->sdp);
    const QString answerText = QString::fromUtf8(text);
    g_free(text);
    gst_webrtc_session_description_free(local);
    return answerText;
#else
    Q_UNUSED(webrtcbin)
    Q_UNUSED(offerSdp)
    Q_UNUSED(timeoutMs)
    return webrtcAvailability().error();
#endif
}

} // namespace fusion::media
