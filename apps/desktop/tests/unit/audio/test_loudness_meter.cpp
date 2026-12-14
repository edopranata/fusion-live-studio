#include "audio/loudness_meter.h"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <vector>

using namespace fusion::audio;

namespace {

constexpr int kRate = 48000;

// Stereo sine at a peak level in dBFS, in both channels (or only the left one).
std::vector<float> sine(double frequency, double peakDb, double seconds, bool leftOnly = false)
{
    const auto frames = static_cast<std::size_t>(seconds * kRate);
    const double amplitude = std::pow(10.0, peakDb / 20.0);
    std::vector<float> samples(2 * frames);
    for (std::size_t i = 0; i < frames; ++i) {
        const auto value = static_cast<float>(amplitude * std::sin(2.0 * std::numbers::pi * frequency * i / kRate));
        samples[2 * i] = value;
        samples[2 * i + 1] = leftOnly ? 0.0f : value;
    }
    return samples;
}

void feed(LoudnessMeter& meter, const std::vector<float>& samples)
{
    // In blocks of 10 ms, as the audio engine delivers them.
    const std::size_t block = 2 * kRate / 100;
    for (std::size_t i = 0; i < samples.size(); i += block) {
        meter.process(samples.data() + i, std::min(block, samples.size() - i) / 2);
    }
}

} // namespace

// EBU Tech 3341, test 1: stereo 1 kHz sine at −23 dBFS reads −23.0 LUFS (±0.1).
TEST(LoudnessMeter, SineAtMinus23ReadsMinus23)
{
    LoudnessMeter meter(kRate);
    feed(meter, sine(1000.0, -23.0, 20.0));
    const Loudness loudness = meter.loudness();
    EXPECT_NEAR(loudness.momentary, -23.0, 0.1);
    EXPECT_NEAR(loudness.shortTerm, -23.0, 0.1);
    EXPECT_NEAR(loudness.integrated, -23.0, 0.1);
}

// BS.1770: a 1 kHz sine at 0 dBFS in one channel is −3.01 LUFS; other sample rates agree.
TEST(LoudnessMeter, OneChannelAndOtherSampleRates)
{
    LoudnessMeter meter(kRate);
    feed(meter, sine(1000.0, 0.0, 3.0, true));
    EXPECT_NEAR(meter.loudness().shortTerm, -3.01, 0.1);

    LoudnessMeter meter44(44100);
    const double amplitude = std::pow(10.0, -23.0 / 20.0);
    std::vector<float> samples(2 * 44100 * 5);
    for (std::size_t i = 0; i < samples.size() / 2; ++i) {
        samples[2 * i] = samples[2 * i + 1] =
            static_cast<float>(amplitude * std::sin(2.0 * std::numbers::pi * 1000.0 * i / 44100));
    }
    meter44.process(samples.data(), samples.size() / 2);
    EXPECT_NEAR(meter44.loudness().integrated, -23.0, 0.1);
}

// EBU Tech 3341, test 3 (shape): −36, −23, −36 LUFS for 10, 60 and 10 s gives −23 integrated:
// the quiet parts are below the relative gate. Silence is below the absolute gate.
TEST(LoudnessMeter, GatingKeepsQuietPartsOut)
{
    LoudnessMeter meter(kRate);
    feed(meter, sine(1000.0, -36.0, 10.0));
    feed(meter, sine(1000.0, -23.0, 60.0));
    feed(meter, sine(1000.0, -36.0, 10.0));
    feed(meter, std::vector<float>(2 * kRate * 20, 0.0f));
    const Loudness loudness = meter.loudness();
    EXPECT_NEAR(loudness.integrated, -23.0, 0.1);
    EXPECT_EQ(loudness.momentary, Loudness::kSilence);
    EXPECT_EQ(loudness.shortTerm, Loudness::kSilence);
}

TEST(LoudnessMeter, MomentaryFollowsWithin400MsAndResetStartsIntegratedAgain)
{
    LoudnessMeter meter(kRate);
    EXPECT_EQ(meter.loudness(), Loudness{}) << "nothing measured yet";
    feed(meter, sine(1000.0, -14.0, 5.0));
    EXPECT_NEAR(meter.loudness().integrated, -14.0, 0.1);

    feed(meter, sine(1000.0, -30.0, 0.4));
    const Loudness after = meter.loudness();
    EXPECT_NEAR(after.momentary, -30.0, 0.2);
    EXPECT_GT(after.shortTerm, -20.0) << "3 s window still holds the louder part";

    meter.resetIntegrated();
    EXPECT_EQ(meter.loudness().integrated, Loudness::kSilence);
    feed(meter, sine(1000.0, -30.0, 3.0));
    EXPECT_NEAR(meter.loudness().integrated, -30.0, 0.2);
}
