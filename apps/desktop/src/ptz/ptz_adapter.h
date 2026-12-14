#pragma once

#include "application/ptz_camera.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <memory>
#include <vector>

namespace fusion::ptz {

enum class PtzConnectionState {
    Disconnected,
    Connecting,
    Connected,
    Error, // see PtzAdapter::error()
};

[[nodiscard]] QString ptzConnectionStateName(PtzConnectionState state);

// A position stored in the camera.
struct PtzPreset {
    QString token; // camera's id of the preset
    QString name;

    bool operator==(const PtzPreset&) const = default;
};

// What the connected camera supports.
struct PtzCapabilities {
    bool panTilt = false;
    bool zoom = false;
    bool focus = false;     // continuous focus (near/far) and auto focus
    bool presets = false;
    bool home = false;

    bool operator==(const PtzCapabilities&) const = default;
};

// Picture settings a camera may offer (ONVIF imaging). Keys of PtzImageSetting.
namespace image_settings {
inline constexpr auto kBrightness = "brightness";
inline constexpr auto kContrast = "contrast";
inline constexpr auto kSaturation = "saturation";
inline constexpr auto kSharpness = "sharpness";
inline constexpr auto kWhiteBalance = "white_balance";      // choice: AUTO, MANUAL
inline constexpr auto kRedGain = "red_gain";                // manual white balance
inline constexpr auto kBlueGain = "blue_gain";              // manual white balance
inline constexpr auto kExposure = "exposure";               // choice: AUTO, MANUAL
inline constexpr auto kExposureTime = "exposure_time";      // manual exposure (µs)
inline constexpr auto kGain = "gain";                       // manual exposure (dB)
inline constexpr auto kIris = "iris";                       // manual exposure (dB)
inline constexpr auto kBacklight = "backlight";             // choice: OFF, ON
inline constexpr auto kBacklightLevel = "backlight_level";
inline constexpr auto kWideDynamicRange = "wdr";            // choice: OFF, ON
inline constexpr auto kWideDynamicRangeLevel = "wdr_level";
inline constexpr auto kDayNight = "day_night";              // choice: AUTO, ON (day), OFF (night)
inline constexpr auto kFocus = "focus";                     // choice: AUTO, MANUAL
} // namespace image_settings

// One picture setting with the values the camera allows: a range (min..max) or choices.
struct PtzImageSetting {
    QString key; // image_settings
    double min = 0.0;
    double max = 0.0;
    double value = 0.0;
    QStringList choices; // as the protocol names them
    QString choice;

    [[nodiscard]] bool isChoice() const { return !choices.isEmpty(); }
    bool operator==(const PtzImageSetting&) const = default;
};

// Where and how to reach a camera. The password is only held in memory.
struct PtzEndpoint {
    QString address; // host[:port] or the device service URL
    QString username;
    QString password;
};

// One protocol's connection to one PTZ camera (writing-block 4.11: each protocol is a
// separate adapter). Commands are asynchronous and fire-and-forget: failures are reported
// through commandFailed() and, if the camera is lost, a state change. Velocities and speeds
// are in −1..1 (fractions of the camera's range); 0 stops that axis.
//
// Lives on the UI thread; implementations must not block it.
class PtzAdapter : public QObject {
    Q_OBJECT

public:
    explicit PtzAdapter(QObject* parent = nullptr) : QObject(parent) {}
    ~PtzAdapter() override = default;

    // Connects (or reconnects) and reads the capabilities and presets.
    virtual void connectTo(const PtzEndpoint& endpoint) = 0;
    virtual void disconnectFrom() = 0;

    // Continuous movement: pan (− left, + right), tilt (− down, + up), zoom (− wide, + tele).
    virtual void move(double pan, double tilt, double zoom) = 0;
    // Stops pan, tilt and zoom.
    virtual void stop() = 0;
    // Continuous focus: − near, + far, 0 stops.
    virtual void focus(double speed) = 0;
    virtual void setAutoFocus(bool enabled) = 0;

    virtual void gotoPreset(const QString& token, double speed) = 0;
    // Stores the current position. An empty token creates a new preset.
    virtual void savePreset(const QString& token, const QString& name) = 0;
    virtual void home(double speed) = 0;
    virtual void refreshPresets() = 0;

    // Picture settings: read again from the camera, or change one (a number for a range,
    // a choice's name for a choice). The camera keeps them. No-ops without support.
    virtual void refreshImageSettings() {}
    virtual void setImageSetting(const QString& key, const QVariant& value)
    {
        Q_UNUSED(key);
        Q_UNUSED(value);
    }

    [[nodiscard]] PtzConnectionState state() const { return m_state; }
    [[nodiscard]] const QString& error() const { return m_error; }
    [[nodiscard]] const PtzCapabilities& capabilities() const { return m_capabilities; }
    [[nodiscard]] const std::vector<PtzPreset>& presets() const { return m_presets; }
    // The settings the camera offers, in the order of image_settings; empty without support.
    [[nodiscard]] const std::vector<PtzImageSetting>& imageSettings() const { return m_imageSettings; }
    // RTSP address of the camera's main stream, if the protocol reports one (without
    // credentials).
    [[nodiscard]] const QString& streamUrl() const { return m_streamUrl; }

signals:
    void stateChanged();
    void presetsChanged();
    void imageSettingsChanged();
    // A command was refused or did not reach the camera (the connection may still be up).
    void commandFailed(const QString& message);

protected:
    void setState(PtzConnectionState state, const QString& error = {});
    void setCapabilities(const PtzCapabilities& capabilities);
    void setPresets(std::vector<PtzPreset> presets);
    void setImageSettings(std::vector<PtzImageSetting> settings);
    void setStreamUrl(const QString& url) { m_streamUrl = url; }

private:
    PtzConnectionState m_state = PtzConnectionState::Disconnected;
    QString m_error;
    PtzCapabilities m_capabilities;
    std::vector<PtzPreset> m_presets;
    std::vector<PtzImageSetting> m_imageSettings;
    QString m_streamUrl;
};

// Creates the adapter for a protocol.
class PtzAdapterFactory {
public:
    virtual ~PtzAdapterFactory() = default;
    [[nodiscard]] virtual std::unique_ptr<PtzAdapter> create(application::PtzProtocol protocol) = 0;
};

} // namespace fusion::ptz
