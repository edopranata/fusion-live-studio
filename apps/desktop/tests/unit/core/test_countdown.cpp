#include "core/countdown.h"

#include <gtest/gtest.h>

using namespace fusion::core;
using namespace std::chrono_literals;

TEST(Countdown, NextTimeOfDayIsTodayOrTomorrow)
{
    const QDateTime now(QDate(2026, 12, 14), QTime(18, 0), QTimeZone::UTC);
    EXPECT_EQ(nextTimeOfDay(QTime(19, 30), now), QDateTime(QDate(2026, 12, 14), QTime(19, 30), QTimeZone::UTC));
    EXPECT_EQ(nextTimeOfDay(QTime(7, 0), now), QDateTime(QDate(2026, 12, 15), QTime(7, 0), QTimeZone::UTC));
    // The moment itself has passed.
    EXPECT_EQ(nextTimeOfDay(QTime(18, 0), now), QDateTime(QDate(2026, 12, 15), QTime(18, 0), QTimeZone::UTC));
}

TEST(Countdown, ParsesTypedTimes)
{
    EXPECT_EQ(parseTimeOfDay(QStringLiteral("19:30")), QTime(19, 30));
    EXPECT_EQ(parseTimeOfDay(QStringLiteral(" 7.05 ")), QTime(7, 5));
    EXPECT_EQ(parseTimeOfDay(QStringLiteral("1930")), QTime(19, 30));
    EXPECT_EQ(parseTimeOfDay(QStringLiteral("930")), QTime(9, 30));
    EXPECT_EQ(parseTimeOfDay(QStringLiteral("19")), QTime(19, 0));
    EXPECT_EQ(parseTimeOfDay(QStringLiteral("0:00")), QTime(0, 0));
    EXPECT_FALSE(parseTimeOfDay(QStringLiteral("24:00")));
    EXPECT_FALSE(parseTimeOfDay(QStringLiteral("19:75")));
    EXPECT_FALSE(parseTimeOfDay(QStringLiteral("evening")));
    EXPECT_FALSE(parseTimeOfDay(QString()));
}

TEST(Countdown, TextAndPhase)
{
    EXPECT_EQ(countdownText(299'001ms), QStringLiteral("−5:00"));
    EXPECT_EQ(countdownText(299'000ms), QStringLiteral("−4:59"));
    EXPECT_EQ(countdownText(1ms), QStringLiteral("−0:01"));
    EXPECT_EQ(countdownText(0ms), QStringLiteral("+0:00"));
    EXPECT_EQ(countdownText(-12'500ms), QStringLiteral("+0:12"));
    EXPECT_EQ(countdownText(3'723'000ms), QStringLiteral("−1:02:03"));
    EXPECT_EQ(countdownText(-3'600'000ms), QStringLiteral("+1:00:00"));

    EXPECT_EQ(countdownPhase(61s), CountdownPhase::Running);
    EXPECT_EQ(countdownPhase(60s), CountdownPhase::Soon);
    EXPECT_EQ(countdownPhase(1ms), CountdownPhase::Soon);
    EXPECT_EQ(countdownPhase(0ms), CountdownPhase::Over);
    EXPECT_EQ(countdownPhase(-5s), CountdownPhase::Over);
}
