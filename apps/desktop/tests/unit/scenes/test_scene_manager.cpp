#include "application/project_manager.h"
#include "scenes/scene_manager.h"
#include "scenes/scene_source.h"
#include "switcher/program_output.h"
#include "switcher/switcher.h"

#include <QSignalSpy>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace fusion;
using application::InputType;
using application::SceneDefinition;
using application::TransitionType;
using scenes::SceneManager;
using switcher::Switcher;

namespace {

class NullOutput : public switcher::ProgramOutput {
public:
    void start(const application::VideoFormat&) override {}
    void stop() override {}
    void setState(const switcher::ProgramState& state) override { last = state; }
    switcher::ProgramState last;

protected:
    std::uint64_t renderedFrameCount() const override { return 0; }
};

struct SourceLog {
    int created = 0;
    int started = 0;
    int stopped = 0;
    std::vector<SceneDefinition> updates;
    application::VideoFormat lastFormat;
};

class FakeSceneSource : public scenes::SceneSource {
public:
    FakeSceneSource(const SceneDefinition& scene, SourceLog& log)
        : SceneSource(scene.id), m_log(log)
    {
    }
    void start() override { ++m_log.started; }
    void stop() override { ++m_log.stopped; }
    void update(const SceneDefinition& scene) override { m_log.updates.push_back(scene); }

private:
    SourceLog& m_log;
};

class FakeSceneFactory : public scenes::SceneSourceFactory {
public:
    std::unique_ptr<scenes::SceneSource> create(const SceneDefinition& scene,
                                                const application::VideoFormat& format) override
    {
        ++log.created;
        log.lastFormat = format;
        return std::make_unique<FakeSceneSource>(scene, log);
    }
    SourceLog log;
};

class SceneManagerTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        application::ProjectSettings settings;
        settings.name = QStringLiteral("Show");
        ASSERT_TRUE(m_projects.createProject(m_dir.filePath(QStringLiteral("show.flsproj")), settings));
        m_camera = m_projects
                       .addInput(application::makeInputDefinition(InputType::TestPattern,
                                                                  QStringLiteral("Camera")))
                       .value()
                       .id;
        m_switcher = std::make_unique<Switcher>(m_projects, m_output);
        m_scenes = std::make_unique<SceneManager>(m_projects, *m_switcher, m_factory);
    }

    QUuid addScene(const QString& name)
    {
        SceneDefinition scene = application::makeSceneDefinition(name);
        scene.items.push_back(application::makeSceneItem(m_camera));
        auto added = m_projects.addScene(scene);
        EXPECT_TRUE(added);
        return added.value().id;
    }

    QTemporaryDir m_dir;
    application::ProjectManager m_projects;
    NullOutput m_output;
    FakeSceneFactory m_factory;
    QUuid m_camera;
    std::unique_ptr<Switcher> m_switcher;
    std::unique_ptr<SceneManager> m_scenes;
};

} // namespace

TEST_F(SceneManagerTest, IdleScenesDoNotRun)
{
    addScene(QStringLiteral("A"));
    addScene(QStringLiteral("B"));
    EXPECT_EQ(m_scenes->sourceCount(), 0u);
    EXPECT_EQ(m_factory.log.created, 0);
}

TEST_F(SceneManagerTest, SceneOnPreviewRunsAndGoesToProgram)
{
    const QUuid scene = addScene(QStringLiteral("Interview"));
    m_switcher->cut(); // camera to Program
    ASSERT_EQ(m_switcher->program(), m_camera);
    QSignalSpy replaced(m_scenes.get(), &SceneManager::sourceReplaced);

    ASSERT_TRUE(m_switcher->setPreview(scene));
    ASSERT_NE(m_scenes->source(scene), nullptr);
    EXPECT_EQ(m_factory.log.started, 1);
    EXPECT_EQ(replaced.count(), 1);

    m_switcher->cut();
    EXPECT_EQ(m_switcher->program(), scene);
    EXPECT_EQ(m_output.last.program, scene);
    // Preview now holds the camera, Program the scene: the scene keeps running.
    EXPECT_EQ(m_switcher->preview(), m_camera);
    EXPECT_NE(m_scenes->source(scene), nullptr);
    EXPECT_EQ(m_factory.log.created, 1);

    // Back on Preview only: still running, never recreated.
    m_switcher->cut();
    EXPECT_EQ(m_switcher->preview(), scene);
    EXPECT_NE(m_scenes->source(scene), nullptr);
    EXPECT_EQ(m_factory.log.created, 1);
}

