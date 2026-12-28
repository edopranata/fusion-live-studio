#include "application/input_definition.h"
#include "guest/guest_link.h"
#include "guest/guest_link_qr.h"
#include "guest/guest_offer.h"
#include "guest/http_request.h"

#include <gtest/gtest.h>

#include <QSet>

using namespace fusion;
using guest::ParseState;

TEST(HttpRequestTest, WaitsForTheWholeRequest)
{
    EXPECT_EQ(guest::parseHttpRequest("GET /guest/x HTTP/1.1\r\nHost: a\r\n", 1024).state, ParseState::Incomplete);
    const QByteArray head = "POST /guest/x/offer HTTP/1.1\r\nHost: a\r\nContent-Length: 10\r\n\r\n";
    EXPECT_EQ(guest::parseHttpRequest(head + "12345", 1024).state, ParseState::Incomplete);

    const auto parsed = guest::parseHttpRequest(head + "1234567890", 1024);
    ASSERT_EQ(parsed.state, ParseState::Complete);
    EXPECT_EQ(parsed.request.method, "POST");
    EXPECT_EQ(parsed.request.path, "/guest/x/offer");
    EXPECT_EQ(parsed.request.headers.value("host"), "a");
    EXPECT_EQ(parsed.request.body, "1234567890");
}

TEST(HttpRequestTest, SplitsTheQuery)
{
    const auto parsed = guest::parseHttpRequest("GET /guest/x/status?session=a%2Db&x=1 HTTP/1.1\r\n\r\n", 0);
    ASSERT_EQ(parsed.state, ParseState::Complete);
    EXPECT_EQ(parsed.request.path, "/guest/x/status");
    EXPECT_EQ(guest::queryValue(parsed.request.query, "session"), "a-b");
    EXPECT_EQ(guest::queryValue(parsed.request.query, "x"), "1");
    EXPECT_TRUE(guest::queryValue(parsed.request.query, "y").isEmpty());
}

TEST(HttpRequestTest, RefusesWhatItDoesNotUnderstand)
{
    EXPECT_EQ(guest::parseHttpRequest("HELLO\r\n\r\n", 0).state, ParseState::Invalid);
    EXPECT_EQ(guest::parseHttpRequest("GET guest HTTP/1.1\r\n\r\n", 0).state, ParseState::Invalid);
    EXPECT_EQ(guest::parseHttpRequest("POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", 0).state,
              ParseState::Invalid);
    EXPECT_EQ(guest::parseHttpRequest("POST / HTTP/1.1\r\nContent-Length: -3\r\n\r\n", 0).state, ParseState::Invalid);
    EXPECT_EQ(guest::parseHttpRequest("POST / HTTP/1.1\r\nContent-Length: 2000\r\n\r\n", 1000).state,
              ParseState::TooLarge);
    EXPECT_EQ(guest::parseHttpRequest(QByteArray(guest::kMaxHeaderBytes + 10, 'a'), 0).state, ParseState::TooLarge);
}

TEST(HttpRequestTest, ResponseClosesTheConnection)
{
    const QByteArray response = guest::httpResponse(404, "text/plain", "none");
    EXPECT_TRUE(response.startsWith("HTTP/1.1 404 Not Found\r\n"));
    EXPECT_TRUE(response.contains("Content-Length: 4\r\n"));
    EXPECT_TRUE(response.contains("Connection: close\r\n"));
    EXPECT_TRUE(response.contains("Cache-Control: no-store\r\n"));
    EXPECT_TRUE(response.endsWith("\r\n\r\nnone"));
}

TEST(GuestLinkTest, TokensAreRandomAndUrlSafe)
{
    QSet<QString> seen;
    for (int i = 0; i < 100; ++i) {
        const QString token = guest::makeGuestToken();
        EXPECT_TRUE(guest::isGuestToken(token)) << token.toStdString();
        seen.insert(token);
    }
    EXPECT_EQ(seen.size(), 100);
    EXPECT_FALSE(guest::isGuestToken(QStringLiteral("short")));
    EXPECT_FALSE(guest::isGuestToken(QStringLiteral("abcdefghijklmnopqrst/+")));
}

