#pragma once

#include <QDateTime>
#include <QString>
#include <QTime>
#include <QTimeZone>

#include <chrono>
#include <optional>

namespace fusion::core {

// Countdown to the start of the show, shown in the header beside the clock (user request,
// 2026-12-14).

// The last minute before the target is shown as "soon".
inline constexpr std::chrono::milliseconds kCountdownSoon{60'000};
// A target this far in the past is dropped (an old show, not this one).
inline constexpr std::chrono::hours kCountdownStale{12};

enum class CountdownPhase { Running, Soon, Over };

// The next moment `time` of day after `now`: today, or tomorrow if it has passed.
[[nodiscard]] QDateTime nextTimeOfDay(QTime time, const QDateTime& now);

// A time of day typed by the user: "19:30", "19.30", "1930", "930" or "19".
[[nodiscard]] std::optional<QTime> parseTimeOfDay(const QString& text);

// "−4:59", "−1:02:03" before the target (seconds rounded up), "+0:12" after it.
[[nodiscard]] QString countdownText(std::chrono::milliseconds remaining);

[[nodiscard]] CountdownPhase countdownPhase(std::chrono::milliseconds remaining);

} // namespace fusion::core
