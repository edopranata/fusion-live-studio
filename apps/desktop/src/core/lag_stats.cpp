#include "core/lag_stats.h"

#include <algorithm>

namespace fusion::core {

LagStats::LagStats(std::int64_t intervalNs) : m_interval(intervalNs) {}

std::optional<LagStats::Report> LagStats::add(std::int64_t lagNs, std::int64_t nowNs)
{
    std::lock_guard lock(m_mutex);
    if (!m_start) {
        m_start = nowNs;
        m_min = m_max = lagNs;
        m_sum = 0;
        m_count = 0;
    }
    m_min = std::min(m_min, lagNs);
    m_max = std::max(m_max, lagNs);
    m_sum += lagNs;
    ++m_count;
    if (nowNs - *m_start < m_interval) {
        return std::nullopt;
    }
    constexpr std::int64_t kMs = 1'000'000;
    Report report{m_min / kMs, m_sum / m_count / kMs, m_max / kMs, m_count};
    m_start.reset();
    return report;
}

} // namespace fusion::core
