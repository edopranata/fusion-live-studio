#include "gstreamer/gst_runtime.h"
#include "gstreamer/gst_utils.h"

#include <gst/app/gstappsink.h>
#include <gst/gst.h>

#include <gtest/gtest.h>

using namespace fusion;

namespace {
constexpr long long kMs = 1'000'000;
}

// A live source's samples reach a sink right after they were made: the lag of the timing log
// lies between zero and a few frames. Sound is counted from the end of its block.
TEST(SampleLag, LiveSamplesArriveSoonAfterTheirTime)
{
    ASSERT_TRUE(media::initializeGStreamer());
    for (const bool sound : {false, true}) {
        GError* error = nullptr;
        GstElement* pipeline = gst_parse_launch(
            sound ? "audiotestsrc is-live=true samplesperbuffer=480 ! audio/x-raw,rate=48000 ! appsink name=sink sync=false"
                  : "videotestsrc is-live=true ! video/x-raw,width=160,height=90,framerate=30/1 ! appsink name=sink sync=false",
            &error);
        ASSERT_EQ(error, nullptr);
        GstElement* sink = gst_bin_get_by_name(GST_BIN(pipeline), "sink");
        ASSERT_NE(gst_element_set_state(pipeline, GST_STATE_PLAYING), GST_STATE_CHANGE_FAILURE);
        for (int i = 0; i < 10; ++i) {
            GstSample* sample = gst_app_sink_try_pull_sample(GST_APP_SINK(sink), 2 * GST_SECOND);
            ASSERT_NE(sample, nullptr);
            const auto lag = media::sampleLag(sink, sample, sound);
            gst_sample_unref(sample);
            ASSERT_TRUE(lag.has_value());
            // audiotestsrc hands a block on when its start is due (a microphone when its end
            // was captured): up to one block (10 ms) early here.
            EXPECT_GE(lag->lagNs, (sound ? -15 : -5) * kMs) << (sound ? "sound" : "pictures");
            // Within a second: the test checks the sign and the unit, not the speed (on a busy
            // CI runner pictures came up to 155 ms late, 2026-12-24).
            EXPECT_LT(lag->lagNs, 1000 * kMs) << (sound ? "sound" : "pictures");
            EXPECT_GT(lag->nowNs, 0);
        }
        gst_element_set_state(pipeline, GST_STATE_NULL);
        gst_object_unref(sink);
        gst_object_unref(pipeline);
    }
}
