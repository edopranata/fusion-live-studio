#pragma once

#include <QHostAddress>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QUdpSocket>

#include <vector>

namespace fusion::ptz {

// Finds ONVIF cameras on the local network with WS-Discovery: a Probe for
// NetworkVideoTransmitter devices to 239.255.255.250:3702; cameras answer with their
// device service addresses (XAddrs) and scopes (name, hardware). Answers are collected
// until the timeout, then finished() is emitted.
class OnvifDiscovery : public QObject {
    Q_OBJECT

public:
    struct Camera {
        QString address;  // host[:port], or the device service URL if its path is unusual
        QString name;     // from the camera's scopes; may be empty
        QString hardware; // model, from the scopes; may be empty
    };

    explicit OnvifDiscovery(QObject* parent = nullptr);

    // Sends the probe and collects answers for timeoutMs. A running search restarts.
    void start(int timeoutMs = 3000);
    [[nodiscard]] bool isRunning() const { return m_timer.isActive(); }
    [[nodiscard]] const std::vector<Camera>& cameras() const { return m_cameras; }

    // Sends the probe to this address instead of the multicast group (tests).
    void setTarget(const QHostAddress& address, quint16 port);

signals:
    void camerasChanged();
    void finished();

private:
    void readAnswers();

    QUdpSocket m_socket;
    QTimer m_timer;
    QHostAddress m_target{QStringLiteral("239.255.255.250")};
    quint16 m_port = 3702;
    std::vector<Camera> m_cameras;
};

} // namespace fusion::ptz
