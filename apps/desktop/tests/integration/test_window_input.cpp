#include "application/input_definition.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/window_capture.h"
#include "inputs/input_source.h"

#include <QJsonObject>
#include <QPointer>
#include <QTest>

#include <gst/audio/audio.h>
#include <gst/gst.h>
#include <gst/video/video.h>

#include <gtest/gtest.h>

#include <atomic>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

// The window input with a capturer that needs no window and no permission.

using namespace fusion;
using application::InputType;
using inputs::InputStatus;
namespace keys = application::input_settings;

namespace {

class FakeCapturer final : public media::WindowCapturer {
public:
    ~FakeCapturer() override { FakeCapturer::stop(); }

    void start(PictureHandler pictures, SoundHandler sound) override
    {
        std::lock_guard lock(m_mutex);
        m_pictures = std::move(pictures);
        m_sound = std::move(sound);
    }
    void stop() override
    {
        std::lock_guard lock(m_mutex);
        m_pictures = nullptr;
        m_sound = nullptr;
    }
    // On a thread of its own, as the system does it.
    void picture(int width, int height, std::uint8_t luma)
    {
        std::thread([=, this]() {
            const std::size_t stride = static_cast<std::size_t>(width) + 64; // padded rows
            const std::vector<std::uint8_t> y(stride * static_cast<std::size_t>(height), luma);
            const std::vector<std::uint8_t> uv(stride * static_cast<std::size_t>(height / 2), 128);
            std::lock_guard lock(m_mutex);
            if (m_pictures) {
                m_pictures({y.data(), uv.data(), stride, stride, width, height});
            }
        }).join();
    }
    void sound(int frames)
    {
        std::thread([=, this]() {
            const std::vector<float> samples(static_cast<std::size_t>(frames) * 2, 0.5F);
            std::lock_guard lock(m_mutex);
            if (m_sound) {
                m_sound(samples.data(), frames);
            }
        }).join();
    }
    bool running()
    {
        std::lock_guard lock(m_mutex);
        return static_cast<bool>(m_pictures);
    }
    bool hasSound()
    {
        std::lock_guard lock(m_mutex);
        return static_cast<bool>(m_sound);
    }

private:
    std::mutex m_mutex;
    PictureHandler m_pictures;
    SoundHandler m_sound;
};

class FakeSystem final : public media::WindowCaptureSystem {
public:
    std::unique_ptr<media::WindowCapturer> create(const media::WindowCaptureRequest& wanted) override
    {
        request = wanted;
        ++created;
        auto made = std::make_unique<FakeCapturer>();
        capturer = made.get();
        return made;
    }
    void listWindows(WindowList done) override { done(QList<media::CapturableWindow>{}); }

    media::WindowCaptureRequest request;
    QPointer<FakeCapturer> capturer;
    int created = 0;
};

class WindowInputTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        auto initialized = media::initializeGStreamer();
        ASSERT_TRUE(initialized) << initialized.error().toString().toStdString();
        m_factory.setWindowCaptureSystem(&m_system);
        m_video = m_factory.sampleHub().addConsumer([this](const QUuid&, GstSample* sample) {
            GstVideoInfo info;
            GstVideoFrame frame;
            if (!gst_video_info_from_caps(&info, gst_sample_get_caps(sample)) ||
                !gst_video_frame_map(&frame, &info, gst_sample_get_buffer(sample), GST_MAP_READ)) {
                return;
            }
            const int x = GST_VIDEO_FRAME_WIDTH(&frame) / 2;
            const int y = GST_VIDEO_FRAME_HEIGHT(&frame) / 2;
            m_luma = static_cast<const std::uint8_t*>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0))
                [y * GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0) + x * GST_VIDEO_FRAME_COMP_PSTRIDE(&frame, 0)];
            m_width = GST_VIDEO_FRAME_WIDTH(&frame);
            m_height = GST_VIDEO_FRAME_HEIGHT(&frame);
            gst_video_frame_unmap(&frame);
            ++m_pictures;
        });
        m_audio = m_factory.audioHub().addConsumer([this](const QUuid&, GstSample* sample) {
            GstMapInfo map;
            if (gst_buffer_map(gst_sample_get_buffer(sample), &map, GST_MAP_READ)) {
                if (map.size >= sizeof(float) && reinterpret_cast<const float*>(map.data)[0] > 0.4F) {
                    ++m_sounds;
                }
                gst_buffer_unmap(gst_sample_get_buffer(sample), &map);
            }
        });
    }
    void TearDown() override
    {
        m_factory.sampleHub().removeConsumer(m_video);
        m_factory.audioHub().removeConsumer(m_audio);
        m_source.reset();
        m_factory.waitIdle();
    }
    void start(bool sound = true, std::optional<bool> cursor = std::nullopt)
    {
        QJsonObject settings{{QLatin1String(keys::kWindowApp), QStringLiteral("com.example.meet")},
                             {QLatin1String(keys::kWindowTitle), QStringLiteral("Meeting | A")},
                             {QLatin1String(keys::kWindowAudio), sound}};
        if (cursor) {
            settings.insert(QLatin1String(keys::kWindowCursor), *cursor);
        }
        m_source = m_factory.create(
            application::makeInputDefinition(InputType::Window, QStringLiteral("Meeting"), settings),
            {1280, 720, {30, 1}});
        m_source->start();
        ASSERT_TRUE(m_system.capturer);
        ASSERT_TRUE(m_system.capturer->running());
    }

    FakeSystem m_system; // outlives the sources
    media::GstInputSourceFactory m_factory{nullptr, nullptr};
    std::unique_ptr<inputs::InputSource> m_source;
    media::SampleHub::ConsumerId m_video{};
    media::SampleHub::ConsumerId m_audio{};
    std::atomic<int> m_pictures = 0;
    std::atomic<int> m_sounds = 0;
    std::atomic<int> m_luma = -1;
    std::atomic<int> m_width = 0;
    std::atomic<int> m_height = 0;
};

