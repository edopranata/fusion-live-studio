#include "core/resource_monitor.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QSignalSpy>

#include <gtest/gtest.h>

#include <cmath>

using namespace fusion::core;

TEST(ResourceMonitor, ReadsProcessCpuTimeAndMemory)
{
    ASSERT_TRUE(processCpuTime().has_value());
    EXPECT_GT(processResidentBytes(), 1024u * 1024u);
}

TEST(ResourceMonitor, MeasuresBusyCpu)
{
    ResourceMonitor monitor(std::chrono::hours(1)); // sampled by hand
    EXPECT_GT(monitor.usage().residentBytes, 0u);
    EXPECT_GE(monitor.usage().logicalCores, 1);
    QElapsedTimer busy;
    busy.start();
    volatile double sink = 0.0;
    while (busy.elapsed() < 200) {
        sink = sink + std::sqrt(static_cast<double>(busy.nsecsElapsed()));
    }
    QSignalSpy changed(&monitor, &ResourceMonitor::usageChanged);
    monitor.sample();
    EXPECT_EQ(changed.count(), 1);
    // One thread was busy the whole time: about 100 % of one core.
    EXPECT_GT(monitor.usage().cpuPercent, 50.0);
    EXPECT_LT(monitor.usage().cpuPercent, 400.0);
}

TEST(ResourceMonitor, TellsWhetherAProcessIsRunning)
{
    EXPECT_TRUE(fusion::core::isProcessRunning(QCoreApplication::applicationPid()));
    EXPECT_FALSE(fusion::core::isProcessRunning(0));
    EXPECT_FALSE(fusion::core::isProcessRunning(-5));
    EXPECT_FALSE(fusion::core::isProcessRunning(2147483000)); // above every platform's pid range
}

TEST(ResourceMonitor, ReadsNetworkTrafficOfTheComputer)
{
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX) || defined(Q_OS_WIN)
    const auto first = networkTotals();
    ASSERT_TRUE(first.has_value());
    const auto second = networkTotals();
    ASSERT_TRUE(second.has_value());
    EXPECT_GE(second->sentBytes, first->sentBytes);
    EXPECT_GE(second->receivedBytes, first->receivedBytes);

    ResourceMonitor monitor(std::chrono::hours(1));
    QElapsedTimer wait;
    wait.start();
    while (wait.elapsed() < 20) {
    }
    monitor.sample();
    ASSERT_TRUE(monitor.usage().uploadBitsPerSecond.has_value());
    EXPECT_GE(*monitor.usage().uploadBitsPerSecond, 0.0);
    ASSERT_TRUE(monitor.usage().downloadBitsPerSecond.has_value());
#else
    GTEST_SKIP() << "network totals are not read on this platform yet";
#endif
}

TEST(ResourceMonitor, NetworkRateInBitsASecond)
{
    EXPECT_DOUBLE_EQ(networkRate(1000, 251000, 2.0), 1'000'000.0); // 250 kB in 2 s: 1 Mbit/s
    EXPECT_DOUBLE_EQ(networkRate(5000, 100, 1.0), 0.0) << "counter restarted";
    EXPECT_DOUBLE_EQ(networkRate(0, 100, 0.0), 0.0);
}
