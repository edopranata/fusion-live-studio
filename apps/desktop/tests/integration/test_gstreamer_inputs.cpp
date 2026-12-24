#include "application/project_manager.h"
#include "gstreamer/camera_sound.h"
#include "gstreamer/device_in_use.h"
#include "gstreamer/device_monitor.h"
#include "gstreamer/gst_frame_converter.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_runtime.h"
#include "inputs/input_manager.h"
#include "inputs/input_source.h"
#include "open_files.h"

#include <QElapsedTimer>
#include <QImage>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QVideoSink>

#include <gst/gst.h>
#include <gst/video/video.h>

#include <gtest/gtest.h>

#include <atomic>
#include <cstring>
#include <iostream>

using namespace fusion;
using application::InputDefinition;
using application::InputType;
using inputs::InputStatus;
namespace keys = application::input_settings;

namespace {

constexpr int kTimeoutMs = 10000;

application::VideoFormat smallFormat()
{
    return {320, 240, {30, 1}};
}

// Encodes a short test clip with elements from gst-plugins-good (no GPL encoders).
QString makeTestClip(const QString& path, int frames)
{
    const QString description =
        QStringLiteral("videotestsrc num-buffers=%1 ! video/x-raw,width=160,height=120,framerate=30/1 "
                       "! jpegenc ! avimux ! filesink location=\"%2\"")
            .arg(frames)
            .arg(path);
    GError* error = nullptr;
    GstElement* pipeline = gst_parse_launch(description.toUtf8().constData(), &error);
    if (!pipeline) {
        return media::takeGErrorMessage(error);
    }
    gst_element_set_state(pipeline, GST_STATE_PLAYING);
    GstBus* bus = gst_element_get_bus(pipeline);
    GstMessage* message = gst_bus_timed_pop_filtered(
        bus, 10 * GST_SECOND, static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR));
    QString result;
    if (!message || GST_MESSAGE_TYPE(message) == GST_MESSAGE_ERROR) {
        result = QStringLiteral("encoding failed");
    }
    if (message) {
        gst_message_unref(message);
    }
    gst_object_unref(bus);
    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_object_unref(pipeline);
    return result;
}

// Encodes a short sound-only file with the given encoder chain (e.g. "wavenc"); empty
// result on success.
QString makeAudioFile(const QString& path, int milliseconds, const QString& encoder)
{
    const QString description =
        QStringLiteral("audiotestsrc num-buffers=%1 samplesperbuffer=441 ! audio/x-raw,rate=44100,channels=2 "
                       "! audioconvert ! %2 ! filesink location=\"%3\"")
            .arg(milliseconds / 10)
            .arg(encoder, path);
    GError* error = nullptr;
    GstElement* pipeline = gst_parse_launch(description.toUtf8().constData(), &error);
    if (!pipeline) {
        return media::takeGErrorMessage(error);
    }
    gst_element_set_state(pipeline, GST_STATE_PLAYING);
    GstBus* bus = gst_element_get_bus(pipeline);
    GstMessage* message = gst_bus_timed_pop_filtered(
        bus, 10 * GST_SECOND, static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR));
    QString result;
    if (!message || GST_MESSAGE_TYPE(message) == GST_MESSAGE_ERROR) {
        result = QStringLiteral("encoding failed");
    }
    if (message) {
        gst_message_unref(message);
    }
    gst_object_unref(bus);
    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_object_unref(pipeline);
    return result;
}

class GstInputsTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        auto initialized = media::initializeGStreamer();
        ASSERT_TRUE(initialized) << initialized.error().toString().toStdString();
    }

    std::unique_ptr<inputs::InputSource> create(const InputDefinition& input)
    {
        return m_factory.create(input, smallFormat());
    }

    static bool waitForFrames(inputs::InputSource& source, quint64 count)
    {
        return QTest::qWaitFor([&]() { return source.frameCount() >= count; }, kTimeoutMs);
    }

    QTemporaryDir m_dir;
    media::GstInputSourceFactory m_factory{nullptr};
};

} // namespace

TEST(GstFrameConverter, ConvertsNv12WithStrides)
{
    ASSERT_TRUE(media::initializeGStreamer());
    GstVideoInfo info;
    gst_video_info_set_format(&info, GST_VIDEO_FORMAT_NV12, 4, 2);
    GstBuffer* buffer = gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&info), nullptr);
    GstVideoFrame frame;
    ASSERT_TRUE(gst_video_frame_map(&frame, &info, buffer, GST_MAP_WRITE));
    auto* y = static_cast<guint8*>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0));
    auto* uv = static_cast<guint8*>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 1));
    for (int row = 0; row < 2; ++row) {
        for (int col = 0; col < 4; ++col) {
            y[row * GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0) + col] = static_cast<guint8>(10 * row + col);
        }
    }
    for (int col = 0; col < 4; ++col) {
        uv[col] = static_cast<guint8>(100 + col);
    }
    gst_video_frame_unmap(&frame);

    GstCaps* caps = gst_video_info_to_caps(&info);
    GstSample* sample = gst_sample_new(buffer, caps, nullptr, nullptr);
    gst_caps_unref(caps);
    gst_buffer_unref(buffer);

    std::optional<QVideoFrame> converted = media::videoFrameFromSample(sample);
    gst_sample_unref(sample);
    ASSERT_TRUE(converted.has_value());
    EXPECT_EQ(converted->pixelFormat(), QVideoFrameFormat::Format_NV12);
    EXPECT_EQ(converted->size(), QSize(4, 2));

    ASSERT_TRUE(converted->map(QVideoFrame::ReadOnly));
    EXPECT_EQ(converted->bits(0)[1], 1);
    EXPECT_EQ(converted->bits(0)[converted->bytesPerLine(0) + 3], 13);
    EXPECT_EQ(converted->bits(1)[2], 102);
    converted->unmap();
}

