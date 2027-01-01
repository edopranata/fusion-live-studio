#include "browser/page_sound_server.h"

#include <QStringList>
#include <QTcpSocket>
#include <QTest>
#include <QUrl>
#include <QtEndian>

#include <gtest/gtest.h>

#include <mutex>
#include <vector>

using fusion::browser::PageSoundServer;

namespace {

constexpr int kTimeoutMs = 5000;

// A client frame as a browser sends it: FIN, masked.
QByteArray clientFrame(quint8 opcode, const QByteArray& payload)
{
    QByteArray frame;
    frame.append(static_cast<char>(0x80 | opcode));
    if (payload.size() < 126) {
        frame.append(static_cast<char>(0x80 | payload.size()));
    } else {
        frame.append(static_cast<char>(0x80 | 126));
        const auto size = qToBigEndian(static_cast<quint16>(payload.size()));
        frame.append(reinterpret_cast<const char*>(&size), sizeof(size));
    }
    const char mask[4] = {0x12, 0x34, 0x56, 0x78};
    frame.append(mask, 4);
    for (qsizetype i = 0; i < payload.size(); ++i) {
        frame.append(static_cast<char>(payload[i] ^ mask[i % 4]));
    }
    return frame;
}

// Opens a WebSocket to `path` on the server's port; returns the reply's status line.
QByteArray handshake(QTcpSocket& socket, const QUrl& url, const QString& path)
{
    socket.connectToHost(QStringLiteral("127.0.0.1"), static_cast<quint16>(url.port()));
    if (!socket.waitForConnected(kTimeoutMs)) {
        return {};
    }
    socket.write("GET " + path.toLatin1() +
                 " HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                 "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n");
    QByteArray reply;
    while (!reply.contains("\r\n\r\n") && socket.waitForReadyRead(kTimeoutMs)) {
        reply.append(socket.readAll());
    }
    return reply;
}

struct Received {
    std::mutex mutex;
    QStringList streams;
    std::vector<float> samples;

    int count()
    {
        std::lock_guard lock(mutex);
        return static_cast<int>(streams.size());
    }
};

} // namespace

// The page's blocks arrive on the server's thread, named after the frame the page sent
// first, as floats; 16-bit samples keep their value.
TEST(PageSoundServer, BlocksOfThePageArriveWithTheFramesName)
{
    Received received;
    PageSoundServer server([&](const QString& stream, const float* samples, std::size_t frames) {
        std::lock_guard lock(received.mutex);
        received.streams.append(stream);
        received.samples.assign(samples, samples + frames * 2);
    });
    const QUrl url(server.url());
    ASSERT_EQ(url.scheme(), QStringLiteral("ws"));
    ASSERT_EQ(url.host(), QStringLiteral("127.0.0.1"));

    QTcpSocket socket;
    const QByteArray reply = handshake(socket, url, url.path());
    ASSERT_TRUE(reply.startsWith("HTTP/1.1 101")) << reply.toStdString();
    // RFC 6455's own example key and answer.
    EXPECT_TRUE(reply.contains("Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=")) << reply.toStdString();

    QByteArray pcm;
    for (const qint16 value : {qint16(16384), qint16(-16384), qint16(0), qint16(32767)}) {
        const auto little = qToLittleEndian(value);
        pcm.append(reinterpret_cast<const char*>(&little), sizeof(little));
    }
    socket.write(clientFrame(0x1, "frame-a"));
    socket.write(clientFrame(0x2, pcm));
    socket.flush();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return received.count() >= 1; }, kTimeoutMs));
    std::lock_guard lock(received.mutex);
    EXPECT_EQ(received.streams.value(0), QStringLiteral("frame-a"));
    ASSERT_EQ(received.samples.size(), 4U);
    EXPECT_FLOAT_EQ(received.samples[0], 0.5F);
    EXPECT_FLOAT_EQ(received.samples[1], -0.5F);
    EXPECT_FLOAT_EQ(received.samples[2], 0.0F);
    EXPECT_GT(received.samples[3], 0.999F);
    EXPECT_EQ(server.connectionCount(), 1);
}

// Without the token nobody gets in: another program on this computer cannot send sound
// into a browser input.
TEST(PageSoundServer, AWrongPathIsRefused)
{
    Received received;
    PageSoundServer server([&](const QString& stream, const float*, std::size_t) {
        std::lock_guard lock(received.mutex);
        received.streams.append(stream);
    });
    const QUrl url(server.url());
    QTcpSocket socket;
    const QByteArray reply = handshake(socket, url, QStringLiteral("/guess"));
    EXPECT_TRUE(reply.startsWith("HTTP/1.1 403")) << reply.toStdString();
    EXPECT_EQ(server.connectionCount(), 0);
}

TEST(PageSoundServer, OddSizedBlocksAreNoSound)
{
    EXPECT_TRUE(PageSoundServer::toFloat(QByteArray(6, '\0')).empty());
    EXPECT_TRUE(PageSoundServer::toFloat({}).empty());
    EXPECT_EQ(PageSoundServer::toFloat(QByteArray(8, '\0')).size(), 4U);
}
