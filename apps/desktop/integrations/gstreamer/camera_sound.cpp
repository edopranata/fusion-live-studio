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

} // namespace

std::optional<MediaDevice> audioOfCamera(const MediaDevice& camera, const QList<MediaDevice>& audioInputs)
{
    for (const MediaDevice& audio : audioInputs) {
        if (audio.displayName.compare(camera.displayName, Qt::CaseInsensitive) == 0) {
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