TEST(GstFrameConverter, RejectsUnsupportedFormat)
{
    ASSERT_TRUE(media::initializeGStreamer());
    GstVideoInfo info;
    gst_video_info_set_format(&info, GST_VIDEO_FORMAT_v210, 48, 2);
    GstBuffer* buffer = gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&info), nullptr);
    GstCaps* caps = gst_video_info_to_caps(&info);
    GstSample* sample = gst_sample_new(buffer, caps, nullptr, nullptr);
    gst_caps_unref(caps);
    gst_buffer_unref(buffer);
    EXPECT_FALSE(media::videoFrameFromSample(sample).has_value());
    gst_sample_unref(sample);
}

TEST_F(GstInputsTest, TestPatternProducesFramesAtProjectFormat)
{
    auto source = create(application::makeInputDefinition(
        InputType::TestPattern, QStringLiteral("Bars"),
        QJsonObject{{QLatin1String(keys::kPattern), QStringLiteral("ball")}}));
    QVideoSink sink;
    source->addVideoSink(&sink);
    source->start();

    ASSERT_TRUE(waitForFrames(*source, 5)) << source->statusMessage().toStdString();
    EXPECT_EQ(source->status(), InputStatus::Running);
    EXPECT_EQ(source->lastFrame().size(), QSize(320, 240));
    EXPECT_EQ(sink.videoFrame().size(), QSize(320, 240));

    source->stop();
    EXPECT_EQ(source->status(), InputStatus::Stopped);
    m_factory.waitIdle();
}

// A live source with a picture delay shows each picture that much later, at its own rate.
TEST_F(GstInputsTest, PictureDelayHoldsThePicturesBack)
{
    const auto pattern = [](int delayMs) {
        return application::makeInputDefinition(
            InputType::TestPattern, QStringLiteral("Bars"),
            QJsonObject{{QLatin1String(keys::kPattern), QStringLiteral("ball")},
                        {QLatin1String(keys::kPictureDelay), delayMs}});
    };
    auto direct = create(pattern(0));
    auto delayed = create(pattern(400));
    QElapsedTimer clock;
    clock.start();
    direct->start();
    delayed->start();
    qint64 firstDirect = -1;
    qint64 firstDelayed = -1;
    ASSERT_TRUE(QTest::qWaitFor([&]() {
        if (firstDirect < 0 && direct->frameCount() > 0) {
            firstDirect = clock.elapsed();
        }
        if (firstDelayed < 0 && delayed->frameCount() > 0) {
            firstDelayed = clock.elapsed();
        }
        return firstDirect >= 0 && firstDelayed >= 0;
    }, kTimeoutMs));
    EXPECT_GE(firstDelayed - firstDirect, 300) << "about 400 ms later";
    EXPECT_LT(firstDelayed - firstDirect, 1000);

    const quint64 directBefore = direct->frameCount();
    const quint64 delayedBefore = delayed->frameCount();
    QTest::qWait(1000);
    const auto gained = [](quint64 now, quint64 before) { return static_cast<long long>(now - before); };
    EXPECT_NEAR(gained(delayed->frameCount(), delayedBefore), gained(direct->frameCount(), directBefore), 6)
        << "the same rate";
    direct->stop();
    delayed->stop();
    m_factory.waitIdle();
}

TEST_F(GstInputsTest, PictureDelayChangesWhileRunning)
{
    auto definition = application::makeInputDefinition(
        InputType::TestPattern, QStringLiteral("Bars"),
        QJsonObject{{QLatin1String(keys::kPattern), QStringLiteral("ball")}, {QLatin1String(keys::kPictureDelay), 0}});
    auto source = create(definition);
    source->start();
    ASSERT_TRUE(waitForFrames(*source, 5)) << source->statusMessage().toStdString();

    // 400 ms more: the source is not opened again; its picture holds still for that time.
    definition.settings.insert(QLatin1String(keys::kPictureDelay), 400);
    ASSERT_TRUE(source->updateDefinition(definition)) << "applied while running";
    QTest::qWait(50); // a picture already on its way
    const quint64 held = source->frameCount();
    QTest::qWait(250);
    EXPECT_LE(source->frameCount() - held, 1U) << "the pictures wait in the delay";
    EXPECT_TRUE(waitForFrames(*source, held + 10)) << "and come again, later";
    EXPECT_EQ(source->status(), inputs::InputStatus::Running);

    definition.settings.insert(QLatin1String(keys::kPictureDelay), 0);
    ASSERT_TRUE(source->updateDefinition(definition));
    EXPECT_TRUE(waitForFrames(*source, source->frameCount() + 10));
    source->stop();
    m_factory.waitIdle();
}

