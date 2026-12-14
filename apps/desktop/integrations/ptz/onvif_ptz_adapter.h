#pragma once

#include "core/result.h"
#include "ptz/onvif_soap.h"
#include "ptz/ptz_adapter.h"

#include <QNetworkAccessManager>
#include <QUrl>

#include <deque>
#include <functional>
#include <optional>
#include <utility>

namespace fusion::ptz {

// PTZ over ONVIF (Profile S: device, media, PTZ and imaging services) with SOAP over HTTP
// and WS-Security UsernameToken (password digest; HTTP digest authentication is answered
// too). The camera's clock offset is measured first (GetSystemDateAndTime), because the
// token is only accepted when its time is close to the camera's.
//
// Connecting reads the services (GetCapabilities), the first profile with a PTZ
// configuration (GetProfiles), its RTSP stream address (GetStreamUri) and its presets.
// Continuous moves are sent one at a time: a newer move replaces a pending one, so a
// joystick never queues up commands, and a stop is never dropped.
//
// The password is only kept in memory and never logged.
class OnvifPtzAdapter final : public PtzAdapter {
    Q_OBJECT

public:
    explicit OnvifPtzAdapter(QObject* parent = nullptr);
    ~OnvifPtzAdapter() override;

    void connectTo(const PtzEndpoint& endpoint) override;
    void disconnectFrom() override;
    void move(double pan, double tilt, double zoom) override;
    void stop() override;
    void focus(double speed) override;
    void setAutoFocus(bool enabled) override;
    void gotoPreset(const QString& token, double speed) override;
    void savePreset(const QString& token, const QString& name) override;
    void home(double speed) override;
    void refreshPresets() override;
    void refreshImageSettings() override;
    // Changes are sent one at a time, each from the settings the camera reported after the
    // one before (a group is sent whole); a newer value of the same setting replaces a
    // waiting one.
    void setImageSetting(const QString& key, const QVariant& value) override;

    // Request timeout (tests shorten it).
    void setTimeoutMs(int timeoutMs) { m_timeoutMs = timeoutMs; }

private:
    using Reply = std::function<void(core::Result<QByteArray>)>;

    struct Motion {
        bool stop = false;
        double pan = 0.0;
        double tilt = 0.0;
        double zoom = 0.0;
    };

    void call(const QUrl& url, const QString& action, const QString& body, bool authenticated,
              Reply done);
    void fail(const QString& message);
    void finishConnect();
    void sendMotion(const Motion& motion);
    void command(const QUrl& url, const QString& action, const QString& body,
                 std::function<void()> then = {});
    [[nodiscard]] bool ready() const;
    [[nodiscard]] QString speedElement(double speed) const;
    [[nodiscard]] bool hasImaging() const;
    void sendNextImageSetting();
    void readImagingSettings(std::function<void()> then);

    QNetworkAccessManager m_network;
    PtzEndpoint m_endpoint;
    QUrl m_deviceUrl;
    onvif::Services m_services;
    onvif::Profile m_profile;
    qint64 m_clockOffsetMs = 0; // camera clock − local clock
    quint64 m_generation = 0;   // replies of an older connection are dropped
    int m_timeoutMs = 5000;

    bool m_motionBusy = false;
    std::optional<Motion> m_pendingMotion;

    QByteArray m_imagingSettingsXml;
    QByteArray m_imagingOptionsXml;
    bool m_imagingBusy = false;
    std::deque<std::pair<QString, QVariant>> m_imagingQueue;
};

class OnvifAdapterFactory final : public PtzAdapterFactory {
public:
    [[nodiscard]] std::unique_ptr<PtzAdapter> create(application::PtzProtocol protocol) override;
};

} // namespace fusion::ptz