TEST_F(SceneManagerTest, SceneLeavingPreviewStops)
{
    const QUuid scene = addScene(QStringLiteral("Interview"));
    ASSERT_TRUE(m_switcher->setPreview(scene));
    ASSERT_TRUE(m_switcher->setPreview(m_camera));
    EXPECT_EQ(m_scenes->source(scene), nullptr);
    EXPECT_EQ(m_factory.log.stopped, 1);
}

TEST_F(SceneManagerTest, EditsReachTheRunningSource)
{
    const QUuid id = addScene(QStringLiteral("Interview"));
    ASSERT_TRUE(m_switcher->setPreview(id));
    SceneDefinition scene = *m_projects.findScene(id);
    scene.items.front().opacity = 0.5;
    ASSERT_TRUE(m_projects.updateScene(scene));
    ASSERT_EQ(m_factory.log.updates.size(), 1u);
    EXPECT_EQ(m_factory.log.updates.back().items.front().opacity, 0.5);
    EXPECT_EQ(m_factory.log.created, 1);
}

TEST_F(SceneManagerTest, FormatChangeRecreatesSources)
{
    const QUuid scene = addScene(QStringLiteral("Interview"));
    ASSERT_TRUE(m_switcher->setPreview(scene));
    application::ProjectSettings settings = m_projects.currentProject()->settings;
    settings.video.width = 1280;
    settings.video.height = 720;
    ASSERT_TRUE(m_projects.updateSettings(settings));
    EXPECT_EQ(m_factory.log.created, 2);
    EXPECT_EQ(m_factory.log.lastFormat.width, 1280);
    EXPECT_NE(m_scenes->source(scene), nullptr);
}

TEST_F(SceneManagerTest, RemovingSceneOnProgramGoesToBlack)
{
    const QUuid scene = addScene(QStringLiteral("Interview"));
    ASSERT_TRUE(m_switcher->setPreview(scene));
    m_switcher->cut();
    ASSERT_TRUE(m_projects.removeScene(scene));
    EXPECT_TRUE(m_switcher->program().isNull());
    EXPECT_TRUE(m_output.last.program.isNull());
    EXPECT_EQ(m_scenes->sourceCount(), 0u);
}

TEST_F(SceneManagerTest, TransitionKeepsBothScenesRunning)
{
    const QUuid a = addScene(QStringLiteral("A"));
    const QUuid b = addScene(QStringLiteral("B"));
    ASSERT_TRUE(m_projects.updateTransition({TransitionType::Fade, 1000}));
    ASSERT_TRUE(m_switcher->setPreview(a));
    m_switcher->cut();
    ASSERT_TRUE(m_switcher->setPreview(b));
    m_switcher->autoTransition();
    ASSERT_TRUE(m_switcher->isTransitioning());
    EXPECT_NE(m_scenes->source(a), nullptr);
    EXPECT_NE(m_scenes->source(b), nullptr);
}

TEST_F(SceneManagerTest, ClosingProjectStopsEverything)
{
    const QUuid scene = addScene(QStringLiteral("Interview"));
    ASSERT_TRUE(m_switcher->setPreview(scene));
    m_projects.closeProject();
    EXPECT_EQ(m_scenes->sourceCount(), 0u);
}

TEST_F(SceneManagerTest, ShutdownStopsSources)
{
    const QUuid scene = addScene(QStringLiteral("Interview"));
    ASSERT_TRUE(m_switcher->setPreview(scene));
    m_scenes->shutdown();
    EXPECT_EQ(m_scenes->sourceCount(), 0u);
    ASSERT_TRUE(m_switcher->setPreview(m_camera));
    ASSERT_TRUE(m_switcher->setPreview(scene));
    EXPECT_EQ(m_scenes->sourceCount(), 0u);
}
