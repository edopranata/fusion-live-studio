#include "ptz/onvif_discovery.h"
#include "ptz/onvif_ptz_adapter.h"
#include "ptz/onvif_soap.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QNetworkDatagram>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimeZone>
#include <QUdpSocket>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <memory>
#include <vector>

using namespace fusion;
using ptz::PtzConnectionState;
namespace onvif = ptz::onvif;

namespace {

constexpr auto kUser = "operator";
constexpr auto kPassword = "pa55word";

QByteArray soapResponse(const QString& body)
{
    return QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                          "<SOAP-ENV:Envelope xmlns:SOAP-ENV=\"http://www.w3.org/2003/05/soap-envelope\" "
                          "xmlns:tt=\"http://www.onvif.org/ver10/schema\" "
                          "xmlns:tds=\"http://www.onvif.org/ver10/device/wsdl\" "
                          "xmlns:trt=\"http://www.onvif.org/ver10/media/wsdl\" "
                          "xmlns:tptz=\"http://www.onvif.org/ver20/ptz/wsdl\" "
                          "xmlns:timg=\"http://www.onvif.org/ver20/imaging/wsdl\">"
                          "<SOAP-ENV:Body>%1</SOAP-ENV:Body></SOAP-ENV:Envelope>")
        .arg(body)
        .toUtf8();
}

QByteArray fault(const QString& reason)
{
    return soapResponse(QStringLiteral("<SOAP-ENV:Fault><SOAP-ENV:Code><SOAP-ENV:Value>"
                                       "SOAP-ENV:Sender</SOAP-ENV:Value></SOAP-ENV:Code>"
                                       "<SOAP-ENV:Reason><SOAP-ENV:Text xml:lang=\"en\">%1"
                                       "</SOAP-ENV:Text></SOAP-ENV:Reason></SOAP-ENV:Fault>")
                            .arg(reason));
}

// A camera answering ONVIF requests over HTTP on localhost. It checks the WS-Security
// token of every request but GetSystemDateAndTime, like a real camera.
class FakeOnvifCamera : public QObject {
public:
    struct Request {
        QString action; // last part of the SOAP action
        QByteArray body;
    };

    FakeOnvifCamera()
    {
        EXPECT_TRUE(m_server.listen(QHostAddress::LocalHost));
        QObject::connect(&m_server, &QTcpServer::newConnection, this, [this]() {
            while (QTcpSocket* socket = m_server.nextPendingConnection()) {
                auto buffer = std::make_shared<QByteArray>();
                QObject::connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer]() {
                    buffer->append(socket->readAll());
                    handle(socket, *buffer);
                });
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }

    [[nodiscard]] QString address() const
    {
        return QStringLiteral("127.0.0.1:%1").arg(m_server.serverPort());
    }
    [[nodiscard]] QString base() const { return QStringLiteral("http://") + address(); }
    [[nodiscard]] QString serviceBase() const
    {
        return serviceHost.isEmpty() ? base()
                                     : QStringLiteral("http://%1:%2").arg(serviceHost).arg(m_server.serverPort());
    }

    std::vector<Request> requests;
    QDateTime clock = QDateTime::currentDateTimeUtc().addSecs(3600); // camera clock 1 h ahead
    bool hasPtz = true;
    bool refuseAll = false;
    QString presetsXml = QStringLiteral(
        "<tptz:Preset token=\"1\"><tt:Name>Pulpit</tt:Name></tptz:Preset>"
        "<tptz:Preset token=\"2\"><tt:Name>Choir</tt:Name></tptz:Preset>");
    int tokenFailures = 0;
    // Host name the camera puts into its service addresses instead of its address (some
    // cameras report one the computer cannot resolve).
    QString serviceHost;
    int brightness = 50;
    QString whiteBalance = QStringLiteral("AUTO");
    int redGain = 30;

    [[nodiscard]] std::vector<QString> actions() const
    {
        std::vector<QString> list;
        for (const Request& request : requests) {
            list.push_back(request.action);
        }
        return list;
    }

private:
    void handle(QTcpSocket* socket, const QByteArray& data)
    {
        const int headerEnd = data.indexOf("\r\n\r\n");
        if (headerEnd < 0) {
            return;
        }
        const QByteArray headers = data.left(headerEnd);
        qsizetype length = 0;
        QString action;
        for (const QByteArray& line : headers.split('\n')) {
            const QByteArray lower = line.trimmed().toLower();
            if (lower.startsWith("content-length:")) {
                length = lower.mid(15).trimmed().toLongLong();
            } else if (lower.startsWith("content-type:")) {
                const int start = line.indexOf("action=\"");
                if (start >= 0) {
                    const QByteArray rest = line.mid(start + 8);
                    action = QString::fromUtf8(rest.left(rest.indexOf('"')));
                    action = action.mid(action.lastIndexOf(QLatin1Char('/')) + 1);
                }
            }
        }
        if (data.size() < headerEnd + 4 + length) {
            return; // body not complete
        }
        const QByteArray body = data.mid(headerEnd + 4, length);
        requests.push_back({action, body});

        QByteArray response = answer(action, body);
        socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/soap+xml; charset=utf-8\r\n"
                      "Connection: close\r\nContent-Length: " +
                      QByteArray::number(response.size()) + "\r\n\r\n" + response);
        socket->disconnectFromHost();
    }

