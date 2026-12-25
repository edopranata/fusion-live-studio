#include "application/playlist.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/gst_utils.h"
#include "gstreamer/sample_hub.h"
#include "inputs/input_source.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <gst/gst.h>
#include <gst/video/video.h>
#include <gtest/gtest.h>

#include <atomic>

using namespace fusion;
using application::InputType;
using inputs::InputSource;
using inputs::InputStatus;
namespace keys = application::playlist_settings;

namespace {

constexpr int kTimeoutMs = 10000;

// A short sound-only WAV file; empty result on success.
QString makeSound(const QString& path, int milliseconds)
{
    const QString description =
        QStringLiteral("audiotestsrc num-buffers=%1 samplesperbuffer=441 ! audio/x-raw,rate=44100,channels=2 "
                       "! audioconvert ! wavenc ! filesink location=\"%2\"")
            .arg(milliseconds / 10)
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

class PlaylistInputTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        ASSERT_TRUE(media::initializeGStreamer());
        ASSERT_TRUE(m_dir.isValid());
    }
    void TearDown() override
    {
        if (m_source) {
            m_source->stopBlocking();
        }
    }

    QString sound(const QString& name, int milliseconds)
    {
        const QString path = m_dir.filePath(name);
        EXPECT_EQ(makeSound(path, milliseconds), QString());
        return path;
    }
    void setFiles(const QStringList& files, QJsonObject options = {})
    {
        QJsonArray tracks;
        for (const QString& file : files) {
            tracks.append(QJsonObject{{QLatin1String(keys::kTrackFile), file}});
        }
        options.insert(QLatin1String(keys::kTracks), tracks);
        m_input.settings = options;
    }
    void start(const QStringList& files, const QJsonObject& options = {})
    {
        m_input = application::makeInputDefinition(InputType::Playlist, QStringLiteral("Music"));
        setFiles(files, options);
        m_source = m_factory.create(m_input, {640, 360, {30, 1}});
        m_source->start();
        ASSERT_TRUE(QTest::qWaitFor([&]() { return m_source->status() == InputStatus::Running; }, kTimeoutMs))
            << m_source->statusMessage().toStdString();
    }
    bool atFile(int page, int timeoutMs = kTimeoutMs) const
    {
        return QTest::qWaitFor([&]() { return m_source->playback().page == page; }, timeoutMs);
    }

    QTemporaryDir m_dir;
    media::GstInputSourceFactory m_factory{nullptr};
    application::InputDefinition m_input;
    std::unique_ptr<InputSource> m_source;
};

} // namespace

TEST_F(PlaylistInputTest, PlaysTheFilesOneAfterTheOtherAndStopsAtTheEnd)
{
    start({sound(QStringLiteral("one.wav"), 500), sound(QStringLiteral("two.wav"), 500),
           sound(QStringLiteral("three.wav"), 500)},
          {{QLatin1String(application::input_settings::kLoop), false}});
    EXPECT_EQ(m_source->playback().page, 1);
    EXPECT_EQ(m_source->playback().pageCount, 3);
    EXPECT_EQ(m_source->playback().title, QStringLiteral("one"));
    EXPECT_FALSE(m_source->playback().playing) << "waits like a clip until it is played";

    const QUuid id = m_source->inputId();
    std::atomic<int> sound{0};
    const auto consumer = m_factory.audioHub().addConsumer([&](const QUuid& from, GstSample*) {
        if (from == id) {
            sound.fetch_add(1);
        }
    });
    QElapsedTimer clock;
    clock.start();
    m_source->play();
    ASSERT_TRUE(atFile(2));
    EXPECT_EQ(m_source->playback().title, QStringLiteral("two"));
    ASSERT_TRUE(atFile(3));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_source->playback().ended; }, kTimeoutMs));
    const qint64 took = clock.elapsed();
    EXPECT_GE(took, 1300) << "all three files were played";
    EXPECT_LT(took, 3000) << "without gaps between them";
    EXPECT_GT(sound.load(), 10);
    EXPECT_EQ(m_source->status(), InputStatus::Running);
    m_factory.audioHub().removeConsumer(consumer);

    // Played again: from the first file.
    m_source->play();
    EXPECT_TRUE(atFile(1));
    EXPECT_TRUE(m_source->playback().playing);
}

TEST_F(PlaylistInputTest, LoopPlaysTheFirstFileAgainAfterTheLast)
{
    start({sound(QStringLiteral("a.wav"), 400), sound(QStringLiteral("b.wav"), 400)});
    m_source->play();
    ASSERT_TRUE(atFile(2));
    ASSERT_TRUE(atFile(1)) << "around again";
    EXPECT_TRUE(m_source->playback().playing);
    EXPECT_FALSE(m_source->playback().ended);
}

TEST_F(PlaylistInputTest, PreviousNextAndFromTheStart)
{
    start({sound(QStringLiteral("a.wav"), 3000), sound(QStringLiteral("b.wav"), 3000),
           sound(QStringLiteral("c.wav"), 3000)},
          {{QLatin1String(application::input_settings::kLoop), false}});
    m_source->pageCommand(InputSource::PageCommand::Back);
    QTest::qWait(200);
    EXPECT_EQ(m_source->playback().page, 1) << "nothing before the first file without loop";
    m_source->pageCommand(InputSource::PageCommand::Forward);
    ASSERT_TRUE(atFile(2));
    EXPECT_EQ(m_source->playback().title, QStringLiteral("b"));
    EXPECT_FALSE(m_source->playback().playing) << "a paused playlist stays paused";
    m_source->play();
    m_source->pageCommand(InputSource::PageCommand::Forward);
    ASSERT_TRUE(atFile(3));
    EXPECT_TRUE(m_source->playback().playing);
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_source->playback().positionMs > 200; }, kTimeoutMs))
        << "the chosen file plays";
    m_source->pageCommand(InputSource::PageCommand::Home);
    EXPECT_TRUE(atFile(1));
    EXPECT_EQ(m_source->status(), InputStatus::Running);
}

