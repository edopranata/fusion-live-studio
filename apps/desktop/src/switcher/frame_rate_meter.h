#pragma once

#include "switcher/program_state.h"

#include <cstdint>
#include <optional>

namespace fusion::switcher {

// Measures a frame rate from a monotonically increasing frame counter sampled at
// irregular intervals (e.g. once per second from a UI timer).
class FrameRateMeter {
public:
    // Records the counter value at time now. Returns the frame rate since the previous
    // sample, or nothing for the first sample or when no time has passed.
    std::optional<double> sample(std::uint64_t frameCount, Clock::time_point now);

    void reset() { m_previous.reset(); }

private:
    struct Sample {
        std::uint64_t frames = 0;
        Clock::time_point time;
    };
    std::optional<Sample> m_previous;
};

// The output is healthy when it delivers at least this share of the target frame rate.
inline constexpr double kHealthyFrameRateRatio = 0.9;

[[nodiscard]] bool isFrameRateHealthy(double measured, double target);

} // namespace fusion::switcher
