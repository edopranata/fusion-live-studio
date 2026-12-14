#include "audio/aac_rtp_timestamps.h"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>

using fusion::audio::AacRtpLayout;
using fusion::audio::AacRtpTimestamps;
using fusion::audio::aacFrameLength;

namespace {

// Payload of an AAC-hbr packet with `frames` AU headers of 16 bits each (and no data).
std::array<std::uint8_t, 2> headers(int frames)
{
    const int bits = 16 * frames;
    return {static_cast<std::uint8_t>(bits >> 8), static_cast<std::uint8_t>(bits & 0xff)};
}

} // namespace

TEST(AacRtpTimestamps, FrameLengthFromTheConfig)
{
    EXPECT_EQ(aacFrameLength(QStringLiteral("1190")), 1024); // AAC-LC, 48 kHz, stereo
    EXPECT_EQ(aacFrameLength(QStringLiteral("1188")), 1024); // AAC-LC, 48 kHz, mono
    EXPECT_EQ(aacFrameLength(QStringLiteral("1194")), 960);  // frame length flag
    EXPECT_EQ(aacFrameLength(QStringLiteral("2B11")), 2048); // HE-AAC
    EXPECT_EQ(aacFrameLength(QString()), 1024);
    EXPECT_EQ(aacFrameLength(QStringLiteral("zz")), 1024);
}

TEST(AacRtpTimestamps, FramesAreCountedFromTheAuHeaders)
{
    const AacRtpTimestamps fixer;
    for (int frames : {1, 2, 5}) {
        const auto payload = headers(frames);
        EXPECT_EQ(fixer.frameCount(payload.data(), payload.size()), frames);
    }
}

TEST(AacRtpTimestamps, TimestampsOnA20MsGridFollowTheFrames)
{
    // 48 kHz, 1024 samples per frame (21.33 ms), stamped on a 20 ms (960) grid.
    AacRtpTimestamps fixer;
    const auto payload = headers(1);
    const std::uint32_t start = 4'294'960'000U; // wraps around during the test
    for (std::uint32_t i = 0; i < 200; ++i) {
        const std::uint32_t exact = start + i * 1024U;
        const std::uint32_t rounded = start + (i * 1024U) / 960U * 960U;
        const auto fixed = fixer.fix(static_cast<std::uint16_t>(65500 + i), rounded, payload.data(), payload.size());
        EXPECT_EQ(fixed.value_or(rounded), exact) << i;
    }
    EXPECT_GT(fixer.fixedCount(), 100);
    EXPECT_EQ(fixer.resyncCount(), 0);
}

TEST(AacRtpTimestamps, CorrectStreamsAreLeftAlone)
{
    AacRtpTimestamps fixer;
    const auto payload = headers(2);
    for (std::uint32_t i = 0; i < 50; ++i) {
        EXPECT_FALSE(fixer.fix(static_cast<std::uint16_t>(i), 1000U + i * 2048U, payload.data(), payload.size()));
    }
    EXPECT_EQ(fixer.fixedCount(), 0);
}

TEST(AacRtpTimestamps, AfterLostPacketsOrABigJumpTheCamerasTimeIsTaken)
{
    AacRtpTimestamps fixer(AacRtpLayout{});
    const auto payload = headers(1);
    fixer.fix(1, 0, payload.data(), payload.size());
    fixer.fix(2, 960, payload.data(), payload.size()); // fixed to 1024
    // Packet 3 lost: packet 4 keeps its own time.
    EXPECT_FALSE(fixer.fix(4, 3000, payload.data(), payload.size()));
    // Following on, but the camera jumped by a second: its time again.
    EXPECT_FALSE(fixer.fix(5, 3000 + 48000, payload.data(), payload.size()));
    EXPECT_EQ(fixer.fix(6, 3000 + 48000 + 960, payload.data(), payload.size()), 3000U + 48000U + 1024U);
    EXPECT_EQ(fixer.resyncCount(), 2);
}
