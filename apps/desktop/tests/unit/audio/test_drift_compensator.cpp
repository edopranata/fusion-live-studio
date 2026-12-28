#include "audio/drift_compensator.h"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <vector>

using fusion::audio::DriftCompensator;

namespace {

constexpr int kRate = 48000;
constexpr std::size_t kBlock = 1024;

// A source whose clock makes `actualRate` frames per second of the reference clock while
// it says kRate: blocks of a 440 Hz tone, stamped with the reference time they belong to,
// with up to ±jitterNs of noise.
struct DriftingSource {
    double actualRate;
    std::int64_t jitterNs = 0;
    double phase = 0.0;
    double sentFrames = 0.0;
    unsigned noise = 12345;

    std::int64_t nextPts()
    {
        noise = noise * 1103515245U + 12345U;
        const std::int64_t jitter =
            jitterNs > 0 ? static_cast<std::int64_t>(noise % (2 * jitterNs)) - jitterNs : 0;
        return static_cast<std::int64_t>(sentFrames / actualRate * 1e9) + jitter;
    }
    std::vector<float> block()
    {
        std::vector<float> samples(2 * kBlock);
        for (std::size_t i = 0; i < kBlock; ++i) {
            const auto value = static_cast<float>(0.5 * std::sin(phase));
            samples[2 * i] = value;
            samples[2 * i + 1] = value;
            phase += 2.0 * std::numbers::pi * 440.0 / kRate;
        }
        sentFrames += kBlock;
        return samples;
    }
};

struct Result {
    double outFrames = 0.0;
    double referenceSeconds = 0.0;
    float largestStep = 0.0F; // largest change between two output samples
};

Result run(DriftingSource& source, DriftCompensator& compensator, double seconds)
{
    Result result;
    float previous = 0.0F;
    bool first = true;
    while (source.sentFrames / source.actualRate < seconds) {
        const std::int64_t pts = source.nextPts();
        const std::vector<float> in = source.block();
        const std::vector<float> out = compensator.process(in.data(), kBlock, kRate, pts);
        for (std::size_t i = 0; i < out.size(); i += 2) {
            if (!first) {
                result.largestStep = std::max(result.largestStep, std::abs(out[i] - previous));
            }
            previous = out[i];
            first = false;
        }
        result.outFrames += static_cast<double>(out.size() / 2);
    }
    result.referenceSeconds = source.sentFrames / source.actualRate;
    return result;
}

// Largest step of the 440 Hz tone at 48 kHz: 0.5 × 2π × 440 / 48000 ≈ 0.029.
constexpr float kToneStep = 0.032F;

} // namespace

TEST(DriftCompensator, WithoutDriftTheSoundPassesUnchanged)
{
    DriftingSource source{kRate};
    DriftCompensator compensator;
    const Result result = run(source, compensator, 10.0);
    EXPECT_NEAR(result.outFrames, source.sentFrames, 2.0);
    EXPECT_NEAR(compensator.ratio(), 1.0, 1e-6);
    EXPECT_LT(result.largestStep, kToneStep);
}

TEST(DriftCompensator, AFastOrSlowClockIsFollowedWithoutJumps)
{
    for (const double drift : {0.005, -0.005, 0.0002}) {
        SCOPED_TRACE(drift);
        DriftingSource source{kRate * (1.0 + drift), 3'000'000}; // ±3 ms timestamp jitter
        DriftCompensator compensator;
        const Result result = run(source, compensator, 60.0);
        // The output fills the reference time (here 1 s = kRate frames), within 10 ms.
        EXPECT_NEAR(result.outFrames, result.referenceSeconds * kRate, 0.010 * kRate);
        EXPECT_NEAR(compensator.ratio(), 1.0 / (1.0 + drift), 0.0003);
        EXPECT_LT(result.largestStep, kToneStep); // no jump in the sound
    }
}

TEST(DriftCompensator, OutputTimestampsAreEvenWhenTheInputsAreNot)
{
    DriftingSource source{kRate * 1.003, 20'000'000}; // ±20 ms jitter
    DriftCompensator compensator;
    std::int64_t expectedNext = -1;
    std::int64_t largestDeviation = 0;
    for (int i = 0; i < 2000; ++i) {
        const std::int64_t pts = source.nextPts();
        const std::vector<float> in = source.block();
        const std::vector<float> out = compensator.process(in.data(), kBlock, kRate, pts);
        if (expectedNext >= 0 && i > 50) {
            largestDeviation = std::max<std::int64_t>(largestDeviation, std::llabs(compensator.outputPtsNs() - expectedNext));
        }
        expectedNext = compensator.outputPtsNs() +
                       static_cast<std::int64_t>(std::llround((out.size() / 2) * 1e9 / kRate));
    }
    EXPECT_LE(largestDeviation, 1); // each block continues the previous one (rounding only)
}

