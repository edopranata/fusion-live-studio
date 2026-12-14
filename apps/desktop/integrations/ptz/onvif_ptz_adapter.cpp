#include "ptz/onvif_ptz_adapter.h"

#include "core/logging.h"

#include <QAuthenticator>
#include <QDateTime>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRandomGenerator>

#include <algorithm>

namespace fusion::ptz {

namespace {

constexpr auto kModule = "ptz.onvif";

QString deviceAction(const char* name)
{
    return QStringLiteral("http://www.onvif.org/ver10/device/wsdl/") + QLatin1String(name);
}
QString mediaAction(const char* name)
{
    return QStringLiteral("http://www.onvif.org/ver10/media/wsdl/") + QLatin1String(name);
}
QString ptzAction(const char* name)
{
    return QStringLiteral("http://www.onvif.org/ver20/ptz/wsdl/") + QLatin1String(name);
}
QString imagingAction(const char* name)
{
    return QStringLiteral("http://www.onvif.org/ver20/imaging/wsdl/") + QLatin1String(name);
}

QByteArray randomNonce()
{
    QByteArray nonce(16, Qt::Uninitialized);
    for (char& byte : nonce) {
        byte = static_cast<char>(QRandomGenerator::system()->bounded(256));
    }
    return nonce;
}

double clampUnit(double value)
{
    return std::clamp(value, -1.0, 1.0);
}

} // namespace

OnvifPtzAdapter::OnvifPtzAdapter(QObject* parent) : PtzAdapter(parent)
{
    // Cameras that use HTTP digest authentication instead of (or besides) WS-Security.
    connect(&m_network, &QNetworkAccessManager::authenticationRequired, this,
            [this](QNetworkReply* reply, QAuthenticator* authenticator) {
                if (reply->property("fusionAuthTried").toBool() || m_endpoint.username.isEmpty()) {
                    return; // wrong credentials: let the request fail with 401
                }
                reply->setProperty("fusionAuthTried", true);
                authenticator->setUser(m_endpoint.username);
                authenticator->setPassword(m_endpoint.password);
            });
}

OnvifPtzAdapter::~OnvifPtzAdapter() = default;

void OnvifPtzAdapter::call(const QUrl& url, const QString& action, const QString& body,
                           bool authenticated, Reply done)
{
    QByteArray payload;
    if (authenticated && !m_endpoint.username.isEmpty()) {
        const QDateTime created =
            QDateTime::currentDateTimeUtc().addMSecs(m_clockOffsetMs);
        payload = onvif::envelope(body, m_endpoint.username, m_endpoint.password, created,
                                  randomNonce());
    } else {
        payload = onvif::envelope(body);
    }
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("application/soap+xml; charset=utf-8; action=\"%1\"").arg(action));
    request.setTransferTimeout(m_timeoutMs);
    QNetworkReply* reply = m_network.post(request, payload);
    const quint64 generation = m_generation;
    QPointer<OnvifPtzAdapter> self(this);
    connect(reply, &QNetworkReply::finished, this,
            [self, reply, generation, done = std::move(done)]() {
                reply->deleteLater();
                if (!self || generation != self->m_generation) {
                    return; // disconnected or reconnected meanwhile
                }
                const QByteArray data = reply->readAll();
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (auto fault = onvif::faultReason(data)) {
                    const bool denied = fault->contains(QStringLiteral("authoriz"), Qt::CaseInsensitive) ||
                                        fault->contains(QStringLiteral("authentic"), Qt::CaseInsensitive);
                    done(core::makeError(denied ? core::ErrorCode::InvalidArgument
                                                : core::ErrorCode::Unknown,
                                         kModule, *fault,
                                         denied ? QStringLiteral("Check the user name and password.")
                                                : QString()));
                    return;
                }
                if (status == 401) {
                    done(core::makeError(core::ErrorCode::InvalidArgument, kModule,
                                         QStringLiteral("The camera refused the user name or password."),
                                         QStringLiteral("Check the user name and password.")));
                    return;
                }
                if (reply->error() != QNetworkReply::NoError) {
                    done(core::makeError(core::ErrorCode::IoError, kModule,
                                         QStringLiteral("Cannot reach the camera: %1")
                                             .arg(reply->errorString()),
                                         QStringLiteral("Check the address and that the camera is "
                                                        "on the network with ONVIF enabled.")));
                    return;
                }
                done(data);
            });
}