    bool tokenValid(const QByteArray& body)
    {
        const auto user = onvif::firstText(body, QStringLiteral("Username"));
        const auto digest = onvif::firstText(body, QStringLiteral("Password"));
        const auto nonce = onvif::firstText(body, QStringLiteral("Nonce"));
        const auto created = onvif::firstText(body, QStringLiteral("Created"));
        if (!user || !digest || !nonce || !created || *user != QLatin1String(kUser)) {
            return false;
        }
        // The token's time must be close to the camera's clock.
        const QDateTime time = QDateTime::fromString(*created, Qt::ISODate);
        if (!time.isValid() || std::abs(time.secsTo(clock)) > 30) {
            return false;
        }
        return onvif::passwordDigest(QByteArray::fromBase64(nonce->toLatin1()), *created,
                                     QLatin1String(kPassword)) == *digest;
    }

    QByteArray answer(const QString& action, const QByteArray& body)
    {
        if (action == QStringLiteral("GetSystemDateAndTime")) {
            const QDate d = clock.date();
            const QTime t = clock.time();
            return soapResponse(
                QStringLiteral("<tds:GetSystemDateAndTimeResponse><tds:SystemDateAndTime>"
                               "<tt:UTCDateTime><tt:Time><tt:Hour>%1</tt:Hour><tt:Minute>%2"
                               "</tt:Minute><tt:Second>%3</tt:Second></tt:Time><tt:Date>"
                               "<tt:Year>%4</tt:Year><tt:Month>%5</tt:Month><tt:Day>%6</tt:Day>"
                               "</tt:Date></tt:UTCDateTime></tds:SystemDateAndTime>"
                               "</tds:GetSystemDateAndTimeResponse>")
                    .arg(t.hour())
                    .arg(t.minute())
                    .arg(t.second())
                    .arg(d.year())
                    .arg(d.month())
                    .arg(d.day()));
        }
        if (refuseAll || !tokenValid(body)) {
            ++tokenFailures;
            return fault(QStringLiteral("Sender not Authorized"));
        }
        if (action == QStringLiteral("GetCapabilities")) {
            return soapResponse(
                QStringLiteral("<tds:GetCapabilitiesResponse><tds:Capabilities>"
                               "<tt:Device><tt:XAddr>%1/onvif/device_service</tt:XAddr></tt:Device>"
                               "<tt:Imaging><tt:XAddr>%1/onvif/imaging</tt:XAddr></tt:Imaging>"
                               "<tt:Media><tt:XAddr>%1/onvif/media</tt:XAddr></tt:Media>%2"
                               "</tds:Capabilities></tds:GetCapabilitiesResponse>")
                    .arg(serviceBase(), hasPtz ? QStringLiteral("<tt:PTZ><tt:XAddr>%1/onvif/ptz</tt:XAddr>"
                                                                "</tt:PTZ>")
                                                     .arg(serviceBase())
                                               : QString()));
        }
        if (action == QStringLiteral("GetProfiles")) {
            return soapResponse(QStringLiteral(
                "<trt:GetProfilesResponse>"
                "<trt:Profiles token=\"sub\" fixed=\"true\"><tt:Name>Sub</tt:Name>"
                "<tt:VideoSourceConfiguration token=\"vsc\"><tt:Name>V</tt:Name>"
                "<tt:SourceToken>src0</tt:SourceToken></tt:VideoSourceConfiguration>"
                "</trt:Profiles>"
                "<trt:Profiles token=\"main\" fixed=\"true\"><tt:Name>Main</tt:Name>"
                "<tt:VideoSourceConfiguration token=\"vsc\"><tt:Name>V</tt:Name>"
                "<tt:SourceToken>src0</tt:SourceToken></tt:VideoSourceConfiguration>"
                "<tt:PTZConfiguration token=\"ptz0\"><tt:Name>PTZ</tt:Name></tt:PTZConfiguration>"
                "</trt:Profiles></trt:GetProfilesResponse>"));
        }
        if (action == QStringLiteral("GetStreamUri")) {
            return soapResponse(QStringLiteral(
                "<trt:GetStreamUriResponse><trt:MediaUri>"
                "<tt:Uri>rtsp://admin:leak@127.0.0.1:554/main</tt:Uri>"
                "</trt:MediaUri></trt:GetStreamUriResponse>"));
        }
        if (action == QStringLiteral("GetImagingSettings")) {
            return soapResponse(
                QStringLiteral("<timg:GetImagingSettingsResponse>"
                               "<timg:ImagingSettings><tt:Brightness>%1</tt:Brightness>"
                               "<tt:Exposure><tt:Mode>AUTO</tt:Mode><tt:MinGain>0</tt:MinGain><tt:Gain>3</tt:Gain>"
                               "</tt:Exposure><tt:Focus><tt:AutoFocusMode>MANUAL</tt:AutoFocusMode></tt:Focus>"
                               "<tt:WhiteBalance><tt:Mode>%2</tt:Mode><tt:CrGain>%3</tt:CrGain><tt:CbGain>40"
                               "</tt:CbGain></tt:WhiteBalance></timg:ImagingSettings>"
                               "</timg:GetImagingSettingsResponse>")
                    .arg(brightness)
                    .arg(whiteBalance)
                    .arg(redGain));
        }
        if (action == QStringLiteral("GetOptions")) {
            return soapResponse(QStringLiteral(
                "<timg:GetOptionsResponse>"
                "<timg:ImagingOptions><tt:Brightness><tt:Min>0</tt:Min><tt:Max>100</tt:Max></tt:Brightness>"
                "<tt:Exposure><tt:Mode>AUTO</tt:Mode><tt:Mode>MANUAL</tt:Mode><tt:Gain><tt:Min>0</tt:Min>"
                "<tt:Max>30</tt:Max></tt:Gain></tt:Exposure>"
                "<tt:Focus><tt:AutoFocusModes>AUTO</tt:AutoFocusModes><tt:AutoFocusModes>MANUAL"
                "</tt:AutoFocusModes></tt:Focus>"
                "<tt:WhiteBalance><tt:Mode>AUTO</tt:Mode><tt:Mode>MANUAL</tt:Mode><tt:YrGain><tt:Min>0"
                "</tt:Min><tt:Max>255</tt:Max></tt:YrGain><tt:YbGain><tt:Min>0</tt:Min><tt:Max>255"
                "</tt:Max></tt:YbGain></tt:WhiteBalance></timg:ImagingOptions></timg:GetOptionsResponse>"));
        }
        if (action == QStringLiteral("SetImagingSettings")) {
            if (const auto value = onvif::firstText(body, QStringLiteral("Brightness"))) {
                brightness = value->toInt();
            }
            if (const auto mode = onvif::childText(body, QStringLiteral("WhiteBalance"), QStringLiteral("Mode"))) {
                whiteBalance = *mode;
            }
            if (const auto gain = onvif::firstText(body, QStringLiteral("CrGain"))) {
                redGain = gain->toInt();
            }
        }
        if (action == QStringLiteral("GetPresets")) {
            return soapResponse(
                QStringLiteral("<tptz:GetPresetsResponse>%1</tptz:GetPresetsResponse>").arg(presetsXml));
        }
        if (action == QStringLiteral("SetPreset")) {
            presetsXml += QStringLiteral("<tptz:Preset token=\"3\"><tt:Name>New</tt:Name></tptz:Preset>");
            return soapResponse(QStringLiteral(
                "<tptz:SetPresetResponse><tptz:PresetToken>3</tptz:PresetToken></tptz:SetPresetResponse>"));
        }
        return soapResponse(QStringLiteral("<%1Response/>").arg(action));
    }

