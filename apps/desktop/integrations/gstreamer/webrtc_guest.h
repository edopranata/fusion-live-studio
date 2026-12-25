#pragma once

#include "core/result.h"

#include <QByteArray>
#include <QString>

typedef struct _GstElement GstElement;

namespace fusion::media {

// Receiving remote guests with GStreamer's webrtcbin (ICE by libnice). Without the
// GStreamer WebRTC library at build time (FUSION_HAS_WEBRTC) every call reports that this
// build cannot receive guests.

// Whether this build and the installed GStreamer can receive remote guests.
[[nodiscard]] core::Result<void> webrtcAvailability();

// A webrtcbin for one guest, receiving only; posts kGuestConnectionMessage (field "state":
// GstWebRTCPeerConnectionState) on the pipeline's bus when its connection changes.
// Floating reference; null if the element is missing.
[[nodiscard]] GstElement* makeGuestWebRtc(bool loopbackOnly);

inline constexpr auto kGuestConnectionMessage = "fusion-guest-connection";
// Values of GstWebRTCPeerConnectionState.
enum class GuestConnection { New = 0, Connecting = 1, Connected = 2, Disconnected = 3, Failed = 4, Closed = 5 };

// Takes a browser's offer (all its ICE candidates in it) and returns the answer with all of
// this side's candidates. Blocks until ICE gathering is done (at most timeoutMs), so it
// runs on the pipeline executor, with webrtcbin's pipeline started.
[[nodiscard]] core::Result<QString> answerGuestOffer(GstElement* webrtcbin, const QByteArray& offerSdp,
                                                     int timeoutMs);

} // namespace fusion::media
