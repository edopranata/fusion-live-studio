#include "gstreamer/gst_runtime.h"
#include "gstreamer/overlay_picture.h"

#include <gst/gst.h>
#include <gst/video/video-overlay-composition.h>

#include <gtest/gtest.h>

#include <vector>

using namespace fusion;
using media::PixelBox;

namespace {

// width x height pixels of four bytes, rows of stride bytes, all transparent.
struct Picture {
    int width;
    int height;
    int stride;
    std::vector<guint8> bytes;

    Picture(int w, int h, int s) : width(w), height(h), stride(s), bytes(static_cast<std::size_t>(s) * h, 0) {}
    void show(int x, int y, int alphaByte, guint8 alpha = 255)
    {
        bytes[static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(x) * 4 + alphaByte] = alpha;
    }
    [[nodiscard]] PixelBox visible(int alphaByte) const
    {
        return media::visiblePart(bytes.data(), stride, width, height, alphaByte);
    }
};

bool same(const PixelBox& a, const PixelBox& b)
{
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

} // namespace

TEST(OverlayPictureTest, VisiblePartFindsEveryNonTransparentPixel)
{
    for (const int alphaByte : {0, 3}) {
        Picture picture(9, 5, 40); // odd width, rows with padding
        EXPECT_TRUE(picture.visible(alphaByte).isEmpty());
        picture.show(8, 1, alphaByte, 1); // last column, faintest alpha
        EXPECT_TRUE(same(picture.visible(alphaByte), {8, 1, 1, 1}));
        picture.show(3, 3, alphaByte);
        EXPECT_TRUE(same(picture.visible(alphaByte), {3, 1, 6, 3}));
        picture.show(0, 4, alphaByte);
        EXPECT_TRUE(same(picture.visible(alphaByte), {0, 1, 9, 4}));
    }
    // Colour bytes do not count, only the alpha.
    Picture colours(4, 2, 16);
    for (std::size_t i = 0; i < colours.bytes.size(); ++i) {
        if (i % 4 != 3) {
            colours.bytes[i] = 200;
        }
    }
    EXPECT_TRUE(colours.visible(3).isEmpty());
}

namespace {

GstSample* bgraSample(int width, int height, int stripTop, int stripHeight)
{
    GstBuffer* buffer = gst_buffer_new_allocate(nullptr, static_cast<gsize>(width) * height * 4, nullptr);
    GstMapInfo map;
    gst_buffer_map(buffer, &map, GST_MAP_WRITE);
    std::fill_n(map.data, map.size, guint8{0});
    for (int y = stripTop; y < stripTop + stripHeight; ++y) {
        for (int x = width / 4; x < width * 3 / 4; ++x) {
            guint8* pixel = map.data + (static_cast<std::size_t>(y) * width + x) * 4;
            pixel[0] = 255; // blue
            pixel[3] = 255;
        }
    }
    gst_buffer_unmap(buffer, &map);
    GstCaps* caps = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "BGRA", "width", G_TYPE_INT, width,
                                        "height", G_TYPE_INT, height, "framerate", GST_TYPE_FRACTION, 30, 1, nullptr);
    GstSample* sample = gst_sample_new(buffer, caps, nullptr, nullptr);
    gst_buffer_unref(buffer);
    gst_caps_unref(caps);
    return sample;
}

} // namespace

// A picture with alpha becomes a rectangle of its visible part only, at its scale.
TEST(OverlayPictureTest, RectangleCoversOnlyTheVisiblePart)
{
    ASSERT_TRUE(media::initializeGStreamer());
    GstVideoInfo canvas;
    gst_video_info_set_format(&canvas, GST_VIDEO_FORMAT_NV12, 400, 200);
    GstSample* sample = bgraSample(400, 200, 150, 20);
    media::OverlayPicture picture;

    const auto check = [&](const media::PixelGeometry& place, int x, int y, guint width, guint height) {
        GstVideoOverlayRectangle* rectangle = picture.render(sample, place, canvas);
        ASSERT_NE(rectangle, nullptr);
        gint rx = 0, ry = 0;
        guint rw = 0, rh = 0;
        gst_video_overlay_rectangle_get_render_rectangle(rectangle, &rx, &ry, &rw, &rh);
        EXPECT_EQ(rx, x);
        EXPECT_EQ(ry, y);
        EXPECT_EQ(rw, width);
        EXPECT_EQ(rh, height);
        gst_video_overlay_rectangle_unref(rectangle);
    };
    // At its size over the whole canvas.
    check({{0, 400}, {0, 200}, {0, 400}, {0, 200}}, 100, 150, 200, 20);
    // At half its size in the bottom-right quarter.
    check({{0, 400}, {0, 200}, {200, 200}, {100, 100}}, 250, 175, 100, 10);

    GstSample* empty = bgraSample(400, 200, 0, 0);
    EXPECT_EQ(picture.render(empty, {{0, 400}, {0, 200}, {0, 400}, {0, 200}}, canvas), nullptr);
    gst_sample_unref(empty);
    gst_sample_unref(sample);
}
