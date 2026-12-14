#include "core/serial_executor.h"

#include <future>
#include <utility>

#if defined(__APPLE__)
#include <pthread.h>
#endif

namespace fusion::core {

SerialExecutor::SerialExecutor(std::string name) : m_name(std::move(name))
{
    m_thread = std::thread([this]() { run(); });
}

SerialExecutor::~SerialExecutor()
{
    {
        std::lock_guard lock(m_mutex);
        m_stopping = true;
    }
    m_condition.notify_all();
    m_thread.join();
}

void SerialExecutor::post(std::function<void()> task)
{
    {
        std::lock_guard lock(m_mutex);
        m_tasks.push_back(std::move(task));
    }
    m_condition.notify_one();
}

void SerialExecutor::waitIdle()
{
    auto done = std::make_shared<std::promise<void>>();
    std::future<void> finished = done->get_future();
    post([done]() { done->set_value(); });
    finished.wait();
}

void SerialExecutor::run()
{
#if defined(__APPLE__)
    pthread_setname_np(m_name.substr(0, 63).c_str());
#endif
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock lock(m_mutex);
            m_condition.wait(lock, [this]() { return m_stopping || !m_tasks.empty(); });
            if (m_tasks.empty()) {
                return; // stopping and drained
            }
            task = std::move(m_tasks.front());
            m_tasks.pop_front();
        }
        task();
    }
}

} // namespace fusion::core