TEST(GuestLinkTest, LinksAndLogs)
{
    EXPECT_EQ(guest::guestLink(QStringLiteral("192.0.2.4"), 7443, QStringLiteral("tok")),
              QStringLiteral("https://192.0.2.4:7443/guest/tok"));
    EXPECT_EQ(guest::guestLink(QStringLiteral("fe80::1"), 7443, QStringLiteral("tok")),
              QStringLiteral("https://[fe80::1]:7443/guest/tok"));
    const QString token = guest::makeGuestToken();
    EXPECT_FALSE(guest::guestTokenForLog(token).contains(token.mid(3)));
}

TEST(RemoteGuestInputTest, NeedsItsLinkAndHasSound)
{
    using application::InputType;
    EXPECT_EQ(application::inputTypeName(InputType::RemoteGuest), QStringLiteral("remote_guest"));
    EXPECT_EQ(application::inputTypeFromName(QStringLiteral("remote_guest")), InputType::RemoteGuest);

    auto input = application::makeInputDefinition(InputType::RemoteGuest, QStringLiteral("Guest"));
    EXPECT_FALSE(application::validateInputDefinition(input));
    input.settings.insert(QLatin1String(application::input_settings::kGuestToken), guest::makeGuestToken());
    EXPECT_TRUE(application::validateInputDefinition(input));
    EXPECT_TRUE(application::hasAudio(input));
    EXPECT_TRUE(application::canRecordIso(input));
    EXPECT_FALSE(application::hasPlayback(input));
}

TEST(RemoteGuestInputTest, CameraQualityChosenByTheHost)
{
    auto input = application::makeInputDefinition(
        application::InputType::RemoteGuest, QStringLiteral("Guest"),
        QJsonObject{{QLatin1String(application::input_settings::kGuestToken), QStringLiteral("AAAAAAAAAAAAAAAAAAAAAA")}});
    EXPECT_EQ(application::guestVideo(input), (application::GuestVideo{720, 2'500'000})) << "default";
    input.settings.insert(QLatin1String(application::input_settings::kGuestQuality), QStringLiteral("480p"));
    EXPECT_EQ(application::guestVideo(input).height, 480);
    input.settings.insert(QLatin1String(application::input_settings::kGuestQuality), QStringLiteral("1080p"));
    EXPECT_EQ(application::guestVideo(input).height, 1080);
    input.settings.insert(QLatin1String(application::input_settings::kGuestQuality), QStringLiteral("4K"));
    EXPECT_EQ(application::guestVideo(input).height, 720) << "unknown: the default";
    EXPECT_EQ(application::guestQualities(), (QStringList{QStringLiteral("480p"), QStringLiteral("720p"), QStringLiteral("1080p")}));
}

TEST(GuestOfferTest, ReadsTheReturnFeedOfABrowserOffer)
{
    // As a browser offers: sound first, several codecs, CRLF line ends.
    const QByteArray offer = "v=0\r\no=- 1 2 IN IP4 127.0.0.1\r\ns=-\r\nt=0 0\r\n"
                             "m=audio 9 UDP/TLS/RTP/SAVPF 63 111 9\r\na=mid:0\r\na=sendrecv\r\n"
                             "a=rtpmap:63 red/48000/2\r\na=rtpmap:111 opus/48000/2\r\na=rtpmap:9 G722/8000\r\n"
                             "m=video 9 UDP/TLS/RTP/SAVPF 96 97 98\r\na=mid:1\r\na=sendrecv\r\n"
                             "a=rtpmap:96 VP8/90000\r\na=rtpmap:97 rtx/90000\r\na=rtpmap:98 VP8/90000\r\n";
    const guest::GuestOfferMedia media = guest::readGuestOffer(offer);
    EXPECT_EQ(media.audioPayload, 111);
    EXPECT_EQ(media.videoPayload, 96) << "the first VP8";
    EXPECT_TRUE(media.sendsAudioBack());
    EXPECT_TRUE(media.sendsVideoBack());
}