TEST_F(PlaylistInputTest, MissingFileIsSkipped)
{
    start({m_dir.filePath(QStringLiteral("gone.wav")), sound(QStringLiteral("here.wav"), 400),
           m_dir.filePath(QStringLiteral("gone too.wav")), sound(QStringLiteral("last.wav"), 400)},
          {{QLatin1String(application::input_settings::kLoop), false}});
    EXPECT_EQ(m_source->playback().page, 2);
    EXPECT_EQ(m_source->playback().title, QStringLiteral("here"));
    m_source->play();
    ASSERT_TRUE(atFile(4));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_source->playback().ended; }, kTimeoutMs));
    EXPECT_EQ(m_source->status(), InputStatus::Running);
}

TEST_F(PlaylistInputTest, ChangedListKeepsTheFilePlaying)
{
    const QString a = sound(QStringLiteral("a.wav"), 3000);
    const QString b = sound(QStringLiteral("b.wav"), 3000);
    const QString c = sound(QStringLiteral("c.wav"), 3000);
    start({a, b, c});
    m_source->play();
    m_source->pageCommand(InputSource::PageCommand::Forward);
    ASSERT_TRUE(atFile(2));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_source->playback().positionMs > 300; }, kTimeoutMs));
    QSignalSpy status(m_source.get(), &InputSource::statusChanged);

    setFiles({c, b}); // a removed, b now the last
    EXPECT_TRUE(m_source->updateDefinition(m_input));
    EXPECT_EQ(m_source->playback().page, 2);
    EXPECT_EQ(m_source->playback().pageCount, 2);
    EXPECT_EQ(m_source->playback().title, QStringLiteral("b"));
    EXPECT_GT(m_source->playback().positionMs, 300) << "b goes on";

    setFiles({a, c}); // b removed: the first file plays
    EXPECT_TRUE(m_source->updateDefinition(m_input));
    EXPECT_TRUE(atFile(1));
    EXPECT_EQ(m_source->playback().title, QStringLiteral("a"));
    EXPECT_TRUE(m_source->playback().playing);
    EXPECT_EQ(status.count(), 0) << "the input keeps running";
}

TEST_F(PlaylistInputTest, SoundPictureHasTheProgramShapeAndChangesWhilePlaying)
{
    start({sound(QStringLiteral("a.wav"), 3000)});
    const QUuid id = m_source->inputId();
    std::atomic<int> frames{0};
    std::atomic<int> width{0};
    std::atomic<int> height{0};
    const auto consumer = m_factory.sampleHub().addConsumer([&](const QUuid& from, GstSample* sample) {
        if (from != id) {
            return;
        }
        GstVideoInfo info;
        if (gst_video_info_from_caps(&info, gst_sample_get_caps(sample))) {
            width = GST_VIDEO_INFO_WIDTH(&info);
            height = GST_VIDEO_INFO_HEIGHT(&info);
        }
        frames.fetch_add(1);
    });
    m_source->play();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return frames.load() > 5; }, kTimeoutMs));
    EXPECT_EQ(width.load(), 640) << "drawn in the program's shape, sharp";
    EXPECT_EQ(height.load(), 360);
    const int counted = frames.load();
    QTest::qWait(1000);
    const int perSecond = frames.load() - counted;
    EXPECT_GE(perSecond, 24) << "the program's 30 frames a second";
    EXPECT_LE(perSecond, 36) << "not a frame for every buffer of sound";

    QSignalSpy status(m_source.get(), &InputSource::statusChanged);
    for (const auto picture : application::soundPictures()) {
        m_input.settings.insert(QLatin1String(application::input_settings::kSoundPicture),
                                application::soundPictureName(picture));
        EXPECT_TRUE(m_source->updateDefinition(m_input));
        const int before = frames.load();
        EXPECT_TRUE(QTest::qWaitFor([&]() { return frames.load() > before + 3; }, kTimeoutMs))
            << application::soundPictureName(picture).toStdString();
    }
    EXPECT_EQ(status.count(), 0) << "the picture changes without a restart";
    m_factory.sampleHub().removeConsumer(consumer);
}

// The next file follows without a flush and with times from 0 again: its picture must not
// wait until its position passes the length of the file before.
TEST_F(PlaylistInputTest, SoundPictureGoesOnInTheNextFile)
{
    start({sound(QStringLiteral("a.wav"), 3000), sound(QStringLiteral("b.wav"), 3000)});
    const QUuid id = m_source->inputId();
    std::atomic<int> frames{0};
    const auto consumer = m_factory.sampleHub().addConsumer([&](const QUuid& from, GstSample*) {
        if (from == id) {
            frames.fetch_add(1);
        }
    });
    m_source->play();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return frames.load() > 5; }, kTimeoutMs));
    ASSERT_TRUE(atFile(2));
    QTest::qWait(500);
    const int counted = frames.load();
    QTest::qWait(1000);
    const int perSecond = frames.load() - counted;
    EXPECT_GE(perSecond, 24) << "the picture goes on in the second file";
    EXPECT_LE(perSecond, 36);
    m_factory.sampleHub().removeConsumer(consumer);
}
