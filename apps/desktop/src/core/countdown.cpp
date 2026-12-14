#include "core/countdown.h"

#include <QRegularExpression>

namespace fusion::core {

QDateTime nextTimeOfDay(QTime time, const QDateTime& now)
{
    QDateTime target(now.date(), time, now.timeZone());
    if (target <= now) {
        target = target.addDays(1);
    }
    return target;
}

std::optional<QTime> parseTimeOfDay(const QString& text)
{
    static const QRegularExpression separated(QStringLiteral(R"(^\s*(\d{1,2})\s*[:.]\s*(\d{2})\s*$)"));
    static const QRegularExpression digits(QStringLiteral(R"(^\s*(\d{1,4})\s*$)"));
    int hours = -1;
    int minutes = 0;
    if (const auto match = separated.match(text); match.hasMatch()) {
        hours = match.captured(1).toInt();
        minutes = match.captured(2).toInt();
    } else if (const auto plain = digits.match(text); plain.hasMatch()) {
        const QString number = plain.captured(1);
        if (number.size() <= 2) {
            hours = number.toInt();
        } else {
            hours = number.left(number.size() - 2).toInt();
            minutes = number.right(2).toInt();
        }
    }
    const QTime time(hours, minutes);
    if (hours < 0 || !time.isValid()) {
        return std::nullopt;
    }
    return time;
}

QString countdownText(std::chrono::milliseconds remaining)
{
    const qint64 ms = remaining.count();
    // Before the target the seconds are rounded up: "−0:01" until the moment itself.
    const qint64 seconds = ms > 0 ? (ms + 999) / 1000 : -ms / 1000;
    const qint64 h = seconds / 3600;
    const qint64 m = (seconds / 60) % 60;
    const qint64 s = seconds % 60;
    const QString sign = ms > 0 ? QStringLiteral("−") : QStringLiteral("+");
    const auto two = [](qint64 v) { return QStringLiteral("%1").arg(v, 2, 10, QLatin1Char('0')); };
    return h > 0 ? QStringLiteral("%1%2:%3:%4").arg(sign).arg(h).arg(two(m), two(s))
                 : QStringLiteral("%1%2:%3").arg(sign).arg(m).arg(two(s));
}

CountdownPhase countdownPhase(std::chrono::milliseconds remaining)
{
    if (remaining.count() <= 0) {
        return CountdownPhase::Over;
    }
    return remaining <= kCountdownSoon ? CountdownPhase::Soon : CountdownPhase::Running;
}

} // namespace fusion::core
