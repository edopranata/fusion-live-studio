#include "guest/guest_offer.h"

#include <QList>

namespace fusion::guest {

namespace {

enum class Media { Other, Video, Audio };

struct Section {
    Media media = Media::Other;
    int payload = -1;
    bool receives = true; // no direction attribute: sendrecv
};

void take(GuestOfferMedia& offer, const Section& section)
{
    // The first section of a kind counts (one camera, one microphone).
    if (section.media == Media::Video && offer.videoPayload < 0 && section.payload >= 0) {
        offer.videoPayload = section.payload;
        offer.takesVideo = section.receives;
    } else if (section.media == Media::Audio && offer.audioPayload < 0 && section.payload >= 0) {
        offer.audioPayload = section.payload;
        offer.takesAudio = section.receives;
    }
}

} // namespace

GuestOfferMedia readGuestOffer(const QByteArray& sdp)
{
    GuestOfferMedia offer;
    Section section;
    bool inMedia = false;
    for (QByteArray line : sdp.split('\n')) {
        line = line.trimmed();
        if (line.startsWith("m=")) {
            if (inMedia) {
                take(offer, section);
            }
            inMedia = true;
            section = {};
            section.media = line.startsWith("m=video ") ? Media::Video
                            : line.startsWith("m=audio ") ? Media::Audio
                                                          : Media::Other;
        } else if (!inMedia) {
            continue;
        } else if (line.startsWith("a=rtpmap:")) {
            // a=rtpmap:<payload> <encoding>/<clock rate>[/<channels>]
            const QByteArray value = line.mid(9);
            const qsizetype space = value.indexOf(' ');
            if (space <= 0 || section.payload >= 0) {
                continue;
            }
            bool ok = false;
            const int payload = value.left(space).toInt(&ok);
            const QByteArray encoding = value.mid(space + 1).toUpper();
            const bool wanted = section.media == Media::Video ? encoding.startsWith("VP8/")
                                : section.media == Media::Audio ? encoding.startsWith("OPUS/")
                                                                : false;
            if (ok && wanted && payload >= 0 && payload <= 127) {
                section.payload = payload;
            }
        } else if (line == "a=sendonly" || line == "a=inactive") {
            section.receives = false;
        } else if (line == "a=sendrecv" || line == "a=recvonly") {
            section.receives = true;
        }
    }
    if (inMedia) {
        take(offer, section);
    }
    return offer;
}

GuestAnswerMedia readGuestAnswer(const QByteArray& sdp)
{
    GuestAnswerMedia answer;
    bool videoSeen = false;
    bool audioSeen = false;
    Media media = Media::Other;
    bool sends = true; // no direction attribute: sendrecv
    const auto finish = [&]() {
        if (media == Media::Video && !videoSeen) {
            videoSeen = true;
            answer.sendsVideo = sends;
        } else if (media == Media::Audio && !audioSeen) {
            audioSeen = true;
            answer.sendsAudio = sends;
        }
    };
    bool inMedia = false;
    for (QByteArray line : sdp.split('\n')) {
        line = line.trimmed();
        if (line.startsWith("m=")) {
            if (inMedia) {
                finish();
            }
            inMedia = true;
            sends = true;
            media = line.startsWith("m=video ") ? Media::Video
                    : line.startsWith("m=audio ") ? Media::Audio
                                                  : Media::Other;
        } else if (!inMedia) {
            continue;
        } else if (line == "a=recvonly" || line == "a=inactive") {
            sends = false;
        } else if (line == "a=sendrecv" || line == "a=sendonly") {
            sends = true;
        }
    }
    if (inMedia) {
        finish();
    }
    return answer;
}

} // namespace fusion::guest
