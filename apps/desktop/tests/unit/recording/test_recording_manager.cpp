#include "../output/fake_output_sink.h"

#include "application/project_manager.h"
#include "recording/recording_manager.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <gtest/gtest.h>

using namespace fusion;
using output::Container;
using recording::RecordingManager;
using recording::RecordingState;

namespace {

constexpr std::uint64_t kGiB = 1024ULL * 1024 * 1024;

class RecordingManagerTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        application::ProjectSettings settings;
        settings.name = QStringLiteral("Sunday: Service");
        ASSERT_TRUE(m_projects.createProject(m_dir.filePath(QStringLiteral("show.flsproj")), settings));
        m_manager = std::make_unique<RecordingManager>(m_projects, m_sinks,
                                                       m_dir.filePath(QStringLiteral("Movies")));
        m_manager->setFreeSpaceProvider([this](const QString&) { return m_free; });
    }

    void TearDown() override { m_manager.reset(); }

    QTemporaryDir m_dir;
    application::ProjectManager m_projects;
    fakes::FakeOutputSinkFactory m_sinks;
    std::unique_ptr<RecordingManager> m_manager;
    std::uint64_t m_free = 100 * kGiB;
};

} // namespace

TEST(RecordingFileName, UsesProjectNameAndTimeWithSafeCharacters)
{
    const QDateTime time(QDate(2026, 12, 11), QTime(14, 5, 9));
    EXPECT_EQ(RecordingManager::fileNameFor(QStringLiteral("Sunday: Service/1"), time,
                                            application::RecordingFormat::Mkv),
              QStringLiteral("Sunday_ Service_1 2026-12-11 14-05-09.mkv"));
    EXPECT_EQ(RecordingManager::fileNameFor(QStringLiteral("  "), time, application::RecordingFormat::Mp4),
              QStringLiteral("Recording 2026-12-11 14-05-09.mp4"));
}

TEST_F(RecordingManagerTest, RecordsToTheDefaultFolderAsMkv)
{
    m_manager->start();
    EXPECT_EQ(m_manager->status().state, RecordingState::Starting);
    auto* sink = m_sinks.last();
    ASSERT_NE(sink, nullptr);
    EXPECT_EQ(sink->config.container, Container::Matroska);
    EXPECT_TRUE(sink->config.target.startsWith(m_dir.filePath(QStringLiteral("Movies/Sunday_ Service "))))
        << sink->config.target.toStdString();
    EXPECT_TRUE(sink->config.target.endsWith(QStringLiteral(".mkv")));
    EXPECT_TRUE(QDir(m_dir.filePath(QStringLiteral("Movies"))).exists());
    EXPECT_EQ(sink->config.videoBitrateKbps, 20000);

    sink->run();
    EXPECT_EQ(m_manager->status().state, RecordingState::Recording);
    QSignalSpy finished(m_manager.get(), &RecordingManager::recordingFinished);
    m_manager->stop();
    EXPECT_EQ(m_manager->status().state, RecordingState::Stopping);
    sink->finish();
    EXPECT_EQ(m_manager->status().state, RecordingState::Idle);
    ASSERT_EQ(finished.count(), 1);
    EXPECT_EQ(finished.at(0).at(0).toString(), sink->config.target);
}

TEST_F(RecordingManagerTest, TheDefaultFolderCanChangeAndSnapshotsGoWithTheRecordings)
{
    const QDateTime time(QDate(2026, 12, 14), QTime(19, 30, 5));
    EXPECT_EQ(m_manager->snapshotPath(time),
              m_dir.filePath(QStringLiteral("Movies/Sunday_ Service Program 2026-12-14 19-30-05.png")));

    m_manager->setDefaultDirectory(m_dir.filePath(QStringLiteral("Show")));
    EXPECT_EQ(m_manager->recordingDirectory(), m_dir.filePath(QStringLiteral("Show")));
    ASSERT_TRUE(QDir().mkpath(m_dir.filePath(QStringLiteral("Show"))));
    QFile taken(m_dir.filePath(QStringLiteral("Show/Sunday_ Service Program 2026-12-14 19-30-05.png")));
    ASSERT_TRUE(taken.open(QIODevice::WriteOnly));
    taken.close();
    EXPECT_EQ(m_manager->snapshotPath(time),
              m_dir.filePath(QStringLiteral("Show/Sunday_ Service Program 2026-12-14 19-30-05 (2).png")))
        << "a second snapshot in the same second gets a number";

    // The project's own folder wins over the default, for recordings and snapshots.
    auto outputs = m_projects.currentProject()->outputs;
    outputs.recording.directory = m_dir.filePath(QStringLiteral("rec"));
    ASSERT_TRUE(m_projects.updateOutputSettings(outputs));
    EXPECT_TRUE(m_manager->snapshotPath(time).startsWith(m_dir.filePath(QStringLiteral("rec/"))));
}

