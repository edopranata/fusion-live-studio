#include "output/drop_monitor.h"

#include <gtest/gtest.h>

using fusion::output::DropMonitor;

TEST(DropMonitor, QuietWithoutLostFrames)
{
    DropMonitor monitor;
    EXPECT_FALSE(monitor.update({{"Recording", 0}, {"Stream", 0}}, 0));
    EXPECT_FALSE(monitor.update({{"Recording", 0}, {"Stream", 0}}, 1000));
    EXPECT_FALSE(monitor.dropping());
    EXPECT_TRUE(monitor.droppingOutputs().isEmpty());
}

TEST(DropMonitor, WarnsWhileFramesAreLostAndForAWhileAfter)
{
    DropMonitor monitor;
    monitor.update({{"Recording", 0}, {"Stream", 0}}, 0);
    EXPECT_TRUE(monitor.update({{"Recording", 30}, {"Stream", 0}}, 1000));
    EXPECT_TRUE(monitor.dropping());
    EXPECT_EQ(monitor.droppingOutputs(), QStringList{"Recording"});
    EXPECT_TRUE(monitor.update({{"Recording", 30}, {"Stream", 5}}, 2000));
    EXPECT_EQ(monitor.droppingOutputs(), (QStringList{"Recording", "Stream"}));
    EXPECT_EQ(monitor.lostInEpisode(), 35U);

    // No new losses: the recording's warning ends first, then the stream's.
    EXPECT_FALSE(monitor.update({{"Recording", 30}, {"Stream", 5}}, 1000 + DropMonitor::kHoldMs - 1));
    EXPECT_TRUE(monitor.update({{"Recording", 30}, {"Stream", 5}}, 1000 + DropMonitor::kHoldMs));
    EXPECT_EQ(monitor.droppingOutputs(), QStringList{"Stream"});
    EXPECT_TRUE(monitor.update({{"Recording", 30}, {"Stream", 5}}, 2000 + DropMonitor::kHoldMs));
    EXPECT_FALSE(monitor.dropping());
    EXPECT_EQ(monitor.lostInEpisode(), 35U) << "kept for the log line after the episode";
}

TEST(DropMonitor, NewRecordingCountsFromZeroAgain)
{
    DropMonitor monitor;
    monitor.update({{"Recording", 400}}, 0); // first sight: earlier losses count once
    EXPECT_TRUE(monitor.dropping());
    monitor.update({{"Recording", 400}}, DropMonitor::kHoldMs);
    EXPECT_FALSE(monitor.dropping());
    EXPECT_FALSE(monitor.update({{"Recording", 0}}, DropMonitor::kHoldMs + 1000)) << "counter restarted";
    EXPECT_TRUE(monitor.update({{"Recording", 3}}, DropMonitor::kHoldMs + 2000));
    EXPECT_EQ(monitor.lostInEpisode(), 3U);
}
