#include "audio/loudness_meter.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace fusion::audio {
namespace {

constexpr double kOffset = -0.691; // BS.1770: a 1 kHz sine at 0 dBFS in one channel is −3.01 LUFS

} // namespace

double loudnessOfEnergy(double energy)
{
    return energy > 0.0 ? kOffset + 10.0 * std::log10(energy) : Loudness::kSilence;
}

double LoudnessMeter::Biquad::run(double x, int channel)
{
    // Transposed direct form II.
    const double y = b0 * x + z1[static_cast<std::size_t>(channel)];
    z1[static_cast<std::size_t>(channel)] = b1 * x - a1 * y + z2[static_cast<std::size_t>(channel)];
    z2[static_cast<std::size_t>(channel)] = b2 * x - a2 * y;
    return y;
}

LoudnessMeter::LoudnessMeter(int sampleRate)
    : m_sampleRate(std::max(8000, sampleRate)),
      m_stepFrames(static_cast<std::size_t>(m_sampleRate / 10))
{
    // K-weighting for any sample rate (BS.1770 gives the 48 kHz coefficients; these are
    // the analogue prototypes they come from).
    const double fs = m_sampleRate;
    {
        const double f0 = 1681.974450955533;
        const double gain = 3.999843853973347;
        const double q = 0.7071752369554196;
        const double k = std::tan(std::numbers::pi * f0 / fs);
        const double vh = std::pow(10.0, gain / 20.0);
        const double vb = std::pow(vh, 0.4996667741545416);
        const double a0 = 1.0 + k / q + k * k;
        m_shelf.b0 = (vh + vb * k / q + k * k) / a0;
        m_shelf.b1 = 2.0 * (k * k - vh) / a0;
        m_shelf.b2 = (vh - vb * k / q + k * k) / a0;
        m_shelf.a1 = 2.0 * (k * k - 1.0) / a0;
        m_shelf.a2 = (1.0 - k / q + k * k) / a0;
    }
    {
        const double f0 = 38.13547087602444;
        const double q = 0.5003270373238773;
        const double k = std::tan(std::numbers::pi * f0 / fs);
        const double a0 = 1.0 + k / q + k * k;
        m_highPass.b0 = 1.0;
        m_highPass.b1 = -2.0;
        m_highPass.b2 = 1.0;
        m_highPass.a1 = 2.0 * (k * k - 1.0) / a0;
        m_highPass.a2 = (1.0 - k / q + k * k) / a0;
    }
    const auto bins = static_cast<std::size_t>((kTopLoudness - kAbsoluteGate) / kBinWidth) + 1;
    m_binCounts.assign(bins, 0);
    m_binEnergy.assign(bins, 0.0);
}

void LoudnessMeter::process(const float* interleaved, std::size_t frames)
{
    for (std::size_t i = 0; i < frames; ++i) {
        for (int channel = 0; channel < 2; ++channel) {
            const double x = interleaved[2 * i + static_cast<std::size_t>(channel)];
            const double y = m_highPass.run(m_shelf.run(x, channel), channel);
            m_stepSum += y * y;
        }
        if (++m_stepCount == m_stepFrames) {
            endStep();
        }
    }
}

void LoudnessMeter::endStep()
{
    m_steps[m_stepIndex] = m_stepSum / static_cast<double>(m_stepFrames);
    m_stepIndex = (m_stepIndex + 1) % kShortTermSteps;
    ++m_stepsSeen;
    m_stepSum = 0.0;
    m_stepCount = 0;
    // Denormals and filter noise after silence: keep the state finite and small.
    for (Biquad* filter : {&m_shelf, &m_highPass}) {
        for (std::size_t c = 0; c < 2; ++c) {
            if (std::abs(filter->z1[c]) < 1e-30) {
                filter->z1[c] = 0.0;
            }
            if (std::abs(filter->z2[c]) < 1e-30) {
                filter->z2[c] = 0.0;
            }
        }
    }
    if (m_stepsSeen < kMomentarySteps) {
        return;
    }
    double energy = 0.0;
    for (std::size_t i = 1; i <= kMomentarySteps; ++i) {
        energy += m_steps[(m_stepIndex + kShortTermSteps - i) % kShortTermSteps];
    }
    energy /= kMomentarySteps;
    const double level = loudnessOfEnergy(energy);
    if (!(level > kAbsoluteGate)) {
        return;
    }
    const auto bin = std::min(m_binCounts.size() - 1,
                              static_cast<std::size_t>((level - kAbsoluteGate) / kBinWidth));
    ++m_binCounts[bin];
    m_binEnergy[bin] += energy;
}

Loudness LoudnessMeter::loudness() const
{
    Loudness result;
    const auto average = [this](std::size_t steps) {
        double sum = 0.0;
        for (std::size_t i = 1; i <= steps; ++i) {
            sum += m_steps[(m_stepIndex + kShortTermSteps - i) % kShortTermSteps];
        }
        return sum / static_cast<double>(steps);
    };
    if (m_stepsSeen >= kMomentarySteps) {
        result.momentary = loudnessOfEnergy(average(kMomentarySteps));
        result.shortTerm = loudnessOfEnergy(average(std::min(m_stepsSeen, kShortTermSteps)));
    }

    double energy = 0.0;
    std::uint64_t count = 0;
    for (std::size_t i = 0; i < m_binCounts.size(); ++i) {
        energy += m_binEnergy[i];
        count += m_binCounts[i];
    }
    if (count == 0) {
        return result;
    }
    const double relativeGate = loudnessOfEnergy(energy / static_cast<double>(count)) + kRelativeGate;
    energy = 0.0;
    count = 0;
    for (std::size_t i = 0; i < m_binCounts.size(); ++i) {
        // A bin counts when its blocks are above the relative gate (its lower edge, so
        // blocks just under the gate may count: 0.1 LU at most).
        const double binTop = kAbsoluteGate + static_cast<double>(i + 1) * kBinWidth;
        if (binTop > relativeGate) {
            energy += m_binEnergy[i];
            count += m_binCounts[i];
        }
    }
    if (count > 0) {
        result.integrated = loudnessOfEnergy(energy / static_cast<double>(count));
    }
    return result;
}

void LoudnessMeter::resetIntegrated()
{
    std::fill(m_binCounts.begin(), m_binCounts.end(), 0);
    std::fill(m_binEnergy.begin(), m_binEnergy.end(), 0.0);
}

} // namespace fusion::audio
