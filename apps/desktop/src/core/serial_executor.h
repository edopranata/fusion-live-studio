#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace fusion::core {

// Runs tasks one at a time, in submission order, on a dedicated thread.
// Used where operations must not block the UI thread but must not overtake each other
// (e.g. media pipeline state changes). Thread-safe.
class SerialExecutor {
public:
    explicit SerialExecutor(std::string name);
    // Runs all queued tasks, then joins the thread.
    ~SerialExecutor();

    SerialExecutor(const SerialExecutor&) = delete;
    SerialExecutor& operator=(const SerialExecutor&) = delete;

    void post(std::function<void()> task);
    // Blocks until every task posted before this call has finished.
    // Must not be called from a task.
    void waitIdle();

private:
    void run();

    std::string m_name;
    std::mutex m_mutex;
    std::condition_variable m_condition;
    std::deque<std::function<void()>> m_tasks;
    bool m_stopping = false;
    std::thread m_thread;
};

} // namespace fusion::core
