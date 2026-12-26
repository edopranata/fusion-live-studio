#include "application/project_manager.h"
#include "application/text_input.h"
#include "inputs/input_manager.h"
#include "inputs/input_source.h"
#include "inputs/input_source_factory.h"
#include "playback/playback_director.h"
#include "switcher/program_output.h"
#include "switcher/switcher.h"

#include <QJsonObject>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace fusion;
using application::InputDefinition;
using application::InputType;
namespace keys = application::input_settings;

namespace {

// Clip with a fake transport: records play/pause/seek.
class FakeSource : public inputs::InputSource {
public:
    FakeSource(const InputDefinition& input) : InputSource(input.id), m_clip(application::hasPlayback(input)) {}

    void start() override
    {
        setPlayback({});
        setStatus(inputs::InputStatus::Starting);
        setStatus(inputs::InputStatus::Running);
    }
    void stop() override { setStatus(inputs::InputStatus::Stopped); }
    bool hasPlayback() const override { return m_clip; }
    void play() override
    {
        if (!m_clip) {
            return;
        }
        ++plays;
        auto state = playback();
        state.playing = true;
        setPlayback(state);
    }
    void pause() override
    {
        if (!m_clip) {
            return;
        }
        ++pauses;
        auto state = playback();
        state.playing = false;
        setPlayback(state);
    }
    void seek(qint64 positionMs) override
    {
        auto state = playback();
        state.positionMs = positionMs;
        setPlayback(state);
        lastSeek = positionMs;
    }
    bool updateDefinition(const InputDefinition&) override { return m_clip; }
    void setOnAir(bool next) override { onAir = next; }
    // Plays to the end: stops on the last frame.
    void finish()
    {
        auto state = playback();
        state.playing = false;
        state.ended = true;
        setPlayback(state);
    }

    int plays = 0;
    int pauses = 0;
    bool onAir = false;
    qint64 lastSeek = -1;

private:
    bool m_clip;
};

class FakeFactory : public inputs::InputSourceFactory {
public:
    std::unique_ptr<inputs::InputSource> create(const InputDefinition& input,
                                                const application::VideoFormat&) override
    {
        return std::make_unique<FakeSource>(input);
    }
};

class NullOutput : public switcher::ProgramOutput {
public:
    void start(const application::VideoFormat&) override {}
    void stop() override {}
    void setState(const switcher::ProgramState&) override {}

protected:
    std::uint64_t renderedFrameCount() const override { return 0; }
};

class PlaybackDirectorTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        application::ProjectSettings settings;
        settings.name = QStringLiteral("Show");
        ASSERT_TRUE(m_projects.createProject(m_dir.filePath(QStringLiteral("show.flsproj")), settings));
        m_clipA = addClip(QStringLiteral("/a.mp4"));
        m_clipB = addClip(QStringLiteral("/b.mp4"));
        m_camera = m_projects
                       .addInput(application::makeInputDefinition(
                           InputType::Camera, QStringLiteral("Cam"),
                           QJsonObject{{QLatin1String(keys::kDeviceId), QStringLiteral("cam")}}))
                       .value()
                       .id;
        m_inputs = std::make_unique<inputs::InputManager>(m_projects, m_factory);
        m_switcher = std::make_unique<switcher::Switcher>(m_projects, m_output);
        m_director = std::make_unique<playback::PlaybackDirector>(m_projects, *m_switcher, *m_inputs);
    }

    QUuid addClip(const QString& path, const QJsonObject& options = {})
    {
        QJsonObject settings = options;
        settings.insert(QLatin1String(keys::kFilePath), path);
        return m_projects
            .addInput(application::makeInputDefinition(InputType::VideoFile, QStringLiteral("Clip"),
                                                       settings))
            .value()
            .id;
    }

    FakeSource& source(const QUuid& id) { return *static_cast<FakeSource*>(m_inputs->source(id)); }

    void cutTo(const QUuid& id)
    {
        ASSERT_TRUE(m_switcher->setPreview(id));
        m_switcher->cut();
    }

    QTemporaryDir m_dir;
    application::ProjectManager m_projects;
    FakeFactory m_factory;
    NullOutput m_output;
    std::unique_ptr<inputs::InputManager> m_inputs;
    std::unique_ptr<switcher::Switcher> m_switcher;
    std::unique_ptr<playback::PlaybackDirector> m_director;
    QUuid m_clipA;
    QUuid m_clipB;
    QUuid m_camera;
};

} // namespace

