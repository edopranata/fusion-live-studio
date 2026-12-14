#pragma once

#include "core/result.h"

#include <QString>
#include <QUuid>

#include <optional>

namespace fusion::application {

// Control protocol of a PTZ camera. Each protocol has its own adapter (src/ptz).
enum class PtzProtocol {
    Onvif,
};

[[nodiscard]] QString ptzProtocolName(PtzProtocol protocol);
[[nodiscard]] std::optional<PtzProtocol> ptzProtocolFromName(const QString& name);

inline constexpr int kMinPtzSpeed = 1;
inline constexpr int kMaxPtzSpeed = 100;
inline constexpr int kDefaultPtzSpeed = 50;
inline constexpr int kMaxPtzCameraNameLength = 100;

// A PTZ camera controlled over the network (Milestone 7e). It is separate from the inputs:
// its picture may go to an external switcher; it can be linked to the input that shows
// its video, so that putting that input on Preview selects the camera for control.
// The password is not part of the definition: it is kept in the credential store
// (core::SecretStore) under ptzPasswordAccount(id).
struct PtzCameraDefinition {
    QUuid id;
    QString name;
    PtzProtocol protocol = PtzProtocol::Onvif;
    // Host name or IP address, with an optional :port ("192.168.1.20", "cam.local:8080"),
    // or a full device service URL ("http://192.168.1.20/onvif/device_service").
    QString address;
    QString username;
    QUuid inputId; // linked input, or null
    int panTiltSpeed = kDefaultPtzSpeed; // 1–100 % of the camera's maximum
    int zoomSpeed = kDefaultPtzSpeed;    // 1–100 %

    bool operator==(const PtzCameraDefinition&) const = default;
};

[[nodiscard]] core::Result<void> validatePtzCamera(const PtzCameraDefinition& camera);

// Where a camera's address leads, as "host:port" (port 80, or 443 for https, when the
// address names none), to show the user; empty for an empty address.
[[nodiscard]] QString ptzCameraEndpoint(const QString& address);

// Credential store account of a PTZ camera's password.
[[nodiscard]] QString ptzPasswordAccount(const QUuid& cameraId);

} // namespace fusion::application
