#pragma once

#include "application/audio_settings.h"

#include <array>
#include <cstddef>

namespace fusion::audio {

// Audio processing of the mixer (Milestone 7c) on interleaved stereo float samples. The
// processors run on the audio streaming threads: process() never allocates, locks or
// blocks. configure() recomputes coefficients and keeps the filter state, so parameter
// changes do not click. Not thread-safe: one thread per instance.

// Second-order IIR filter (RBJ audio EQ cookbook), one state per stereo side.
class Biquad {
public:
    void setLowShelf(double sampleRate, double frequency, double gainDb);
    void setPeak(double sampleRate, double frequency, double gainDb, double q);
    void setHighShelf(double sampleRate, double frequency, double gainDb);
    void setIdentity();
    void reset();
    [[nodiscard]] float process(float x, std::size_t side);
    // Magnitude response at a frequency (tests).
    [[nodiscard]] double magnitudeDb(double sampleRate, double frequency) const;

private:
    void set(double b0, double b1, double b2, double a0, double a1, double a2);

    double m_b0 = 1.0, m_b1 = 0.0, m_b2 = 0.0, m_a1 = 0.0, m_a2 = 0.0;
    std::array<double, 2> m_z1{}, m_z2{};
};

// Input channels (stereo, left or right only) → gate → 3-band EQ → compressor → balance
// (pan) of one channel.
class ChannelProcessor {
public:
    static constexpr double kEqLowHz = 120.0;
    static constexpr double kEqMidHz = 1000.0;
    static constexpr double kEqMidQ = 0.7;
    static constexpr double kEqHighHz = 8000.0;
    static constexpr double kGateFloorDb = -80.0;
    static constexpr double kGateAttackMs = 1.0;
    static constexpr double kGateHoldMs = 100.0;
    static constexpr double kGateReleaseMs = 150.0;
    static constexpr double kCompressorAttackMs = 10.0;
    static constexpr double kCompressorReleaseMs = 150.0;

    // Uses the channels, pan, eq, compressor and gate fields of audio.
    void configure(int sampleRate, const application::ChannelAudio& audio);
    void process(float* interleavedStereo, std::size_t frames);
    // True when process() changes the signal (one side only, any filter on, or pan off
    // centre).
    [[nodiscard]] bool active() const;
    // Current compressor gain reduction (dB, ≥ 0) and whether the gate is closed.
    [[nodiscard]] double gainReductionDb() const { return m_reductionDb; }
    [[nodiscard]] bool gateClosed() const { return m_gateGain < 0.5; }

private:
    int m_sampleRate = 0;
    application::ChannelAudio m_settings;
    std::array<Biquad, 3> m_eq;
    // Gate
    double m_gateGain = 1.0;
    double m_gateGainDb = 0.0;
    double m_gateHoldLeft = 0.0; // samples
    double m_gateAttack = 0.0, m_gateRelease = 0.0, m_gateHold = 0.0;
    // Compressor
    double m_reductionDb = 0.0;
    double m_compAttack = 0.0, m_compRelease = 0.0;
    // Balance
    std::array<float, 2> m_balance{1.0F, 1.0F};
};

// Peak limiter of a bus: keeps the output at or below the ceiling (instant attack,
// 100 ms release, hard clip at the ceiling for what the attack lets through).
class Limiter {
public:
    static constexpr double kReleaseMs = 100.0;

    void configure(int sampleRate, double ceilingDb = application::kLimiterCeilingDb);
    void reset() { m_gain = 1.0; }
    void process(float* interleavedStereo, std::size_t frames);
    [[nodiscard]] double gainReductionDb() const;

private:
    double m_ceiling = 1.0;
    double m_release = 0.0;
    double m_gain = 1.0;
};

// One-pole smoothing coefficient for a time constant in milliseconds.
[[nodiscard]] double smoothingCoefficient(int sampleRate, double milliseconds);

} // namespace fusion::audio
