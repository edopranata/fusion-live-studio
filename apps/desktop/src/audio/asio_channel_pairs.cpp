#include "audio/asio_channel_pairs.h"

#include <QRegularExpression>

namespace fusion::audio {

namespace {

// "Playback 3" → ("Playback ", 3); no number at the end → (name, -1).
std::pair<QString, int> splitNumber(const QString& name)
{
    static const QRegularExpression pattern(QStringLiteral("^(.*?)(\\d+)$"));
    const QRegularExpressionMatch match = pattern.match(name);
    if (!match.hasMatch()) {
        return {name, -1};
    }
    return {match.captured(1), match.captured(2).toInt()};
}

QString unnamed(int firstIndex, int count)
{
    return count == 1 ? QStringLiteral("Channel %1").arg(firstIndex + 1)
                      : QStringLiteral("Channels %1/%2").arg(firstIndex + 1).arg(firstIndex + 2);
}

} // namespace

QString asioPairLabel(const QString& first, const QString& second, int firstIndex)
{
    const QString a = first.trimmed();
    const QString b = second.trimmed();
    if (a.isEmpty() && b.isEmpty()) {
        return unnamed(firstIndex, 2);
    }
    if (a.isEmpty() || b.isEmpty()) {
        return a.isEmpty() ? b : a;
    }
    const auto [prefixA, numberA] = splitNumber(a);
    const auto [prefixB, numberB] = splitNumber(b);
    if (numberA >= 0 && numberB == numberA + 1 && prefixA == prefixB) {
        return QStringLiteral("%1%2/%3").arg(prefixA).arg(numberA).arg(numberB);
    }
    return a + QStringLiteral(" + ") + b;
}

std::vector<AsioChannelPair> asioChannelPairs(const QStringList& channelNames)
{
    std::vector<AsioChannelPair> pairs;
    const int total = static_cast<int>(channelNames.size());
    for (int first = 0; first < total; first += 2) {
        AsioChannelPair pair;
        pair.first = first;
        pair.count = first + 1 < total ? 2 : 1;
        if (pair.count == 2) {
            pair.label = asioPairLabel(channelNames.at(first), channelNames.at(first + 1), first);
        } else {
            const QString name = channelNames.at(first).trimmed();
            pair.label = name.isEmpty() ? unnamed(first, 1) : name;
        }
        pairs.push_back(pair);
    }
    return pairs;
}

QString asioChannelList(const AsioChannelPair& pair)
{
    return pair.count == 1 ? QString::number(pair.first)
                           : QStringLiteral("%1,%2").arg(pair.first).arg(pair.first + 1);
}

} // namespace fusion::audio