TEST_F(GstInputsTest, FrozenInputKeepsItsPictureGoingAndHoldsItsSound)
{
    // Frozen on air: Program holds the picture (GstProgramOutput); the input itself goes
    // on showing pictures (tile, Preview) and keeps its sound out of the mix.
    auto source = create(application::makeInputDefinition(
        InputType::TestPattern, QStringLiteral("Bars"),
        QJsonObject{{QLatin1String(keys::kPattern), QStringLiteral("ball")},
                    {QLatin1String(keys::kTone), true}}));
    source->start();
    ASSERT_TRUE(waitForFrames(*source, 3)) << source->statusMessage().toStdString();
    const QUuid id = source->inputId();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_factory.audioHub().publishCounts().value(id) > 0; },
                                kTimeoutMs));

    source->setFrozen(true);
    EXPECT_TRUE(source->frozen());
    QTest::qWait(100); // samples already on their way
    const quint64 frames = source->frameCount();
    const quint64 pictures = m_factory.sampleHub().publishCounts().value(id);
    const quint64 sounds = m_factory.audioHub().publishCounts().value(id);
    QTest::qWait(500);
    EXPECT_GT(source->frameCount(), frames);
    EXPECT_GT(m_factory.sampleHub().publishCounts().value(id), pictures);
    EXPECT_EQ(m_factory.audioHub().publishCounts().value(id), sounds);
    EXPECT_EQ(source->status(), InputStatus::Running);

    source->setFrozen(false);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_factory.audioHub().publishCounts().value(id) > sounds; },
                                kTimeoutMs));

    source->stop();
    m_factory.waitIdle();
}

TEST_F(GstInputsTest, StoppedInputsAreFreed)
{
    const QString clip = m_dir.filePath(QStringLiteral("clip.avi"));
    ASSERT_EQ(makeTestClip(clip, 15), QString());
    auto source = create(application::makeInputDefinition(
        InputType::VideoFile, QStringLiteral("Clip"),
        QJsonObject{{QLatin1String(keys::kFilePath), clip}}));
    const auto run = [&]() {
        const quint64 frames = source->frameCount();
        source->start();
        EXPECT_TRUE(QTest::qWaitFor([&]() { return source->status() == InputStatus::Running &&
                                                   source->frameCount() != frames; }, kTimeoutMs));
        source->stopBlocking();
        QCoreApplication::processEvents(); // messages still queued hold the pipeline
    };
    run();
    const int before = test::openFileCount();
    for (int i = 0; i < 6; ++i) {
        run();
    }
    EXPECT_LE(test::openFileCount(), before + 2);
}

TEST_F(GstInputsTest, VideoFileStartsPausedOnFirstFrame)
{
    const QString clip = m_dir.filePath(QStringLiteral("clip.avi"));
    ASSERT_EQ(makeTestClip(clip, 15), QString());

    auto source = create(application::makeInputDefinition(
        InputType::VideoFile, QStringLiteral("Clip"),
        QJsonObject{{QLatin1String(keys::kFilePath), clip}}));
    ASSERT_TRUE(source->hasPlayback());
    source->start();
    ASSERT_TRUE(waitForFrames(*source, 1)) << source->statusMessage().toStdString();
    EXPECT_EQ(source->status(), InputStatus::Running);
    EXPECT_EQ(source->lastFrame().size(), QSize(160, 120));
    EXPECT_FALSE(source->playback().playing);
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->playback().durationMs > 0; }, kTimeoutMs));
    EXPECT_NEAR(source->playback().durationMs, 500, 50); // 15 frames at 30 fps
    QTest::qWait(300);
    EXPECT_LE(source->frameCount(), 2U) << "a paused clip must not play";
    source->stopBlocking();
}

TEST_F(GstInputsTest, VideoFilePlaysAndHoldsLastFrameWithoutLoop)
{
    const QString clip = m_dir.filePath(QStringLiteral("clip.avi"));
    ASSERT_EQ(makeTestClip(clip, 15), QString());

    auto source = create(application::makeInputDefinition(
        InputType::VideoFile, QStringLiteral("Clip"),
        QJsonObject{{QLatin1String(keys::kFilePath), clip}, {QLatin1String(keys::kLoop), false}}));
    source->start();
    ASSERT_TRUE(waitForFrames(*source, 1)) << source->statusMessage().toStdString();
    source->play();
    EXPECT_TRUE(source->playback().playing);
    ASSERT_TRUE(waitForFrames(*source, 8));

    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->playback().ended; }, kTimeoutMs));
    EXPECT_FALSE(source->playback().playing);
    EXPECT_EQ(source->status(), InputStatus::Running) << "the last frame stays visible";
    EXPECT_EQ(source->playback().positionMs, source->playback().durationMs);

    // Play after the end starts again from the beginning.
    const quint64 before = source->frameCount();
    source->play();
    EXPECT_FALSE(source->playback().ended);
    ASSERT_TRUE(waitForFrames(*source, before + 8));
    source->stopBlocking();
}

