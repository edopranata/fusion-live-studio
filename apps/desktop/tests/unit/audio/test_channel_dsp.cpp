#include "audio/channel_dsp.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

using namespace fusion;
using application::ChannelAudio;
using audio::Biquad;
using audio::ChannelProcessor;
using audio::Limiter;

namespace {

constexpr int kRate = 48000;

std::vector<float> sine(double frequency, double amplitude, double seconds)
{
    const auto frames = static_cast<std::size_t>(seconds * kRate);
    std::vector<float> samples(frames * 2);
    for (std::size_t i = 0; i < frames; ++i) {
        const auto value = static_cast<float>(
            amplitude * std::sin(2.0 * std::numbers::pi * frequency * static_cast<double>(i) / kRate));
        samples[2 * i] = value;
        samples[2 * i + 1] = value;
    }
    return samples;
}

std::vector<float> constant(double value, double seconds)
{
    return std::vector<float>(static_cast<std::size_t>(seconds * kRate) * 2,
                              static_cast<float>(value));
}

// Peak (dBFS) of one side over the last part of the buffer (after the filters settled).
double tailPeakDb(const std::vector<float>& samples, std::size_t side, double fromFraction = 0.5)
{
    const std::size_t frames = samples.size() / 2;
    float peak = 0.0F;
    for (auto i = static_cast<std::size_t>(static_cast<double>(frames) * fromFraction); i < frames; ++i) {
        peak = std::max(peak, std::fabs(samples[2 * i + side]));
    }
    return 20.0 * std::log10(std::max(peak, 1e-12F));
}

std::vector<float> run(const ChannelAudio& audio, std::vector<float> samples)
{
    ChannelProcessor processor;
    processor.configure(kRate, audio);
    // Blocks of 10 ms, like the mixer delivers them.
    constexpr std::size_t kBlock = kRate / 100;
    for (std::size_t offset = 0; offset < samples.size() / 2; offset += kBlock) {
        processor.process(samples.data() + 2 * offset,
                          std::min(kBlock, samples.size() / 2 - offset));
    }
    return samples;
}

} // namespace

TEST(ChannelDsp, EqualizerBandsHaveTheirGainAtTheirFrequency)
{
    Biquad low;
    low.setLowShelf(kRate, ChannelProcessor::kEqLowHz, 6.0);
    EXPECT_NEAR(low.magnitudeDb(kRate, 20.0), 6.0, 0.5);
    EXPECT_NEAR(low.magnitudeDb(kRate, 5000.0), 0.0, 0.2);

    Biquad mid;
    mid.setPeak(kRate, ChannelProcessor::kEqMidHz, -9.0, ChannelProcessor::kEqMidQ);
    EXPECT_NEAR(mid.magnitudeDb(kRate, 1000.0), -9.0, 0.01);
    EXPECT_NEAR(mid.magnitudeDb(kRate, 50.0), 0.0, 0.5);
    EXPECT_NEAR(mid.magnitudeDb(kRate, 20000.0), 0.0, 0.5);

    Biquad high;
    high.setHighShelf(kRate, ChannelProcessor::kEqHighHz, 4.0);
    EXPECT_NEAR(high.magnitudeDb(kRate, 20000.0), 4.0, 0.5);
    EXPECT_NEAR(high.magnitudeDb(kRate, 100.0), 0.0, 0.1);
}

TEST(ChannelDsp, EqualizerChangesASineByTheBandGain)
{
    ChannelAudio audio;
    audio.eq = {true, 0.0, 6.0, 0.0};
    const auto out = run(audio, sine(1000.0, 0.25, 0.5));
    EXPECT_NEAR(tailPeakDb(out, 0), 20.0 * std::log10(0.25) + 6.0, 0.3);
}

TEST(ChannelDsp, NeutralSettingsLeaveTheSignalUntouched)
{
    const auto in = sine(440.0, 0.5, 0.2);
    ChannelAudio audio;
    audio.eq = {false, 12.0, 12.0, 12.0}; // disabled: ignored
    const auto out = run(audio, in);
    EXPECT_EQ(out, in);
}

