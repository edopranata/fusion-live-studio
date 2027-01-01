#include "browser/page_sound_server.h"

#include "core/logging.h"

#include <QCryptographicHash>
#include <QHash>
#include <QHostAddress>
#include <QMetaObject>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QtEndian>

#include <array>
#include <atomic>
#include <cstring>

namespace fusion::browser {

namespace {

constexpr int kMaxRequestBytes = 8 * 1024;       // the handshake request
constexpr qint64 kMaxMessageBytes = 256 * 1024;  // a block is about 4 kB
constexpr int kMaxConnections = 32;              // one per frame of the page
constexpr auto kAcceptGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

enum Opcode : quint8 {
    kContinuation = 0x0,
    kText = 0x1,
    kBinary = 0x2,
    kClose = 0x8,
    kPing = 0x9,
    kPong = 0xA,
};

QByteArray serverFrame(Opcode opcode, const QByteArray& payload)
{
    QByteArray frame;
    frame.append(static_cast<char>(0x80 | opcode)); // FIN, no mask from the server
    if (payload.size() < 126) {
        frame.append(static_cast<char>(payload.size()));
    } else {
        frame.append(static_cast<char>(126));
        const auto size = qToBigEndian(static_cast<quint16>(payload.size()));
        frame.append(reinterpret_cast<const char*>(&size), sizeof(size));
    }
    frame.append(payload);
    return frame;
}

// Equal without stopping at the first difference (the token).
bool sameText(const QByteArray& a, const QByteArray& b)
{
    if (a.size() != b.size()) {
        return false;
    }
    unsigned char difference = 0;
    for (qsizetype i = 0; i < a.size(); ++i) {
        difference |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return difference == 0;
}

} // namespace

class PageSoundServer::Worker final : public QObject {
public:
    Worker(Deliver deliver, QByteArray token) : m_deliver(std::move(deliver)), m_token(std::move(token)) {}

    // On the worker's thread.
    quint16 listen()
    {
        m_server = new QTcpServer(this);
        m_server->setMaxPendingConnections(kMaxConnections);
        connect(m_server, &QTcpServer::pendingConnectionAvailable, this, &Worker::accept);
        if (!m_server->listen(QHostAddress::LocalHost, 0)) {
            qCWarning(lcMedia).noquote() << "Page sound: cannot listen on the loopback address:"
                                         << m_server->errorString();
            return 0;
        }
        return m_server->serverPort();
    }

    // On the worker's thread, before it ends.
    void close()
    {
        for (QTcpSocket* socket : m_clients.keys()) {
            socket->abort();
            socket->deleteLater();
        }
        m_clients.clear();
        if (m_server) {
            m_server->close();
        }
    }

    std::atomic<int> connections{0};

private:
    struct Client {
        QByteArray input;   // bytes not handled yet
        bool open = false;  // handshake done
        bool refused = false; // wrong request: nothing more is read
        QByteArray message; // a fragmented message so far
        bool binary = false; // of that message
        QString stream;
    };

    void accept()
    {
        while (QTcpSocket* socket = m_server->nextPendingConnection()) {
            if (m_clients.size() >= kMaxConnections) {
                socket->abort();
                socket->deleteLater();
                continue;
            }
            m_clients.insert(socket, Client{});
            connect(socket, &QTcpSocket::readyRead, this, [this, socket]() { read(socket); });
            connect(socket, &QTcpSocket::disconnected, this, [this, socket]() { drop(socket); });
        }
    }

    void drop(QTcpSocket* socket)
    {
        if (m_clients.remove(socket)) {
            socket->deleteLater();
        }
    }

    void fail(QTcpSocket* socket)
    {
        socket->abort(); // emits disconnected: drop
        drop(socket);
    }

    void read(QTcpSocket* socket)
    {
        auto it = m_clients.find(socket);
        if (it == m_clients.end()) {
            return;
        }
        if (it->refused) {
            socket->readAll();
            return;
        }
        it->input.append(socket->readAll());
        if (!it->open && !handshake(socket, *it)) {
            return;
        }
        while (m_clients.contains(socket) && frame(socket, *it)) {
        }
    }

