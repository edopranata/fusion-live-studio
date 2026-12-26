#include "application/audio_settings.h"
#include "application/input_definition.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/sample_hub.h"
#include "inputs/input_source.h"

#include <QSignalSpy>
#include <QTest>

#include <gst/audio/audio.h>
#include <gst/gst.h>
#include <gst/video/video.h>
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <numbers>
#include <thread>
#include <vector>

using namespace fusion;
using application::AudioBus;
using application::InputType;
using inputs::InputSource;
using inputs::InputStatus;
namespace keys = application::input_settings;

namespace {

constexpr int kTimeoutMs = 10000;
constexpr int kRate = 48000;
constexpr int kBlock = 480; // 10 ms

// A frame of the visualizer as the hub got it: size, format, and pixels when BGRA.
struct Seen {
    std::atomic<int> frames{0};
    std::atomic<int> width{0};
    std::atomic<int> height{0};
    std::atomic<int> format{GST_VIDEO_FORMAT_UNKNOWN};
    std::atomic<int> clearPixels{0};  // alpha 0, in the last BGRA frame
    std::atomic<int> paintedPixels{0}; // alpha > 0
};

class VisualizerInputTest : public ::testing::Test {
protected:
    void SetUp() override { ASSERT_TRUE(media::initializeGStreamer()); }
    void TearDown() override
    {
        m_soundRuns.store(false);
        if (m_sound.joinable()) {
            m_sound.join();
        }
        if (m_consumer != 0) {
            m_factory.sampleHub().removeConsumer(m_consumer);
        }
        if (m_source) {
            m_source->stopBlocking();
        }
    }

    // Publishes a loud 1 kHz tone as the bus would, a block every 10 ms, from a thread of
    // its own that catches up when it was late: the visualizer draws a picture per amount of
    // sound, so a timer on a busy CI runner (that fires late and never catches up) gave it
    // too little sound and too few pictures.
    void playBus(AudioBus bus)
    {
        m_busId = application::audioBusHubId(bus);
        m_soundRuns.store(true);
        m_sound = std::thread([this]() {
            int phase = 0;
            auto next = std::chrono::steady_clock::now();
            while (m_soundRuns.load()) {
                std::vector<float> samples(static_cast<std::size_t>(kBlock) * 2);
                for (int i = 0; i < kBlock; ++i, ++phase) {
                    const float value = 0.8F * std::sin(2.0F * std::numbers::pi_v<float> * 1000.0F * phase / kRate);
                    samples[static_cast<std::size_t>(i) * 2] = value;
                    samples[static_cast<std::size_t>(i) * 2 + 1] = value;
                }
                GstBuffer* buffer = gst_buffer_new_memdup(samples.data(), samples.size() * sizeof(float));
                GstCaps* caps = gst_caps_new_simple("audio/x-raw", "format", G_TYPE_STRING, GST_AUDIO_NE(F32),
                                                    "layout", G_TYPE_STRING, "interleaved", "rate", G_TYPE_INT, kRate,
                                                    "channels", G_TYPE_INT, 2, nullptr);
                GstSample* sample = gst_sample_new(buffer, caps, nullptr, nullptr);
                m_factory.audioHub().publish(m_busId, sample);
                gst_sample_unref(sample);
                gst_caps_unref(caps);
                gst_buffer_unref(buffer);
                next += std::chrono::milliseconds(10);
                std::this_thread::sleep_until(next);
            }
        });
    }

    void start(QJsonObject settings = {})
    {
        m_input = application::makeInputDefinition(InputType::Visualizer, QStringLiteral("Spectrum"), settings);
        m_source = m_factory.create(m_input, {640, 360, {30, 1}});
        const QUuid id = m_source->inputId();
        m_consumer = m_factory.sampleHub().addConsumer([this, id](const QUuid& from, GstSample* sample) {
            if (from != id) {
                return;
            }
            GstVideoInfo info;
            if (!gst_video_info_from_caps(&info, gst_sample_get_caps(sample))) {
                return;
            }
            m_seen.width = GST_VIDEO_INFO_WIDTH(&info);
            m_seen.height = GST_VIDEO_INFO_HEIGHT(&info);
            m_seen.format = GST_VIDEO_INFO_FORMAT(&info);
            if (GST_VIDEO_INFO_FORMAT(&info) == GST_VIDEO_FORMAT_BGRA) {
                GstVideoFrame frame;
                if (gst_video_frame_map(&frame, &info, gst_sample_get_buffer(sample), GST_MAP_READ)) {
                    int clear = 0;
                    int painted = 0;
                    const auto* data = static_cast<const guint8*>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0));
                    const int stride = GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0);
                    for (int y = 0; y < GST_VIDEO_INFO_HEIGHT(&info); y += 4) {
                        for (int x = 0; x < GST_VIDEO_INFO_WIDTH(&info); x += 4) {
                            (data[y * stride + x * 4 + 3] == 0 ? clear : painted)++;
                        }
                    }
                    m_seen.clearPixels = clear;
                    m_seen.paintedPixels = painted;
                    gst_video_frame_unmap(&frame);
                }
            }
            m_seen.frames.fetch_add(1);
        });
        m_source->start();
    }

    media::GstInputSourceFactory m_factory{nullptr};
    application::InputDefinition m_input;
    std::unique_ptr<InputSource> m_source;
    media::SampleHub::ConsumerId m_consumer = 0;
    std::thread m_sound;
    std::atomic<bool> m_soundRuns{false};
    QUuid m_busId;
    Seen m_seen;
};

} // namespace

TEST_F(VisualizerInputTest, ShowsTheMasterBusInTheProgramShape)
{
    EXPECT_FALSE(application::hasAudio(application::makeInputDefinition(InputType::Visualizer, QStringLiteral("V"))))
        << "its own sound would come back into the mix";
    playBus(AudioBus::Master);
    start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_source->status() == InputStatus::Running; }, kTimeoutMs))
        << m_source->statusMessage().toStdString();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_seen.frames.load() > 5; }, kTimeoutMs));
    EXPECT_EQ(m_seen.width.load(), 640);
    EXPECT_EQ(m_seen.height.load(), 360);
    EXPECT_NE(m_seen.format.load(), GST_VIDEO_FORMAT_BGRA) << "opaque: the compositors' format";

    const int counted = m_seen.frames.load();
    QTest::qWait(1000);
    const int perSecond = m_seen.frames.load() - counted;
    EXPECT_GE(perSecond, 20);
    EXPECT_LE(perSecond, 36);
}

TEST_F(VisualizerInputTest, TransparentBackgroundKeepsOnlyThePicture)
{
    playBus(AudioBus::Master);
    start({{QLatin1String(keys::kTransparent), true}});
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_seen.frames.load() > 10; }, kTimeoutMs))
        << m_source->statusMessage().toStdString();
    EXPECT_EQ(m_seen.format.load(), GST_VIDEO_FORMAT_BGRA);
    EXPECT_GT(m_seen.clearPixels.load(), 0) << "the background is clear";
    EXPECT_GT(m_seen.paintedPixels.load(), 0) << "the bars are drawn";
}

TEST_F(VisualizerInputTest, ShowsOnlyTheChosenBus)
{
    playBus(AudioBus::Master);
    start({{QLatin1String(keys::kAudioBus), application::audioBusName(AudioBus::B)}});
    QTest::qWait(1500);
    EXPECT_EQ(m_seen.frames.load(), 0) << "Master's sound is not Bus B's";
}
