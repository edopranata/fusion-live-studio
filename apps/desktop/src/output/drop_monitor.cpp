#include "output/drop_monitor.h"

namespace fusion::output {

bool DropMonitor::update(const std::vector<Count>& counts, std::int64_t nowMs)
{
    const QStringList before = droppingOutputs();
    if (m_recent.empty()) {
        m_episodeLost = 0;
    }
    m_order.clear();
    for (const Count& count : counts) {
        m_order << count.output;
        const auto last = m_last.find(count.output);
        const std::uint64_t previous = last == m_last.end() ? 0 : last->second;
        const std::uint64_t lost = count.dropped >= previous ? count.dropped - previous : count.dropped;
        m_last[count.output] = count.dropped;
        if (lost > 0) {
            m_recent[count.output] = nowMs;
            m_episodeLost += lost;
        }
    }
    for (auto it = m_recent.begin(); it != m_recent.end();) {
        it = nowMs - it->second >= kHoldMs ? m_recent.erase(it) : std::next(it);
    }
    return droppingOutputs() != before;
}

QStringList DropMonitor::droppingOutputs() const
{
    QStringList names;
    for (const QString& name : m_order) {
        if (m_recent.count(name) > 0) {
            names << name;
        }
    }
    // An output that stopped while it was losing frames stays listed until the hold ends.
    for (const auto& [name, time] : m_recent) {
        if (!names.contains(name)) {
            names << name;
        }
    }
    return names;
}

} // namespace fusion::output
