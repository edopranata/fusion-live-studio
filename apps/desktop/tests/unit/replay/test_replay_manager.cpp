#include "../output/fake_output_sink.h"

#include "application/project_manager.h"
#include "inputs/input_manager.h"
#include "inputs/input_source.h"
#include "inputs/input_source_factory.h"
#include "replay/replay_manager.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <gtest/gtest.h>

using namespace fusion;
using application::InputType;
using output::Container;
using replay::BufferState;
using replay::ReplayManager;

namespace {

constexpr qint64 kSecond = 1000000000;
constexpr int kSettleMs = 50;

class ReplaySource : public inputs::InputSource {
public:
    explicit ReplaySource(const application::InputDefinition& input) : InputSource(input.id) {}
    void start() override { setStatus(inputs::InputStatus::Running); }
    void stop() override { setStatus(inputs::InputStatus::Stopped); }
    bool hasPlayback() const override { return true; }
    void loadReplay(const inputs::ReplayClip& clip) override { loaded.push_back(clip); }
    void setPlaybackRate(double rate) override { rates.push_back(rate); }

    std::vector<inputs::ReplayClip> loaded;
    std::vector<double> rates;
};

class Factory : public inputs::InputSourceFactory {
public:
    std::unique_ptr<inputs::InputSource> create(const application::InputDefinition& input,
                                                const application::VideoFormat&) override
    {
        return std::make_unique<ReplaySource>(input);
    }
};

class ReplayManagerTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        application::ProjectSettings settings;
        settings.name = QStringLiteral("Match");
        ASSERT_TRUE(m_projects.createProject(m_dir.filePath(QStringLiteral("match.flsproj")), settings));
        m_inputs = std::make_unique<inputs::InputManager>(m_projects, m_factory);
        m_manager = std::make_unique<ReplayManager>(m_projects, *m_inputs, m_sinks, m_remuxer,
                                                    m_dir.filePath(QStringLiteral("work")));
        m_manager->setSettleMs(kSettleMs);
    }

    void TearDown() override
    {
        m_manager.reset();
        m_inputs.reset();
    }

    QUuid addReplayInput(int bufferSeconds = 20)
    {
        namespace keys = application::input_settings;
        auto added = m_projects.addInput(application::makeInputDefinition(
            InputType::Replay, QStringLiteral("Replay"),
            QJsonObject{{QLatin1String(keys::kBufferSeconds), bufferSeconds}}));
        EXPECT_TRUE(added);
        return added ? added.value().id : QUuid();
    }

    // Starts the buffer and opens segments every two seconds from 0 to (count-1)*2 s.
    fakes::FakeOutputSink* runBuffer(int segments)
    {
        auto* sink = m_sinks.last();
        EXPECT_NE(sink, nullptr);
        sink->run();
        for (int i = 0; i < segments; ++i) {
            const QString path = QDir(m_manager->bufferDirectory()).filePath(QStringLiteral("replay-%1.ts").arg(i));
            QFile file(path);
            EXPECT_TRUE(file.open(QIODevice::WriteOnly));
            sink->openSegment(path, i * 2 * kSecond);
        }
        sink->runningTime = segments * 2 * kSecond;
        return sink;
    }

    ReplaySource* replaySource(const QUuid& id) { return dynamic_cast<ReplaySource*>(m_inputs->source(id)); }

    QTemporaryDir m_dir;
    application::ProjectManager m_projects;
    Factory m_factory;
    fakes::FakeOutputSinkFactory m_sinks;
    fakes::FakeRemuxer m_remuxer;
    std::unique_ptr<inputs::InputManager> m_inputs;
    std::unique_ptr<ReplayManager> m_manager;
};

} // namespace

TEST_F(ReplayManagerTest, NoBufferWithoutAReplayInput)
{
    EXPECT_EQ(m_manager->state(), BufferState::Off);
    EXPECT_TRUE(m_sinks.created.empty());
}

