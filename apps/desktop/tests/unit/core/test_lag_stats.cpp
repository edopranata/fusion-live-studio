#include "core/lag_stats.h"

#include <gtest/gtest.h>

using fusion::core::LagStats;

namespace {
constexpr std::int64_t kMs = 1'000'000;
}

TEST(LagStats, ReportsMinAverageAndMaxOncePerInterval)
{
    LagStats stats(1000 * kMs);
    EXPECT_FALSE(stats.add(20 * kMs, 0));
    EXPECT_FALSE(stats.add(40 * kMs, 500 * kMs));
    const auto report = stats.add(60 * kMs, 1000 * kMs);
    ASSERT_TRUE(report);
    EXPECT_EQ(report->minMs, 20);
    EXPECT_EQ(report->averageMs, 40);
    EXPECT_EQ(report->maxMs, 60);
    EXPECT_EQ(report->count, 3);

    // The next interval starts with the next buffer.
    EXPECT_FALSE(stats.add(-5 * kMs, 1100 * kMs));
    const auto next = stats.add(5 * kMs, 2100 * kMs);
    ASSERT_TRUE(next);
    EXPECT_EQ(next->minMs, -5);
    EXPECT_EQ(next->averageMs, 0);
    EXPECT_EQ(next->maxMs, 5);
}