void OnvifPtzAdapter::fail(const QString& message)
{
    ++m_generation;
    m_motionBusy = false;
    m_pendingMotion.reset();
    m_imagingBusy = false;
    m_imagingQueue.clear();
    qCWarning(lcPtz).noquote() << "ONVIF camera" << m_deviceUrl.host() << ":" << message;
    setState(PtzConnectionState::Error, message);
}

void OnvifPtzAdapter::connectTo(const PtzEndpoint& endpoint)
{
    ++m_generation;
    m_endpoint = endpoint;
    m_deviceUrl = onvif::deviceServiceUrl(endpoint.address);
    m_services = {};
    m_profile = {};
    m_clockOffsetMs = 0;
    m_motionBusy = false;
    m_pendingMotion.reset();
    m_imagingBusy = false;
    m_imagingQueue.clear();
    m_imagingSettingsXml.clear();
    m_imagingOptionsXml.clear();
    setStreamUrl({});
    setCapabilities({});
    setPresets({});
    setImageSettings({});
    if (!m_deviceUrl.isValid() || m_deviceUrl.host().isEmpty()) {
        setState(PtzConnectionState::Error, QStringLiteral("The camera address is not valid."));
        return;
    }
    setState(PtzConnectionState::Connecting);

    // 1. Clock (unauthenticated; some cameras refuse it, then the local clock is used).
    call(m_deviceUrl, deviceAction("GetSystemDateAndTime"),
         QStringLiteral("<tds:GetSystemDateAndTime/>"), false,
         [this](core::Result<QByteArray> clock) {
             if (!clock && clock.error().code == core::ErrorCode::IoError) {
                 fail(clock.error().description);
                 return;
             }
             if (clock) {
                 if (auto time = onvif::parseSystemTime(clock.value())) {
                     m_clockOffsetMs = QDateTime::currentDateTimeUtc().msecsTo(*time);
                 }
             }
             // 2. Services.
             call(m_deviceUrl, deviceAction("GetCapabilities"),
                  QStringLiteral("<tds:GetCapabilities><tds:Category>All</tds:Category>"
                                 "</tds:GetCapabilities>"),
                  true, [this](core::Result<QByteArray> capabilities) {
                      if (!capabilities) {
                          fail(capabilities.error().description);
                          return;
                      }
                      m_services = onvif::parseCapabilities(capabilities.value());
                      // Services under a host name the computer may not resolve: use the
                      // device's host.
                      m_services.media = onvif::onDeviceHost(m_services.media, m_deviceUrl);
                      m_services.ptz = onvif::onDeviceHost(m_services.ptz, m_deviceUrl);
                      m_services.imaging = onvif::onDeviceHost(m_services.imaging, m_deviceUrl);
                      if (m_services.media.isEmpty()) {
                          fail(QStringLiteral("The camera reports no ONVIF media service."));
                          return;
                      }
                      // 3. Profile.
                      call(m_services.media, mediaAction("GetProfiles"),
                           QStringLiteral("<trt:GetProfiles/>"), true,
                           [this](core::Result<QByteArray> profiles) {
                               if (!profiles) {
                                   fail(profiles.error().description);
                                   return;
                               }
                               const auto list = onvif::parseProfiles(profiles.value());
                               if (list.empty()) {
                                   fail(QStringLiteral("The camera reports no media profile."));
                                   return;
                               }
                               const auto withPtz = std::find_if(
                                   list.begin(), list.end(),
                                   [](const onvif::Profile& p) { return p.hasPtz; });
                               m_profile = withPtz != list.end() ? *withPtz : list.front();
                               // 4. Stream address (optional).
                               call(m_services.media, mediaAction("GetStreamUri"),
                                    QStringLiteral(
                                        "<trt:GetStreamUri><trt:StreamSetup>"
                                        "<tt:Stream>RTP-Unicast</tt:Stream><tt:Transport>"
                                        "<tt:Protocol>RTSP</tt:Protocol></tt:Transport>"
                                        "</trt:StreamSetup><trt:ProfileToken>%1</trt:ProfileToken>"
                                        "</trt:GetStreamUri>")
                                        .arg(m_profile.token.toHtmlEscaped()),
                                    true, [this](core::Result<QByteArray> stream) {
                                        if (stream) {
                                            if (auto uri = onvif::firstText(stream.value(),
                                                                            QStringLiteral("Uri"))) {
                                                QUrl url = onvif::onDeviceHost(QUrl(*uri), m_deviceUrl);
                                                url.setUserInfo({}); // never keep credentials
                                                setStreamUrl(url.toString());
                                            }
                                        }
                                        finishConnect();
                                    });
                           });
                  });
         });
}