    // The upgrade request; true when the connection is open.
    bool handshake(QTcpSocket* socket, Client& client)
    {
        const qsizetype end = client.input.indexOf("\r\n\r\n");
        if (end < 0) {
            if (client.input.size() > kMaxRequestBytes) {
                fail(socket);
            }
            return false;
        }
        const QList<QByteArray> lines = client.input.left(end).split('\n');
        client.input.remove(0, end + 4);
        const QList<QByteArray> request = lines.value(0).trimmed().split(' ');
        QByteArray key;
        for (qsizetype i = 1; i < lines.size(); ++i) {
            const qsizetype colon = lines[i].indexOf(':');
            if (colon > 0 && lines[i].left(colon).trimmed().toLower() == "sec-websocket-key") {
                key = lines[i].mid(colon + 1).trimmed();
            }
        }
        if (request.size() < 3 || request[0] != "GET" || key.isEmpty() ||
            !sameText(request[1], QByteArray("/") + m_token)) {
            // Closed once the answer is out; deleted when it is disconnected (drop).
            client.refused = true;
            socket->write("HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            socket->disconnectFromHost();
            return false;
        }
        const QByteArray accept =
            QCryptographicHash::hash(key + kAcceptGuid, QCryptographicHash::Sha1).toBase64();
        socket->write("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                      "Sec-WebSocket-Accept: " + accept + "\r\n\r\n");
        socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        client.open = true;
        client.stream = QStringLiteral("socket-%1").arg(++m_nextStream);
        const int count = ++connections;
        if (count == 1) {
            qCInfo(lcMedia) << "Page sound: the page sends its sound through the local socket";
        }
        return true;
    }

    // One client frame; false when more bytes are needed or the connection ended.
    bool frame(QTcpSocket* socket, Client& client)
    {
        const QByteArray& in = client.input;
        if (in.size() < 2) {
            return false;
        }
        const auto first = static_cast<quint8>(in[0]);
        const auto second = static_cast<quint8>(in[1]);
        const bool fin = (first & 0x80) != 0;
        const auto opcode = static_cast<Opcode>(first & 0x0F);
        if ((second & 0x80) == 0) {
            fail(socket); // client frames are always masked
            return false;
        }
        qint64 length = second & 0x7F;
        qsizetype offset = 2;
        if (length == 126) {
            if (in.size() < 4) {
                return false;
            }
            length = qFromBigEndian<quint16>(in.constData() + 2);
            offset = 4;
        } else if (length == 127) {
            if (in.size() < 10) {
                return false;
            }
            const quint64 big = qFromBigEndian<quint64>(in.constData() + 2);
            length = big > static_cast<quint64>(kMaxMessageBytes) ? kMaxMessageBytes + 1 : static_cast<qint64>(big);
            offset = 10;
        }
        if (length > kMaxMessageBytes) {
            fail(socket);
            return false;
        }
        if (in.size() < offset + 4 + length) {
            return false;
        }
        std::array<char, 4> mask{};
        std::memcpy(mask.data(), in.constData() + offset, mask.size());
        QByteArray payload = in.mid(offset + 4, length);
        for (qsizetype i = 0; i < payload.size(); ++i) {
            payload[i] = static_cast<char>(payload[i] ^ mask[static_cast<std::size_t>(i % 4)]);
        }
        client.input.remove(0, offset + 4 + length);

        switch (opcode) {
        case kBinary:
        case kText:
        case kContinuation:
            if (opcode != kContinuation) {
                client.message.clear();
                client.binary = opcode == kBinary;
            }
            if (client.message.size() + payload.size() > kMaxMessageBytes) {
                fail(socket);
                return false;
            }
            client.message.append(payload);
            if (fin) {
                if (!client.binary) {
                    // The frame's name, as in its console messages: one stream either way.
                    if (client.message.size() <= 64) {
                        client.stream = QString::fromLatin1(client.message);
                    }
                } else {
                    const std::vector<float> samples = toFloat(client.message);
                    if (!samples.empty() && m_deliver) {
                        m_deliver(client.stream, samples.data(), samples.size() / 2);
                    }
                }
                client.message.clear();
            }
            return true;
        case kPing:
            socket->write(serverFrame(kPong, payload.left(125)));
            return true;
        case kPong:
            return true;
        case kClose:
            socket->write(serverFrame(kClose, payload.left(2)));
            socket->disconnectFromHost();
            return false;
        }
        fail(socket); // unknown opcode
        return false;
    }

    Deliver m_deliver;
    QByteArray m_token;
    QTcpServer* m_server = nullptr;
    QHash<QTcpSocket*, Client> m_clients;
    int m_nextStream = 0;

    friend class PageSoundServer;
};

PageSoundServer::PageSoundServer(Deliver deliver)
    : m_thread(std::make_unique<QThread>())
{
    std::array<quint32, 4> random{};
    QRandomGenerator::system()->fillRange(random.data(), random.size());
    const QByteArray token =
        QByteArray(reinterpret_cast<const char*>(random.data()), sizeof(random)).toHex();
    m_worker = new Worker(std::move(deliver), token);
    m_thread->setObjectName(QStringLiteral("page sound"));
    m_worker->moveToThread(m_thread.get());
    m_thread->start();
    quint16 port = 0;
    QMetaObject::invokeMethod(m_worker, [this, &port]() { port = m_worker->listen(); },
                              Qt::BlockingQueuedConnection);
    if (port != 0) {
        m_url = QStringLiteral("ws://127.0.0.1:%1/%2").arg(port).arg(QString::fromLatin1(token));
    }
}

PageSoundServer::~PageSoundServer()
{
    QMetaObject::invokeMethod(m_worker, [this]() {
        m_worker->close();
        delete m_worker;
    }, Qt::BlockingQueuedConnection);
    m_thread->quit();
    m_thread->wait();
}

int PageSoundServer::connectionCount() const
{
    return m_worker->connections.load();
}

std::vector<float> PageSoundServer::toFloat(const QByteArray& pcm)
{
    constexpr qsizetype kFrameBytes = 2 * static_cast<qsizetype>(sizeof(qint16));
    if (pcm.isEmpty() || pcm.size() % kFrameBytes != 0) {
        return {};
    }
    std::vector<float> samples(static_cast<std::size_t>(pcm.size()) / sizeof(qint16));
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const qint16 value = qFromLittleEndian<qint16>(pcm.constData() + i * sizeof(qint16));
        samples[i] = static_cast<float>(value) / 32768.0F;
    }
    return samples;
}

} // namespace fusion::browser
