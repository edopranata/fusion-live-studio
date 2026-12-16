#include "gstreamer/camera_sound.h"

#include <QStringList>

namespace fusion::media {

namespace {

constexpr auto kUsbAudioPrefix = "AppleUSBAudioEngine:";

// USB location of a macOS UVC camera from its AVFoundation id: one hexadecimal number,
// "0x" followed by the location (upper 32 bits), the vendor id and the product id (16 bits
// each), without leading zeros ("0x2120000534d2109": location 0x02120000).
std::optional<quint64> cameraLocation(const QString& cameraId)
{
    if (!cameraId.startsWith(QLatin1String("0x")) || cameraId.size() > 2 + 16) {
        return std::nullopt;
    }
    bool ok = false;
    const quint64 value = cameraId.mid(2).toULongLong(&ok, 16);
    const quint64 location = value >> 32;
    return ok && location != 0 ? std::optional<quint64>(location) : std::nullopt;
}

// Letters and digits only, lower case: "OBSBOT Tiny 2" and "obsbot tiny2" are the same.
QString plain(const QString& name)
{
    QString result;
    for (const QChar c : name) {
        if (c.isLetterOrNumber()) {
            result.append(c.toLower());
        }
    }
    return result;
}

// Windows names a device's microphone "<what it is> (<the device>)": "Digital Audio
// Interface (Cam Link 4K)", "Microphone (OBSBOT Tiny2 Audio)". The part in parentheses,
// without a last word such as "Audio", against the camera's name: the same, or the start of
// it ("OBSBOT Tiny2" of "OBSBOT Tiny 2 StreamCamera"). Short parts ("HD Audio") do not count.
bool windowsMicrophoneOf(const QString& audioName, const QString& cameraName)
{
    const qsizetype open = audioName.lastIndexOf(QLatin1Char('('));
    if (open < 0 || !audioName.endsWith(QLatin1Char(')'))) {
        return false;
    }
    QString device = plain(audioName.mid(open + 1, audioName.size() - open - 2));
    const QString camera = plain(cameraName);
    if (device == camera) {
        return true;
    }
    for (const char* word : {"audio", "microphone", "mic"}) {
        if (device.endsWith(QLatin1String(word))) {
            device.chop(qsizetype(qstrlen(word)));
            break;
        }
    }
    constexpr qsizetype kShortest = 5;
    return device.size() >= kShortest && camera.startsWith(device);
}

} // namespace

std::optional<MediaDevice> audioOfCamera(const MediaDevice& camera, const QList<MediaDevice>& audioInputs)
{
    for (const MediaDevice& audio : audioInputs) {
        if (audio.displayName.compare(camera.displayName, Qt::CaseInsensitive) == 0) {
            return audio;
        }
    }
    for (const MediaDevice& audio : audioInputs) {
        if (windowsMicrophoneOf(audio.displayName, camera.displayName)) {
            return audio;
        }
    }
    const std::optional<quint64> location = cameraLocation(camera.id);
    for (const MediaDevice& audio : audioInputs) {
        if (!audio.id.startsWith(QLatin1String(kUsbAudioPrefix))) {
            continue;
        }
        const QStringList parts = audio.id.mid(int(qstrlen(kUsbAudioPrefix))).split(QLatin1Char(':'));
        if (parts.size() < 4) {
            continue;
        }
        // From the end: the name of the product may itself hold a colon.
        const QString place = parts.at(parts.size() - 2);
        const QString product = parts.mid(1, parts.size() - 3).join(QLatin1Char(':'));
        if (product.compare(camera.displayName, Qt::CaseInsensitive) == 0) {
            return audio;
        }
        bool ok = false;
        const quint64 audioLocation = place.toULongLong(&ok, 16);
        if (location && ok && audioLocation == *location) {
            return audio;
        }
    }
    return std::nullopt;
}

} // namespace fusion::media