TEST_F(WindowInputTest, ShowsTheWindowAndFollowsItsSize)
{
    start();
    EXPECT_EQ(m_system.request.app, QStringLiteral("com.example.meet"));
    EXPECT_EQ(m_system.request.title, QStringLiteral("Meeting | A"));
    EXPECT_EQ(m_system.request.maxSize, QSize(1280, 720));

    m_system.capturer->picture(640, 360, 180);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_pictures > 0 && m_source->status() == InputStatus::Running; }, 5000));
    EXPECT_NEAR(m_luma, 180, 3);
    const double wide = static_cast<double>(m_width) / m_height;
    EXPECT_NEAR(wide, 16.0 / 9.0, 0.02);

    m_system.capturer->picture(480, 360, 60); // the user made the window narrower
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_luma < 70; }, 5000));
    EXPECT_EQ(m_source->status(), InputStatus::Running);
}

TEST_F(WindowInputTest, StillWindowKeepsSendingItsPicture)
{
    start();
    m_system.capturer->picture(640, 360, 120);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_pictures >= 3; }, 5000));
    EXPECT_NEAR(m_luma, 120, 3);
}

TEST_F(WindowInputTest, SoundGoesToTheMixerOnlyIfWanted)
{
    start();
    m_system.capturer->picture(640, 360, 120);
    EXPECT_TRUE(QTest::qWaitFor(
        [&]() {
            m_system.capturer->sound(960);
            return m_sounds > 3;
        },
        5000));
    m_source.reset();

    start(false);
    EXPECT_FALSE(m_system.request.sound);
    EXPECT_FALSE(m_system.capturer->hasSound());
}

TEST_F(WindowInputTest, MousePointerOnlyIfWanted)
{
    start();
    EXPECT_FALSE(m_system.request.cursor) << "off unless chosen";
    m_source.reset();

    start(true, true);
    EXPECT_TRUE(m_system.request.cursor);
    m_source.reset();

    start(true, false);
    EXPECT_FALSE(m_system.request.cursor);
}

TEST_F(WindowInputTest, WaitsForAClosedWindowAndTakesItAgain)
{
    start();
    m_system.capturer->picture(640, 360, 120);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_source->status() == InputStatus::Running; }, 5000));

    emit m_system.capturer->failed(QStringLiteral("closed"));
    EXPECT_EQ(m_source->status(), InputStatus::Disconnected);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_system.created == 2 && m_system.capturer; }, 15000));
    m_system.capturer->picture(640, 360, 200);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_luma > 190 && m_source->status() == InputStatus::Running; }, 5000));

    m_source->stop();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return !m_system.capturer; }, 5000)) << "the capture ends with the input";
}

TEST_F(WindowInputTest, SaysSoWhereWindowsCannotBeCaptured)
{
    m_factory.setWindowCaptureSystem(nullptr);
    m_source = m_factory.create(
        application::makeInputDefinition(InputType::Window, QStringLiteral("Meeting"),
                                         {{QLatin1String(keys::kWindowApp), QStringLiteral("a")},
                                          {QLatin1String(keys::kWindowTitle), QStringLiteral("b")}}),
        {1280, 720, {30, 1}});
    m_source->start();
    EXPECT_EQ(m_source->status(), InputStatus::Error);
    EXPECT_FALSE(m_source->statusMessage().isEmpty());
}

} // namespace