TEST_F(ReplayManagerTest, BuffersTheProgramInRollingSegments)
{
    addReplayInput(30);
    ASSERT_EQ(m_sinks.created.size(), 1u);
    auto* sink = m_sinks.last();
    EXPECT_EQ(m_manager->state(), BufferState::Starting);
    EXPECT_EQ(sink->config.container, Container::SegmentedTs);
    EXPECT_TRUE(sink->config.videoSourceId.isNull()) << "the program";
    EXPECT_FALSE(sink->config.audioSourceId.has_value()) << "the master mix";
    EXPECT_EQ(sink->config.segmentSeconds, ReplayManager::kSegmentSeconds);
    EXPECT_GE(sink->config.maxSegments * sink->config.segmentSeconds, 30);
    EXPECT_EQ(sink->config.keyframeIntervalSec, 1);
    EXPECT_TRUE(sink->config.target.startsWith(m_manager->bufferDirectory()));
    EXPECT_TRUE(QDir(m_manager->bufferDirectory()).exists());

    runBuffer(3);
    EXPECT_EQ(m_manager->state(), BufferState::Buffering);
    EXPECT_DOUBLE_EQ(m_manager->bufferedSeconds(), 6.0);
}

TEST_F(ReplayManagerTest, MarkInAndOutCutsTheCoveringSegmentsIntoAClip)
{
    const QUuid input = addReplayInput();
    auto* sink = runBuffer(5); // segments at 0, 2, 4, 6, 8 s; now 10 s
    sink->runningTime = 3 * kSecond;
    m_manager->markIn();
    EXPECT_TRUE(m_manager->hasMarkIn());
    sink->runningTime = 7 * kSecond;
    m_manager->markOut();
    EXPECT_FALSE(m_manager->hasMarkIn());
    EXPECT_TRUE(m_manager->isCutting());
    EXPECT_TRUE(m_remuxer.jobs.empty()) << "waits until the encoder has written OUT";

    QTest::qWait(kSettleMs + 100);
    ASSERT_EQ(m_remuxer.jobs.size(), 1u);
    const auto& job = m_remuxer.jobs[0];
    ASSERT_EQ(job.inputs.size(), 3) << job.inputs.join(QLatin1Char(' ')).toStdString();
    EXPECT_TRUE(job.inputs[0].endsWith(QStringLiteral("replay-1.ts"))); // 2–4 s
    EXPECT_TRUE(job.inputs[2].endsWith(QStringLiteral("replay-3.ts"))); // 6–8 s
    EXPECT_EQ(job.container, Container::Matroska);
    EXPECT_TRUE(job.output.startsWith(m_manager->eventDirectory()));

    m_remuxer.complete();
    EXPECT_FALSE(m_manager->isCutting());
    ASSERT_EQ(m_manager->events().size(), 1u);
    const replay::ReplayEvent& event = m_manager->events().front();
    EXPECT_EQ(event.startMs, 1000); // 3 s, in a clip that starts at 2 s
    EXPECT_EQ(event.endMs, 5000);
    EXPECT_EQ(m_manager->currentEvent(), event.number);

    auto* source = replaySource(input);
    ASSERT_NE(source, nullptr);
    ASSERT_EQ(source->loaded.size(), 1u);
    EXPECT_EQ(source->loaded[0].path, event.path);
    EXPECT_EQ(source->loaded[0].startMs, 1000);
    EXPECT_EQ(source->loaded[0].endMs, 5000);
    EXPECT_DOUBLE_EQ(source->loaded[0].rate, 1.0);
}

TEST_F(ReplayManagerTest, InstantReplayTakesTheLastSeconds)
{
    addReplayInput();
    runBuffer(6); // now 12 s; default replay length 8 s → 4–12 s
    m_manager->instantReplay();
    QTest::qWait(kSettleMs + 100);
    ASSERT_EQ(m_remuxer.jobs.size(), 1u);
    EXPECT_EQ(m_remuxer.jobs[0].inputs.size(), 4); // segments at 4, 6, 8, 10 s
    m_remuxer.complete();
    ASSERT_EQ(m_manager->events().size(), 1u);
    EXPECT_EQ(m_manager->events()[0].startMs, 0);
    EXPECT_EQ(m_manager->events()[0].durationMs(), 8000);
}

TEST_F(ReplayManagerTest, ReplayStartIsClampedToTheBuffer)
{
    addReplayInput();
    runBuffer(2); // only 0–4 s buffered
    m_manager->instantReplay();
    QTest::qWait(kSettleMs + 100);
    ASSERT_EQ(m_remuxer.jobs.size(), 1u);
    m_remuxer.complete();
    EXPECT_EQ(m_manager->events()[0].startMs, 0);
    EXPECT_EQ(m_manager->events()[0].durationMs(), 4000);
}