TEST(DriftCompensator, AGapInTheTimestampsStartsAnew)
{
    DriftingSource source{kRate * 1.005};
    DriftCompensator compensator;
    run(source, compensator, 5.0);
    EXPECT_LT(compensator.ratio(), 1.0);

    // The camera stopped for a second: no catching up afterwards, the next block starts anew.
    source.sentFrames += source.actualRate;
    const std::vector<float> in = source.block();
    const std::vector<float> out = compensator.process(in.data(), kBlock, kRate,
                                                       static_cast<std::int64_t>(5.0e9 + 1.0e9));
    EXPECT_DOUBLE_EQ(compensator.ratio(), 1.0);
    EXPECT_NEAR(static_cast<double>(out.size() / 2), kBlock, 1.0);
    EXPECT_EQ(compensator.restarts(), 1);
    EXPECT_EQ(compensator.gaps(), 0);

    // A lost block (21 ms) is a gap, not a restart.
    const auto blockNs = static_cast<std::int64_t>(kBlock * 1e9 / kRate);
    const std::vector<float> next = source.block();
    compensator.process(next.data(), kBlock, kRate, static_cast<std::int64_t>(5.0e9 + 1.0e9) + 2 * blockNs);
    EXPECT_EQ(compensator.gaps(), 1);
    EXPECT_EQ(compensator.restarts(), 1);
    EXPECT_NEAR(static_cast<double>(compensator.gapAheadNs()), static_cast<double>(blockNs), 1e6);
    EXPECT_EQ(compensator.gapBackNs(), 0);
}

TEST(DriftCompensator, CorrectionIsLimited)
{
    DriftingSource source{kRate * 1.10}; // 10 %: no clock, something else
    DriftCompensator compensator;
    run(source, compensator, 20.0);
    EXPECT_NEAR(compensator.ratio(), 1.0 - DriftCompensator::kMaxCorrection, 1e-5);
    EXPECT_NEAR(compensator.clockRatio(), 1.0 - DriftCompensator::kMaxCorrection, 1e-9);
}

namespace {

// Runs blocks of an exact clock through the compensator, stamped by `ptsAt` (seconds of
// sound sent -> timestamp in ns); returns the ratio's range from `fromSeconds` on.
template <typename PtsAt>
std::pair<double, double> ratioRange(DriftCompensator& compensator, double seconds, double fromSeconds, PtsAt ptsAt)
{
    DriftingSource source{kRate};
    double lowest = 2.0;
    double highest = 0.0;
    while (source.sentFrames / kRate < seconds) {
        const double sent = source.sentFrames / kRate;
        const std::vector<float> in = source.block();
        compensator.process(in.data(), kBlock, kRate, ptsAt(sent));
        if (sent >= fromSeconds) {
            lowest = std::min(lowest, compensator.ratio());
            highest = std::max(highest, compensator.ratio());
        }
    }
    return {lowest, highest};
}

// What webrtcbin's jitter buffer does after a hold longer than its latency (seen with a fake
// guest whose packets were held 300 ms every 2.3 s): the timestamps jump ahead 500 ms, then
// slew back 300 ms within a second.
std::int64_t afterHolds(double sent)
{
    const double cycle = 2.3;
    const auto n = static_cast<int>(sent / cycle);
    const double within = sent - n * cycle;
    const double slew = 0.3 * std::min(1.0, within);
    return static_cast<std::int64_t>((sent + n * 0.2 + (n > 0 ? 0.5 - 0.3 : 0.0) - slew) * 1e9);
}

} // namespace

// A jitter buffer slews its timestamps while it learns the sender's clock: 110 ms within the
// first second (webrtcbin, seen with a fake guest). That is no clock 2 % fast: before, the
// compensator measured it so and changed the pitch by 2 % for 8 s at every guest's start.
TEST(DriftCompensator, TimestampsThatSettleAtTheStartAreNoClock)
{
    DriftCompensator compensator;
    const auto [lowest, highest] = ratioRange(compensator, 30.0, 0.0, [](double sent) {
        return static_cast<std::int64_t>((sent - 0.11 * std::min(1.0, sent)) * 1e9);
    });
    EXPECT_GE(lowest, 1.0 - DriftCompensator::kMaxCatchUp - 1e-9);
    EXPECT_LE(highest, 1.0 + DriftCompensator::kMaxCatchUp + 1e-9);
    ASSERT_TRUE(compensator.clockMeasured());
    EXPECT_NEAR(compensator.clockRatio(), 1.0, 0.0005);
}

// Holds longer than the jitter buffer's latency (Wi-Fi): jumps and slews of the timestamps.
// The pitch stays (within the catch-up) and no clock is claimed from them; before, the ratio
// stayed at its 2 % limit and the log said "sound clock: 2.041 %".
TEST(DriftCompensator, HoldsOfTheNetworkAreNoClock)
{
    DriftCompensator compensator;
    const auto [lowest, highest] = ratioRange(compensator, 60.0, 0.0, &afterHolds);
    EXPECT_GE(lowest, 1.0 - DriftCompensator::kMaxCatchUp - 1e-9);
    EXPECT_LE(highest, 1.0 + DriftCompensator::kMaxCatchUp + 1e-9);
    EXPECT_GT(compensator.restarts(), 20);
    EXPECT_NEAR(compensator.clockRatio(), 1.0, 1e-9) << "no 10 s between two jumps: nothing measured";
}

// A restart (the timestamps jumped) keeps the clock measured: the sender's clock is the same.
TEST(DriftCompensator, ARestartKeepsTheMeasuredClock)
{
    DriftingSource source{kRate * 1.005};
    DriftCompensator compensator;
    run(source, compensator, 20.0);
    ASSERT_TRUE(compensator.clockMeasured());
    const double clock = compensator.clockRatio();
    EXPECT_NEAR(clock, 1.0 / 1.005, 0.0003);
    source.sentFrames += source.actualRate;
    const std::vector<float> in = source.block();
    compensator.process(in.data(), kBlock, kRate, static_cast<std::int64_t>(22.0e9));
    EXPECT_EQ(compensator.restarts(), 1);
    EXPECT_DOUBLE_EQ(compensator.ratio(), clock);
}
