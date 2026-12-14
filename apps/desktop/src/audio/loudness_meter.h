#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <vector>

namespace fusion::audio {

// Loudness of a stereo signal in LUFS (−∞ for silence), as ITU-R BS.1770-4 and EBU R128
// measure it: momentary (last 400 ms), short-term (last 3 s) and integrated (since the
// last reset, gated: blocks below −70 LUFS and blocks more than 10 LU below the ungated
// level do not count, so pauses do not pull it down).
struct Loudness {
    static constexpr double kSilence = -std::numeric_limits<double>::infinity();
    double momentary = kSilence;
    double shortTerm = kSilence;
    double integrated = kSilence;

    bool operator==(const Loudness&) const = default;
};

// Measures interleaved stereo F32 samples. Not thread-safe: the caller serialises
// process() and the readings. Integrated loudness keeps a histogram (0.1 LU bins), so it
// costs the same after hours as after seconds.
class LoudnessMeter {
public:
    explicit LoudnessMeter(int sampleRate);

    [[nodiscard]] int sampleRate() const { return m_sampleRate; }

    void process(const float* interleaved, std::size_t frames);
    [[nodiscard]] Loudness loudness() const;
    // Starts the integrated loudness again (momentary and short-term go on).
    void resetIntegrated();

    static constexpr double kAbsoluteGate = -70.0;
    static constexpr double kRelativeGate = -10.0;

private:
    struct Biquad {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        std::array<double, 2> z1{}; // per channel
        std::array<double, 2> z2{};
        double run(double x, int channel);
    };

    void endStep();

    int m_sampleRate;
    std::size_t m_stepFrames;    // 100 ms
    Biquad m_shelf;              // K-weighting stage 1: high shelf
    Biquad m_highPass;           // stage 2: high pass (RLB)
    double m_stepSum = 0.0;      // sum of both channels' squares in the current step
    std::size_t m_stepCount = 0; // frames in the current step

    static constexpr std::size_t kShortTermSteps = 30; // 3 s
    static constexpr std::size_t kMomentarySteps = 4;  // 400 ms
    std::array<double, kShortTermSteps> m_steps{};     // mean square of each step, ring
    std::size_t m_stepIndex = 0;
    std::size_t m_stepsSeen = 0;

    // Integrated: 400 ms blocks every 100 ms, above the absolute gate, by loudness.
    static constexpr double kBinWidth = 0.1;
    static constexpr double kTopLoudness = 10.0;
    std::vector<std::uint32_t> m_binCounts;
    std::vector<double> m_binEnergy;
};

// LUFS of a mean square (sum over the channels), −∞ for 0.
[[nodiscard]] double loudnessOfEnergy(double energy);

} // namespace fusion::audio