TEST_F(PlaybackDirectorTest, ClipsWaitUntilTheyGoOnAir)
{
    ASSERT_TRUE(m_switcher->setPreview(m_clipA));
    EXPECT_EQ(source(m_clipA).plays, 0) << "Preview alone does not play a clip";
    EXPECT_FALSE(source(m_clipA).playback().playing);
}

TEST_F(PlaybackDirectorTest, CutPlaysIncomingAndRewindsOutgoingClip)
{
    cutTo(m_clipA);
    EXPECT_TRUE(source(m_clipA).playback().playing);
    EXPECT_TRUE(m_director->isOnAir(m_clipA));

    cutTo(m_clipB);
    EXPECT_TRUE(source(m_clipB).playback().playing);
    EXPECT_FALSE(source(m_clipA).playback().playing);
    EXPECT_EQ(source(m_clipA).lastSeek, 0) << "auto pause returns to the first frame";
}

TEST_F(PlaybackDirectorTest, AutoTransitionPlaysAtStartAndPausesAtEnd)
{
    cutTo(m_clipA);
    ASSERT_TRUE(m_switcher->setPreview(m_clipB));
    application::TransitionSettings fade;
    fade.durationMs = 1000;
    ASSERT_TRUE(m_projects.updateTransition(fade));
    m_switcher->autoTransition();
    ASSERT_TRUE(m_switcher->isTransitioning());
    EXPECT_TRUE(source(m_clipB).playback().playing) << "incoming clip plays during the fade";
    EXPECT_TRUE(source(m_clipA).playback().playing) << "outgoing clip plays until the fade ends";

    m_switcher->cut(); // finishes the transition
    EXPECT_FALSE(source(m_clipA).playback().playing);
    EXPECT_TRUE(source(m_clipB).playback().playing);
}

TEST_F(PlaybackDirectorTest, ClipsInProgramSceneFollowTheScene)
{
    auto scene = application::makeSceneDefinition(QStringLiteral("PiP"));
    scene.items = {application::makeSceneItem(m_camera), application::makeSceneItem(m_clipA)};
    const QUuid sceneId = m_projects.addScene(scene).value().id;
    ASSERT_TRUE(m_switcher->setPreview(sceneId));
    EXPECT_FALSE(source(m_clipA).playback().playing) << "scene on Preview: clip waits";

    m_switcher->cut();
    EXPECT_TRUE(source(m_clipA).playback().playing);

    // Hiding the layer takes the clip off air.
    auto edited = *m_projects.findScene(sceneId);
    edited.items[1].visible = false;
    ASSERT_TRUE(m_projects.updateScene(edited));
    EXPECT_FALSE(source(m_clipA).playback().playing);
}

TEST_F(PlaybackDirectorTest, OptionsCanTurnAutoPlayAndAutoPauseOff)
{
    const QUuid manual = addClip(QStringLiteral("/m.mp4"), {{QLatin1String(keys::kAutoPlay), false},
                                                            {QLatin1String(keys::kAutoPause), false}});
    cutTo(manual);
    EXPECT_FALSE(source(manual).playback().playing) << "auto play off";
    source(manual).play(); // the operator presses Play
    cutTo(m_clipA);
    EXPECT_TRUE(source(manual).playback().playing) << "auto pause off: keeps playing";
    EXPECT_EQ(source(manual).lastSeek, -1);
}

TEST_F(PlaybackDirectorTest, LiveSourcesAreNotTouched)
{
    cutTo(m_camera);
    cutTo(m_clipA);
    EXPECT_EQ(source(m_camera).plays, 0);
    EXPECT_EQ(source(m_camera).pauses, 0);
}

TEST_F(PlaybackDirectorTest, SourcesAreToldWhenTheyAreOnAir)
{
    cutTo(m_camera);
    EXPECT_TRUE(source(m_camera).onAir) << "a live source too (a remote guest's page shows it)";
    EXPECT_FALSE(source(m_clipA).onAir);
    cutTo(m_clipA);
    EXPECT_FALSE(source(m_camera).onAir);
    EXPECT_TRUE(source(m_clipA).onAir);
}

