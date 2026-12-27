#include "core/shutdown_watchdog.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <thread>

using namespace fusion::core;
using namespace std::chrono_literals;

namespace {

// Records timeouts instead of ending the process.
struct Recorder {
    std::mutex mutex;
    QString step;
    std::chrono::milliseconds budget{0};
    std::atomic<int> calls{0};

    ShutdownWatchdog::TimeoutHandler handler()
    {
        return [this](const QString& name, std::chrono::milliseconds limit) {
            std::lock_guard lock(mutex);
            step = name;
            budget = limit;
            ++calls;
        };
    }
};

bool waitFor(const std::atomic<int>& value, int expected, std::chrono::milliseconds timeout)
{
    const auto end = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < end) {
        if (value.load() >= expected) {
            return true;
        }
        std::this_thread::sleep_for(5ms);
    }
    return value.load() >= expected;
}

} // namespace

TEST(ShutdownWatchdog, StepThatOverrunsItsBudgetIsReportedOnce)
{
    Recorder recorder;
    ShutdownWatchdog watchdog(recorder.handler());
    watchdog.step(QStringLiteral("replay buffer"), 50ms);

    ASSERT_TRUE(waitFor(recorder.calls, 1, 2s));
    std::this_thread::sleep_for(150ms);
    EXPECT_EQ(recorder.calls.load(), 1);
    std::lock_guard lock(recorder.mutex);
    EXPECT_EQ(recorder.step, QStringLiteral("replay buffer"));
    EXPECT_EQ(recorder.budget, 50ms);
}

TEST(ShutdownWatchdog, StepsThatFinishInTimeAreNotReported)
{
    Recorder recorder;
    ShutdownWatchdog watchdog(recorder.handler());
    // Each step lasts 40 ms of a 150 ms budget; together they take longer than one budget.
    // A busy machine (the macOS CI runner) can sleep far longer than asked: a step that
    // really took longer than its budget is rightly reported, so the steps' real lengths
    // are measured, and only those that stayed well inside the budget must be quiet.
    int overran = 0;
    auto started = std::chrono::steady_clock::now();
    const auto measure = [&]() {
        const auto now = std::chrono::steady_clock::now();
        if (now - started > 130ms) {
            ++overran;
        }
        started = now;
    };
    const char* steps[] = {"recording", "stream", "inputs", "scenes", "program output"};
    for (const char* step : steps) {
        if (step != steps[0]) {
            measure(); // the step before ends here
        }
        watchdog.step(QString::fromLatin1(step), 150ms);
        std::this_thread::sleep_for(40ms);
    }
    measure();
    watchdog.finish();
    std::this_thread::sleep_for(200ms);
    // No step overran (the usual case): no report at all.
    EXPECT_LE(recorder.calls.load(), overran) << overran << " of 5 steps took longer than 130 ms";
}

TEST(ShutdownWatchdog, ALaterStepHasItsOwnBudget)
{
    Recorder recorder;
    ShutdownWatchdog watchdog(recorder.handler());
    watchdog.step(QStringLiteral("recording"), 2s);
    watchdog.step(QStringLiteral("inputs"), 50ms); // shorter than the previous deadline

    ASSERT_TRUE(waitFor(recorder.calls, 1, 1s));
    std::lock_guard lock(recorder.mutex);
    EXPECT_EQ(recorder.step, QStringLiteral("inputs"));
}

TEST(ShutdownWatchdog, FinishedOrUnusedWatchdogNeverFires)
{
    Recorder recorder;
    {
        ShutdownWatchdog unused(recorder.handler());
    }
    ShutdownWatchdog watchdog(recorder.handler());
    watchdog.step(QStringLiteral("audio mixer"), 50ms);
    watchdog.finish();
    watchdog.step(QStringLiteral("after finish"), 10ms); // ignored
    std::this_thread::sleep_for(150ms);
    EXPECT_EQ(recorder.calls.load(), 0);
}

TEST(ShutdownWatchdogDeathTest, EndProcessEndsWithTheExitCode)
{
    EXPECT_EXIT(ShutdownWatchdog::endProcess(7), testing::ExitedWithCode(7), "");
}

TEST(ShutdownWatchdogDeathTest, AfterMainReturnsTheLaterCleanupIsSkippedOnWindows)
{
    // An exit function registered before stands for the clean-up that comes after main's
    // objects (on Windows the libraries'): it would end the process with 9.
    const auto exitAfterMain = [] {
        std::atexit([] { std::_Exit(9); });
        ShutdownWatchdog::endWithoutLibraryCleanup(3);
        std::exit(3);
    };
#ifdef _WIN32
    EXPECT_EXIT(exitAfterMain(), testing::ExitedWithCode(3), "");
#else
    EXPECT_EXIT(exitAfterMain(), testing::ExitedWithCode(9), "");
#endif
}
