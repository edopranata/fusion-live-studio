#include "output/timestamp_mapper.h"

namespace fusion::output {

TimestampMapper::TimestampMapper(std::int64_t maxDriftNs, std::int64_t resyncNs, std::int64_t windowNs,
                                 std::int64_t settleNs)
    : m_maxDrift(maxDriftNs), m_resync(resyncNs), m_window(windowNs), m_settle(settleNs)
{
}

std::optional<std::int64_t> TimestampMapper::map(std::int64_t sourcePts, std::int64_t arrivalNs,
                                                 std::int64_t durationNs)
{
    if (!m_anchored) {
        m_anchored = true;
        m_anchorSource = sourcePts;
        m_anchorOutput = arrivalNs;
        m_firstArrival = arrivalNs;
    }
    std::int64_t mapped = m_anchorOutput + (sourcePts - m_anchorSource);
    const bool wentBack = m_lastSource && sourcePts < *m_lastSource - m_maxDrift;
    m_lastSource = sourcePts;
    if (wentBack || mapped - arrivalNs > m_maxDrift) {
        m_anchorSource = sourcePts;
        m_anchorOutput = arrivalNs;
        m_firstArrival = arrivalNs;
        m_shortest.clear();
        mapped = arrivalNs;
        m_settling = true;
        ++m_reanchors;
    }

    // The shortest delay within the window.
    const std::int64_t delay = arrivalNs - sourcePts;
    while (!m_shortest.empty() && m_shortest.back().delay >= delay) {
        m_shortest.pop_back();
    }
    m_shortest.push_back({arrivalNs, delay});
    while (arrivalNs - m_shortest.front().arrival > m_window) {
        m_shortest.pop_front();
    }
    const std::int64_t shortest = m_shortest.front().delay;
    const std::int64_t offset = m_anchorOutput - m_anchorSource;
    const std::int64_t since = arrivalNs - m_firstArrival;
    if (since >= m_window) {
        m_settling = false;
    }
    if ((since >= m_window || (m_settling && since >= m_settle))
        && (offset - shortest > m_resync || shortest - offset > m_maxDrift)) {
        m_anchorOutput = m_anchorSource + shortest;
        mapped = m_anchorOutput + (sourcePts - m_anchorSource);
        m_settling = false;
        ++m_resyncs;
    }
    if (mapped < 0) {
        return std::nullopt;
    }
    if (m_lastEnd && mapped < *m_lastEnd) {
        if (*m_lastEnd - mapped > durationNs / 2) {
            return std::nullopt;
        }
        // Small overlap (rounding, re-anchoring): continue right after the previous buffer
        // and keep the mapping continuous from here.
        m_anchorOutput += *m_lastEnd - mapped;
        mapped = *m_lastEnd;
    }
    m_lastEnd = mapped + durationNs;
    return mapped;
}

void TimestampMapper::reset()
{
    m_anchored = false;
    m_settling = false;
    m_lastEnd.reset();
    m_lastSource.reset();
    m_reanchors = 0;
    m_resyncs = 0;
    m_shortest.clear();
}

} // namespace fusion::output
