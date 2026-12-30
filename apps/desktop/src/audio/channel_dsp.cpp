#include "audio/channel_dsp.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace fusion::audio {

namespace {

constexpr double kTiny = 1e-12;

double toDb(double amplitude)
{
    return 20.0 * std::log10(std::max(amplitude, kTiny));
}

double fromDb(double decibels)
{
    return std::pow(10.0, decibels / 20.0);
}

} // namespace

double smoothingCoefficient(int sampleRate, double milliseconds)
{
    if (sampleRate <= 0 || milliseconds <= 0.0) {
        return 0.0;
    }
    return std::exp(-1.0 / (static_cast<double>(sampleRate) * milliseconds / 1000.0));
}

// ---------------------------------------------------------------------------------- Biquad

void Biquad::set(double b0, double b1, double b2, double a0, double a1, double a2)
{
    m_b0 = b0 / a0;
    m_b1 = b1 / a0;
    m_b2 = b2 / a0;
    m_a1 = a1 / a0;
    m_a2 = a2 / a0;
}

void Biquad::setIdentity()
{
    set(1.0, 0.0, 0.0, 1.0, 0.0, 0.0);
}

void Biquad::reset()
{
    m_z1 = {};
    m_z2 = {};
}

void Biquad::setLowShelf(double sampleRate, double frequency, double gainDb)
{
    const double a = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * std::numbers::pi * frequency / sampleRate;
    const double cosw = std::cos(w0);
    const double alpha = std::sin(w0) / 2.0 * std::sqrt(2.0); // shelf slope S = 1
    const double sqa = 2.0 * std::sqrt(a) * alpha;
    set(a * ((a + 1) - (a - 1) * cosw + sqa), 2 * a * ((a - 1) - (a + 1) * cosw),
        a * ((a + 1) - (a - 1) * cosw - sqa), (a + 1) + (a - 1) * cosw + sqa,
        -2 * ((a - 1) + (a + 1) * cosw), (a + 1) + (a - 1) * cosw - sqa);
}

void Biquad::setHighShelf(double sampleRate, double frequency, double gainDb)
{
    const double a = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * std::numbers::pi * frequency / sampleRate;
    const double cosw = std::cos(w0);
    const double alpha = std::sin(w0) / 2.0 * std::sqrt(2.0);
    const double sqa = 2.0 * std::sqrt(a) * alpha;
    set(a * ((a + 1) + (a - 1) * cosw + sqa), -2 * a * ((a - 1) + (a + 1) * cosw),
        a * ((a + 1) + (a - 1) * cosw - sqa), (a + 1) - (a - 1) * cosw + sqa,
        2 * ((a - 1) - (a + 1) * cosw), (a + 1) - (a - 1) * cosw - sqa);
}

void Biquad::setPeak(double sampleRate, double frequency, double gainDb, double q)
{
    const double a = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * std::numbers::pi * frequency / sampleRate;
    const double alpha = std::sin(w0) / (2.0 * q);
    const double cosw = std::cos(w0);
    set(1 + alpha * a, -2 * cosw, 1 - alpha * a, 1 + alpha / a, -2 * cosw, 1 - alpha / a);
}

float Biquad::process(float x, std::size_t side)
{
    // Transposed direct form II.
    const double in = x;
    const double out = m_b0 * in + m_z1[side];
    m_z1[side] = m_b1 * in - m_a1 * out + m_z2[side];
    m_z2[side] = m_b2 * in - m_a2 * out;
    return static_cast<float>(out);
}

double Biquad::magnitudeDb(double sampleRate, double frequency) const
{
    const double w = 2.0 * std::numbers::pi * frequency / sampleRate;
    const std::complex<double> z1 = std::polar(1.0, -w);
    const std::complex<double> z2 = z1 * z1;
    const std::complex<double> h = (m_b0 + m_b1 * z1 + m_b2 * z2) / (1.0 + m_a1 * z1 + m_a2 * z2);
    return toDb(std::abs(h));
}

// ------------------------------------------------------------------------ ChannelProcessor