TEST_F(GstInputsTest, VideoFilePauseAndSeek)
{
    const QString clip = m_dir.filePath(QStringLiteral("long.avi"));
    ASSERT_EQ(makeTestClip(clip, 90), QString()); // 3 s

    auto source = create(application::makeInputDefinition(
        InputType::VideoFile, QStringLiteral("Clip"),
        QJsonObject{{QLatin1String(keys::kFilePath), clip}}));
    source->start();
    ASSERT_TRUE(waitForFrames(*source, 1));
    source->play();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->playback().positionMs >= 600; }, kTimeoutMs));
    source->pause();
    EXPECT_FALSE(source->playback().playing);
    QTest::qWait(200);
    const quint64 paused = source->frameCount();
    const qint64 position = source->playback().positionMs;
    QTest::qWait(400);
    EXPECT_LE(source->frameCount(), paused + 1) << "paused clip keeps playing";
    EXPECT_NEAR(source->playback().positionMs, position, 40);

    // Seeking while paused shows the frame at the new position.
    const quint64 beforeSeek = source->frameCount();
    source->seek(2000);
    EXPECT_EQ(source->playback().positionMs, 2000);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return source->frameCount() > beforeSeek; }, kTimeoutMs))
        << "no preroll frame after seek";
    source->rewind();
    EXPECT_EQ(source->playback().positionMs, 0);
    source->stopBlocking();
}

// The button back to the beginning of a clip relies on this.
TEST_F(GstInputsTest, SeekingKeepsAClipPlayingOrStopped)
{
    const QString clip = m_dir.filePath(QStringLiteral("seek.avi"));
    ASSERT_EQ(makeTestClip(clip, 45), QString()); // 1.5 s
    auto source = create(application::makeInputDefinition(
        InputType::VideoFile, QStringLiteral("Clip"),
        QJsonObject{{QLatin1String(keys::kFilePath), clip}, {QLatin1String(keys::kLoop), false}}));
    source->start();
    ASSERT_TRUE(waitForFrames(*source, 1));
    const auto position = [&]() { return source->playback().positionMs; };

    source->play();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return position() >= 700; }, kTimeoutMs));
    source->seek(0);
    EXPECT_TRUE(source->playback().playing);
    EXPECT_LT(position(), 100);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return position() >= 400; }, kTimeoutMs)) << "plays on";

    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->playback().ended; }, kTimeoutMs));
    const quint64 atEnd = source->frameCount();
    source->seek(0);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return source->frameCount() > atEnd; }, kTimeoutMs)) << "shows the first picture";
    QTest::qWait(400);
    EXPECT_FALSE(source->playback().playing);
    EXPECT_FALSE(source->playback().ended);
    EXPECT_EQ(position(), 0);
    EXPECT_LE(source->frameCount(), atEnd + 2) << "stays stopped";
    source->play();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return position() >= 400; }, kTimeoutMs));
    source->stopBlocking();
}

TEST_F(GstInputsTest, ClipOptionsChangeWithoutRestart)
{
    const QString clip = m_dir.filePath(QStringLiteral("clip.avi"));
    ASSERT_EQ(makeTestClip(clip, 15), QString());
    auto definition = application::makeInputDefinition(
        InputType::VideoFile, QStringLiteral("Clip"),
        QJsonObject{{QLatin1String(keys::kFilePath), clip}});
    auto source = create(definition);
    source->start();
    ASSERT_TRUE(waitForFrames(*source, 1));

    auto changed = definition;
    changed.settings.insert(QLatin1String(keys::kLoop), false);
    changed.settings.insert(QLatin1String(keys::kAutoPlay), false);
    EXPECT_TRUE(source->updateDefinition(changed));
    changed.settings.insert(QLatin1String(keys::kPicture), QJsonObject{{QStringLiteral("fit"), QStringLiteral("fill")}});
    EXPECT_TRUE(source->updateDefinition(changed)) << "the picture is placed by Program, not by the input";
    changed.settings.insert(QLatin1String(keys::kFilePath), m_dir.filePath(QStringLiteral("other.avi")));
    EXPECT_FALSE(source->updateDefinition(changed)) << "another file needs a new pipeline";
    source->stopBlocking();
}

TEST_F(GstInputsTest, VideoFileLoops)
{
    const QString clip = m_dir.filePath(QStringLiteral("loop.avi"));
    ASSERT_EQ(makeTestClip(clip, 10), QString());

    auto source = create(application::makeInputDefinition(
        InputType::VideoFile, QStringLiteral("Loop"),
        QJsonObject{{QLatin1String(keys::kFilePath), clip}, {QLatin1String(keys::kLoop), true}}));
    source->start();
    source->play();
    // More frames than the clip contains proves it restarted.
    ASSERT_TRUE(waitForFrames(*source, 25)) << source->statusMessage().toStdString();
    EXPECT_EQ(source->status(), InputStatus::Running);
    source->stopBlocking();
}

