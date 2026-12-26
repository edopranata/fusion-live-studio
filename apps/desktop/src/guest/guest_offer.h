#pragma once

#include <QByteArray>

namespace fusion::guest {

// What a guest's offer (SDP) says about the return feed: the payload type of each codec
// the host sends back (VP8 video, Opus sound) and whether the guest takes it (an m-line
// that is sendrecv or recvonly). The answer only sends back on a payload type of the offer.
struct GuestOfferMedia {
    int videoPayload = -1; // VP8, -1 if the offer has none
    int audioPayload = -1; // Opus, -1 if the offer has none
    bool takesVideo = false;
    bool takesAudio = false;

    [[nodiscard]] bool sendsVideoBack() const { return takesVideo && videoPayload >= 0; }
    [[nodiscard]] bool sendsAudioBack() const { return takesAudio && audioPayload >= 0; }
};

[[nodiscard]] GuestOfferMedia readGuestOffer(const QByteArray& sdp);

// What the host's answer (SDP) sends: whether its first video and first audio section is
// sendrecv or sendonly. A return stream the answer does not send never reaches the guest.
struct GuestAnswerMedia {
    bool sendsVideo = false;
    bool sendsAudio = false;
};

[[nodiscard]] GuestAnswerMedia readGuestAnswer(const QByteArray& sdp);

} // namespace fusion::guest