    QTcpServer m_server;
};

bool waitFor(const std::function<bool()>& condition, int timeoutMs = 5000)
{
    QDeadlineTimer deadline(timeoutMs);
    while (!condition() && !deadline.hasExpired()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    return condition();
}

ptz::PtzEndpoint endpoint(const FakeOnvifCamera& camera, const QString& password = QLatin1String(kPassword))
{
    return {camera.address(), QLatin1String(kUser), password};
}

} // namespace

TEST(OnvifSoap, PasswordDigestMatchesTheWsSecurityProfile)
{
    EXPECT_EQ(onvif::passwordDigest("0123456789abcdef", QStringLiteral("2026-12-12T08:00:00Z"),
                                    QStringLiteral("pw")),
              QStringLiteral("ipGbKfsimkmebUHT+n3qmkOrxB0="));
}

TEST(OnvifSoap, EnvelopeCarriesTheTokenButNotThePassword)
{
    const QDateTime created(QDate(2026, 12, 12), QTime(8, 0), QTimeZone::UTC);
    const QByteArray xml = onvif::envelope(QStringLiteral("<tds:GetCapabilities/>"),
                                           QStringLiteral("admin"), QStringLiteral("hunter2"),
                                           created, "0123456789abcdef");
    EXPECT_FALSE(xml.contains("hunter2"));
    EXPECT_EQ(onvif::firstText(xml, QStringLiteral("Username")), QStringLiteral("admin"));
    EXPECT_EQ(onvif::firstText(xml, QStringLiteral("Created")), QStringLiteral("2026-12-12T08:00:00Z"));
    EXPECT_EQ(onvif::firstText(xml, QStringLiteral("Nonce")),
              QString::fromLatin1(QByteArray("0123456789abcdef").toBase64()));
    EXPECT_TRUE(xml.contains("<tds:GetCapabilities/>"));
    // Without a user name there is no security header.
    EXPECT_FALSE(onvif::envelope(QStringLiteral("<x/>")).contains("Security"));
}