TEST_F(GstInputsTest, ImageIsShownContinuously)
{
    const QString imagePath = m_dir.filePath(QStringLiteral("logo.png"));
    QImage image(64, 48, QImage::Format_ARGB32);
    image.fill(Qt::red);
    ASSERT_TRUE(image.save(imagePath));

    auto source = create(application::makeInputDefinition(
        InputType::Image, QStringLiteral("Logo"),
        QJsonObject{{QLatin1String(keys::kFilePath), imagePath}}));
    source->start();
    ASSERT_TRUE(waitForFrames(*source, 3)) << source->statusMessage().toStdString();
    EXPECT_EQ(source->lastFrame().size(), QSize(64, 48));
    EXPECT_EQ(source->status(), InputStatus::Running);
    source->stopBlocking();
}

TEST_F(GstInputsTest, MissingFileReportsError)
{
    auto source = create(application::makeInputDefinition(
        InputType::VideoFile, QStringLiteral("Missing"),
        QJsonObject{{QLatin1String(keys::kFilePath), m_dir.filePath(QStringLiteral("nope.mp4"))}}));
    source->start();
    EXPECT_EQ(source->status(), InputStatus::Error);
    EXPECT_TRUE(source->statusMessage().contains(QStringLiteral("not found")));
}

TEST_F(GstInputsTest, CorruptFileReportsError)
{
    const QString path = m_dir.filePath(QStringLiteral("corrupt.mp4"));
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(QByteArray(64 * 1024, 'x'));
    file.close();

    auto source = create(application::makeInputDefinition(
        InputType::VideoFile, QStringLiteral("Corrupt"),
        QJsonObject{{QLatin1String(keys::kFilePath), path}}));
    source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->status() == InputStatus::Error; }, kTimeoutMs))
        << inputs::inputStatusName(source->status()).toStdString();
    m_factory.waitIdle();
}

TEST_F(GstInputsTest, RapidRestartsStayConsistent)
{
    auto source = create(
        application::makeInputDefinition(InputType::TestPattern, QStringLiteral("Bars")));
    for (int i = 0; i < 10; ++i) {
        source->start();
        source->stop();
    }
    source->start();
    ASSERT_TRUE(waitForFrames(*source, 3));
    EXPECT_EQ(source->status(), InputStatus::Running);
    source->stopBlocking();
}

TEST_F(GstInputsTest, MultipleSourcesRunTogetherWithInputManager)
{
    application::ProjectManager projects;
    application::ProjectSettings settings;
    settings.name = QStringLiteral("Show");
    settings.video = smallFormat();
    ASSERT_TRUE(projects.createProject(m_dir.filePath(QStringLiteral("show.flsproj")), settings));

    inputs::InputManager manager(projects, m_factory);
    std::vector<QUuid> ids;
    for (const char* pattern : {"smpte", "ball", "snow"}) {
        auto added = projects.addInput(application::makeInputDefinition(
            InputType::TestPattern, QString::fromLatin1(pattern),
            QJsonObject{{QLatin1String(keys::kPattern), QString::fromLatin1(pattern)}}));
        ASSERT_TRUE(added);
        ids.push_back(added.value().id);
    }
    for (const QUuid& id : ids) {
        ASSERT_NE(manager.source(id), nullptr);
        ASSERT_TRUE(waitForFrames(*manager.source(id), 3));
    }

    ASSERT_TRUE(projects.removeInput(ids.front()));
    EXPECT_EQ(manager.source(ids.front()), nullptr);
    manager.shutdown();
}

// Providers that report no plugging are asked again every few seconds (macOS). Listing only,
// no device is opened. Nothing changes while nothing is plugged: no event, same list.
TEST_F(GstInputsTest, PolledDeviceListsStayStable)
{
    for (const auto kind : {media::DeviceMonitor::Kind::Camera, media::DeviceMonitor::Kind::AudioInput}) {
        media::DeviceMonitor monitor(kind);
        int changes = 0;
        QObject::connect(&monitor, &media::DeviceMonitor::devicesChanged, [&]() { ++changes; });
        ASSERT_TRUE(monitor.start());
        QTest::qWait(1500); // the first list
        const QList<media::MediaDevice> first = monitor.devices();
        const int changesBefore = changes;
        QTest::qWait(kind == media::DeviceMonitor::Kind::Camera ? 4500 : 5500); // two polls, one
        EXPECT_EQ(changes, changesBefore);
        EXPECT_EQ(monitor.devices(), first);
    }
    // Destroyed while its first list or a poll may still run.
    for (int i = 0; i < 5; ++i) {
        media::DeviceMonitor monitor(media::DeviceMonitor::Kind::Camera);
        ASSERT_TRUE(monitor.start());
        QTest::qWait(i * 500);
    }
}

// Refresh in the Add Input dialog: the devices are listed again at once; with nothing
// plugged in or out the list stays as it was, without a change reported.
TEST_F(GstInputsTest, RescanListsTheDevicesAgain)
{
    for (const auto kind : {media::DeviceMonitor::Kind::Camera, media::DeviceMonitor::Kind::AudioInput}) {
        media::DeviceMonitor monitor(kind);
        int changes = 0;
        QObject::connect(&monitor, &media::DeviceMonitor::devicesChanged, [&]() { ++changes; });
        monitor.rescan(); // not started: nothing happens
        ASSERT_TRUE(monitor.start());
        QTest::qWait(1500); // the first list
        const QList<media::MediaDevice> first = monitor.devices();
        const int changesBefore = changes;
        monitor.rescan();
        monitor.rescan(); // while the first still runs
        QTest::qWait(3000);
        EXPECT_EQ(changes, changesBefore);
        EXPECT_EQ(monitor.devices(), first);
    }
}