TEST_F(RecordingManagerTest, RecordsTheChosenAudioBus)
{
    m_manager->start();
    ASSERT_NE(m_sinks.last(), nullptr);
    EXPECT_FALSE(m_sinks.last()->config.audioSourceId.has_value()) << "master by default";
    m_manager->stop();
    m_sinks.last()->finish();

    auto outputs = m_projects.currentProject()->outputs;
    outputs.recording.audioBus = application::AudioBus::B;
    ASSERT_TRUE(m_projects.updateOutputSettings(outputs));
    m_manager->start();
    ASSERT_NE(m_sinks.last(), nullptr);
    EXPECT_EQ(m_sinks.last()->config.audioSourceId,
              application::audioBusHubId(application::AudioBus::B));
}

TEST_F(RecordingManagerTest, UsesTheProfileFolderAndFormat)
{
    auto outputs = m_projects.currentProject()->outputs;
    outputs.recording.directory = m_dir.filePath(QStringLiteral("rec"));
    outputs.recording.format = application::RecordingFormat::Mp4;
    ASSERT_TRUE(m_projects.updateOutputSettings(outputs));
    m_manager->start();
    ASSERT_NE(m_sinks.last(), nullptr);
    EXPECT_EQ(m_sinks.last()->config.container, Container::Mp4);
    EXPECT_TRUE(m_sinks.last()->config.target.startsWith(m_dir.filePath(QStringLiteral("rec/"))));
    EXPECT_TRUE(m_sinks.last()->config.target.endsWith(QStringLiteral(".mp4")));
}

TEST_F(RecordingManagerTest, DoesNotOverwriteAnExistingFile)
{
    m_manager->start();
    ASSERT_NE(m_sinks.last(), nullptr);
    const QString first = m_sinks.last()->config.target;
    QFile file(first);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.close();
    m_sinks.last()->run();
    m_manager->stop();
    m_sinks.last()->finish();
    m_manager->start();
    ASSERT_NE(m_sinks.last(), nullptr);
    const QString second = m_sinks.last()->config.target;
    if (second.section(QLatin1Char(' '), 0, -2) == first.section(QLatin1Char(' '), 0, -2)) {
        // Started within the same second: a counter keeps the names apart.
        EXPECT_NE(second, first);
    }
}

TEST_F(RecordingManagerTest, RefusesToStartWithLittleDiskSpace)
{
    m_free = 500ULL * 1024 * 1024;
    QSignalSpy errors(m_manager.get(), &RecordingManager::errorOccurred);
    m_manager->start();
    EXPECT_EQ(m_manager->status().state, RecordingState::Error);
    EXPECT_EQ(errors.count(), 1);
    EXPECT_TRUE(m_sinks.created.empty());
}

TEST_F(RecordingManagerTest, StopsWhenTheDiskIsAlmostFull)
{
    m_manager->start();
    auto* sink = m_sinks.last();
    ASSERT_NE(sink, nullptr);
    sink->run();
    m_free = 100ULL * 1024 * 1024;
    QSignalSpy errors(m_manager.get(), &RecordingManager::errorOccurred);
    ASSERT_TRUE(errors.wait(2000));
    EXPECT_EQ(sink->stops, 1);
    EXPECT_EQ(m_manager->status().state, RecordingState::Stopping);
}

TEST_F(RecordingManagerTest, SinkFailureIsAnError)
{
    m_manager->start();
    ASSERT_NE(m_sinks.last(), nullptr);
    m_sinks.last()->fail(QStringLiteral("Disk error"));
    EXPECT_EQ(m_manager->status().state, RecordingState::Error);
    EXPECT_EQ(m_manager->status().error, QStringLiteral("Disk error"));
    EXPECT_FALSE(m_manager->isActive());
}

TEST_F(RecordingManagerTest, ShutdownFinishesTheFile)
{
    m_manager->start();
    auto* sink = m_sinks.last();
    ASSERT_NE(sink, nullptr);
    sink->run();
    m_manager->shutdown(1000);
    EXPECT_EQ(m_sinks.blockingStops, 1);
    EXPECT_FALSE(m_manager->isActive());
}

