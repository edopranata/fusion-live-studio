#include "ptz/onvif_discovery.h"

#include "core/logging.h"
#include "ptz/onvif_soap.h"

#include <QNetworkDatagram>
#include <QUrl>
#include <QUuid>

#include <algorithm>

namespace fusion::ptz {

namespace {

QString addressFromXAddr(const QString& xaddr)
{
    const QUrl url(xaddr);
    if (url.scheme() == QStringLiteral("http") &&
        (url.path() == QStringLiteral("/onvif/device_service") || url.path().isEmpty())) {
        return url.port() > 0 && url.port() != 80
                   ? QStringLiteral("%1:%2").arg(url.host()).arg(url.port())
                   : url.host();
    }
    return xaddr;
}

} // namespace

OnvifDiscovery::OnvifDiscovery(QObject* parent) : QObject(parent)
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        m_socket.close();
        qCInfo(lcPtz) << "ONVIF discovery found" << m_cameras.size() << "camera(s)";
        emit finished();
    });
    connect(&m_socket, &QUdpSocket::readyRead, this, &OnvifDiscovery::readAnswers);
}

void OnvifDiscovery::setTarget(const QHostAddress& address, quint16 port)
{
    m_target = address;
    m_port = port;
}

void OnvifDiscovery::start(int timeoutMs)
{
    m_socket.close();
    m_cameras.clear();
    emit camerasChanged();
    if (!m_socket.bind(QHostAddress::AnyIPv4, 0)) {
        qCWarning(lcPtz).noquote() << "ONVIF discovery cannot open a socket:" << m_socket.errorString();
        emit finished();
        return;
    }
    m_socket.setSocketOption(QAbstractSocket::MulticastTtlOption, 1);
    const QByteArray probe = onvif::probeMessage(
        QStringLiteral("uuid:") + QUuid::createUuid().toString(QUuid::WithoutBraces));
    // UDP may drop a datagram: send the probe twice.
    for (int i = 0; i < 2; ++i) {
        if (m_socket.writeDatagram(probe, m_target, m_port) < 0) {
            qCWarning(lcPtz).noquote() << "ONVIF discovery cannot send the probe:"
                                       << m_socket.errorString();
        }
    }
    m_timer.start(timeoutMs);
}

void OnvifDiscovery::readAnswers()
{
    bool changed = false;
    while (m_socket.hasPendingDatagrams()) {
        const QNetworkDatagram datagram = m_socket.receiveDatagram();
        for (const onvif::ProbeMatch& match : onvif::parseProbeMatches(datagram.data())) {
            if (!onvif::isVideoDevice(match)) {
                continue; // a computer or printer answering WS-Discovery
            }
            // An IPv4 http address (IPv6 link-local addresses are hard to reach); a host name
            // the computer may not resolve is replaced by the address the answer came from.
            Camera camera;
            camera.address = addressFromXAddr(onvif::reachableXAddr(match, datagram.senderAddress()));
            camera.name = match.name;
            camera.hardware = match.hardware;
            const bool known = std::any_of(m_cameras.begin(), m_cameras.end(),
                                           [&](const Camera& c) { return c.address == camera.address; });
            if (!known) {
                m_cameras.push_back(camera);
                changed = true;
            }
        }
    }
    if (changed) {
        emit camerasChanged();
    }
}

} // namespace fusion::ptz
