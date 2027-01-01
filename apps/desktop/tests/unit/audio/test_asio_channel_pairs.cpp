#include "audio/asio_channel_pairs.h"

#include <gtest/gtest.h>

using namespace fusion::audio;

// The inputs and outputs of a Maono P2's ASIO driver, as it names them (2026-12-31).
TEST(AsioChannelPairs, ASoundCardsChannelsGoInPairs)
{
    const QStringList inputs{QStringLiteral("In 1"),         QStringLiteral("In 2"),
                             QStringLiteral("Playback 1"),   QStringLiteral("Playback 2"),
                             QStringLiteral("Playback 3"),   QStringLiteral("Playback 4"),
                             QStringLiteral("Playback 5"),   QStringLiteral("Playback 6"),
                             QStringLiteral("OTG Input 1"),  QStringLiteral("OTG Input 2")};
    const std::vector<AsioChannelPair> expected{
        {0, 2, QStringLiteral("In 1/2")},         {2, 2, QStringLiteral("Playback 1/2")},
        {4, 2, QStringLiteral("Playback 3/4")},   {6, 2, QStringLiteral("Playback 5/6")},
        {8, 2, QStringLiteral("OTG Input 1/2")}};
    EXPECT_EQ(asioChannelPairs(inputs), expected);

    const std::vector<AsioChannelPair> outputs = asioChannelPairs(
        {QStringLiteral("HP Out 1"), QStringLiteral("HP Out 2"), QStringLiteral("Stream Out 1"),
         QStringLiteral("Stream Out 2")});
    ASSERT_EQ(outputs.size(), 2U);
    EXPECT_EQ(outputs[0].label, QStringLiteral("HP Out 1/2"));
    EXPECT_EQ(outputs[1].label, QStringLiteral("Stream Out 1/2"));
    EXPECT_EQ(asioChannelList(outputs[1]), QStringLiteral("2,3"));
}

TEST(AsioChannelPairs, OtherNamesAreJoinedAndAnOddChannelStandsAlone)
{
    EXPECT_EQ(asioPairLabel(QStringLiteral("Left"), QStringLiteral("Right"), 0), QStringLiteral("Left + Right"));
    // Numbers that do not follow each other, or different beginnings.
    EXPECT_EQ(asioPairLabel(QStringLiteral("Mic 1"), QStringLiteral("Mic 3"), 0), QStringLiteral("Mic 1 + Mic 3"));
    EXPECT_EQ(asioPairLabel(QStringLiteral("Mic 1"), QStringLiteral("Line 2"), 0), QStringLiteral("Mic 1 + Line 2"));
    EXPECT_EQ(asioPairLabel(QString(), QString(), 4), QStringLiteral("Channels 5/6"));
    EXPECT_EQ(asioPairLabel(QStringLiteral("SPDIF L"), QString(), 2), QStringLiteral("SPDIF L"));

    const std::vector<AsioChannelPair> pairs =
        asioChannelPairs({QStringLiteral("Analog 1"), QStringLiteral("Analog 2"), QStringLiteral("Loopback")});
    ASSERT_EQ(pairs.size(), 2U);
    EXPECT_EQ(pairs[1], (AsioChannelPair{2, 1, QStringLiteral("Loopback")}));
    EXPECT_EQ(asioChannelList(pairs[1]), QStringLiteral("2"));
    EXPECT_EQ(asioChannelPairs({QString()})[0].label, QStringLiteral("Channel 1"));
    EXPECT_TRUE(asioChannelPairs({}).empty());
}