void OnvifPtzAdapter::finishConnect()
{
    PtzCapabilities capabilities;
    const bool ptz = !m_services.ptz.isEmpty() && m_profile.hasPtz;
    capabilities.panTilt = ptz;
    capabilities.zoom = ptz;
    capabilities.presets = ptz;
    capabilities.home = ptz;
    capabilities.focus = !m_services.imaging.isEmpty() && !m_profile.videoSourceToken.isEmpty();
    setCapabilities(capabilities);
    qCInfo(lcPtz) << "ONVIF camera" << m_deviceUrl.host() << "connected; profile"
                  << m_profile.token << (ptz ? "with PTZ" : "without PTZ");
    setState(PtzConnectionState::Connected);
    if (ptz) {
        refreshPresets();
    }
    if (capabilities.focus) {
        refreshImageSettings();
    }
}

void OnvifPtzAdapter::disconnectFrom()
{
    ++m_generation;
    m_motionBusy = false;
    m_pendingMotion.reset();
    m_imagingBusy = false;
    m_imagingQueue.clear();
    m_endpoint = {};
    setPresets({});
    setImageSettings({});
    setState(PtzConnectionState::Disconnected);
}

bool OnvifPtzAdapter::ready() const
{
    return state() == PtzConnectionState::Connected && capabilities().panTilt;
}

void OnvifPtzAdapter::command(const QUrl& url, const QString& action, const QString& body,
                              std::function<void()> then)
{
    call(url, action, body, true, [this, then = std::move(then)](core::Result<QByteArray> result) {
        if (!result) {
            if (result.error().code == core::ErrorCode::IoError) {
                fail(result.error().description);
            } else {
                qCWarning(lcPtz).noquote() << "ONVIF command refused:" << result.error().description;
                emit commandFailed(result.error().description);
            }
        }
        if (then) {
            then();
        }
    });
}

void OnvifPtzAdapter::sendMotion(const Motion& motion)
{
    if (!ready()) {
        return;
    }
    if (m_motionBusy) {
        // Replace a waiting move; a stop always wins over an older move.
        m_pendingMotion = motion;
        return;
    }
    m_motionBusy = true;
    const QString profile = m_profile.token.toHtmlEscaped();
    const QString body =
        motion.stop
            ? QStringLiteral("<tptz:Stop><tptz:ProfileToken>%1</tptz:ProfileToken>"
                             "<tptz:PanTilt>true</tptz:PanTilt><tptz:Zoom>true</tptz:Zoom>"
                             "</tptz:Stop>")
                  .arg(profile)
            : QStringLiteral("<tptz:ContinuousMove><tptz:ProfileToken>%1</tptz:ProfileToken>"
                             "<tptz:Velocity><tt:PanTilt x=\"%2\" y=\"%3\"/><tt:Zoom x=\"%4\"/>"
                             "</tptz:Velocity></tptz:ContinuousMove>")
                  .arg(profile, onvif::number(motion.pan), onvif::number(motion.tilt),
                       onvif::number(motion.zoom));
    const quint64 generation = m_generation;
    command(m_services.ptz, ptzAction(motion.stop ? "Stop" : "ContinuousMove"), body,
            [this, generation]() {
                if (generation != m_generation) {
                    return;
                }
                m_motionBusy = false;
                if (auto next = std::exchange(m_pendingMotion, std::nullopt)) {
                    sendMotion(*next);
                }
            });
}

void OnvifPtzAdapter::move(double pan, double tilt, double zoom)
{
    pan = clampUnit(pan);
    tilt = clampUnit(tilt);
    zoom = clampUnit(zoom);
    if (pan == 0.0 && tilt == 0.0 && zoom == 0.0) {
        stop();
        return;
    }
    sendMotion({false, pan, tilt, zoom});
}

void OnvifPtzAdapter::stop()
{
    sendMotion({true, 0.0, 0.0, 0.0});
}