TEST_F(PlaybackDirectorTest, ChangingClipOptionsDoesNotRestartIt)
{
    cutTo(m_clipA);
    auto* before = m_inputs->source(m_clipA);
    auto changed = *m_projects.findInput(m_clipA);
    changed.settings.insert(QLatin1String(keys::kLoop), false);
    ASSERT_TRUE(m_projects.updateInput(changed));
    EXPECT_EQ(m_inputs->source(m_clipA), before);
    EXPECT_TRUE(source(m_clipA).playback().playing);
}

TEST_F(PlaybackDirectorTest, RestartedClipOnAirPlaysAgain)
{
    cutTo(m_clipA);
    m_inputs->reconnect(m_clipA); // stop + start: begins paused
    EXPECT_TRUE(source(m_clipA).playback().playing);

    auto changed = *m_projects.findInput(m_clipA);
    changed.settings.insert(QLatin1String(keys::kFilePath), QStringLiteral("/other.mp4"));
    ASSERT_TRUE(m_projects.updateInput(changed));
    EXPECT_TRUE(source(m_clipA).playback().playing) << "new file on air plays";
}

// Opening a saved project starts from rest, whatever was playing when it was saved.
TEST_F(PlaybackDirectorTest, OpeningTheProjectAgainLeavesEveryClipStopped)
{
    const QUuid keepsPlaying = addClip(QStringLiteral("/k.mp4"), {{QLatin1String(keys::kAutoPause), false}});
    const QString path = m_dir.filePath(QStringLiteral("show.flsproj"));
    const auto playEverything = [&]() {
        cutTo(keepsPlaying);
        cutTo(m_clipA); // Program
        ASSERT_TRUE(m_switcher->setPreview(m_clipB));
        source(m_clipB).play(); // rehearsed on Preview
        ASSERT_TRUE(source(m_clipA).playback().playing && source(m_clipB).playback().playing &&
                    source(keepsPlaying).playback().playing);
        ASSERT_TRUE(m_projects.saveProject());
    };
    const auto expectAllStopped = [&](const char* how) {
        for (const QUuid& id : {m_clipA, m_clipB, keepsPlaying}) {
            EXPECT_FALSE(source(id).playback().playing) << how;
            EXPECT_EQ(source(id).plays, 0) << how;
        }
        EXPECT_TRUE(m_switcher->program().isNull()) << how;
        EXPECT_TRUE(m_director->onAir().empty()) << how;
    };

    playEverything();
    ASSERT_TRUE(m_projects.openProject(path));
    expectAllStopped("opened again while open");

    playEverything();
    m_projects.closeProject();
    ASSERT_TRUE(m_projects.openProject(path));
    expectAllStopped("closed and opened");

    // Saving is not opening: the show goes on.
    playEverything();
    ASSERT_TRUE(m_projects.saveProjectAs(m_dir.filePath(QStringLiteral("copy.flsproj"))));
    EXPECT_TRUE(source(m_clipA).playback().playing);
    EXPECT_EQ(m_switcher->program(), m_clipA);
}

TEST_F(PlaybackDirectorTest, ClipOnALayerPlaysUntilTheLayerGoesOff)
{
    cutTo(m_camera);
    ASSERT_TRUE(m_switcher->toggleLayer(1, m_clipA));
    EXPECT_TRUE(source(m_clipA).playback().playing);
    cutTo(m_clipB);
    EXPECT_TRUE(source(m_clipA).playback().playing) << "a cut does not touch the layers";
    ASSERT_TRUE(m_switcher->toggleLayer(1, m_clipA));
    EXPECT_FALSE(source(m_clipA).playback().playing);
}

namespace {

class ReplayReturnTest : public PlaybackDirectorTest {
protected:
    void SetUp() override
    {
        PlaybackDirectorTest::SetUp();
        m_replay = addReplay({});
        application::TransitionSettings cut;
        cut.type = application::TransitionType::Cut;
        ASSERT_TRUE(m_projects.updateTransition(cut));
    }

    QUuid addReplay(const QJsonObject& settings)
    {
        return m_projects
            .addInput(application::makeInputDefinition(InputType::Replay, QStringLiteral("Replay"), settings))
            .value()
            .id;
    }

    QUuid m_replay;
};

} // namespace

