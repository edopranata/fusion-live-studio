#include "application/ptz_camera.h"

#include <QUrl>

namespace fusion::application {

using core::ErrorCode;
using core::makeError;

namespace {

constexpr auto kModule = "application.ptz";

} // namespace

QString ptzProtocolName(PtzProtocol protocol)
{
    switch (protocol) {
    case PtzProtocol::Onvif:
        return QStringLiteral("onvif");
    }
    return QStringLiteral("onvif");
}

std::optional<PtzProtocol> ptzProtocolFromName(const QString& name)
{
    if (name == QStringLiteral("onvif")) {
        return PtzProtocol::Onvif;
    }
    return std::nullopt;
}

QString ptzCameraEndpoint(const QString& address)
{
    const QString trimmed = address.trimmed();
    if (trimmed.isEmpty()) {
        return {};
    }
    const QUrl url(trimmed.contains(QStringLiteral("://")) ? trimmed : QStringLiteral("http://") + trimmed);
    if (!url.isValid() || url.host().isEmpty()) {
        return trimmed;
    }
    const int port = url.port(url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0 ? 443 : 80);
    const QString host = url.host().contains(QLatin1Char(':')) ? QStringLiteral("[%1]").arg(url.host()) : url.host();
    return QStringLiteral("%1:%2").arg(host).arg(port);
}

core::Result<void> validatePtzCamera(const PtzCameraDefinition& camera)
{
    if (camera.id.isNull()) {
        return makeError(ErrorCode::InvalidArgument, kModule, QStringLiteral("PTZ camera id is missing."));
    }
    const QString name = camera.name.trimmed();
    if (name.isEmpty() || name.size() > kMaxPtzCameraNameLength) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("A PTZ camera needs a name of 1 to %1 characters.")
                             .arg(kMaxPtzCameraNameLength));
    }
    const QString address = camera.address.trimmed();
    if (address.isEmpty() || address.contains(QLatin1Char(' ')) || address.contains(QLatin1Char('@'))) {
        // '@' would mean credentials in the address: they belong in username and password.
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("PTZ camera '%1' has no valid address.").arg(name),
                         QStringLiteral("Enter the camera's IP address, e.g. 192.168.1.20, without user name or password."));
    }
    for (const int speed : {camera.panTiltSpeed, camera.zoomSpeed}) {
        if (speed < kMinPtzSpeed || speed > kMaxPtzSpeed) {
            return makeError(ErrorCode::InvalidArgument, kModule,
                             QStringLiteral("PTZ speeds must be between %1 and %2 %.")
                                 .arg(kMinPtzSpeed)
                                 .arg(kMaxPtzSpeed));
        }
    }
    return {};
}

QString ptzPasswordAccount(const QUuid& cameraId)
{
    return QStringLiteral("ptz-password/") + cameraId.toString(QUuid::WithoutBraces);
}

} // namespace fusion::application
