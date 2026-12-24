#include "output/timestamp_mapper.h"

#include <gtest/gtest.h>

#include <optional>

using fusion::output::TimestampMapper;

namespace {
constexpr std::int64_t kMs = 1'000'000;
}

TEST(TimestampMapper, AnchorsFirstBufferAtArrivalAndKeepsSourceSpacing)
{
    TimestampMapper mapper;
    EXPECT_EQ(mapper.map(5000 * kMs, 100 * kMs, 10 * kMs), 100 * kMs);
    // Arrival jitter does not reach the output.
    EXPECT_EQ(mapper.map(5010 * kMs, 113 * kMs, 10 * kMs), 110 * kMs);
    EXPECT_EQ(mapper.map(5020 * kMs, 118 * kMs, 10 * kMs), 120 * kMs);
    EXPECT_EQ(mapper.reanchorCount(), 0);
}

TEST(TimestampMapper, ReanchorsWhenTheSourceRestarts)
{
    TimestampMapper mapper(100 * kMs);
    ASSERT_TRUE(mapper.map(5000 * kMs, 100 * kMs, 10 * kMs));
    ASSERT_TRUE(mapper.map(5010 * kMs, 110 * kMs, 10 * kMs));
    // The source pipeline restarted: its timestamps begin again near zero.
    EXPECT_EQ(mapper.map(0, 400 * kMs, 10 * kMs), 400 * kMs);
    EXPECT_EQ(mapper.map(10 * kMs, 411 * kMs, 10 * kMs), 410 * kMs);
    EXPECT_EQ(mapper.reanchorCount(), 1);
}

// The audio engine was rebuilt for another output device: its timestamps begin again, and
// its first buffers arrive 60 ms later than the ones after them. The mapping comes back to
// the shortest delay after half a second, not after a whole window of late sound.
TEST(TimestampMapper, SettlesSoonAfterTheSourceRestarts)
{
    TimestampMapper mapper;
    std::int64_t arrival = 1000 * kMs;
    for (int i = 0; i < 300; ++i, arrival += 10 * kMs) { // 3 s, then the source restarts
        ASSERT_TRUE(mapper.map(5000 * kMs + i * 10 * kMs, arrival, 10 * kMs));
    }
    const std::int64_t restart = arrival + 50 * kMs; // the rebuild takes 50 ms
    std::optional<std::int64_t> settledAt;
    for (int i = 0; i < 200; ++i) {
        // The first buffers come 60 ms late and catch up within 100 ms.
        const std::int64_t late = i < 10 ? (60 - i * 6) * kMs : 0;
        const auto mapped = mapper.map(i * 10 * kMs, restart + i * 10 * kMs + late, 10 * kMs);
        if (i == 0) {
            ASSERT_EQ(mapped, restart + 60 * kMs); // anchored at the late arrival
        }
        if (!settledAt && mapper.resyncCount() > 0) {
            settledAt = i * 10 * kMs;
        }
    }
    EXPECT_EQ(mapper.reanchorCount(), 1);
    EXPECT_EQ(mapper.resyncCount(), 1);
    ASSERT_TRUE(settledAt);
    EXPECT_GE(*settledAt, 500 * kMs);
    EXPECT_LT(*settledAt, 600 * kMs);
    // Back on the arrival of a buffer that is on time.
    EXPECT_EQ(mapper.offset(), restart);
}

TEST(TimestampMapper, NeverGoesBackwards)
{
    TimestampMapper mapper;
    ASSERT_EQ(mapper.map(0, 100 * kMs, 10 * kMs), 100 * kMs);
    // Overlaps the previous buffer by 2 ms: moved behind it.
    EXPECT_EQ(mapper.map(8 * kMs, 108 * kMs, 10 * kMs), 110 * kMs);
    // The same buffer again (fully overlapping): dropped.
    EXPECT_FALSE(mapper.map(8 * kMs, 109 * kMs, 10 * kMs).has_value());
    EXPECT_EQ(mapper.map(20 * kMs, 121 * kMs, 10 * kMs), 122 * kMs);
}

TEST(TimestampMapper, ResetStartsOver)
{
    TimestampMapper mapper;
    ASSERT_TRUE(mapper.map(0, 100 * kMs, 10 * kMs));
    mapper.reset();
    EXPECT_EQ(mapper.map(900 * kMs, 50 * kMs, 10 * kMs), 50 * kMs);
}

TEST(TimestampMapper, ArrivalJitterCausesNoResync)
{
    TimestampMapper mapper;
    for (int i = 0; i < 600; ++i) { // 10 s at 60 fps, arriving 0–9 ms late
        ASSERT_TRUE(mapper.map(i * 16 * kMs, 1000 * kMs + i * 16 * kMs + (i * 7 % 10) * kMs, 16 * kMs));
    }
    EXPECT_EQ(mapper.resyncCount(), 0);
    EXPECT_EQ(mapper.reanchorCount(), 0);
}