TEST(OnvifSoap, DeviceServiceUrlFromAddress)
{
    EXPECT_EQ(onvif::deviceServiceUrl(QStringLiteral("192.168.1.20")).toString(),
              QStringLiteral("http://192.168.1.20/onvif/device_service"));
    EXPECT_EQ(onvif::deviceServiceUrl(QStringLiteral("192.168.1.20:8000")).toString(),
              QStringLiteral("http://192.168.1.20:8000/onvif/device_service"));
    EXPECT_EQ(onvif::deviceServiceUrl(QStringLiteral("http://cam.local/onvif/device_service2")).toString(),
              QStringLiteral("http://cam.local/onvif/device_service2"));
    EXPECT_EQ(onvif::deviceServiceUrl(QStringLiteral("http://cam.local")).toString(),
              QStringLiteral("http://cam.local/onvif/device_service"));
}

TEST(OnvifSoap, ParsesFaultsProbeMatchesAndPresets)
{
    EXPECT_EQ(onvif::faultReason(fault(QStringLiteral("Sender not Authorized"))),
              QStringLiteral("Sender not Authorized"));
    EXPECT_FALSE(onvif::faultReason(soapResponse(QStringLiteral("<ok/>"))).has_value());

    const QByteArray probe = R"(<?xml version="1.0"?>
<s:Envelope xmlns:s="http://www.w3.org/2003/05/soap-envelope" xmlns:d="http://schemas.xmlsoap.org/ws/2005/04/discovery">
<s:Body><d:ProbeMatches><d:ProbeMatch>
<d:Scopes>onvif://www.onvif.org/type/video_encoder onvif://www.onvif.org/name/Feelworld%20PTZ onvif://www.onvif.org/hardware/4K12X</d:Scopes>
<d:XAddrs>http://[fe80::1]/onvif/device_service http://192.168.1.20:8000/onvif/device_service</d:XAddrs>
</d:ProbeMatch></d:ProbeMatches></s:Body></s:Envelope>)";
    const auto matches = onvif::parseProbeMatches(probe);
    ASSERT_EQ(matches.size(), 1u);
    EXPECT_EQ(matches.front().name, QStringLiteral("Feelworld PTZ"));
    EXPECT_EQ(matches.front().hardware, QStringLiteral("4K12X"));
    EXPECT_EQ(matches.front().xaddrs.size(), 2);

    const auto presets = onvif::parsePresets(soapResponse(QStringLiteral(
        "<tptz:GetPresetsResponse><tptz:Preset token=\"7\"><tt:Name>Wide</tt:Name>"
        "<tt:PTZPosition/></tptz:Preset><tptz:Preset token=\"\"/></tptz:GetPresetsResponse>")));
    ASSERT_EQ(presets.size(), 1u); // presets without a token are skipped
    EXPECT_EQ(presets.front().token, QStringLiteral("7"));
    EXPECT_EQ(presets.front().name, QStringLiteral("Wide"));
}

