#include "guest/guest_link.h"

#include <QByteArray>
#include <QRandomGenerator>

#include <array>

namespace fusion::guest {

QString makeGuestToken()
{
    std::array<quint32, 4> words{};
    QRandomGenerator::system()->fillRange(words.data(), words.size());
    const QByteArray bytes(reinterpret_cast<const char*>(words.data()), sizeof(words));
    return QString::fromLatin1(bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

bool isGuestToken(const QString& token)
{
    if (token.size() != 22) {
        return false;
    }
    for (const QChar c : token) {
        const bool ok = (c >= QLatin1Char('a') && c <= QLatin1Char('z')) ||
                        (c >= QLatin1Char('A') && c <= QLatin1Char('Z')) ||
                        (c >= QLatin1Char('0') && c <= QLatin1Char('9')) || c == QLatin1Char('-') ||
                        c == QLatin1Char('_');
        if (!ok) {
            return false;
        }
    }
    return true;
}

QString guestLink(const QString& host, int port, const QString& token)
{
    const QString shownHost = host.contains(QLatin1Char(':')) ? QStringLiteral("[%1]").arg(host) : host;
    return QStringLiteral("https://%1:%2/guest/%3").arg(shownHost).arg(port).arg(token);
}

QString guestTokenForLog(const QString& token)
{
    return token.left(3) + QStringLiteral("…");
}

} // namespace fusion::guest
