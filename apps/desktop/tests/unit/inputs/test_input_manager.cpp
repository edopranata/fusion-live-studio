#include "application/project_manager.h"
#include "inputs/input_manager.h"
#include "inputs/input_source.h"
#include "inputs/input_source_factory.h"

#include <QElapsedTimer>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QVideoFrame>
#include <QVideoFrameFormat>
#include <QVideoSink>

#include <gtest/gtest.h>

#include <map>

using namespace fusion;
using application::InputDefinition;
using application::InputType;
namespace keys = application::input_settings;

namespace {

struct FakeLog {
    int created = 0;
    int destroyed = 0;
    std::map<QUuid, int> starts;
    std::map<QUuid, int> stops;
};

class FakeSource : public inputs::InputSource {
public:
    FakeSource(const QUuid& id, FakeLog& log) : InputSource(id), m_log(log) { ++m_log.created; }
    ~FakeSource() override { ++m_log.destroyed; }

    void start() override
    {
        ++m_log.starts[inputId()];
        setStatus(inputs::InputStatus::Running);
    }
    void stop() override
    {
        ++m_log.stops[inputId()];
        setStatus(inputs::InputStatus::Stopped);
    }
    void push(const QVideoFrame& frame) { deliverFrame(frame); }

private:
    FakeLog& m_log;
};

class FakeFactory : public inputs::InputSourceFactory {
public:
    std::unique_ptr<inputs::InputSource> create(const InputDefinition& input,
                                                const application::VideoFormat& format) override
    {
        lastFormat = format;
        return std::make_unique<FakeSource>(input.id, log);
    }

    FakeLog log;
    application::VideoFormat lastFormat;
};

class InputManagerTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        application::ProjectSettings settings;
        settings.name = QStringLiteral("Show");
        ASSERT_TRUE(m_projects.createProject(m_dir.filePath(QStringLiteral("show.flsproj")), settings));
    }

    InputDefinition addFile(const QString& name)
    {
        auto added = m_projects.addInput(application::makeInputDefinition(
            InputType::VideoFile, name,
            QJsonObject{{QLatin1String(keys::kFilePath), QStringLiteral("/%1.mp4").arg(name)}}));
        EXPECT_TRUE(added);
        return added.value();
    }

    QTemporaryDir m_dir;
    application::ProjectManager m_projects;
    FakeFactory m_factory;
};

} // namespace

TEST_F(InputManagerTest, CreatesAndStartsSourcesForNewInputs)
{
    inputs::InputManager manager(m_projects, m_factory);
    const InputDefinition first = addFile(QStringLiteral("a"));
    const InputDefinition second = addFile(QStringLiteral("b"));

    EXPECT_EQ(manager.sourceCount(), 2u);
    ASSERT_NE(manager.source(first.id), nullptr);
    EXPECT_EQ(manager.source(first.id)->status(), inputs::InputStatus::Running);
    EXPECT_EQ(m_factory.log.starts[second.id], 1);
}

TEST_F(InputManagerTest, RenamingDoesNotRestartSource)
{
    inputs::InputManager manager(m_projects, m_factory);
    InputDefinition input = addFile(QStringLiteral("a"));
    inputs::InputSource* before = manager.source(input.id);

    input.name = QStringLiteral("Renamed");
    ASSERT_TRUE(m_projects.updateInput(input));
    EXPECT_EQ(manager.source(input.id), before);
    EXPECT_EQ(m_factory.log.starts[input.id], 1);
}

TEST_F(InputManagerTest, ChangingSettingsRecreatesSource)
{
    inputs::InputManager manager(m_projects, m_factory);
    InputDefinition input = addFile(QStringLiteral("a"));

    input.settings.insert(QLatin1String(keys::kFilePath), QStringLiteral("/other.mp4"));
    ASSERT_TRUE(m_projects.updateInput(input));
    EXPECT_EQ(m_factory.log.created, 2);
    EXPECT_EQ(m_factory.log.destroyed, 1);
    EXPECT_EQ(m_factory.log.starts[input.id], 2);
}

TEST_F(InputManagerTest, DisablingStopsAndEnablingStarts)
{
    inputs::InputManager manager(m_projects, m_factory);
    InputDefinition input = addFile(QStringLiteral("a"));

    input.enabled = false;
    ASSERT_TRUE(m_projects.updateInput(input));
    EXPECT_EQ(manager.source(input.id)->status(), inputs::InputStatus::Stopped);
    EXPECT_EQ(m_factory.log.stops[input.id], 1);

    input.enabled = true;
    ASSERT_TRUE(m_projects.updateInput(input));
    EXPECT_EQ(manager.source(input.id)->status(), inputs::InputStatus::Running);
    EXPECT_EQ(m_factory.log.created, 1);
}

TEST_F(InputManagerTest, DisabledInputIsCreatedButNotStarted)
{
    inputs::InputManager manager(m_projects, m_factory);
    InputDefinition input = application::makeInputDefinition(InputType::TestPattern,
                                                             QStringLiteral("Bars"));
    input.enabled = false;
    ASSERT_TRUE(m_projects.addInput(input));
    ASSERT_NE(manager.source(input.id), nullptr);
    EXPECT_EQ(m_factory.log.starts[input.id], 0);
}

TEST_F(InputManagerTest, RemovingInputDestroysSource)
{
    inputs::InputManager manager(m_projects, m_factory);
    const InputDefinition input = addFile(QStringLiteral("a"));
    ASSERT_TRUE(m_projects.removeInput(input.id));
    EXPECT_EQ(manager.source(input.id), nullptr);
    EXPECT_EQ(m_factory.log.destroyed, 1);
}

