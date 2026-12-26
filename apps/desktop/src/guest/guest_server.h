#pragma once

#include "core/result.h"

#include <QByteArray>
#include <QHash>
#include <QHostAddress>
#include <QObject>
#include <QPointer>
#include <QSslCertificate>
#include <QSslKey>
#include <QString>
#include <QStringList>

#include <functional>

class QSslServer;
class QSslSocket;

namespace fusion::guest {

struct HttpRequest;

// What the guest server hands a remote guest input: its guest's offer, and when the guest
// leaves. Called on the server's thread (the UI thread).
class GuestEndpoint {
public:
    struct Answer {
        QString sdp;     // with all of this side's ICE candidates
        QString session; // the guest's call, until it ends
        // The picture the host wants from the guest's camera: its height and bit rate.
        int videoHeight = 720;
        int videoMaxBitrate = 2'500'000;
    };
    using AnswerCallback = std::function<void(core::Result<Answer>)>;

    virtual ~GuestEndpoint() = default;
    // The browser's offer (non-trickle: its candidates are in it). done is called once, later
    // or at once. A guest that joins again (a reloaded page) takes the place of the call.
    virtual void offerFromGuest(const QString& sdp, const QString& guestName, AnswerCallback done) = 0;
    // The guest's page asks every few seconds whether its call still runs.
    [[nodiscard]] virtual bool guestSessionLive(const QString& session) const = 0;
    // Whether a guest's call runs (or is starting): the page of an ended one learns that the
    // link was opened on another device.
    [[nodiscard]] virtual bool guestCallActive() const { return false; }
    // Whether the guest is on air (Program, a layer or a running transition): its page shows it.
    [[nodiscard]] virtual bool guestOnAir() const { return false; }
    virtual void guestLeft(const QString& session) = 0;
};

// HTTPS server of remote guests on the local network: serves the guest page at
// /guest/<token> and takes its offer (POST /guest/<token>/offer, JSON {sdp, name} →
// {sdp, session, video: {height, maxBitrate}}), status (GET /guest/<token>/status?session=…
// → {live, onAir, replaced}) and leave (POST /guest/<token>/leave). It listens only while a remote guest input is registered.
//
// Browsers open the camera only on secure pages, so it speaks TLS with a self-signed
// certificate, kept in a file (made once by makePem, again when it expires): the guest
// confirms it once in the browser.
class GuestServer : public QObject {
    Q_OBJECT

public:
    // A self-signed certificate and its private key, in PEM.
    using MakePem = std::function<core::Result<QByteArray>()>;

    GuestServer(QString certificateFile, MakePem makePem, QObject* parent = nullptr);
    ~GuestServer() override;

    static constexpr int kDefaultPort = 7443;
    // Taken at the next start of listening.
    void setPort(int port) { m_port = port; }
    // Any address by default; tests listen on the loopback address only.
    void setBindAddress(const QHostAddress& address) { m_bindAddress = address; }
    // Listens on the loopback address only: the media go over it too (tests).
    [[nodiscard]] bool loopbackOnly() const { return m_bindAddress.isLoopback(); }

    // Registers a remote guest input (starts listening with the first one).
    [[nodiscard]] core::Result<void> addGuest(const QString& token, GuestEndpoint* endpoint);
    // Only if the token is still the endpoint's (a recreated input may have taken it).
    void removeGuest(const QString& token, const GuestEndpoint* endpoint);

    [[nodiscard]] bool isListening() const;
    [[nodiscard]] int port() const; // listening port, else the configured one
    // Addresses of this computer the guests can reach (IPv4 on the local network; the
    // loopback address when loopbackOnly), and the links of a token with them.
    [[nodiscard]] QStringList hostAddresses() const;
    [[nodiscard]] QStringList links(const QString& token) const;

    // The page a guest opens (tests).
    [[nodiscard]] static QByteArray guestPage();

signals:
    void listeningChanged();

private:
    [[nodiscard]] core::Result<void> listen();
    void stopListening();
    [[nodiscard]] core::Result<void> loadCertificate();
    void onConnection();
    void onReadyRead(QSslSocket* socket);
    void handle(QSslSocket* socket, const HttpRequest& request);
    void reply(QSslSocket* socket, int status, const QByteArray& contentType, const QByteArray& body);

    QString m_certificateFile;
    MakePem m_makePem;
    QSslCertificate m_certificate;
    QSslKey m_key;
    int m_port = kDefaultPort;
    QHostAddress m_bindAddress = QHostAddress::Any;
    QSslServer* m_server = nullptr;
    QHash<QString, GuestEndpoint*> m_guests; // token → endpoint (not owned)
};

// The private key of a PEM text with a certificate and a key (EC or RSA); null if none.
[[nodiscard]] QSslKey privateKeyFromPem(const QByteArray& pem);

} // namespace fusion::guest
