#include "gstreamer/gst_runtime.h"
#include "gstreamer/sound_picture.h"

#include <QElapsedTimer>
#include <QImage>
#include <QLibraryInfo>

#include <gst/app/gstappsink.h>
#include <gst/gst.h>
#include <gst/video/video.h>
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <numbers>
#include <vector>

using namespace fusion;
using application::SoundPicture;
using media::SoundPictureDrawer;

namespace {

constexpr int kRate = 48000;

// Stereo blocks of a sine (frequency in Hz, amplitude 0..1), as a 25 fps visualizer gets them.
std::vector<float> sine(float hz, float amplitude, int frames, int& phase)
{
    std::vector<float> samples(static_cast<std::size_t>(frames) * 2);
    for (int i = 0; i < frames; ++i, ++phase) {
        const float value = amplitude * std::sin(2.0F * std::numbers::pi_v<float> * hz * phase / kRate);
        samples[static_cast<std::size_t>(i) * 2] = value;
        samples[static_cast<std::size_t>(i) * 2 + 1] = value;
    }
    return samples;
}

QImage drawn(SoundPictureDrawer& drawer, SoundPicture style, float hz, float amplitude, int blocks = 8)
{
    QImage frame(640, 360, QImage::Format_RGB32);
    int phase = 0;
    for (int b = 0; b < blocks; ++b) {
        const auto block = sine(hz, amplitude, kRate / 25, phase);
        drawer.draw(frame, style, block.data(), kRate / 25, 2, kRate);
    }
    return frame;
}

int brightPixels(const QImage& frame)
{
    int count = 0;
    for (int y = 0; y < frame.height(); y += 2) {
        for (int x = 0; x < frame.width(); x += 2) {
            if (qGray(frame.pixel(x, y)) > 110) {
                ++count;
            }
        }
    }
    return count;
}

} // namespace

TEST(SoundPicture, LoudToneLightsItsBandFromGreenToRed)
{
    SoundPictureDrawer drawer;
    const QImage frame = drawn(drawer, SoundPicture::LedBars, 1000.0F, 1.0F);
    const auto& levels = drawer.levels();
    ASSERT_EQ(levels.size(), 20U);
    const auto loudest = std::max_element(levels.begin(), levels.end()) - levels.begin();
    EXPECT_GT(levels[static_cast<std::size_t>(loudest)], 0.9F);
    EXPECT_LT(levels.front(), 0.4F) << "40 Hz stays low for a 1 kHz tone";

    // The band's column: green at the bottom, red at the top (areas of 8 % margin, 18 rows).
    const double column = 640 * 0.84 / 20;
    const int x = static_cast<int>(640 * 0.08 + (static_cast<double>(loudest) + 0.5) * column);
    const QColor bottom = frame.pixelColor(x, static_cast<int>(360 * 0.9 - 360 * 0.8 / 18 / 2));
    const QColor top = frame.pixelColor(x, static_cast<int>(360 * 0.1 + 360 * 0.8 / 18 / 2));
    EXPECT_GT(bottom.green(), 180);
    EXPECT_LT(bottom.red(), 100);
    EXPECT_GT(top.red(), 200);
    EXPECT_LT(top.green(), 100);
}

TEST(SoundPicture, SilenceLightsNothing)
{
    SoundPictureDrawer drawer;
    const QImage frame = drawn(drawer, SoundPicture::LedBars, 1000.0F, 0.0F);
    for (const float level : drawer.levels()) {
        EXPECT_EQ(level, 0.0F);
    }
    EXPECT_EQ(brightPixels(frame), 0);
}

TEST(SoundPicture, LevelsFallSlowlyAfterTheSoundStops)
{
    SoundPictureDrawer drawer;
    drawn(drawer, SoundPicture::Bars, 1000.0F, 1.0F);
    const float loud = *std::max_element(drawer.levels().begin(), drawer.levels().end());
    drawn(drawer, SoundPicture::Bars, 1000.0F, 0.0F, 1);
    const float after = *std::max_element(drawer.levels().begin(), drawer.levels().end());
    EXPECT_LT(after, loud);
    EXPECT_GT(after, loud - 0.2F) << "falls, does not drop at once";
}

TEST(SoundPicture, EveryStyleDrawsTheSound)
{
    for (const auto style : application::soundPictures()) {
        SoundPictureDrawer quiet;
        SoundPictureDrawer loud;
        const int dark = brightPixels(drawn(quiet, style, 440.0F, 0.0F));
        const int lit = brightPixels(drawn(loud, style, 440.0F, 0.8F));
        EXPECT_GT(lit, dark + 50) << application::soundPictureName(style).toStdString();
    }
}