// Capture devices and webcams are listed as a camera and an audio input (ids as macOS gives
// them, 2026-12-13): the camera's sound is found by name, product or USB location.
TEST(CameraSound, FindsTheAudioInputOfACamera)
{
    const QList<media::MediaDevice> audio = {
        {QStringLiteral("MSLoopbackDriverDevice_UID"), QStringLiteral("Microsoft Teams Audio")},
        {QStringLiteral("BuiltInMicrophoneDevice"), QStringLiteral("MacBook Pro Microphone")},
        {QStringLiteral("AppleUSBAudioEngine:MACROSILICON:usb video:2120000:3"), QStringLiteral("usb audio")},
        {QStringLiteral("AppleUSBAudioEngine:Elgato:Cam Link 4K:0001A2B3C4D50:4"), QStringLiteral("Cam Link 4K")},
    };
    const auto camLink = media::audioOfCamera({QStringLiteral("0x22300000fd90066"), QStringLiteral("Cam Link 4K")}, audio);
    ASSERT_TRUE(camLink);
    EXPECT_EQ(camLink->displayName, QStringLiteral("Cam Link 4K"));
    // MacroSilicon HDMI capture (Vention): "usb video" and "usb audio".
    const auto stick = media::audioOfCamera({QStringLiteral("0x2120000534d2109"), QStringLiteral("usb video")}, audio);
    ASSERT_TRUE(stick);
    EXPECT_EQ(stick->displayName, QStringLiteral("usb audio"));
    // Same device under another name: found by its USB location.
    const auto renamed = media::audioOfCamera({QStringLiteral("0x2120000534d2109"), QStringLiteral("HDMI Capture")}, audio);
    ASSERT_TRUE(renamed);
    EXPECT_EQ(renamed->id, stick->id);
    // The built-in camera has no audio input of its own (the microphone is a separate device).
    EXPECT_FALSE(media::audioOfCamera(
        {QStringLiteral("6C707041-05AC-0010-0007-000000000001"), QStringLiteral("MacBook Pro Camera")}, audio));
    // Another USB device at another place: video only.
    EXPECT_FALSE(media::audioOfCamera({QStringLiteral("0x1110000123445678"), QStringLiteral("Webcam")}, audio));
}

// Windows: a device's microphone is named "<kind> (<device>)" (names from a user's log).
TEST(CameraSound, WindowsMicrophoneIsFoundByTheNameInParentheses)
{
    const QList<media::MediaDevice> audio = {
        {QStringLiteral("Default Audio Capture Device"), QStringLiteral("Default Audio Capture Device")},
        {QStringLiteral("Speakers (Realtek(R) Audio)"), QStringLiteral("Speakers (Realtek(R) Audio)")},
        {QStringLiteral("Capture Input terminal (HD Audio)"), QStringLiteral("Capture Input terminal (HD Audio)")},
        {QStringLiteral("OBSBOT Tiny2 Microphone (OBSBOT Tiny2 Audio)"), QStringLiteral("OBSBOT Tiny2 Microphone (OBSBOT Tiny2 Audio)")},
        {QStringLiteral("Digital Audio Interface (Cam Link 4K)"), QStringLiteral("Digital Audio Interface (Cam Link 4K)")},
        {QStringLiteral("Microphone Array (Realtek(R) Audio)"), QStringLiteral("Microphone Array (Realtek(R) Audio)")},
    };
    const auto of = [&](const char* camera) {
        const auto found = media::audioOfCamera({QLatin1String(camera), QLatin1String(camera)}, audio);
        return found ? found->displayName : QString();
    };
    EXPECT_EQ(of("Cam Link 4K"), QStringLiteral("Digital Audio Interface (Cam Link 4K)"));
    EXPECT_EQ(of("OBSBOT Tiny 2 StreamCamera"), QStringLiteral("OBSBOT Tiny2 Microphone (OBSBOT Tiny2 Audio)"));
    EXPECT_EQ(of("USB2.0 HD UVC WebCam"), QString()) << "the laptop's microphone is no part of its webcam";
    EXPECT_EQ(of("UHD Camera"), QString()) << "\"HD Audio\" is too short to say";
}