TEST(OnvifSoap, ReadsAndChangesPictureSettings)
{
    const QByteArray settings = soapResponse(QStringLiteral(
        "<timg:GetImagingSettingsResponse><timg:ImagingSettings>"
        "<tt:BacklightCompensation><tt:Mode>OFF</tt:Mode><tt:Level>10</tt:Level></tt:BacklightCompensation>"
        "<tt:Brightness>55</tt:Brightness><tt:ColorSaturation>59</tt:ColorSaturation>"
        "<tt:Exposure><tt:Mode>MANUAL</tt:Mode><tt:Window bottom=\"1\" top=\"0\"/><tt:MinGain>0</tt:MinGain>"
        "<tt:ExposureTime>20000</tt:ExposureTime><tt:Gain>6</tt:Gain></tt:Exposure>"
        "<tt:IrCutFilter>AUTO</tt:IrCutFilter><tt:Sharpness>7</tt:Sharpness>"
        "<tt:WhiteBalance><tt:Mode>AUTO</tt:Mode><tt:CrGain>128</tt:CrGain><tt:CbGain>120</tt:CbGain></tt:WhiteBalance>"
        "</timg:ImagingSettings></timg:GetImagingSettingsResponse>"));
    const QByteArray options = soapResponse(QStringLiteral(
        "<timg:GetOptionsResponse><timg:ImagingOptions>"
        "<tt:BacklightCompensation><tt:Mode>OFF</tt:Mode><tt:Mode>ON</tt:Mode></tt:BacklightCompensation>"
        "<tt:Brightness><tt:Min>0</tt:Min><tt:Max>100</tt:Max></tt:Brightness>"
        "<tt:ColorSaturation><tt:Min>0</tt:Min><tt:Max>100</tt:Max></tt:ColorSaturation>"
        "<tt:Exposure><tt:Mode>AUTO</tt:Mode><tt:Mode>MANUAL</tt:Mode>"
        "<tt:ExposureTime><tt:Min>100</tt:Min><tt:Max>40000</tt:Max></tt:ExposureTime>"
        "<tt:Gain><tt:Min>0</tt:Min><tt:Max>0</tt:Max></tt:Gain></tt:Exposure>"
        "<tt:IrCutFilterModes>ON</tt:IrCutFilterModes><tt:IrCutFilterModes>OFF</tt:IrCutFilterModes>"
        "<tt:IrCutFilterModes>AUTO</tt:IrCutFilterModes>"
        "<tt:Sharpness><tt:Min>0</tt:Min><tt:Max>15</tt:Max></tt:Sharpness>"
        "<tt:WhiteBalance><tt:Mode>AUTO</tt:Mode><tt:Mode>MANUAL</tt:Mode>"
        "<tt:YrGain><tt:Min>0</tt:Min><tt:Max>255</tt:Max></tt:YrGain></tt:WhiteBalance>"
        "</timg:ImagingOptions></timg:GetOptionsResponse>"));

    const auto parsed = onvif::parseImaging(settings, options);
    std::vector<QString> keys;
    for (const auto& setting : parsed) {
        keys.push_back(setting.key);
    }
    namespace k = ptz::image_settings;
    // In the order of image_settings; the gain (no range), the backlight level and the blue
    // gain (no options) are left out.
    EXPECT_EQ(keys, (std::vector<QString>{QLatin1String(k::kBrightness), QLatin1String(k::kSaturation),
                                          QLatin1String(k::kSharpness), QLatin1String(k::kWhiteBalance),
                                          QLatin1String(k::kRedGain), QLatin1String(k::kExposure),
                                          QLatin1String(k::kExposureTime), QLatin1String(k::kBacklight),
                                          QLatin1String(k::kDayNight)}));
    EXPECT_EQ(parsed[0].value, 55.0);
    EXPECT_EQ(parsed[0].max, 100.0);
    EXPECT_EQ(parsed[2].max, 15.0);
    EXPECT_EQ(parsed[3].choices, (QStringList{QStringLiteral("AUTO"), QStringLiteral("MANUAL")}));
    EXPECT_EQ(parsed[3].choice, QStringLiteral("AUTO"));
    EXPECT_EQ(parsed[6].value, 20000.0);
    EXPECT_EQ(parsed.back().choices.size(), 3);

    EXPECT_EQ(onvif::imagingChange(settings, QLatin1String(k::kBrightness), 60),
              QStringLiteral("<tt:Brightness>60</tt:Brightness>"));
    // A group goes whole, in the schema's order, with the camera's other values; elements
    // with children (the exposure window) are left out.
    EXPECT_EQ(onvif::imagingChange(settings, QLatin1String(k::kRedGain), 140.0),
              QStringLiteral("<tt:WhiteBalance><tt:Mode>AUTO</tt:Mode><tt:CrGain>140</tt:CrGain>"
                             "<tt:CbGain>120</tt:CbGain></tt:WhiteBalance>"));
    EXPECT_EQ(onvif::imagingChange(settings, QLatin1String(k::kExposure), QStringLiteral("AUTO")),
              QStringLiteral("<tt:Exposure><tt:Mode>AUTO</tt:Mode><tt:MinGain>0</tt:MinGain>"
                             "<tt:ExposureTime>20000</tt:ExposureTime><tt:Gain>6</tt:Gain></tt:Exposure>"));
    EXPECT_EQ(onvif::imagingChange(settings, QLatin1String(k::kDayNight), QStringLiteral("OFF")),
              QStringLiteral("<tt:IrCutFilter>OFF</tt:IrCutFilter>"));
    EXPECT_FALSE(onvif::imagingChange(settings, QStringLiteral("hue"), 1).has_value());
}

TEST(OnvifSoap, HostNamesTheComputerMayNotKnowAreReplaced)
{
    const QUrl device(QStringLiteral("http://192.0.2.52:2000/onvif/device_service"));
    EXPECT_EQ(onvif::onDeviceHost(QUrl(QStringLiteral("http://cam-hall:2000/onvif/ptz")), device),
              QUrl(QStringLiteral("http://192.0.2.52:2000/onvif/ptz")));
    EXPECT_EQ(onvif::onDeviceHost(QUrl(QStringLiteral("rtsp://cam-hall:554/live/av0")), device),
              QUrl(QStringLiteral("rtsp://192.0.2.52:554/live/av0")));
    // Addresses stay as they are.
    EXPECT_EQ(onvif::onDeviceHost(QUrl(QStringLiteral("http://192.0.2.60/onvif/ptz")), device),
              QUrl(QStringLiteral("http://192.0.2.60/onvif/ptz")));

    onvif::ProbeMatch match;
    match.xaddrs = {QStringLiteral("http://[fe80::1]:5357/x"), QStringLiteral("http://cam-hall:5357/x")};
    EXPECT_EQ(onvif::reachableXAddr(match, QHostAddress(QStringLiteral("::ffff:192.0.2.9"))),
              QStringLiteral("http://192.0.2.9:5357/x"));
    match.xaddrs.append(QStringLiteral("http://192.0.2.9:80/onvif/device_service"));
    EXPECT_EQ(onvif::reachableXAddr(match, QHostAddress(QStringLiteral("192.0.2.9"))),
              QStringLiteral("http://192.0.2.9:80/onvif/device_service"));

    match.types = QStringLiteral("wsdp:Device pub:Computer");
    EXPECT_FALSE(onvif::isVideoDevice(match));
    match.types = QStringLiteral("dn:NetworkVideoTransmitter tds:Device");
    EXPECT_TRUE(onvif::isVideoDevice(match));
}

