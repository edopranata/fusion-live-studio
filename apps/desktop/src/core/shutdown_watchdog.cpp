#include "core/shutdown_watchdog.h"

#include "core/logging.h"

#include <cstdlib>
#include <utility>

namespace fusion::core {

ShutdownWatchdog::ShutdownWatchdog(TimeoutHandler onTimeout) : m_onTimeout(std::move(onTimeout)) {}

ShutdownWatchdog::~ShutdownWatchdog()
{
    finish();
}

void ShutdownWatchdog::step(const QString& name, std::chrono::milliseconds budget)
{
    {
        std::lock_guard lock(m_mutex);
        if (m_stopped) {
            return;
        }
        m_step = name;
        m_budget = budget;
        m_deadline = std::chrono::steady_clock::now() + budget;
        m_armed = true;
        if (!m_thread.joinable()) {
            m_thread = std::thread(&ShutdownWatchdog::run, this);
        }
    }
    m_changed.notify_all();
}

void ShutdownWatchdog::finish()
{
    {
        std::lock_guard lock(m_mutex);
        m_stopped = true;
        m_armed = false;
    }
    m_changed.notify_all();
    if (m_thread.joinable() && m_thread.get_id() != std::this_thread::get_id()) {
        m_thread.join();
    }
}

void ShutdownWatchdog::run()
{
    std::unique_lock lock(m_mutex);
    while (!m_stopped) {
        if (!m_armed) {
            m_changed.wait(lock);
            continue;
        }
        // Woken early when a new step starts (new deadline) or the shutdown finished.
        m_changed.wait_until(lock, m_deadline);
        if (m_stopped || !m_armed || std::chrono::steady_clock::now() < m_deadline) {
            continue;
        }
        m_armed = false;
        const QString step = m_step;
        const std::chrono::milliseconds budget = m_budget;
        lock.unlock();
        if (m_onTimeout) {
            m_onTimeout(step, budget);
        }
        lock.lock();
    }
}

void ShutdownWatchdog::forceExit(const QString& step, std::chrono::milliseconds budget, int exitCode)
{
    qCCritical(lcCore).noquote() << "Shutdown hung in step" << step << "for more than" << budget.count()
                                 << "ms; ending the process";
    std::_Exit(exitCode);
}

} // namespace fusion::core