TEST_F(RecordingManagerTest, RecordsMarkedInputsAsIsoFilesWithTheProgram)
{
    namespace keys = application::input_settings;
    using application::InputType;
    const auto camera = m_projects.addInput(application::makeInputDefinition(
        InputType::Camera, QStringLiteral("Cam/1"),
        QJsonObject{{QLatin1String(keys::kDeviceId), QStringLiteral("cam")}, {QLatin1String(keys::kIsoRecord), true}}));
    const auto clip = m_projects.addInput(application::makeInputDefinition(
        InputType::VideoFile, QStringLiteral("Clip"),
        QJsonObject{{QLatin1String(keys::kFilePath), QStringLiteral("/clip.mp4")}, {QLatin1String(keys::kIsoRecord), true}}));
    ASSERT_TRUE(m_projects.addInput(application::makeInputDefinition(InputType::TestPattern, QStringLiteral("Bars"))));
    ASSERT_TRUE(m_projects.addInput(application::makeInputDefinition(
        InputType::Image, QStringLiteral("Logo"),
        QJsonObject{{QLatin1String(keys::kFilePath), QStringLiteral("/logo.png")}, {QLatin1String(keys::kIsoRecord), true}})));
    ASSERT_TRUE(camera && clip);

    m_manager->start();
    ASSERT_EQ(m_sinks.created.size(), 3u) << "program + camera + clip (not the image)";
    auto* program = m_sinks.created[0].data();
    auto* cameraIso = m_sinks.created[1].data();
    auto* clipIso = m_sinks.created[2].data();
    EXPECT_TRUE(program->config.videoSourceId.isNull());
    EXPECT_FALSE(program->config.audioSourceId.has_value());
    EXPECT_EQ(cameraIso->config.videoSourceId, camera.value().id);
    EXPECT_EQ(cameraIso->config.audioSourceId, std::optional<QUuid>(QUuid())) << "camera: silent audio";
    EXPECT_EQ(clipIso->config.audioSourceId, std::optional<QUuid>(clip.value().id));
    const QString base = program->config.target.chopped(4);
    EXPECT_EQ(cameraIso->config.target, base + QStringLiteral(" - Cam_1.mkv"));
    EXPECT_EQ(clipIso->config.target, base + QStringLiteral(" - Clip.mkv"));
    EXPECT_EQ(m_manager->status().isoActive, 2);

    for (auto* sink : {program, cameraIso, clipIso}) {
        sink->run();
    }
    program->currentStats.droppedFrames = 4;
    clipIso->currentStats.droppedFrames = 3;
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_manager->status().droppedFrames == 7; }, 3000))
        << "lost frames of the ISO files count with the program's";
    QSignalSpy finished(m_manager.get(), &RecordingManager::recordingFinished);
    m_manager->stop();
    EXPECT_EQ(cameraIso->stops, 1);
    EXPECT_EQ(clipIso->stops, 1);
    program->finish();
    cameraIso->finish();
    EXPECT_EQ(m_manager->status().state, RecordingState::Stopping) << "waits for every ISO file";
    EXPECT_EQ(finished.count(), 0);
    clipIso->finish();
    EXPECT_EQ(m_manager->status().state, RecordingState::Idle);
    EXPECT_EQ(finished.count(), 1);
    EXPECT_EQ(m_manager->status().isoFiles.size(), 2);
}

TEST_F(RecordingManagerTest, IsoFailureDoesNotStopTheRecording)
{
    namespace keys = application::input_settings;
    ASSERT_TRUE(m_projects.addInput(application::makeInputDefinition(
        application::InputType::TestPattern, QStringLiteral("Bars"),
        QJsonObject{{QLatin1String(keys::kIsoRecord), true}})));
    m_manager->start();
    ASSERT_EQ(m_sinks.created.size(), 2u);
    QSignalSpy errors(m_manager.get(), &RecordingManager::errorOccurred);
    m_sinks.created[0]->run();
    m_sinks.created[1]->fail(QStringLiteral("encoder broke"));
    EXPECT_EQ(m_manager->status().state, RecordingState::Recording);
    ASSERT_EQ(errors.count(), 1);
    EXPECT_TRUE(errors.at(0).at(0).toString().contains(QStringLiteral("Bars")));
    EXPECT_EQ(m_manager->status().isoActive, 0);
    EXPECT_TRUE(m_manager->status().isoFiles.isEmpty());

    m_manager->stop();
    m_sinks.created[0]->finish();
    EXPECT_EQ(m_manager->status().state, RecordingState::Idle);
}

TEST_F(RecordingManagerTest, ConvertsFinishedMatroskaToMp4)
{
    fakes::FakeRemuxer remuxer;
    m_manager->setRemuxer(&remuxer);
    auto outputs = m_projects.currentProject()->outputs;
    outputs.recording.convertToMp4 = true;
    ASSERT_TRUE(m_projects.updateOutputSettings(outputs));

    m_manager->start();
    auto* sink = m_sinks.last();
    sink->run();
    QFile file(sink->config.target); // the fake writes nothing; conversion needs a file
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("mkv");
    file.close();
    m_manager->stop();
    sink->finish();

    ASSERT_EQ(remuxer.jobs.size(), 1u);
    EXPECT_EQ(remuxer.jobs[0].inputs, QStringList{sink->config.target});
    EXPECT_EQ(remuxer.jobs[0].output, sink->config.target.chopped(4) + QStringLiteral(".mp4"));
    EXPECT_EQ(remuxer.jobs[0].container, Container::Mp4);
    EXPECT_EQ(m_manager->status().converting, 1);
    QSignalSpy converted(m_manager.get(), &RecordingManager::conversionFinished);
    remuxer.complete();
    EXPECT_EQ(m_manager->status().converting, 0);
    EXPECT_EQ(converted.count(), 1);
}

TEST_F(RecordingManagerTest, Mp4RecordingsAreNotConvertedAgain)
{
    fakes::FakeRemuxer remuxer;
    m_manager->setRemuxer(&remuxer);
    auto outputs = m_projects.currentProject()->outputs;
    outputs.recording.convertToMp4 = true;
    outputs.recording.format = application::RecordingFormat::Mp4;
    ASSERT_TRUE(m_projects.updateOutputSettings(outputs));
    m_manager->start();
    m_sinks.last()->run();
    m_manager->stop();
    m_sinks.last()->finish();
    EXPECT_TRUE(remuxer.jobs.empty());
}