TEST(OnvifAdapter, ConnectsWithTheCameraClockAndReadsProfilePresetsAndStream)
{
    FakeOnvifCamera camera;
    ptz::OnvifPtzAdapter adapter;
    adapter.connectTo(endpoint(camera));
    EXPECT_EQ(adapter.state(), PtzConnectionState::Connecting);
    ASSERT_TRUE(waitFor([&]() { return adapter.presets().size() == 2; }));
    EXPECT_EQ(adapter.state(), PtzConnectionState::Connected) << adapter.error().toStdString();
    EXPECT_EQ(camera.tokenFailures, 0); // the token used the camera's clock (1 h ahead)

    EXPECT_TRUE(adapter.capabilities().panTilt);
    EXPECT_TRUE(adapter.capabilities().zoom);
    EXPECT_TRUE(adapter.capabilities().presets);
    EXPECT_TRUE(adapter.capabilities().focus);
    EXPECT_EQ(adapter.presets()[0].name, QStringLiteral("Pulpit"));
    EXPECT_EQ(adapter.presets()[1].token, QStringLiteral("2"));
    // Credentials the camera puts into the stream address are dropped.
    EXPECT_EQ(adapter.streamUrl(), QStringLiteral("rtsp://127.0.0.1:554/main"));
    // The profile with a PTZ configuration is the one controlled.
    const auto getStream = std::find_if(camera.requests.begin(), camera.requests.end(),
                                        [](const auto& r) { return r.action == QStringLiteral("GetStreamUri"); });
    ASSERT_NE(getStream, camera.requests.end());
    EXPECT_TRUE(getStream->body.contains("<trt:ProfileToken>main</trt:ProfileToken>"));
    for (const auto& request : camera.requests) {
        EXPECT_FALSE(request.body.contains(kPassword)) << "password sent in clear";
    }
}

TEST(OnvifAdapter, ServicesUnderAnUnknownHostNameUseTheDeviceAddress)
{
    FakeOnvifCamera camera;
    camera.serviceHost = QStringLiteral("camera-name.invalid");
    ptz::OnvifPtzAdapter adapter;
    adapter.connectTo(endpoint(camera));
    ASSERT_TRUE(waitFor([&]() { return adapter.presets().size() == 2; }));
    EXPECT_EQ(adapter.state(), PtzConnectionState::Connected) << adapter.error().toStdString();
}

TEST(OnvifAdapter, ReadsAndChangesPictureSettingsOneAtATime)
{
    FakeOnvifCamera camera;
    ptz::OnvifPtzAdapter adapter;
    adapter.connectTo(endpoint(camera));
    ASSERT_TRUE(waitFor([&]() { return !adapter.imageSettings().empty(); }));
    const auto valueOf = [&](const char* key) {
        for (const auto& setting : adapter.imageSettings()) {
            if (setting.key == QLatin1String(key)) {
                return setting.isChoice() ? QVariant(setting.choice) : QVariant(setting.value);
            }
        }
        return QVariant();
    };
    namespace k = ptz::image_settings;
    EXPECT_EQ(valueOf(k::kBrightness).toDouble(), 50.0);
    EXPECT_EQ(valueOf(k::kFocus).toString(), QStringLiteral("MANUAL"));

    // White balance to manual, then the red gain at once: the gain must not put the mode
    // back (it is sent with the mode the camera reports after the first change).
    camera.requests.clear();
    adapter.setImageSetting(QLatin1String(k::kWhiteBalance), QStringLiteral("MANUAL"));
    adapter.setImageSetting(QLatin1String(k::kRedGain), 90);
    adapter.setImageSetting(QLatin1String(k::kBrightness), 70);
    adapter.setImageSetting(QLatin1String(k::kBrightness), 75); // replaces the waiting 70
    EXPECT_EQ(valueOf(k::kBrightness).toDouble(), 75.0) << "shown at once";
    ASSERT_TRUE(waitFor([&]() { return camera.brightness == 75 && camera.redGain == 90; }));
    EXPECT_EQ(camera.whiteBalance, QStringLiteral("MANUAL"));
    const auto sets = std::count_if(camera.requests.begin(), camera.requests.end(), [](const auto& r) {
        return r.action == QStringLiteral("SetImagingSettings");
    });
    EXPECT_EQ(sets, 3);
    for (const auto& request : camera.requests) {
        if (request.action == QStringLiteral("SetImagingSettings")) {
            EXPECT_TRUE(request.body.contains("<timg:ForcePersistence>true</timg:ForcePersistence>"));
        }
    }
    ASSERT_TRUE(waitFor([&]() { return valueOf(k::kRedGain).toDouble() == 90.0; }));
    EXPECT_EQ(valueOf(k::kWhiteBalance).toString(), QStringLiteral("MANUAL"));
}

