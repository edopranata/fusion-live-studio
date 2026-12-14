#pragma once

#include "ptz/ptz_adapter.h"

#include <QByteArray>
#include <QDateTime>
#include <QHostAddress>
#include <QString>
#include <QUrl>
#include <QVariant>

#include <optional>
#include <vector>

namespace fusion::ptz::onvif {

// XML namespaces used in requests.
inline constexpr auto kNsSoap = "http://www.w3.org/2003/05/soap-envelope";
inline constexpr auto kNsDevice = "http://www.onvif.org/ver10/device/wsdl";
inline constexpr auto kNsMedia = "http://www.onvif.org/ver10/media/wsdl";
inline constexpr auto kNsPtz = "http://www.onvif.org/ver20/ptz/wsdl";
inline constexpr auto kNsImaging = "http://www.onvif.org/ver20/imaging/wsdl";
inline constexpr auto kNsSchema = "http://www.onvif.org/ver10/schema";

// WS-Security UsernameToken with PasswordDigest:
// Base64(SHA-1(nonce + created + password)).
[[nodiscard]] QString passwordDigest(const QByteArray& nonce, const QString& created,
                                     const QString& password);

// "2026-12-12T08:00:00Z" (UTC, seconds).
[[nodiscard]] QString soapTimestamp(const QDateTime& time);

// A SOAP 1.2 envelope around body (which declares its own prefixes via the envelope:
// tds, trt, tptz, timg, tt). With a user name the header carries a UsernameToken created
// at `created` with the given nonce.
[[nodiscard]] QByteArray envelope(const QString& body, const QString& username = {},
                                  const QString& password = {}, const QDateTime& created = {},
                                  const QByteArray& nonce = {});

// Device service URL for an address: a full http(s) URL is used as it is, otherwise
// "http://<host[:port]>/onvif/device_service".
[[nodiscard]] QUrl deviceServiceUrl(const QString& address);

// Formats a velocity or speed for a request ("0.5", "-1").
[[nodiscard]] QString number(double value);

// Minimal XML reading by local names (namespaces differ between cameras).
// Text of the first element with this local name, or nothing.
[[nodiscard]] std::optional<QString> firstText(const QByteArray& xml, const QString& localName);
// Text of the first element `child` inside the first element `parent`.
[[nodiscard]] std::optional<QString> childText(const QByteArray& xml, const QString& parent,
                                               const QString& child);

// SOAP fault reason, if the response is a fault.
[[nodiscard]] std::optional<QString> faultReason(const QByteArray& xml);

// GetSystemDateAndTime: the camera's UTC time.
[[nodiscard]] std::optional<QDateTime> parseSystemTime(const QByteArray& xml);

// Cameras may report their services under a host name the computer cannot resolve
// (seen in the field). A service or stream address whose host is a name other than
// the device's is moved to the device's host (its port and path stay).
[[nodiscard]] QUrl onDeviceHost(const QUrl& address, const QUrl& device);

// GetCapabilities: service addresses.
struct Services {
    QUrl media;
    QUrl ptz;
    QUrl imaging;
};
[[nodiscard]] Services parseCapabilities(const QByteArray& xml);

// GetProfiles: the profile to control and the video source it shows.
struct Profile {
    QString token;
    QString name;
    QString videoSourceToken;
    bool hasPtz = false;
};
[[nodiscard]] std::vector<Profile> parseProfiles(const QByteArray& xml);

// GetPresets.
struct Preset {
    QString token;
    QString name;
};
[[nodiscard]] std::vector<Preset> parsePresets(const QByteArray& xml);

// WS-Discovery ProbeMatch.
struct ProbeMatch {
    QStringList xaddrs;
    QString types;    // e.g. "dn:NetworkVideoTransmitter tds:Device"; may be empty
    QString name;     // from the onvif://www.onvif.org/name/ scope
    QString hardware; // from the onvif://www.onvif.org/hardware/ scope
};
[[nodiscard]] std::vector<ProbeMatch> parseProbeMatches(const QByteArray& xml);

// Whether a match is a video device (its types name a NetworkVideoTransmitter); other
// WS-Discovery devices (computers, printers) may answer too. Matches without types count.
[[nodiscard]] bool isVideoDevice(const ProbeMatch& match);

// The device address of a match to use: an http address with an IPv4 host first; a host
// name is replaced by the address the answer came from.
[[nodiscard]] QString reachableXAddr(const ProbeMatch& match, const QHostAddress& sender);

// GetImagingSettings and GetOptions (imaging service): the settings the camera offers,
// in the order of image_settings, with their current values. A range needs its limits
// in the options and a value in the settings; a choice needs a value and choices.
[[nodiscard]] std::vector<PtzImageSetting> parseImaging(const QByteArray& settingsXml,
                                                        const QByteArray& optionsXml);

// Content of <timg:ImagingSettings> for SetImagingSettings that changes one setting. Groups
// (exposure, white balance, backlight, wide dynamic range) are sent whole, with the other
// values as the camera reported them. Nothing for an unknown key.
[[nodiscard]] std::optional<QString> imagingChange(const QByteArray& settingsXml, const QString& key,
                                                   const QVariant& value);

// WS-Discovery Probe for NetworkVideoTransmitter devices.
[[nodiscard]] QByteArray probeMessage(const QString& messageId);

} // namespace fusion::ptz::onvif
