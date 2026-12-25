#include "application/input_definition.h"
#include "guest/guest_link.h"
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