// Reads whether another application has a camera open; the camera is not opened. Cameras
// that are listed can be looked up again by id (as when an input opens one).
TEST_F(GstInputsTest, CameraInUseIsReadWithoutOpeningIt)
{
    EXPECT_FALSE(media::cameraInUseElsewhere(QString()));
    EXPECT_FALSE(media::cameraInUseElsewhere(QStringLiteral("no-such-camera")));
    EXPECT_EQ(media::cameraIndex(QStringLiteral("no-such-camera")), -1);
    media::DeviceMonitor monitor(media::DeviceMonitor::Kind::Camera);
    ASSERT_TRUE(monitor.start());
    QTest::qWait(1000);
    for (const media::MediaDevice& camera : monitor.devices()) {
        std::cout << "Camera " << camera.displayName.toStdString() << ": "
                  << (media::cameraInUseElsewhere(camera.id) ? "in use elsewhere" : "free") << '\n';
        // The place looked up before opening is the one GStreamer gives the camera.
        GstElement* source = monitor.createElement(camera);
        ASSERT_NE(source, nullptr);
        gst_object_ref_sink(source);
        if (g_object_class_find_property(G_OBJECT_GET_CLASS(source), "device-index")) {
            gint index = -1;
            g_object_get(source, "device-index", &index, nullptr);
            EXPECT_EQ(media::cameraIndex(camera.id), index) << camera.displayName.toStdString();
        }
        gst_object_unref(source);
        GstCaps* caps = monitor.capabilities(camera);
        EXPECT_NE(caps, nullptr) << camera.displayName.toStdString();
        if (caps) {
            gst_caps_unref(caps);
        }
    }
}

TEST_F(GstInputsTest, CameraCaptureNeedsHardware)
{
    if (qEnvironmentVariableIntValue("FUSION_TEST_CAMERA") != 1) {
        GTEST_SKIP() << "Set FUSION_TEST_CAMERA=1 to test a connected camera (hardware validation).";
    }
    media::DeviceMonitor monitor;
    ASSERT_TRUE(monitor.start());
    ASSERT_TRUE(QTest::qWaitFor([&]() { return !monitor.devices().isEmpty(); }, kTimeoutMs))
        << "No camera found";
    const media::MediaDevice device = monitor.devices().constFirst();

    media::GstInputSourceFactory factory(&monitor);
    auto source = factory.create(
        application::makeInputDefinition(
            InputType::Camera, device.displayName,
            QJsonObject{{QLatin1String(keys::kDeviceId), device.id},
                        {QLatin1String(keys::kDeviceName), device.displayName}}),
        {1920, 1080, {30, 1}});
    source->start();
    ASSERT_TRUE(waitForFrames(*source, 10)) << source->statusMessage().toStdString();
    const QSize size = source->lastFrame().size();
    EXPECT_GT(size.width(), size.height()) << "expected a landscape capture format";
    source->stopBlocking();
}

TEST_F(GstInputsTest, ReplayWithoutClipWaitsForOne)
{
    auto source = create(application::makeInputDefinition(InputType::Replay, QStringLiteral("Replay")));
    source->start();
    EXPECT_EQ(source->status(), InputStatus::Stopped);
    EXPECT_FALSE(source->statusMessage().isEmpty());
    EXPECT_TRUE(source->hasPlayback());
    source->stopBlocking();
}

TEST_F(GstInputsTest, ReplayPlaysItsRangeAtTheChosenSpeed)
{
    const QString clip = m_dir.filePath(QStringLiteral("replay.avi"));
    ASSERT_EQ(makeTestClip(clip, 90), QString()); // 3 s

    std::atomic<int> audioSamples{0};
    auto source = create(application::makeInputDefinition(InputType::Replay, QStringLiteral("Replay")));
    const QUuid id = source->inputId();
    const auto consumer = m_factory.audioHub().addConsumer([&](const QUuid& from, GstSample*) {
        if (from == id) {
            audioSamples.fetch_add(1);
        }
    });
    source->start();
    source->loadReplay({clip, 1000, 1600, 1.0});
    ASSERT_TRUE(waitForFrames(*source, 1)) << source->statusMessage().toStdString();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->playback().durationMs > 0; }, kTimeoutMs));
    EXPECT_NEAR(source->playback().durationMs, 600, 40);
    EXPECT_EQ(source->playback().positionMs, 0);

    // Normal speed: 600 ms of clip in about 600 ms.
    QElapsedTimer timer;
    timer.start();
    source->play();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->playback().ended; }, kTimeoutMs));
    const qint64 normal = timer.elapsed();
    EXPECT_GT(normal, 450);
    EXPECT_LT(normal, 1500);

    // Half speed: about twice as long.
    source->setPlaybackRate(0.5);
    timer.restart();
    source->play();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->playback().ended; }, kTimeoutMs));
    const qint64 slow = timer.elapsed();
    std::cout << "[ INFO     ] replay 600 ms: " << normal << " ms at 100%, " << slow << " ms at 50%"
              << std::endl;
    EXPECT_GT(slow, normal + 400);
    EXPECT_EQ(audioSamples.load(), 0) << "the test clip has no sound";
    m_factory.audioHub().removeConsumer(consumer);
    source->stopBlocking();
}

TEST_F(GstInputsTest, IsoOptionChangesWithoutRestart)
{
    auto definition = application::makeInputDefinition(InputType::TestPattern, QStringLiteral("Bars"));
    auto source = create(definition);
    source->start();
    ASSERT_TRUE(waitForFrames(*source, 1));
    auto changed = definition;
    changed.settings.insert(QLatin1String(keys::kIsoRecord), true);
    EXPECT_TRUE(source->updateDefinition(changed)) << "a camera must not restart for ISO";
    changed.settings.insert(QLatin1String(keys::kPattern), QStringLiteral("ball"));
    EXPECT_FALSE(source->updateDefinition(changed));
    source->stopBlocking();
}