void ChannelProcessor::configure(int sampleRate, const application::ChannelAudio& audio)
{
    const bool rateChanged = sampleRate != m_sampleRate;
    m_sampleRate = sampleRate;
    m_settings = audio;
    if (sampleRate <= 0) {
        return;
    }
    const double rate = sampleRate;
    if (audio.eq.enabled) {
        m_eq[0].setLowShelf(rate, kEqLowHz, audio.eq.lowDb);
        m_eq[1].setPeak(rate, kEqMidHz, audio.eq.midDb, kEqMidQ);
        m_eq[2].setHighShelf(rate, kEqHighHz, audio.eq.highDb);
    } else {
        for (Biquad& band : m_eq) {
            band.setIdentity();
            band.reset();
        }
    }
    if (rateChanged) {
        for (Biquad& band : m_eq) {
            band.reset();
        }
    }
    m_gateAttack = smoothingCoefficient(sampleRate, kGateAttackMs);
    m_gateRelease = smoothingCoefficient(sampleRate, kGateReleaseMs);
    m_gateHold = rate * kGateHoldMs / 1000.0;
    m_compAttack = smoothingCoefficient(sampleRate, kCompressorAttackMs);
    m_compRelease = smoothingCoefficient(sampleRate, kCompressorReleaseMs);
    if (!audio.gate.enabled) {
        m_gateGain = 1.0;
        m_gateGainDb = 0.0;
    }
    if (!audio.compressor.enabled) {
        m_reductionDb = 0.0;
    }
    // Balance: the far side is attenuated, the near side stays at unity.
    const double pan = std::clamp(audio.pan, -1.0, 1.0);
    m_balance = {static_cast<float>(std::min(1.0, 1.0 - pan)),
                 static_cast<float>(std::min(1.0, 1.0 + pan))};
}

bool ChannelProcessor::active() const
{
    return m_settings.channels != application::InputChannels::Stereo || m_settings.eq.enabled ||
           m_settings.compressor.enabled || m_settings.gate.enabled || m_settings.pan != 0.0;
}

void ChannelProcessor::process(float* samples, std::size_t frames)
{
    if (m_sampleRate <= 0 || !active()) {
        return;
    }
    const auto& gate = m_settings.gate;
    const auto& comp = m_settings.compressor;
    const double gateThreshold = fromDb(gate.thresholdDb);
    const double slope = comp.enabled ? 1.0 - 1.0 / comp.ratio : 0.0;
    const double makeup = comp.enabled ? fromDb(comp.makeupDb) : 1.0;

    for (std::size_t i = 0; i < frames; ++i) {
        float& left = samples[2 * i];
        float& right = samples[2 * i + 1];

        // One side of the input on both sides.
        if (m_settings.channels == application::InputChannels::Left) {
            right = left;
        } else if (m_settings.channels == application::InputChannels::Right) {
            left = right;
        }

        if (gate.enabled) {
            // Smoothed in dB, so closing reaches the floor within a few release times.
            const double peak = std::max(std::fabs(left), std::fabs(right));
            double targetDb = kGateFloorDb;
            if (peak >= gateThreshold) {
                targetDb = 0.0;
                m_gateHoldLeft = m_gateHold;
            } else if (m_gateHoldLeft > 0.0) {
                targetDb = 0.0;
                m_gateHoldLeft -= 1.0;
            }
            const double coefficient = targetDb > m_gateGainDb ? m_gateAttack : m_gateRelease;
            m_gateGainDb = targetDb + coefficient * (m_gateGainDb - targetDb);
            m_gateGain = fromDb(m_gateGainDb);
            left = static_cast<float>(left * m_gateGain);
            right = static_cast<float>(right * m_gateGain);
        }

        if (m_settings.eq.enabled) {
            for (Biquad& band : m_eq) {
                left = band.process(left, 0);
                right = band.process(right, 1);
            }
        }

        if (comp.enabled) {
            const double levelDb = toDb(std::max(std::fabs(left), std::fabs(right)));
            const double over = levelDb - comp.thresholdDb;
            const double target = over > 0.0 ? over * slope : 0.0;
            const double coefficient = target > m_reductionDb ? m_compAttack : m_compRelease;
            m_reductionDb = target + coefficient * (m_reductionDb - target);
            const double gain = fromDb(-m_reductionDb) * makeup;
            left = static_cast<float>(left * gain);
            right = static_cast<float>(right * gain);
        }

        left *= m_balance[0];
        right *= m_balance[1];
    }
}

// --------------------------------------------------------------------------------- Limiter

void Limiter::configure(int sampleRate, double ceilingDb)
{
    m_ceiling = fromDb(ceilingDb);
    m_release = smoothingCoefficient(sampleRate, kReleaseMs);
}

void Limiter::process(float* samples, std::size_t frames)
{
    const float ceiling = static_cast<float>(m_ceiling);
    for (std::size_t i = 0; i < frames; ++i) {
        float& left = samples[2 * i];
        float& right = samples[2 * i + 1];
        const double peak = std::max(std::fabs(left), std::fabs(right));
        // Gain this sample needs to stay at the ceiling.
        const double needed = peak > m_ceiling ? m_ceiling / peak : 1.0;
        if (needed < m_gain) {
            m_gain = needed; // instant attack
        } else {
            m_gain = 1.0 + m_release * (m_gain - 1.0); // release towards unity
            m_gain = std::min(m_gain, needed);
        }
        left = std::clamp(static_cast<float>(left * m_gain), -ceiling, ceiling);
        right = std::clamp(static_cast<float>(right * m_gain), -ceiling, ceiling);
    }
}

double Limiter::gainReductionDb() const
{
    return -toDb(m_gain);
}

} // namespace fusion::audio
