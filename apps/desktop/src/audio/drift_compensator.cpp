#include "audio/drift_compensator.h"

#include <algorithm>
#include <cmath>

namespace fusion::audio {

namespace {

constexpr double kNsPerSecond = 1e9;
// Time constant of the ratio's smoothing.
constexpr double kSmoothingSeconds = 0.5;

} // namespace

void DriftCompensator::reset()
{
    const int gaps = m_gaps;
    const int restarts = m_restarts;
    const std::int64_t ahead = m_gapAheadNs;
    const std::int64_t back = m_gapBackNs;
    const double clock = m_clockRatio;
    const bool measured = m_clockMeasured;
    *this = DriftCompensator();
    m_clockRatio = clock;
    m_clockMeasured = measured;
    m_ratio = clock;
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
    // The clock (output frames per input frame), measured once the timestamps settled.
    if (!m_measuring && static_cast<double>(ptsNs - m_startNs) >= kSettleSeconds * kNsPerSecond) {
        m_measuring = true;
        m_measureStartNs = ptsNs;
        m_measureFrames = 0.0;
    }
    if (m_measuring) {
        const double span = static_cast<double>(ptsNs - m_measureStartNs) * m_rate / kNsPerSecond;
        if (span >= kMeasureSeconds * m_rate && m_measureFrames > 0.0) {
            m_clockRatio = std::clamp(span / m_measureFrames, 1.0 - kMaxCorrection, 1.0 + kMaxCorrection);
            m_clockMeasured = true;
        }
    }
    // What is ahead (positive) or behind is worked off slowly, on top of the clock.
    const double error = m_outFrames - expected;
    const double catchUp = std::clamp(-error / (kCatchUpSeconds * m_rate), -kMaxCatchUp, kMaxCatchUp);
    const double target = std::clamp(m_clockRatio + catchUp, 1.0 - kMaxCorrection, 1.0 + kMaxCorrection);
    // Smoothed: the timestamps jitter by milliseconds, the pitch must not.
    const double smoothing = std::min(1.0, static_cast<double>(frames) / (kSmoothingSeconds * m_rate));
    m_ratio += (target - m_ratio) * smoothing;
    if (m_measuring) {
        m_measureFrames += static_cast<double>(frames);
    }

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