TEST(GuestOfferTest, SendsNothingBackToAGuestThatOnlySends)
{
    const QByteArray offer = "v=0\nm=video 9 UDP/TLS/RTP/SAVPF 100\na=sendonly\na=rtpmap:100 VP8/90000\n"
                             "m=audio 9 UDP/TLS/RTP/SAVPF 101\na=rtpmap:101 OPUS/48000/2\n"
                             "m=application 9 UDP/DTLS/SCTP webrtc-datachannel\n";
    const guest::GuestOfferMedia media = guest::readGuestOffer(offer);
    EXPECT_EQ(media.videoPayload, 100);
    EXPECT_FALSE(media.sendsVideoBack()) << "sendonly";
    EXPECT_TRUE(media.sendsAudioBack()) << "no direction: sendrecv";

    const guest::GuestOfferMedia h264 =
        guest::readGuestOffer("m=video 9 UDP/TLS/RTP/SAVPF 102\na=rtpmap:102 H264/90000\n");
    EXPECT_FALSE(h264.sendsVideoBack()) << "no VP8";
    EXPECT_FALSE(guest::readGuestOffer({}).sendsAudioBack());
}

TEST(GuestOfferTest, ReadsWhatTheAnswerSends)
{
    const QByteArray answer = "v=0\r\nm=video 9 UDP/TLS/RTP/SAVPF 96\r\na=sendrecv\r\na=rtpmap:96 VP8/90000\r\n"
                              "m=audio 0 UDP/TLS/RTP/SAVPF 111\r\na=recvonly\r\na=rtpmap:111 OPUS/48000/2\r\n";
    const guest::GuestAnswerMedia media = guest::readGuestAnswer(answer);
    EXPECT_TRUE(media.sendsVideo);
    EXPECT_FALSE(media.sendsAudio) << "recvonly: nothing goes back";

    const guest::GuestAnswerMedia plain = guest::readGuestAnswer("m=audio 9 RTP/AVP 0\n");
    EXPECT_TRUE(plain.sendsAudio) << "no direction: sendrecv";
    EXPECT_FALSE(plain.sendsVideo) << "no video section";
    EXPECT_FALSE(guest::readGuestAnswer("m=video 9 RTP/AVP 96\na=inactive\n").sendsVideo);
}

TEST(GuestLinkQrTest, ALinkBecomesAQrCodeWithItsFinderPatterns)
{
    const QString link = QStringLiteral("https://192.0.2.10:7443/guest/AbCdEfGhIjKlMnOpQrStUv");
    const guest::QrModules code = guest::guestLinkQr(link);
    // 52 bytes at level M: version 4, 33 × 33 modules.
    ASSERT_EQ(code.size, 33);
    ASSERT_EQ(code.dark.size(), 33U * 33U);

    // The three finder patterns: a dark 7 × 7 ring, a light ring, a dark 3 × 3 centre.
    const auto finderAt = [&](int left, int top) {
        for (int y = 0; y < 7; ++y) {
            for (int x = 0; x < 7; ++x) {
                const bool ring = x == 0 || y == 0 || x == 6 || y == 6;
                const bool centre = x >= 2 && x <= 4 && y >= 2 && y <= 4;
                if (code.isDark(left + x, top + y) != (ring || centre)) {
                    return false;
                }
            }
        }
        return true;
    };
    EXPECT_TRUE(finderAt(0, 0));
    EXPECT_TRUE(finderAt(code.size - 7, 0));
    EXPECT_TRUE(finderAt(0, code.size - 7));
    EXPECT_FALSE(finderAt(code.size - 7, code.size - 7)) << "no finder pattern bottom right";

    // The same link, the same code; another link, another code.
    EXPECT_EQ(guest::guestLinkQr(link).dark, code.dark);
    EXPECT_NE(guest::guestLinkQr(QStringLiteral("https://192.0.2.11:7443/guest/AbCdEfGhIjKlMnOpQrStUv")).dark, code.dark);
}

TEST(GuestLinkQrTest, NoLinkOrTooLongATextHasNoCode)
{
    EXPECT_EQ(guest::guestLinkQr(QString()).size, 0);
    EXPECT_EQ(guest::guestLinkQr(QString(4000, QLatin1Char('x'))).size, 0) << "more than version 40 holds";
}
