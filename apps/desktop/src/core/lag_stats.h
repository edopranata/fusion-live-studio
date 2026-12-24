#pragma once

#include <cstdint>
#include <mutex>
#include <optional>

namespace fusion::core {

// How late buffers are at one point of a pipeline (arrival time minus the time they were
// captured or made), summed up over a reporting interval for the log. Thread-safe.
//
// Used to find where picture and sound part ways: a camera's picture and its sound when they
// reach the application, and the mixes (Program, the audio engine) when they leave.
class LagStats {
public:
    struct Report {
        std::int64_t minMs = 0;
        std::int64_t averageMs = 0;
        std::int64_t maxMs = 0;
        int count = 0;
    };

    LagStats() : LagStats(10'000'000'000) {}
    explicit LagStats(std::int64_t intervalNs);

    // Adds one buffer that arrived lagNs after its time, at nowNs (any steady time base).
    // Returns the summary when the interval since the first buffer of it has passed, and
    // starts a new interval.
    [[nodiscard]] std::optional<Report> add(std::int64_t lagNs, std::int64_t nowNs);

private:
    std::mutex m_mutex;
    std::int64_t m_interval;
    std::optional<std::int64_t> m_start;
    std::int64_t m_min = 0;
    std::int64_t m_max = 0;
    std::int64_t m_sum = 0;
    int m_count = 0;
};

} // namespace fusion::core
