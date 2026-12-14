#include "audio/stream_mixer.h"

#include <gtest/gtest.h>

#include <vector>

using namespace fusion;
using audio::StreamMixer;
using namespace std::chrono_literals;

namespace {

std::vector<float> block(float value, std::size_t frames)
{
    return std::vector<float>(frames * 2, value);
}

} // namespace

TEST(StreamMixer, OneStreamPassesThrough)
{
    StreamMixer mixer;
    const auto t = StreamMixer::Clock::now();
    const auto in = block(0.25F, 1024);
    const auto out = mixer.add(QStringLiteral("main"), in.data(), 1024, t);
    EXPECT_EQ(out, in);
}

TEST(StreamMixer, FollowingStreamIsAddedToTheLeadersNextBlock)
{
    StreamMixer mixer;
    const auto t = StreamMixer::Clock::now();
    const auto lead = block(0.25F, 1024);
    const auto frame = block(0.5F, 512);
    ASSERT_EQ(mixer.add(QStringLiteral("main"), lead.data(), 1024, t).size(), 2048U);
    EXPECT_TRUE(mixer.add(QStringLiteral("iframe"), frame.data(), 512, t + 5ms).empty());

    const auto out = mixer.add(QStringLiteral("main"), lead.data(), 1024, t + 21ms);
    ASSERT_EQ(out.size(), 2048U);
    EXPECT_FLOAT_EQ(out.front(), 0.75F);     // both
    EXPECT_FLOAT_EQ(out[1023], 0.75F);       // last value of the follower's 512 frames
    EXPECT_FLOAT_EQ(out[1024], 0.25F);       // the leader alone after that
    EXPECT_EQ(mixer.streamCount(), 2U);
}

TEST(StreamMixer, QuietLeaderIsDroppedAndTheNextOneLeads)
{
    StreamMixer mixer;
    const auto t = StreamMixer::Clock::now();
    const auto a = block(0.25F, 256);
    const auto b = block(0.5F, 256);
    mixer.add(QStringLiteral("a"), a.data(), 256, t);
    EXPECT_TRUE(mixer.add(QStringLiteral("b"), b.data(), 256, t + 10ms).empty());

    // "a" sends no more: after kQuietAfter "b" leads and sends what it held back first.
    const auto out = mixer.add(QStringLiteral("b"), b.data(), 256, t + 10ms + StreamMixer::kQuietAfter + 1ms);
    EXPECT_EQ(mixer.streamCount(), 1U);
    ASSERT_EQ(out.size(), 1024U);
    EXPECT_FLOAT_EQ(out.front(), 0.5F);
    EXPECT_FLOAT_EQ(out.back(), 0.5F);
}

TEST(StreamMixer, FollowerHoldsAtMostAQuarterSecond)
{
    StreamMixer mixer;
    const auto t = StreamMixer::Clock::now();
    const auto lead = block(0.0F, 128);
    const auto loud = block(1.0F, 4800);
    mixer.add(QStringLiteral("main"), lead.data(), 128, t);
    for (int i = 0; i < 10; ++i) { // 1 s of the follower, the leader silent meanwhile
        mixer.add(QStringLiteral("iframe"), loud.data(), 4800, t + 1ms);
    }
    const auto big = block(0.0F, 24000);
    const auto out = mixer.add(QStringLiteral("main"), big.data(), 24000, t + 2ms);
    ASSERT_EQ(out.size(), 48000U);
    std::size_t mixedFrames = 0;
    for (std::size_t i = 0; i < out.size(); i += 2) {
        mixedFrames += out[i] > 0.5F ? 1 : 0;
    }
    EXPECT_EQ(mixedFrames, StreamMixer::kMaxWaitingFrames);
}