TEST(OnvifAdapter, WrongPasswordIsAnError)
{
    FakeOnvifCamera camera;
    ptz::OnvifPtzAdapter adapter;
    adapter.connectTo(endpoint(camera, QStringLiteral("wrong")));
    ASSERT_TRUE(waitFor([&]() { return adapter.state() == PtzConnectionState::Error; }));
    EXPECT_TRUE(adapter.error().contains(QStringLiteral("Authorized"))) << adapter.error().toStdString();
}

TEST(OnvifAdapter, UnreachableCameraIsAnError)
{
    quint16 port = 0;
    {
        QTcpServer probe;
        ASSERT_TRUE(probe.listen(QHostAddress::LocalHost));
        port = probe.serverPort();
    } // closed: nothing listens on the port any more
    ptz::OnvifPtzAdapter adapter;
    adapter.setTimeoutMs(2000);
    adapter.connectTo({QStringLiteral("127.0.0.1:%1").arg(port), QStringLiteral("u"), QStringLiteral("p")});
    ASSERT_TRUE(waitFor([&]() { return adapter.state() == PtzConnectionState::Error; }));
    EXPECT_TRUE(adapter.error().startsWith(QStringLiteral("Cannot reach the camera")));
}

TEST(OnvifAdapter, MovesAreSentOneAtATimeAndTheLatestWins)
{
    FakeOnvifCamera camera;
    ptz::OnvifPtzAdapter adapter;
    adapter.connectTo(endpoint(camera));
    ASSERT_TRUE(waitFor([&]() { return adapter.presets().size() == 2 && !adapter.imageSettings().empty(); }));
    camera.requests.clear();

    adapter.move(0.5, 0.0, 0.0);   // sent
    adapter.move(0.6, 0.0, 0.0);   // waits...
    adapter.move(0.7, -0.25, 0.0); // ...replaced by this one
    adapter.stop();                // ...replaced by the stop
    ASSERT_TRUE(waitFor([&]() { return camera.requests.size() == 2; }));
    QCoreApplication::processEvents();
    ASSERT_EQ(camera.requests.size(), 2u);
    EXPECT_EQ(camera.requests[0].action, QStringLiteral("ContinuousMove"));
    EXPECT_TRUE(camera.requests[0].body.contains("<tt:PanTilt x=\"0.5\" y=\"0\"/>"));
    EXPECT_TRUE(camera.requests[0].body.contains("<tptz:ProfileToken>main</tptz:ProfileToken>"));
    EXPECT_EQ(camera.requests[1].action, QStringLiteral("Stop"));

    camera.requests.clear();
    adapter.move(0.0, 0.0, -0.3); // zoom only
    ASSERT_TRUE(waitFor([&]() { return camera.requests.size() == 1; }));
    EXPECT_TRUE(camera.requests[0].body.contains("<tt:Zoom x=\"-0.3\"/>"));
}