// The picture is drawn on the sound's way to the speakers: a style slower than its frames
// holds up the sound (a glowing line of 1024 points took 35 ms a 1280x720 frame on a Mac
// and the playlist stuttered; dots of antialiased circles took 48 ms on the Windows CI
// machine). The limit leaves room for slow CI machines, which take about four times a
// Mac's time; on a slow computer the element draws every second frame (Pacing).
TEST(SoundPicture, EveryStyleDrawsFarFasterThanItsFrames)
{
    // A debug build of Qt (the Windows CI's Debug build links Qt's debug libraries) paints
    // 15 to 20 times slower than the application's release Qt: its times say nothing.
    if (QLibraryInfo::isDebugBuild()) {
        GTEST_SKIP() << "Qt is a debug build: drawing times are measured with a release Qt";
    }
    constexpr int kFrames = 30;
    // Opaque, transparent (drawn premultiplied by the element)
    for (const auto format : {QImage::Format_RGB32, QImage::Format_ARGB32_Premultiplied})
    for (const auto style : application::soundPictures()) {
        SoundPictureDrawer drawer;
        QImage frame(1280, 720, format);
        int phase = 0;
        QElapsedTimer clock;
        clock.start();
        for (int f = 0; f < kFrames; ++f) {
            const auto block = sine(200.0F + static_cast<float>(f) * 20.0F, 0.8F, kRate / 30, phase);
            drawer.draw(frame, style, block.data(), kRate / 30, 2, kRate);
        }
        const double perFrameMs = static_cast<double>(clock.nsecsElapsed()) / 1e6 / kFrames;
        std::printf("%s%s: %.2f ms a frame\n", qPrintable(application::soundPictureName(style)),
                    format == QImage::Format_RGB32 ? "" : " (transparent)", perFrameMs);
        EXPECT_LT(perFrameMs, 25.0) << application::soundPictureName(style).toStdString()
                                    << " needs three quarters of a 30 fps frame at most";
    }
}

TEST(SoundPicture, TransparentFrameKeepsOnlyThePicture)
{
    for (const auto style : application::soundPictures()) {
        SoundPictureDrawer drawer;
        QImage frame(640, 360, QImage::Format_ARGB32_Premultiplied);
        frame.fill(Qt::white); // whatever was there before: cleared
        int phase = 0;
        for (int b = 0; b < 8; ++b) {
            const auto block = sine(440.0F, 0.8F, kRate / 25, phase);
            drawer.draw(frame, style, block.data(), kRate / 25, 2, kRate);
        }
        int clear = 0;
        int painted = 0;
        for (int y = 0; y < frame.height(); y += 2) {
            for (int x = 0; x < frame.width(); x += 2) {
                (qAlpha(frame.pixel(x, y)) == 0 ? clear : painted)++;
            }
        }
        EXPECT_GT(clear, painted) << application::soundPictureName(style).toStdString() << ": mostly see-through";
        EXPECT_GT(painted, 100) << application::soundPictureName(style).toStdString();
        EXPECT_EQ(qAlpha(frame.pixel(1, 1)), 0) << application::soundPictureName(style).toStdString();
    }
}

TEST(SoundPicture, ElementDrawsFramesOfTheAskedSize)
{
    ASSERT_TRUE(media::initializeGStreamer());
    GstElement* picture = media::makeSoundPicture(SoundPicture::Circle);
    ASSERT_NE(picture, nullptr);
    EXPECT_TRUE(media::isSoundPicture(picture));
    gint style = 0;
    g_object_get(picture, "style", &style, nullptr);
    EXPECT_EQ(style, static_cast<int>(SoundPicture::Circle));

    GstElement* pipeline = gst_pipeline_new(nullptr);
    GstElement* source = gst_element_factory_make("audiotestsrc", nullptr);
    GstElement* convert = gst_element_factory_make("audioconvert", nullptr);
    GstElement* filter = gst_element_factory_make("capsfilter", nullptr);
    GstElement* sink = gst_element_factory_make("appsink", nullptr);
    ASSERT_TRUE(source && convert && filter && sink);
    g_object_set(source, "num-buffers", 40, nullptr);
    GstCaps* caps = gst_caps_from_string("video/x-raw,width=854,height=480,framerate=30/1");
    g_object_set(filter, "caps", caps, nullptr);
    gst_caps_unref(caps);
    g_object_set(sink, "sync", FALSE, nullptr);
    gst_bin_add_many(GST_BIN(pipeline), source, convert, picture, filter, sink, nullptr);
    ASSERT_TRUE(gst_element_link_many(source, convert, picture, filter, sink, nullptr));
    gst_element_set_state(pipeline, GST_STATE_PLAYING);

    GstSample* sample = gst_app_sink_try_pull_sample(GST_APP_SINK(sink), 5 * GST_SECOND);
    ASSERT_NE(sample, nullptr);
    GstVideoInfo info;
    ASSERT_TRUE(gst_video_info_from_caps(&info, gst_sample_get_caps(sample)));
    EXPECT_EQ(GST_VIDEO_INFO_WIDTH(&info), 854);
    EXPECT_EQ(GST_VIDEO_INFO_HEIGHT(&info), 480);
    EXPECT_EQ(GST_VIDEO_INFO_FORMAT(&info), GST_VIDEO_FORMAT_BGRx);
    gst_sample_unref(sample);

    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_object_unref(pipeline);
}