TEST(ChannelDsp, CompressorReducesLevelsAboveTheThresholdByTheRatio)
{
    ChannelAudio audio;
    audio.compressor = {true, -18.0, 4.0, 0.0};
    // −6 dBFS is 12 dB over the threshold: 4:1 leaves 3 dB, so −15 dBFS.
    auto out = run(audio, constant(0.5, 1.0));
    EXPECT_NEAR(tailPeakDb(out, 0), -15.0, 0.2);

    audio.compressor.makeupDb = 6.0;
    out = run(audio, constant(0.5, 1.0));
    EXPECT_NEAR(tailPeakDb(out, 0), -9.0, 0.2);

    // Below the threshold nothing changes.
    audio.compressor.makeupDb = 0.0;
    out = run(audio, constant(0.05, 1.0)); // −26 dBFS
    EXPECT_NEAR(tailPeakDb(out, 0), 20.0 * std::log10(0.05), 0.05);
}

TEST(ChannelDsp, GateClosesBelowTheThresholdAndOpensAbove)
{
    ChannelAudio audio;
    audio.gate = {true, -50.0};
    auto out = run(audio, sine(200.0, std::pow(10.0, -60.0 / 20.0), 1.0)); // −60 dBFS hum
    // Closed: at least 70 dB down after the release (floor −80 dB).
    EXPECT_LT(tailPeakDb(out, 0), -60.0 - 70.0);

    out = run(audio, sine(200.0, 0.1, 1.0)); // −20 dBFS speech level
    EXPECT_NEAR(tailPeakDb(out, 0), -20.0, 0.1);
}

TEST(ChannelDsp, PanAttenuatesTheFarSide)
{
    ChannelAudio audio;
    audio.pan = -1.0;
    auto out = run(audio, constant(0.5, 0.1));
    EXPECT_NEAR(tailPeakDb(out, 0), 20.0 * std::log10(0.5), 1e-4);
    EXPECT_LT(tailPeakDb(out, 1), -200.0);

    audio.pan = 0.5;
    out = run(audio, constant(0.5, 0.1));
    EXPECT_NEAR(tailPeakDb(out, 0), 20.0 * std::log10(0.25), 1e-4);
    EXPECT_NEAR(tailPeakDb(out, 1), 20.0 * std::log10(0.5), 1e-4);
}

// A microphone on the first jack of a stereo sound card: sound on the left, silence on the
// right. Left only plays it on both sides; Right only takes the silent side.
TEST(ChannelDsp, OneInputChannelPlaysOnBothSides)
{
    std::vector<float> microphoneLeft = sine(1000.0, 0.5, 0.1);
    for (std::size_t i = 1; i < microphoneLeft.size(); i += 2) {
        microphoneLeft[i] = 0.0F;
    }
    ChannelAudio audio;
    audio.channels = application::InputChannels::Left;
    ChannelProcessor processor;
    processor.configure(kRate, audio);
    EXPECT_TRUE(processor.active());
    auto out = run(audio, microphoneLeft);
    EXPECT_EQ(out, ([&] {
                  auto both = microphoneLeft;
                  for (std::size_t i = 0; i < both.size(); i += 2) {
                      both[i + 1] = both[i];
                  }
                  return both;
              })());

    audio.channels = application::InputChannels::Right;
    out = run(audio, microphoneLeft);
    EXPECT_LT(tailPeakDb(out, 0, 0.0), -200.0);
    EXPECT_LT(tailPeakDb(out, 1, 0.0), -200.0);

    // Before pan: a left-only microphone panned right is heard on the right.
    audio.channels = application::InputChannels::Left;
    audio.pan = 1.0;
    out = run(audio, microphoneLeft);
    EXPECT_LT(tailPeakDb(out, 0, 0.0), -200.0);
    EXPECT_NEAR(tailPeakDb(out, 1, 0.0), 20.0 * std::log10(0.5), 0.01);
}

TEST(ChannelDsp, LimiterKeepsEverySampleBelowTheCeiling)
{
    Limiter limiter;
    limiter.configure(kRate);
    auto samples = sine(100.0, 2.0, 1.0); // +6 dBFS
    limiter.process(samples.data(), samples.size() / 2);
    const float ceiling = static_cast<float>(std::pow(10.0, application::kLimiterCeilingDb / 20.0));
    EXPECT_LE(*std::max_element(samples.begin(), samples.end()), ceiling);
    EXPECT_GE(*std::min_element(samples.begin(), samples.end()), -ceiling);
    EXPECT_GT(limiter.gainReductionDb(), 5.0);

    // Quiet signals pass unchanged once the limiter has recovered.
    auto quiet = sine(100.0, 0.25, 2.0);
    const auto original = quiet;
    limiter.process(quiet.data(), quiet.size() / 2);
    EXPECT_NEAR(tailPeakDb(quiet, 0), tailPeakDb(original, 0), 0.05);
}
