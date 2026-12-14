#pragma once

#include <QString>

#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

namespace fusion::core {

// Ends a shutdown that hangs. Without it, a pipeline that never stops keeps the process
// running invisibly after its window closed, decoding video and slowing down the next
// start of the application.
//
// The shutdown code announces each step with a time budget. If a step is still running
// when its budget is spent, onTimeout is called once on the watchdog's own thread with
// the step's name; the application logs it and ends the process (forceExit). The thread
// is started by the first step, so the watchdog costs nothing while the application runs.
class ShutdownWatchdog {
public:
    using TimeoutHandler = std::function<void(const QString& step, std::chrono::milliseconds budget)>;

    explicit ShutdownWatchdog(TimeoutHandler onTimeout);
    ~ShutdownWatchdog();
    ShutdownWatchdog(const ShutdownWatchdog&) = delete;
    ShutdownWatchdog& operator=(const ShutdownWatchdog&) = delete;

    // Starts a step; the budget of the previous step no longer applies.
    void step(const QString& name, std::chrono::milliseconds budget);
    // Shutdown completed: disarms the watchdog and stops its thread.
    void finish();

    // Logs that the shutdown hung in step and ends the process at once with exitCode
    // (no destructors run; the log file is flushed line by line).
    [[noreturn]] static void forceExit(const QString& step, std::chrono::milliseconds budget, int exitCode);

private:
    void run();

    TimeoutHandler m_onTimeout;
    std::mutex m_mutex;
    std::condition_variable m_changed;
    std::thread m_thread;
    QString m_step;
    std::chrono::milliseconds m_budget{0};
    std::chrono::steady_clock::time_point m_deadline;
    bool m_armed = false;
    bool m_stopped = false;
};

} // namespace fusion::core