TEST_F(InputManagerTest, ClosingProjectDestroysAllSources)
{
    inputs::InputManager manager(m_projects, m_factory);
    addFile(QStringLiteral("a"));
    addFile(QStringLiteral("b"));
    m_projects.closeProject();
    EXPECT_EQ(manager.sourceCount(), 0u);
    EXPECT_EQ(m_factory.log.destroyed, 2);
}

TEST_F(InputManagerTest, ExistingInputsStartWhenManagerIsCreated)
{
    const InputDefinition input = addFile(QStringLiteral("a"));
    inputs::InputManager manager(m_projects, m_factory);
    ASSERT_NE(manager.source(input.id), nullptr);
    EXPECT_EQ(m_factory.log.starts[input.id], 1);
}

TEST_F(InputManagerTest, FormatChangeRecreatesOnlyGeneratedSources)
{
    inputs::InputManager manager(m_projects, m_factory);
    const InputDefinition file = addFile(QStringLiteral("a"));
    auto pattern = m_projects.addInput(
        application::makeInputDefinition(InputType::TestPattern, QStringLiteral("Bars")));
    ASSERT_TRUE(pattern);

    application::ProjectSettings settings = m_projects.currentProject()->settings;
    settings.video.width = 1280;
    settings.video.height = 720;
    ASSERT_TRUE(m_projects.updateSettings(settings));

    EXPECT_EQ(m_factory.log.starts[file.id], 1);
    EXPECT_EQ(m_factory.log.starts[pattern.value().id], 2);
    EXPECT_EQ(m_factory.lastFormat.width, 1280);
}

TEST_F(InputManagerTest, ReconnectRestartsSource)
{
    inputs::InputManager manager(m_projects, m_factory);
    const InputDefinition input = addFile(QStringLiteral("a"));
    manager.reconnect(input.id);
    EXPECT_EQ(m_factory.log.stops[input.id], 1);
    EXPECT_EQ(m_factory.log.starts[input.id], 2);
}

TEST_F(InputManagerTest, ShutdownStopsEverything)
{
    inputs::InputManager manager(m_projects, m_factory);
    addFile(QStringLiteral("a"));
    manager.shutdown();
    EXPECT_EQ(manager.sourceCount(), 0u);
    // Later project changes are ignored after shutdown.
    addFile(QStringLiteral("b"));
    EXPECT_EQ(manager.sourceCount(), 0u);
}

// Views attach their video sinks when they hear of a new source: it must be there by then.
TEST_F(InputManagerTest, ReplacedSourceCanBeLookedUpWhenItIsAnnounced)
{
    auto input = application::makeInputDefinition(
        application::InputType::VideoFile, QStringLiteral("Clip"),
        QJsonObject{{QLatin1String(application::input_settings::kFilePath), QStringLiteral("/a.mp4")}});
    inputs::InputManager manager(m_projects, m_factory);
    QList<inputs::InputSource*> announced;
    QObject::connect(&manager, &inputs::InputManager::sourceReplaced, &manager,
                     [&](const QUuid& id) { announced.append(manager.source(id)); });
    input.id = m_projects.addInput(input).value().id;
    ASSERT_EQ(announced.size(), 1);
    EXPECT_NE(announced.last(), nullptr) << "added input";

    input.settings.insert(QLatin1String(application::input_settings::kFilePath), QStringLiteral("/b.mp4"));
    ASSERT_TRUE(m_projects.updateInput(input));
    ASSERT_EQ(announced.size(), 2);
    EXPECT_NE(announced.last(), nullptr) << "changed settings";
    EXPECT_EQ(announced.last(), manager.source(input.id));
}

TEST_F(InputManagerTest, TileRateReachesEverySourceNowAndLater)
{
    inputs::InputManager manager(m_projects, m_factory);
    const InputDefinition first = addFile(QStringLiteral("a"));
    EXPECT_EQ(manager.source(first.id)->thumbnailFps(), inputs::kThumbnailFps);

    manager.setThumbnailFps(5);
    EXPECT_EQ(manager.source(first.id)->thumbnailFps(), 5);
    const InputDefinition second = addFile(QStringLiteral("b"));
    EXPECT_EQ(manager.source(second.id)->thumbnailFps(), 5);

    manager.setThumbnailFps(0); // out of range: at least one a second
    EXPECT_EQ(manager.thumbnailFps(), 1);
}

TEST_F(InputManagerTest, TilesGetAtMostTheirRateWhileMonitorsGetEveryFrame)
{
    inputs::InputManager manager(m_projects, m_factory);
    const InputDefinition input = addFile(QStringLiteral("a"));
    manager.setThumbnailFps(5);
    auto* source = static_cast<FakeSource*>(manager.source(input.id));

    QVideoSink tile;
    QVideoSink monitor;
    source->addVideoSink(&tile, inputs::InputSource::SinkKind::Thumbnail);
    source->addVideoSink(&monitor, inputs::InputSource::SinkKind::Full);
    QSignalSpy tileFrames(&tile, &QVideoSink::videoFrameChanged);
    QSignalSpy monitorFrames(&monitor, &QVideoSink::videoFrameChanged);

    // 50 frames over one second (each a new one: a sink ignores the same frame again).
    QElapsedTimer clock;
    clock.start();
    for (int i = 0; i < 50; ++i) {
        source->push(QVideoFrame(QVideoFrameFormat(QSize(16, 16), QVideoFrameFormat::Format_BGRA8888)));
        QTest::qWait(20);
    }
    const double seconds = clock.elapsed() / 1000.0;
    EXPECT_EQ(monitorFrames.count(), 50);
    // About 5 a second (the first at once, the newest one held back at the end).
    EXPECT_GE(tileFrames.count(), 3);
    EXPECT_LE(tileFrames.count(), static_cast<int>(5 * seconds) + 2);
}
