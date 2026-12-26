#include "guest/guest_server.h"

#include "core/logging.h"
#include "guest/guest_link.h"
#include "guest/http_request.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QSaveFile>
#include <QSslConfiguration>
#include <QSslServer>
#include <QSslSocket>
#include <QTimer>

#include <algorithm>

namespace fusion::guest {

namespace {

constexpr auto kModule = "guest";
constexpr qsizetype kMaxBodyBytes = 256 * 1024; // an offer is a few kilobytes
constexpr int kRequestTimeoutMs = 30'000;
constexpr int kMaxConnections = 32;
constexpr auto kBufferProperty = "fusionGuestRequest";
constexpr auto kHandledProperty = "fusionGuestHandled";

core::Error serverError(const QString& description, const QString& suggestion = {})
{
    return core::makeError(core::ErrorCode::IoError, QString::fromLatin1(kModule), description, suggestion);
}

QByteArray json(const QJsonObject& object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QByteArray errorJson(const QString& message)
{
    return json({{QStringLiteral("error"), message}});
}

// Private (RFC 1918) and link-local IPv4 addresses come first: guests are on the same network.
int addressRank(const QHostAddress& address)
{
    const quint32 ip = address.toIPv4Address();
    if ((ip >> 24) == 192 && ((ip >> 16) & 0xff) == 168) {
        return 0;
    }
    if ((ip >> 24) == 10 || ((ip >> 24) == 172 && ((ip >> 16) & 0xf0) == 16)) {
        return 1;
    }
    if ((ip >> 16) == ((169u << 8) | 254u)) {
        return 3;
    }
    return 2;
}

} // namespace

QSslKey privateKeyFromPem(const QByteArray& pem)
{
    const qsizetype begin = pem.indexOf("-----BEGIN ");
    for (qsizetype at = begin; at >= 0; at = pem.indexOf("-----BEGIN ", at + 1)) {
        const qsizetype lineEnd = pem.indexOf('\n', at);
        const QByteArray header = pem.mid(at, lineEnd - at);
        if (!header.contains("PRIVATE KEY")) {
            continue;
        }
        const qsizetype end = pem.indexOf("-----END ", at);
        const qsizetype endLine = end < 0 ? -1 : pem.indexOf('\n', end);
        const QByteArray block = pem.mid(at, endLine < 0 ? -1 : endLine - at + 1);
        for (const QSsl::KeyAlgorithm algorithm : {QSsl::Ec, QSsl::Rsa}) {
            QSslKey key(block, algorithm, QSsl::Pem, QSsl::PrivateKey);
            if (!key.isNull()) {
                return key;
            }
        }
    }
    return {};
}

GuestServer::GuestServer(QString certificateFile, MakePem makePem, QObject* parent)
    : QObject(parent), m_certificateFile(std::move(certificateFile)), m_makePem(std::move(makePem))
{
}

GuestServer::~GuestServer()
{
    stopListening();
}

QByteArray GuestServer::guestPage()
{
    QFile file(QStringLiteral(":/guest/guest_page.html"));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

core::Result<void> GuestServer::addGuest(const QString& token, GuestEndpoint* endpoint)
{
    if (!isGuestToken(token) || !endpoint) {
        return core::makeError(core::ErrorCode::InvalidArgument, QString::fromLatin1(kModule),
                               tr("The remote guest input has no valid guest link."),
                               tr("Remove the input and add it again."));
    }
    if (!isListening()) {
        if (auto listening = listen(); !listening) {
            return listening.error();
        }
    }
    m_guests.insert(token, endpoint);
    return {};
}

void GuestServer::removeGuest(const QString& token, const GuestEndpoint* endpoint)
{
    if (m_guests.value(token) != endpoint) {
        return;
    }
    if (m_guests.remove(token) > 0 && m_guests.isEmpty()) {
        stopListening();
    }
}

bool GuestServer::isListening() const
{
    return m_server && m_server->isListening();
}

int GuestServer::port() const
{
    return isListening() ? m_server->serverPort() : m_port;
}

QStringList GuestServer::hostAddresses() const
{
    if (loopbackOnly()) {
        return {m_bindAddress.toString()};
    }
    QList<QHostAddress> found;
    for (const QNetworkInterface& interface : QNetworkInterface::allInterfaces()) {
        const auto flags = interface.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp) || !flags.testFlag(QNetworkInterface::IsRunning) ||
            flags.testFlag(QNetworkInterface::IsLoopBack)) {
            continue;
        }
        for (const QNetworkAddressEntry& entry : interface.addressEntries()) {
            const QHostAddress address = entry.ip();
            if (address.protocol() == QAbstractSocket::IPv4Protocol && !found.contains(address)) {
                found.append(address);
            }
        }
    }
    std::stable_sort(found.begin(), found.end(), [](const QHostAddress& a, const QHostAddress& b) {
        return addressRank(a) < addressRank(b);
    });
    QStringList addresses;
    for (const QHostAddress& address : found) {
        addresses.append(address.toString());
    }
    return addresses;
}

QStringList GuestServer::links(const QString& token) const
{
    QStringList list;
    for (const QString& host : hostAddresses()) {
        list.append(guestLink(host, port(), token));
    }
    return list;
}

core::Result<void> GuestServer::loadCertificate()
{
    if (!m_certificate.isNull() && !m_key.isNull() &&
        m_certificate.expiryDate() > QDateTime::currentDateTimeUtc().addDays(30)) {
        return {};
    }
    QFile file(m_certificateFile);
    if (file.open(QIODevice::ReadOnly)) {
        const QByteArray pem = file.readAll();
        file.close();
        const QList<QSslCertificate> certificates = QSslCertificate::fromData(pem, QSsl::Pem);
        const QSslKey key = privateKeyFromPem(pem);
        if (!certificates.isEmpty() && !key.isNull() &&
            certificates.first().expiryDate() > QDateTime::currentDateTimeUtc().addDays(30)) {
            m_certificate = certificates.first();
            m_key = key;
            return {};
        }
    }
    if (!m_makePem) {
        return serverError(tr("The guest server has no certificate."));
    }
    auto made = m_makePem();
    if (!made) {
        return made.error();
    }
    const QByteArray pem = made.value();
    const QList<QSslCertificate> certificates = QSslCertificate::fromData(pem, QSsl::Pem);
    const QSslKey key = privateKeyFromPem(pem);
    if (certificates.isEmpty() || key.isNull()) {
        return serverError(tr("The certificate of the guest server could not be made."),
                           tr("This system's TLS support cannot read it."));
    }
    m_certificate = certificates.first();
    m_key = key;
    QDir().mkpath(QFileInfo(m_certificateFile).absolutePath());
    QSaveFile save(m_certificateFile);
    if (save.open(QIODevice::WriteOnly) && save.write(pem) == pem.size() && save.commit()) {
        QFile::setPermissions(m_certificateFile, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        qCInfo(lcGuest) << "Made a new certificate for the guest server, valid until"
                        << m_certificate.expiryDate().toString(Qt::ISODate);
    } else {
        // Still usable in this run; guests confirm it again after the next start.
        qCWarning(lcGuest).noquote() << "Cannot keep the certificate of the guest server:" << save.errorString();
    }
    return {};
}

core::Result<void> GuestServer::listen()
{
    if (!QSslSocket::supportsSsl()) {
        return serverError(tr("This system has no TLS support for the guest server."));
    }
    if (auto loaded = loadCertificate(); !loaded) {
        return loaded.error();
    }
    QSslConfiguration configuration = QSslConfiguration::defaultConfiguration();
    configuration.setLocalCertificate(m_certificate);
    configuration.setPrivateKey(m_key);
    configuration.setPeerVerifyMode(QSslSocket::VerifyNone);
    configuration.setProtocol(QSsl::TlsV1_2OrLater);

    auto* server = new QSslServer(this);
    server->setSslConfiguration(configuration);
    server->setMaxPendingConnections(kMaxConnections);
    server->setHandshakeTimeout(10'000);
    connect(server, &QTcpServer::pendingConnectionAvailable, this, &GuestServer::onConnection);
    // Chromium ends the handshake of each new connection on the self-signed certificate,
    // then connects again with the guest's exception: those failures are expected.
    connect(server, &QSslServer::errorOccurred, this, [](QSslSocket*, QAbstractSocket::SocketError error) {
        if (error != QAbstractSocket::SslHandshakeFailedError && error != QAbstractSocket::RemoteHostClosedError) {
            qCDebug(lcGuest) << "Guest connection failed:" << error;
        }
    });
    if (!server->listen(m_bindAddress, static_cast<quint16>(m_port))) {
        const QString reason = server->errorString();
        delete server;
        return serverError(tr("The guest server cannot listen on port %1: %2").arg(m_port).arg(reason),
                           tr("Another application may use the port. Close it, or choose another port in the settings."));
    }
    m_server = server;
    qCInfo(lcGuest) << "Guest server listens on port" << m_server->serverPort()
                    << (loopbackOnly() ? "(this computer only)" : "");
    emit listeningChanged();
    return {};
}

void GuestServer::stopListening()
{
    if (!m_server) {
        return;
    }
    m_server->close();
    m_server->deleteLater();
    m_server = nullptr;
    qCInfo(lcGuest) << "Guest server stopped";
    emit listeningChanged();
}

void GuestServer::onConnection()
{
    while (m_server && m_server->hasPendingConnections()) {
        auto* socket = qobject_cast<QSslSocket*>(m_server->nextPendingConnection());
        if (!socket) {
            continue;
        }
        socket->setParent(this);
        connect(socket, &QSslSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QSslSocket::readyRead, this, [this, socket] { onReadyRead(socket); });
        QTimer::singleShot(kRequestTimeoutMs, socket, [socket] { socket->abort(); socket->deleteLater(); });
        if (socket->bytesAvailable() > 0) {
            onReadyRead(socket);
        }
    }
}

void GuestServer::onReadyRead(QSslSocket* socket)
{
    if (socket->property(kHandledProperty).toBool()) {
        socket->readAll(); // a request is being answered; nothing more is read
        return;
    }
    QByteArray buffer = socket->property(kBufferProperty).toByteArray() + socket->readAll();
    const ParseResult parsed = parseHttpRequest(buffer, kMaxBodyBytes);
    switch (parsed.state) {
    case ParseState::Incomplete:
        socket->setProperty(kBufferProperty, buffer);
        return;
    case ParseState::Invalid:
        socket->setProperty(kBufferProperty, QVariant());
        socket->setProperty(kHandledProperty, true);
        reply(socket, 400, "application/json", errorJson(tr("Bad request")));
        return;
    case ParseState::TooLarge:
        socket->setProperty(kBufferProperty, QVariant());
        socket->setProperty(kHandledProperty, true);
        reply(socket, 413, "application/json", errorJson(tr("Request too large")));
        return;
    case ParseState::Complete:
        socket->setProperty(kBufferProperty, QVariant());
        socket->setProperty(kHandledProperty, true);
        handle(socket, parsed.request);
        return;
    }
}

void GuestServer::handle(QSslSocket* socket, const HttpRequest& request)
{
    // /guest/<token>[/<action>]
    const QList<QByteArray> parts = request.path.split('/');
    if (parts.size() < 3 || parts.size() > 4 || !parts[0].isEmpty() || parts[1] != "guest") {
        reply(socket, 404, "text/plain; charset=utf-8", "Not found");
        return;
    }
    const QString token = QString::fromLatin1(parts[2]);
    const QByteArray action = parts.size() == 4 ? parts[3] : QByteArray();
    GuestEndpoint* endpoint = m_guests.value(token);
    if (!endpoint) {
        qCInfo(lcGuest).noquote() << "A guest link that is not active was opened:" << guestTokenForLog(token);
        if (action.isEmpty() && request.method == "GET") {
            reply(socket, 404, "text/html; charset=utf-8",
                  "<!DOCTYPE html><meta charset=utf-8><meta name=viewport content=\"width=device-width\">"
                  "<title>Fusion Live Studio</title><body style=\"font-family:sans-serif;padding:2em\">"
                  "<p>This guest link is not active. Ask the host for a new link, or try again when the "
                  "show has started.</p>");
        } else {
            reply(socket, 404, "application/json", errorJson(tr("This guest link is not active.")));
        }
        return;
    }
    if (action.isEmpty()) {
        if (request.method != "GET") {
            reply(socket, 405, "text/plain; charset=utf-8", "Method not allowed");
            return;
        }
        reply(socket, 200, "text/html; charset=utf-8", guestPage());
        return;
    }
    if (action == "status" && request.method == "GET") {
        const QString session = QString::fromUtf8(queryValue(request.query, "session"));
        const bool live = !session.isEmpty() && endpoint->guestSessionLive(session);
        // Not live while another call runs: the link was opened on another device, which took
        // the call's place.
        const bool replaced = !live && !session.isEmpty() && endpoint->guestCallActive();
        reply(socket, 200, "application/json",
              json({{QStringLiteral("live"), live},
                    {QStringLiteral("onAir"), live && endpoint->guestOnAir()},
                    {QStringLiteral("replaced"), replaced}}));
        return;
    }
    if (request.method != "POST") {
        reply(socket, 405, "application/json", errorJson(tr("Method not allowed")));
        return;
    }
    const QJsonObject body = QJsonDocument::fromJson(request.body).object();
    if (action == "leave") {
        endpoint->guestLeft(body.value(QStringLiteral("session")).toString());
        reply(socket, 200, "application/json", "{}");
        return;
    }
    if (action != "offer") {
        reply(socket, 404, "application/json", errorJson(tr("Not found")));
        return;
    }
    const QString sdp = body.value(QStringLiteral("sdp")).toString();
    if (!sdp.startsWith(QLatin1String("v=0"))) {
        reply(socket, 400, "application/json", errorJson(tr("The offer is missing.")));
        return;
    }
    const QString name = body.value(QStringLiteral("name")).toString().left(60);
    QPointer<QSslSocket> guard(socket);
    endpoint->offerFromGuest(sdp, name, [this, guard](core::Result<GuestEndpoint::Answer> answer) {
        if (!guard) {
            return; // the page went away meanwhile
        }
        if (!answer) {
            reply(guard, 503, "application/json", errorJson(answer.error().userMessage()));
            return;
        }
        const GuestEndpoint::Answer& given = answer.value();
        reply(guard, 200, "application/json",
              json({{QStringLiteral("sdp"), given.sdp},
                    {QStringLiteral("session"), given.session},
                    {QStringLiteral("video"), QJsonObject{{QStringLiteral("height"), given.videoHeight},
                                                          {QStringLiteral("maxBitrate"), given.videoMaxBitrate}}}}));
    });
}

void GuestServer::reply(QSslSocket* socket, int status, const QByteArray& contentType, const QByteArray& body)
{
    socket->write(httpResponse(status, contentType, body));
    socket->disconnectFromHost();
}

} // namespace fusion::guest