TEST_F(ReplayManagerTest, RefusesWithoutBufferOrMarkIn)
{
    addReplayInput();
    QSignalSpy errors(m_manager.get(), &ReplayManager::errorOccurred);
    m_manager->instantReplay(); // buffer still starting
    m_manager->markOut();       // no IN
    EXPECT_EQ(errors.count(), 2);
    EXPECT_FALSE(m_manager->isCutting());
}

TEST_F(ReplayManagerTest, SpeedAppliesToTheReplayInput)
{
    const QUuid input = addReplayInput();
    runBuffer(3);
    m_manager->setSpeed(0.5);
    EXPECT_DOUBLE_EQ(m_manager->speed(), 0.5);
    ASSERT_EQ(replaySource(input)->rates.size(), 1u);
    EXPECT_DOUBLE_EQ(replaySource(input)->rates[0], 0.5);

    m_manager->instantReplay();
    QTest::qWait(kSettleMs + 100);
    m_remuxer.complete();
    EXPECT_DOUBLE_EQ(replaySource(input)->loaded.back().rate, 0.5);
}

TEST_F(ReplayManagerTest, KeepsAtMostTheNewestClips)
{
    addReplayInput();
    runBuffer(3);
    for (int i = 0; i < ReplayManager::kMaxEvents + 2; ++i) {
        m_manager->instantReplay();
        // The job starts after the settle time; slow machines (CI) take longer.
        ASSERT_TRUE(QTest::qWaitFor([&]() { return m_remuxer.jobs.size() == 1u; }, kSettleMs + 2000));
        QFile clip(m_remuxer.jobs[0].output);
        ASSERT_TRUE(clip.open(QIODevice::WriteOnly));
        clip.close();
        m_remuxer.complete();
    }
    ASSERT_EQ(static_cast<int>(m_manager->events().size()), ReplayManager::kMaxEvents);
    EXPECT_EQ(m_manager->events().front().number, 3);
    EXPECT_FALSE(QFile::exists(QDir(m_manager->eventDirectory()).filePath(QStringLiteral("replay-1.mkv"))));
    EXPECT_TRUE(QFile::exists(m_manager->events().back().path));
}

TEST_F(ReplayManagerTest, ClosingTheProjectStopsTheBufferAndRemovesClips)
{
    addReplayInput();
    runBuffer(3);
    m_manager->instantReplay();
    QTest::qWait(kSettleMs + 100);
    QFile clip(m_remuxer.jobs[0].output);
    ASSERT_TRUE(clip.open(QIODevice::WriteOnly));
    clip.close();
    m_remuxer.complete();
    const QString path = m_manager->events()[0].path;

    m_projects.closeProject();
    EXPECT_EQ(m_manager->state(), BufferState::Off);
    EXPECT_TRUE(m_manager->events().empty());
    EXPECT_FALSE(QFile::exists(path));
    EXPECT_EQ(m_sinks.blockingStops, 1);
}

TEST_F(ReplayManagerTest, BufferFailureIsReported)
{
    addReplayInput();
    QSignalSpy errors(m_manager.get(), &ReplayManager::errorOccurred);
    m_sinks.last()->fail(QStringLiteral("no encoder"));
    EXPECT_EQ(m_manager->state(), BufferState::Error);
    EXPECT_EQ(errors.count(), 1);
    EXPECT_TRUE(m_manager->error().contains(QStringLiteral("no encoder")));
}

TEST(ReplayWorkDirectories, RemovesOnlyFoldersOfProcessesThatEnded)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    const QDir dir(root.path());
    const QString own = QString::number(QCoreApplication::applicationPid());
    for (const QString& name : {own, QStringLiteral("2147483000"), QStringLiteral("notes")}) {
        ASSERT_TRUE(dir.mkpath(name + QStringLiteral("/buffer")));
        QFile segment(dir.filePath(name + QStringLiteral("/buffer/replay-00001.ts")));
        ASSERT_TRUE(segment.open(QIODevice::WriteOnly));
    }

    EXPECT_EQ(fusion::replay::ReplayManager::removeStaleWorkDirectories(root.path()), 1);
    EXPECT_TRUE(dir.exists(own));            // this process
    EXPECT_FALSE(dir.exists(QStringLiteral("2147483000"))); // ended process
    EXPECT_TRUE(dir.exists(QStringLiteral("notes")));       // not a process folder
    EXPECT_EQ(fusion::replay::ReplayManager::removeStaleWorkDirectories(dir.filePath(QStringLiteral("missing"))), 0);
}