void OnvifPtzAdapter::focus(double speed)
{
    if (state() != PtzConnectionState::Connected || !capabilities().focus) {
        return;
    }
    const QString source = m_profile.videoSourceToken.toHtmlEscaped();
    if (speed == 0.0) {
        command(m_services.imaging, imagingAction("Stop"),
                QStringLiteral("<timg:Stop><timg:VideoSourceToken>%1</timg:VideoSourceToken>"
                               "</timg:Stop>")
                    .arg(source));
        return;
    }
    command(m_services.imaging, imagingAction("Move"),
            QStringLiteral("<timg:Move><timg:VideoSourceToken>%1</timg:VideoSourceToken>"
                           "<timg:Focus><tt:Continuous><tt:Speed>%2</tt:Speed></tt:Continuous>"
                           "</timg:Focus></timg:Move>")
                .arg(source, onvif::number(clampUnit(speed))));
}

void OnvifPtzAdapter::setAutoFocus(bool enabled)
{
    if (state() != PtzConnectionState::Connected || !capabilities().focus) {
        return;
    }
    command(m_services.imaging, imagingAction("SetImagingSettings"),
            QStringLiteral("<timg:SetImagingSettings><timg:VideoSourceToken>%1"
                           "</timg:VideoSourceToken><timg:ImagingSettings><tt:Focus>"
                           "<tt:AutoFocusMode>%2</tt:AutoFocusMode></tt:Focus>"
                           "</timg:ImagingSettings><timg:ForcePersistence>false"
                           "</timg:ForcePersistence></timg:SetImagingSettings>")
                .arg(m_profile.videoSourceToken.toHtmlEscaped(),
                     enabled ? QStringLiteral("AUTO") : QStringLiteral("MANUAL")),
            [this]() { refreshImageSettings(); });
}

QString OnvifPtzAdapter::speedElement(double speed) const
{
    const QString value = onvif::number(std::clamp(speed, 0.01, 1.0));
    return QStringLiteral("<tptz:Speed><tt:PanTilt x=\"%1\" y=\"%1\"/><tt:Zoom x=\"%1\"/>"
                          "</tptz:Speed>")
        .arg(value);
}

void OnvifPtzAdapter::gotoPreset(const QString& token, double speed)
{
    if (!ready() || token.isEmpty()) {
        return;
    }
    command(m_services.ptz, ptzAction("GotoPreset"),
            QStringLiteral("<tptz:GotoPreset><tptz:ProfileToken>%1</tptz:ProfileToken>"
                           "<tptz:PresetToken>%2</tptz:PresetToken>%3</tptz:GotoPreset>")
                .arg(m_profile.token.toHtmlEscaped(), token.toHtmlEscaped(), speedElement(speed)));
}

void OnvifPtzAdapter::savePreset(const QString& token, const QString& name)
{
    if (!ready()) {
        return;
    }
    QString body = QStringLiteral("<tptz:SetPreset><tptz:ProfileToken>%1</tptz:ProfileToken>")
                       .arg(m_profile.token.toHtmlEscaped());
    if (!name.isEmpty()) {
        body += QStringLiteral("<tptz:PresetName>%1</tptz:PresetName>").arg(name.toHtmlEscaped());
    }
    if (!token.isEmpty()) {
        body += QStringLiteral("<tptz:PresetToken>%1</tptz:PresetToken>").arg(token.toHtmlEscaped());
    }
    body += QStringLiteral("</tptz:SetPreset>");
    command(m_services.ptz, ptzAction("SetPreset"), body, [this]() { refreshPresets(); });
}

void OnvifPtzAdapter::home(double speed)
{
    if (!ready()) {
        return;
    }
    command(m_services.ptz, ptzAction("GotoHomePosition"),
            QStringLiteral("<tptz:GotoHomePosition><tptz:ProfileToken>%1</tptz:ProfileToken>%2"
                           "</tptz:GotoHomePosition>")
                .arg(m_profile.token.toHtmlEscaped(), speedElement(speed)));
}

void OnvifPtzAdapter::refreshPresets()
{
    if (!ready()) {
        return;
    }
    call(m_services.ptz, ptzAction("GetPresets"),
         QStringLiteral("<tptz:GetPresets><tptz:ProfileToken>%1</tptz:ProfileToken>"
                        "</tptz:GetPresets>")
             .arg(m_profile.token.toHtmlEscaped()),
         true, [this](core::Result<QByteArray> result) {
             if (!result) {
                 emit commandFailed(result.error().description);
                 return;
             }
             std::vector<PtzPreset> presets;
             for (const onvif::Preset& preset : onvif::parsePresets(result.value())) {
                 presets.push_back({preset.token, preset.name});
             }
             setPresets(std::move(presets));
         });
}