TEST_F(ReplayReturnTest, ProgramGoesBackToTheSourceBeforeTheReplayWhenItEnds)
{
    cutTo(m_camera);
    cutTo(m_replay);
    ASSERT_TRUE(source(m_replay).playback().playing);

    source(m_replay).finish();
    EXPECT_EQ(m_switcher->program(), m_camera) << "back to the camera, not held on the last frame";
    EXPECT_EQ(m_switcher->preview(), m_replay);
    EXPECT_EQ(source(m_replay).lastSeek, 0) << "the replay went off air: rewound";
}

TEST_F(ReplayReturnTest, GoingBackUsesTheProjectTransition)
{
    application::TransitionSettings fade;
    fade.durationMs = 1000;
    ASSERT_TRUE(m_projects.updateTransition(fade));
    cutTo(m_camera);
    ASSERT_TRUE(m_switcher->setPreview(m_replay));
    m_switcher->autoTransition();
    m_switcher->cut(); // the fade to the replay ends
    ASSERT_EQ(m_switcher->program(), m_replay);
    ASSERT_TRUE(source(m_replay).playback().playing) << "played during the fade";

    source(m_replay).finish();
    ASSERT_TRUE(m_switcher->isTransitioning());
    EXPECT_EQ(m_switcher->transition()->to, m_camera);
}

TEST_F(ReplayReturnTest, NoReturnAfterTheOperatorSwitchedAway)
{
    cutTo(m_camera);
    cutTo(m_replay);
    cutTo(m_clipA); // the operator ends the replay early
    source(m_replay).finish();
    EXPECT_EQ(m_switcher->program(), m_clipA);
}

TEST_F(ReplayReturnTest, GoesBackToTheLatestSourceBeforeTheReplay)
{
    cutTo(m_camera);
    cutTo(m_clipA);
    cutTo(m_replay);
    source(m_replay).finish();
    EXPECT_EQ(m_switcher->program(), m_clipA);
}

TEST_F(ReplayReturnTest, OptionOffHoldsTheLastFrame)
{
    const QUuid held = addReplay({{QLatin1String(keys::kReturnAfterReplay), false}});
    cutTo(m_camera);
    cutTo(held);
    source(held).finish();
    EXPECT_EQ(m_switcher->program(), held);
}

TEST_F(ReplayReturnTest, ReplayThatDidNotPlayStaysOnProgram)
{
    const QUuid manual = addReplay({{QLatin1String(keys::kAutoPlay), false}});
    cutTo(m_camera);
    cutTo(manual);
    ASSERT_FALSE(source(manual).playback().playing);
    source(manual).finish(); // e.g. a seek to the end on the Program controls
    EXPECT_EQ(m_switcher->program(), manual);
}

TEST_F(ReplayReturnTest, NoReturnWhenTheSourceBeforeIsGone)
{
    cutTo(m_clipA);
    cutTo(m_replay);
    ASSERT_TRUE(m_projects.removeInput(m_clipA));
    source(m_replay).finish();
    EXPECT_EQ(m_switcher->program(), m_replay);
}

TEST_F(ReplayReturnTest, ClipsThatEndAreNotSwitched)
{
    cutTo(m_camera);
    cutTo(m_clipA);
    source(m_clipA).finish();
    EXPECT_EQ(m_switcher->program(), m_clipA) << "only the replay input returns";
}

TEST_F(PlaybackDirectorTest, CreditsRollWhileOnAirAndGoBackToTheStartAfterwards)
{
    const QUuid credits = m_projects
                              .addInput(application::makeInputDefinition(
                                  InputType::Text, QStringLiteral("Credits"),
                                  application::defaultTextSettings(QStringLiteral("credits"))))
                              .value()
                              .id;
    cutTo(m_clipA); // the closing video
    ASSERT_TRUE(m_switcher->toggleLayer(2, credits));
    EXPECT_TRUE(source(credits).playback().playing) << "rolls once shown over Program";
    ASSERT_TRUE(m_switcher->toggleLayer(2, credits));
    EXPECT_FALSE(source(credits).playback().playing);
    EXPECT_EQ(source(credits).lastSeek, 0) << "back to the start for the next time";
    cutTo(credits);
    EXPECT_TRUE(source(credits).playback().playing) << "also as the Program input";
}
