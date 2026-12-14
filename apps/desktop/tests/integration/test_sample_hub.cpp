#include "gstreamer/sample_hub.h"

#include <gst/gst.h>

#include <gtest/gtest.h>

using namespace fusion::media;

TEST(SampleHub, CountsPublishedSamplesPerSource)
{
    SampleHub hub;
    const QUuid first = QUuid::createUuid();
    const QUuid second = QUuid::createUuid();
    GstSample* sample = gst_sample_new(gst_buffer_new(), nullptr, nullptr, nullptr);
    for (int i = 0; i < 3; ++i) {
        hub.publish(first, sample);
    }
    hub.publish(second, sample);
    hub.publish(first, nullptr); // ignored
    hub.forget(first);           // keeps the count

    const QHash<QUuid, quint64> counts = hub.publishCounts();
    EXPECT_EQ(counts.value(first), 3u);
    EXPECT_EQ(counts.value(second), 1u);
    EXPECT_EQ(counts.size(), 2);
    gst_buffer_unref(gst_sample_get_buffer(sample)); // gst_sample_new took its own reference
    gst_sample_unref(sample);
}
