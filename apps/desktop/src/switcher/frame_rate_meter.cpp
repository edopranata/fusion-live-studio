#include "switcher/frame_rate_meter.h"

namespace fusion::switcher {

std::optional<double> FrameRateMeter::sample(std::uint64_t frameCount, Clock::time_point now)
{
    std::optional<double> rate;
    if (m_previous && now > m_previous->time && frameCount >= m_previous->frames) {
        const std::chrono::duration<double> elapsed = now - m_previous->time;
        rate = static_cast<double>(frameCount - m_previous->frames) / elapsed.count();
    }
    m_previous = Sample{frameCount, now};
    return rate;
}

bool isFrameRateHealthy(double measured, double target)
{
    return target <= 0.0 || measured >= target * kHealthyFrameRateRatio;
}

} // namespace fusion::switcher