bool OnvifPtzAdapter::hasImaging() const
{
    return state() == PtzConnectionState::Connected && capabilities().focus;
}

void OnvifPtzAdapter::readImagingSettings(std::function<void()> then)
{
    call(m_services.imaging, imagingAction("GetImagingSettings"),
         QStringLiteral("<timg:GetImagingSettings><timg:VideoSourceToken>%1</timg:VideoSourceToken>"
                        "</timg:GetImagingSettings>")
             .arg(m_profile.videoSourceToken.toHtmlEscaped()),
         true, [this, then = std::move(then)](core::Result<QByteArray> result) {
             if (result) {
                 m_imagingSettingsXml = result.value();
             } else {
                 qCInfo(lcPtz).noquote() << "ONVIF imaging settings not read:" << result.error().description;
             }
             then();
         });
}

void OnvifPtzAdapter::refreshImageSettings()
{
    if (!hasImaging() || m_imagingBusy) {
        return;
    }
    m_imagingBusy = true;
    readImagingSettings([this]() {
        call(m_services.imaging, imagingAction("GetOptions"),
             QStringLiteral("<timg:GetOptions><timg:VideoSourceToken>%1</timg:VideoSourceToken>"
                            "</timg:GetOptions>")
                 .arg(m_profile.videoSourceToken.toHtmlEscaped()),
             true, [this](core::Result<QByteArray> options) {
                 if (options) {
                     m_imagingOptionsXml = options.value();
                 }
                 m_imagingBusy = false;
                 setImageSettings(onvif::parseImaging(m_imagingSettingsXml, m_imagingOptionsXml));
                 if (!m_imagingQueue.empty()) {
                     sendNextImageSetting();
                 }
             });
    });
}

void OnvifPtzAdapter::setImageSetting(const QString& key, const QVariant& value)
{
    if (!hasImaging()) {
        return;
    }
    // Shown at once; the camera's own value follows when it has answered.
    std::vector<PtzImageSetting> shown = imageSettings();
    for (PtzImageSetting& setting : shown) {
        if (setting.key == key) {
            if (setting.isChoice()) {
                setting.choice = value.toString();
            } else {
                setting.value = std::clamp(value.toDouble(), setting.min, setting.max);
            }
        }
    }
    setImageSettings(std::move(shown));
    const auto waiting = std::find_if(m_imagingQueue.begin(), m_imagingQueue.end(),
                                      [&](const auto& change) { return change.first == key; });
    if (waiting != m_imagingQueue.end()) {
        waiting->second = value;
    } else {
        m_imagingQueue.emplace_back(key, value);
    }
    if (!m_imagingBusy) {
        sendNextImageSetting();
    }
}

void OnvifPtzAdapter::sendNextImageSetting()
{
    if (m_imagingQueue.empty() || !hasImaging()) {
        return;
    }
    const auto [key, value] = m_imagingQueue.front();
    m_imagingQueue.pop_front();
    const auto change = onvif::imagingChange(m_imagingSettingsXml, key, value);
    if (!change) {
        sendNextImageSetting();
        return;
    }
    m_imagingBusy = true;
    const quint64 generation = m_generation;
    command(m_services.imaging, imagingAction("SetImagingSettings"),
            QStringLiteral("<timg:SetImagingSettings><timg:VideoSourceToken>%1</timg:VideoSourceToken>"
                           "<timg:ImagingSettings>%2</timg:ImagingSettings>"
                           "<timg:ForcePersistence>true</timg:ForcePersistence></timg:SetImagingSettings>")
                .arg(m_profile.videoSourceToken.toHtmlEscaped(), *change),
            [this, generation]() {
                if (generation != m_generation) {
                    return;
                }
                // The next change starts from what the camera now reports.
                readImagingSettings([this, generation]() {
                    if (generation != m_generation) {
                        return;
                    }
                    m_imagingBusy = false;
                    if (!m_imagingQueue.empty()) {
                        sendNextImageSetting();
                        return;
                    }
                    setImageSettings(onvif::parseImaging(m_imagingSettingsXml, m_imagingOptionsXml));
                });
            });
}

std::unique_ptr<PtzAdapter> OnvifAdapterFactory::create(application::PtzProtocol protocol)
{
    switch (protocol) {
    case application::PtzProtocol::Onvif:
        return std::make_unique<OnvifPtzAdapter>();
    }
    return nullptr;
}

} // namespace fusion::ptz
