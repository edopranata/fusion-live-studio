#include "audio/asio_driver_presence.h"

#include <QRegularExpression>

namespace fusion::audio {

namespace {

// Whether the text holds the brand as a word of its own ("Maono" in "Shenzhen Maono
// Technology", not in "Maonoxyz").
bool mentions(const QString& text, const QString& brand)
{
    const QRegularExpression word(QStringLiteral("(^|[^\\p{L}\\p{N}])%1($|[^\\p{L}\\p{N}])")
                                      .arg(QRegularExpression::escape(brand)),
                                  QRegularExpression::CaseInsensitiveOption);
    return word.match(text).hasMatch();
}

bool anyMentions(const QStringList& texts, const QString& brand)
{
    for (const QString& text : texts) {
        if (mentions(text, brand)) {
            return true;
        }
    }
    return false;
}

} // namespace

QString asioDriverBrand(const QString& driverName)
{
    static const QRegularExpression separator(QStringLiteral("[^\\p{L}\\p{N}]+"));
    const QStringList words = driverName.split(separator, Qt::SkipEmptyParts);
    if (words.isEmpty()) {
        return {};
    }
    const QString& first = words.first();
    if (first.size() < 3 || first.compare(QStringLiteral("ASIO"), Qt::CaseInsensitive) == 0 ||
        first.compare(QStringLiteral("Generic"), Qt::CaseInsensitive) == 0) {
        return {};
    }
    return first;
}

AsioDevicePresence asioDevicePresence(const QString& driverName, const QStringList& connectedDevices,
                                      const QStringList& knownDevices)
{
    const QString brand = asioDriverBrand(driverName);
    if (brand.isEmpty()) {
        return AsioDevicePresence::Unknown;
    }
    if (anyMentions(connectedDevices, brand)) {
        return AsioDevicePresence::Connected;
    }
    return anyMentions(knownDevices, brand) ? AsioDevicePresence::Unplugged : AsioDevicePresence::Unknown;
}

} // namespace fusion::audio