TEST(TimestampMapper, ReturnsToTheShortestDelayAfterAnOverload)
{
    TimestampMapper mapper;
    std::int64_t source = 0;
    std::int64_t last = 0;
    const auto push = [&](std::int64_t lateMs) {
        const auto mapped = mapper.map(source, 1000 * kMs + source + lateMs * kMs, 10 * kMs);
        source += 10 * kMs;
        if (mapped) {
            EXPECT_GE(*mapped, last) << "never backwards";
            last = *mapped + 10 * kMs;
        }
        return mapped;
    };
    // Overloaded from the start: buffers arrive 90 ms late, the mapping is anchored there.
    for (int i = 0; i < 100; ++i) {
        push(90);
    }
    // The overload ends: buffers arrive on time again; within the window plus a little,
    // the mapping follows.
    for (int i = 0; i < 250; ++i) {
        push(0);
    }
    EXPECT_EQ(mapper.resyncCount(), 1);
    const auto mapped = push(0);
    ASSERT_TRUE(mapped);
    EXPECT_EQ(*mapped, 1000 * kMs + source - 10 * kMs) << "on time again";
}

// The endurance test: the whole application stalled for 100 to 200 ms; sound and picture,
// mapped separately, were anchored again at their late arrival and stayed 45 ms apart.
TEST(TimestampMapper, ABriefStallKeepsTheMapping)
{
    TimestampMapper mapper;
    std::int64_t source = 0;
    const auto push = [&](std::int64_t arrival) {
        const auto mapped = mapper.map(source, arrival, 10 * kMs);
        source += 10 * kMs;
        return mapped;
    };
    for (int i = 0; i < 300; ++i) { // 3 s on time
        const std::int64_t expected = 1000 * kMs + source;
        ASSERT_EQ(push(expected), expected);
    }
    // Stalled for 200 ms: twenty buffers arrive together, then on time again.
    const std::int64_t resumed = 1000 * kMs + source + 200 * kMs;
    for (int i = 0; i < 20; ++i) {
        const std::int64_t expected = 1000 * kMs + source;
        EXPECT_EQ(push(resumed), expected) << "keeps its place on the source's timeline";
    }
    for (int i = 0; i < 400; ++i) {
        const std::int64_t expected = 1000 * kMs + source;
        ASSERT_EQ(push(1000 * kMs + source + (i % 3) * kMs), expected);
    }
    EXPECT_EQ(mapper.reanchorCount(), 0);
    EXPECT_EQ(mapper.resyncCount(), 0);
}

TEST(TimestampMapper, SoundAndPictureStayTogetherThroughAStall)
{
    TimestampMapper audio;
    TimestampMapper video;
    constexpr std::int64_t kFrame = 16'666'667;
    // Sources with different time bases, as the program output and the audio engine have.
    const auto audioPts = [](std::int64_t t) { return 7000 * kMs + t; };
    const auto videoPts = [](std::int64_t t) { return 3000 * kMs + t; };
    std::int64_t audioOffset = 0;
    std::int64_t videoOffset = 0;
    std::int64_t nextAudio = 0;
    std::int64_t nextVideo = 0;
    std::int64_t before = 0; // video minus audio before the stalls
    for (std::int64_t now = 0; now < 8000 * kMs; now += kMs) {
        // Everything stalls from 3000 to 3150 ms, and at 5000 for 100 ms.
        const bool stalled = (now >= 3000 * kMs && now < 3150 * kMs) || (now >= 5000 * kMs && now < 5100 * kMs);
        if (now == 2900 * kMs) {
            before = videoOffset - audioOffset;
        }
        if (stalled) {
            continue;
        }
        while (nextAudio + 10 * kMs <= now) {
            const auto mapped = audio.map(audioPts(nextAudio), 500 * kMs + now, 10 * kMs);
            if (mapped) {
                audioOffset = *mapped - nextAudio;
            }
            nextAudio += 10 * kMs;
        }
        while (nextVideo + kFrame <= now) {
            const auto mapped = video.map(videoPts(nextVideo), 500 * kMs + now + 4 * kMs, kFrame);
            if (mapped) {
                videoOffset = *mapped - nextVideo;
            }
            nextVideo += kFrame;
        }
    }
    EXPECT_NEAR(static_cast<double>(videoOffset - audioOffset), static_cast<double>(before), 1.0 * kMs)
        << "as far apart as before the stalls";
    EXPECT_EQ(audio.reanchorCount() + video.reanchorCount(), 0);
}

TEST(TimestampMapper, MovesForwardWhenEveryBufferOfAWindowIsLate)
{
    TimestampMapper mapper;
    std::int64_t source = 0;
    const auto push = [&](std::int64_t lateMs) {
        const auto mapped = mapper.map(source, 1000 * kMs + source + lateMs * kMs, 10 * kMs);
        source += 10 * kMs;
        return mapped;
    };
    for (int i = 0; i < 300; ++i) {
        ASSERT_TRUE(push(0));
    }
    // From now on every buffer is 150 ms late (the source's clock was held up for good).
    for (int i = 0; i < 250; ++i) {
        push(150);
    }
    EXPECT_EQ(mapper.resyncCount(), 1);
    const auto mapped = push(150);
    ASSERT_TRUE(mapped);
    EXPECT_EQ(*mapped, 1000 * kMs + source - 10 * kMs + 150 * kMs) << "follows the late arrival";
}