// Sound-only files (music as a backsound): a clip input with the playback controls, its
// sound on the audio hub, and a still black picture.
TEST_F(GstInputsTest, AudioOnlyFilePlaysItsSoundWithAStillPicture)
{
    const QString file = m_dir.filePath(QStringLiteral("music.wav"));
    ASSERT_EQ(makeAudioFile(file, 1000, QStringLiteral("wavenc")), QString());

    auto source = create(application::makeInputDefinition(
        InputType::VideoFile, QStringLiteral("Music"),
        QJsonObject{{QLatin1String(keys::kFilePath), file}, {QLatin1String(keys::kLoop), false}}));
    const QUuid id = source->inputId();
    std::atomic<int> audioSamples{0};
    const auto consumer = m_factory.audioHub().addConsumer([&](const QUuid& from, GstSample*) {
        if (from == id) {
            audioSamples.fetch_add(1);
        }
    });
    source->start();
    ASSERT_TRUE(waitForFrames(*source, 1)) << source->statusMessage().toStdString();
    EXPECT_EQ(source->status(), InputStatus::Running);
    EXPECT_FALSE(source->lastFrame().size().isEmpty()) << "a picture made from the sound";
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->playback().durationMs > 0; }, kTimeoutMs));
    EXPECT_NEAR(source->playback().durationMs, 1000, 50);
    QTest::qWait(200);
    EXPECT_EQ(audioSamples.load(), 0) << "paused: no sound";

    source->play();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return audioSamples.load() > 5; }, kTimeoutMs));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->playback().ended; }, kTimeoutMs));
    EXPECT_EQ(source->status(), InputStatus::Running);
    m_factory.audioHub().removeConsumer(consumer);
    source->stopBlocking();
}

TEST_F(GstInputsTest, AudioOnlyFileLoops)
{
    const QString file = m_dir.filePath(QStringLiteral("loop.wav"));
    ASSERT_EQ(makeAudioFile(file, 400, QStringLiteral("wavenc")), QString());
    auto source = create(application::makeInputDefinition(
        InputType::VideoFile, QStringLiteral("Loop"), QJsonObject{{QLatin1String(keys::kFilePath), file}}));
    source->start();
    ASSERT_TRUE(waitForFrames(*source, 1)) << source->statusMessage().toStdString();
    source->play();
    QTest::qWait(1200); // three times the length
    EXPECT_TRUE(source->playback().playing);
    EXPECT_FALSE(source->playback().ended);
    EXPECT_EQ(source->status(), InputStatus::Running);
    source->stopBlocking();
}

TEST_F(GstInputsTest, Mp3FilePlays)
{
    if (!gst_registry_check_feature_version(gst_registry_get(), "lamemp3enc", 1, 0, 0)) {
        GTEST_SKIP() << "No MP3 encoder (lamemp3enc) to make the test file.";
    }
    const QString file = m_dir.filePath(QStringLiteral("music.mp3"));
    ASSERT_EQ(makeAudioFile(file, 1000, QStringLiteral("lamemp3enc")), QString());
    auto source = create(application::makeInputDefinition(
        InputType::VideoFile, QStringLiteral("Music"), QJsonObject{{QLatin1String(keys::kFilePath), file}}));
    source->start();
    ASSERT_TRUE(waitForFrames(*source, 1)) << source->statusMessage().toStdString();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->playback().durationMs > 0; }, kTimeoutMs));
    EXPECT_NEAR(source->playback().durationMs, 1000, 100);
    source->stopBlocking();
}

// Tiles get fewer frames than monitors, but end up with the newest one.
TEST_F(GstInputsTest, ThumbnailSinksRunAtAReducedRateAndEndOnTheLastFrame)
{
    const QString clip = m_dir.filePath(QStringLiteral("clip.avi"));
    ASSERT_EQ(makeTestClip(clip, 45), QString());
    auto source = create(application::makeInputDefinition(
        InputType::VideoFile, QStringLiteral("Clip"),
        QJsonObject{{QLatin1String(keys::kFilePath), clip}, {QLatin1String(keys::kLoop), false}}));
    QVideoSink monitor;
    QVideoSink tile;
    int monitorFrames = 0;
    int tileFrames = 0;
    QObject::connect(&monitor, &QVideoSink::videoFrameChanged, &monitor, [&]() { ++monitorFrames; });
    QObject::connect(&tile, &QVideoSink::videoFrameChanged, &tile, [&]() { ++tileFrames; });
    source->addVideoSink(&monitor);
    source->addVideoSink(&tile, inputs::InputSource::SinkKind::Thumbnail);
    source->start();
    ASSERT_TRUE(waitForFrames(*source, 1));
    source->play();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->playback().ended; }, kTimeoutMs));
    QTest::qWait(200);
    EXPECT_GT(monitorFrames, 35);
    EXPECT_LT(tileFrames, 30);
    EXPECT_GT(tileFrames, 12);
    EXPECT_EQ(tile.videoFrame().startTime(), source->lastFrame().startTime());
    EXPECT_EQ(monitor.videoFrame(), source->lastFrame());
    source->stopBlocking();
    // Frames outlive their pipeline: they keep the memory they show.
    EXPECT_EQ(tile.videoFrame().toImage().size(), QSize(160, 120));
}
