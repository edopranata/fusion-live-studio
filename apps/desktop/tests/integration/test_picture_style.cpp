#include "gstreamer/picture_style.h"

#include <gst/gst.h>
#include <gst/video/video.h>

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <iostream>

using fusion::application::PictureStyle;
using fusion::media::StylePixels;

namespace {

// An AYUV picture whose Y is the column number, opaque.
struct Ayuv {
    GstVideoInfo info;
    GstBuffer* buffer = nullptr;
    GstVideoFrame frame;

    Ayuv(int width, int height)
    {
        gst_video_info_set_format(&info, GST_VIDEO_FORMAT_AYUV, width, height);
        buffer = gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&info), nullptr);
        gst_video_frame_map(&frame, &info, buffer, GST_MAP_READWRITE);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                std::uint8_t* p = at(x, y);
                p[0] = 255;
                p[1] = static_cast<std::uint8_t>(x);
                p[2] = p[3] = 128;
            }
        }
    }
    ~Ayuv()
    {
        gst_video_frame_unmap(&frame);
        gst_buffer_unref(buffer);
    }
    std::uint8_t* at(int x, int y)
    {
        return static_cast<std::uint8_t*>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0)) +
               y * GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0) + x * 4;
    }
};

StylePixels pixels(const PictureStyle& style)
{
    return fusion::media::stylePixels(style, 1080);
}

} // namespace

TEST(PictureStyle, SizesFollowTheProgramHeight)
{
    PictureStyle style;
    style.borderWidth = 10;
    style.cornerRadius = 1;
    EXPECT_EQ(fusion::media::stylePixels(style, 2160).border, 20);
    EXPECT_EQ(fusion::media::stylePixels(style, 360).radius, 1) << "never rounded away";
    style.borderColor = 0xffffffff;
    EXPECT_EQ(pixels(style).borderY, 235);
    style.borderColor = 0xff000000;
    EXPECT_EQ(pixels(style).borderY, 16);
    EXPECT_EQ(pixels(style).borderU, 128);
}

TEST(PictureStyle, MirrorSwapsLeftAndRight)
{
    gst_init(nullptr, nullptr);
    Ayuv picture(8, 2);
    PictureStyle style;
    style.mirror = true;
    fusion::media::styleAyuv(&picture.frame, pixels(style));
    EXPECT_EQ(picture.at(0, 0)[1], 7);
    EXPECT_EQ(picture.at(7, 1)[1], 0);
}

TEST(PictureStyle, RoundCornersAreTransparentAndTheBorderLiesInside)
{
    gst_init(nullptr, nullptr);
    Ayuv picture(40, 40);
    PictureStyle style;
    style.cornerRadius = 10;
    style.borderWidth = 3;
    style.borderColor = 0xffffffff;
    fusion::media::styleAyuv(&picture.frame, pixels(style));
    EXPECT_EQ(picture.at(0, 0)[0], 0) << "corner";
    EXPECT_EQ(picture.at(20, 0)[0], 255) << "edge";
    EXPECT_EQ(picture.at(20, 1)[1], 235) << "border";
    EXPECT_EQ(picture.at(20, 20)[1], 20) << "picture";
}

TEST(PictureStyle, ShadowFallsBelowAndRightAndFades)
{
    gst_init(nullptr, nullptr);
    PictureStyle style;
    style.shadow = 20;
    int dx = 0, dy = 0, width = 0, height = 0;
    GstBuffer* shadow = fusion::media::makeShadow(100, 50, pixels(style), dx, dy, width, height);
    ASSERT_NE(shadow, nullptr);
    EXPECT_EQ(width, 140);
    EXPECT_EQ(height, 90);
    EXPECT_EQ(dx, -10) << "shifted by half its softness";
    GstMapInfo map;
    ASSERT_TRUE(gst_buffer_map(shadow, &map, GST_MAP_READ));
    const auto alpha = [&](int x, int y) { return map.data[(y * width + x) * 4]; };
    EXPECT_GT(alpha(70, 45), 140) << "under the box";
    EXPECT_EQ(alpha(0, 0), 0) << "faded out";
    gst_buffer_unmap(shadow, &map);
    gst_buffer_unref(shadow);
    EXPECT_EQ(fusion::media::makeShadow(100, 50, pixels({}), dx, dy, width, height), nullptr);
}

TEST(PictureStyle, FullHdPictureIsStyledQuickly)
{
    gst_init(nullptr, nullptr);
    GstVideoInfo info;
    gst_video_info_set_format(&info, GST_VIDEO_FORMAT_NV12, 1920, 1080);
    GstBuffer* buffer = gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&info), nullptr);
    GstVideoFrame frame;
    ASSERT_TRUE(gst_video_frame_map(&frame, &info, buffer, GST_MAP_READWRITE));
    PictureStyle style;
    style.borderWidth = 8;
    style.cornerRadius = 40;
    style.opacity = 0.7;
    style.mirror = true;
    const auto start = std::chrono::steady_clock::now();
    constexpr int kFrames = 20;
    for (int i = 0; i < kFrames; ++i) {
        fusion::media::styleNv12(&frame, 0, 0, 1920, 1080, pixels(style));
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / kFrames;
    std::cout << "[ INFO     ] whole 1080p picture with every style: " << ms << " ms a frame\n";
    gst_video_frame_unmap(&frame);
    gst_buffer_unref(buffer);
#if defined(_MSC_VER) && !defined(NDEBUG)
    constexpr double kLimitMs = 400.0; // MSVC debug builds check every access (/RTC1)
#else
    constexpr double kLimitMs = 100.0; // debug build; the release build is several times faster
#endif
    EXPECT_LT(ms, kLimitMs);
}