TEST(OnvifAdapter, PresetsHomeAndFocusCommands)
{
    FakeOnvifCamera camera;
    ptz::OnvifPtzAdapter adapter;
    adapter.connectTo(endpoint(camera));
    ASSERT_TRUE(waitFor([&]() { return adapter.presets().size() == 2 && !adapter.imageSettings().empty(); }));
    camera.requests.clear();

    adapter.gotoPreset(QStringLiteral("2"), 0.5);
    ASSERT_TRUE(waitFor([&]() { return camera.requests.size() == 1; }));
    EXPECT_EQ(camera.requests[0].action, QStringLiteral("GotoPreset"));
    EXPECT_TRUE(camera.requests[0].body.contains("<tptz:PresetToken>2</tptz:PresetToken>"));
    EXPECT_TRUE(camera.requests[0].body.contains("<tt:PanTilt x=\"0.5\" y=\"0.5\"/>"));

    QSignalSpy presetsChanged(&adapter, &ptz::PtzAdapter::presetsChanged);
    adapter.savePreset(QString(), QStringLiteral("Lectern <1>"));
    ASSERT_TRUE(waitFor([&]() { return adapter.presets().size() == 3; }));
    EXPECT_TRUE(camera.requests[1].body.contains("<tptz:PresetName>Lectern &lt;1&gt;</tptz:PresetName>"));
    EXPECT_FALSE(camera.requests[1].body.contains("PresetToken"));
    EXPECT_GE(presetsChanged.count(), 1);

    camera.requests.clear();
    adapter.home(1.0);
    adapter.focus(0.5);
    adapter.focus(0.0);
    adapter.setAutoFocus(true);
    std::vector<QString> actions;
    ASSERT_TRUE(waitFor([&]() {
        actions = camera.actions();
        // The picture settings are read again after the focus mode changed.
        std::erase_if(actions, [](const QString& a) {
            return a == QStringLiteral("GetImagingSettings") || a == QStringLiteral("GetOptions");
        });
        return actions.size() == 4;
    }));
    std::sort(actions.begin(), actions.end());
    EXPECT_EQ(actions, (std::vector<QString>{QStringLiteral("GotoHomePosition"), QStringLiteral("Move"),
                                             QStringLiteral("SetImagingSettings"), QStringLiteral("Stop")}));
    for (const auto& request : camera.requests) {
        if (request.action == QStringLiteral("SetImagingSettings")) {
            EXPECT_TRUE(request.body.contains("<tt:AutoFocusMode>AUTO</tt:AutoFocusMode>"));
            EXPECT_TRUE(request.body.contains("<timg:VideoSourceToken>src0</timg:VideoSourceToken>"));
        }
    }
}

TEST(OnvifAdapter, RefusedCommandKeepsTheConnection)
{
    FakeOnvifCamera camera;
    ptz::OnvifPtzAdapter adapter;
    adapter.connectTo(endpoint(camera));
    ASSERT_TRUE(waitFor([&]() { return adapter.presets().size() == 2; }));
    camera.refuseAll = true;
    QSignalSpy failed(&adapter, &ptz::PtzAdapter::commandFailed);
    adapter.home(1.0);
    ASSERT_TRUE(waitFor([&]() { return failed.count() == 1; }));
    EXPECT_EQ(adapter.state(), PtzConnectionState::Connected);
}

TEST(OnvifAdapter, CameraWithoutPtzConnectsWithoutControls)
{
    FakeOnvifCamera camera;
    camera.hasPtz = false;
    ptz::OnvifPtzAdapter adapter;
    adapter.connectTo(endpoint(camera));
    ASSERT_TRUE(waitFor([&]() { return adapter.state() == PtzConnectionState::Connected; }));
    EXPECT_FALSE(adapter.capabilities().panTilt);
    const std::size_t before = camera.requests.size();
    adapter.move(1.0, 0.0, 0.0);
    QCoreApplication::processEvents();
    EXPECT_EQ(camera.requests.size(), before); // nothing sent
}

TEST(OnvifDiscovery, CollectsProbeMatches)
{
    // A camera answering probes on a local UDP port.
    QUdpSocket fakeCamera;
    ASSERT_TRUE(fakeCamera.bind(QHostAddress::LocalHost, 0));
    int probes = 0;
    QObject::connect(&fakeCamera, &QUdpSocket::readyRead, [&]() {
        while (fakeCamera.hasPendingDatagrams()) {
            const QNetworkDatagram datagram = fakeCamera.receiveDatagram();
            if (!datagram.data().contains("NetworkVideoTransmitter")) {
                continue;
            }
            ++probes;
            const QByteArray match = R"(<?xml version="1.0"?>
<s:Envelope xmlns:s="http://www.w3.org/2003/05/soap-envelope" xmlns:d="http://schemas.xmlsoap.org/ws/2005/04/discovery">
<s:Body><d:ProbeMatches><d:ProbeMatch>
<d:Scopes>onvif://www.onvif.org/name/Stage onvif://www.onvif.org/hardware/PTZ-X</d:Scopes>
<d:XAddrs>http://192.168.1.20/onvif/device_service</d:XAddrs>
</d:ProbeMatch></d:ProbeMatches></s:Body></s:Envelope>)";
            fakeCamera.writeDatagram(match, datagram.senderAddress(), datagram.senderPort());
        }
    });

    ptz::OnvifDiscovery discovery;
    discovery.setTarget(QHostAddress::LocalHost, fakeCamera.localPort());
    QSignalSpy finished(&discovery, &ptz::OnvifDiscovery::finished);
    discovery.start(500);
    EXPECT_TRUE(discovery.isRunning());
    ASSERT_TRUE(finished.wait(3000));
    EXPECT_GE(probes, 1);
    // Two probes, two answers: the camera is listed once.
    ASSERT_EQ(discovery.cameras().size(), 1u);
    EXPECT_EQ(discovery.cameras().front().address, QStringLiteral("192.168.1.20"));
    EXPECT_EQ(discovery.cameras().front().name, QStringLiteral("Stage"));
    EXPECT_EQ(discovery.cameras().front().hardware, QStringLiteral("PTZ-X"));
}
