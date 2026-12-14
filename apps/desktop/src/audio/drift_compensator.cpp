#include "audio/drift_compensator.h"

#include <algorithm>
#include <cmath>

namespace fusion::audio {

namespace {

constexpr double kNsPerSecond = 1e9;
// Received time before the measured drift is trusted (shorter spans are mostly jitter).
constexpr double kMeasureSeconds = 1.0;
// Time constant of the ratio's smoothing.
constexpr double kSmoothingSeconds = 0.5;

} // namespace

void DriftCompensator::reset()
{
    const int gaps = m_gaps;
    const int restarts = m_restarts;
    const std::int64_t ahead = m_gapAheadNs;
    const std::int64_t back = m_gapBackNs;
    *this = DriftCompensator();
    m_gaps = gaps;
    m_restarts = restarts;
    m_gapAheadNs = ahead;
    m_gapBackNs = back;
}

std::vector<float> DriftCompensator::process(const float* samples, std::size_t frames, int sampleRate,
                                             std::int64_t ptsNs)
{
    if (frames == 0 || sampleRate <= 0) {
        return {};
    }
    const bool jumped = m_nextNs >= 0 && std::llabs(ptsNs - m_nextNs) > kRestartNs;
    if (jumped) {
        ++m_restarts;
    } else if (m_nextNs >= 0 && std::llabs(ptsNs - m_nextNs) > kGapNs) {
        ++m_gaps;
        if (ptsNs > m_nextNs) {
            m_gapAheadNs += ptsNs - m_nextNs;
        } else {
            m_gapBackNs += m_nextNs - ptsNs;
        }
    }
    if (!m_started || sampleRate != m_rate || jumped) {
        reset();
        m_started = true;
        m_rate = sampleRate;
        m_startNs = ptsNs;
        m_previous[0] = samples[0];
        m_previous[1] = samples[1];
    }
    m_nextNs = ptsNs + static_cast<std::int64_t>(std::llround(static_cast<double>(frames) * kNsPerSecond / m_rate));

    // Frames that should have gone out by the start of this block, on the reference clock.
    const double expected = static_cast<double>(ptsNs - m_startNs) * m_rate / kNsPerSecond;
    // Measured drift (output frames per input frame), once enough time has been received.
    double base = 1.0;
    if (m_inFrames >= kMeasureSeconds * m_rate && expected > 0.0) {
        base = expected / m_inFrames;
    }
    // What is ahead (positive) or behind is worked off over kCatchUpSeconds.
    const double error = m_outFrames - expected;
    const double target = std::clamp(base - error / (kCatchUpSeconds * m_rate), 1.0 - kMaxCorrection,
                                     1.0 + kMaxCorrection);
    // Smoothed: the timestamps jitter by milliseconds, the pitch must not.
    const double smoothing = std::min(1.0, static_cast<double>(frames) / (kSmoothingSeconds * m_rate));
    m_ratio += (target - m_ratio) * smoothing;
    m_inFrames += static_cast<double>(frames);

    m_outputPtsNs = m_startNs + static_cast<std::int64_t>(std::llround(m_outFrames * kNsPerSecond / m_rate));

    // Linear interpolation; frame -1 is the last frame of the previous block.
    const double step = 1.0 / m_ratio;
    const double last = static_cast<double>(frames) - 1.0;
    std::vector<float> out;
    out.reserve(static_cast<std::size_t>(static_cast<double>(frames) * m_ratio) + 2);
    auto frameAt = [&](std::ptrdiff_t index, int channel) -> float {
        return index < 0 ? m_previous[channel] : samples[2 * static_cast<std::size_t>(index) + channel];
    };
    double position = m_position;
    while (position < last || (frames == 1 && position < 0.0)) {
        const auto index = static_cast<std::ptrdiff_t>(std::floor(position));
        const auto fraction = static_cast<float>(position - static_cast<double>(index));
        for (int channel = 0; channel < 2; ++channel) {
            const float a = frameAt(index, channel);
            const float b = frameAt(index + 1, channel);
            out.push_back(a + (b - a) * fraction);
        }
        position += step;
    }
    m_position = position - static_cast<double>(frames);
    m_previous[0] = samples[2 * (frames - 1)];
    m_previous[1] = samples[2 * (frames - 1) + 1];
    m_outFrames += static_cast<double>(out.size() / 2);
    return out;
}

} // namespace fusion::audio
