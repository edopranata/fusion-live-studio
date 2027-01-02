#include "application/project_manager.h"
#include "switcher/frame_rate_meter.h"
#include "switcher/program_output.h"
#include "switcher/switcher.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <gtest/gtest.h>

using namespace fusion;
using namespace std::chrono_literals;
using application::InputDefinition;
using application::InputType;
using application::TransitionType;
using switcher::ActiveTransition;
using switcher::Clock;
using switcher::OutputStatus;
using switcher::ProgramState;
using switcher::Switcher;

namespace {

class FakeOutput : public switcher::ProgramOutput {
public:
    void start(const application::VideoFormat& format) override
    {
        ++starts;
        lastFormat = format;
        setTargetFrameRate(format.frameRate.toDouble());
        setStatus(OutputStatus::Running);
    }
    void stop() override
    {
        ++stops;
        setStatus(OutputStatus::Stopped);
    }
    void setState(const ProgramState& state) override { states.push_back(state); }

    void render(std::uint64_t count) { frames += count; }
    using ProgramOutput::setTargetFrameRate;

    int starts = 0;
    int stops = 0;
    application::VideoFormat lastFormat;
    std::vector<ProgramState> states;
    std::uint64_t frames = 0;

protected:
    std::uint64_t renderedFrameCount() const override { return frames; }
};

class SwitcherTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        application::ProjectSettings settings;
        settings.name = QStringLiteral("Show");
        ASSERT_TRUE(m_projects.createProject(m_dir.filePath(QStringLiteral("show.flsproj")), settings));
        m_switcher = std::make_unique<Switcher>(m_projects, m_output);
    }

    QUuid addInput(const QString& name)
    {
        auto added = m_projects.addInput(
            application::makeInputDefinition(InputType::TestPattern, name));
        EXPECT_TRUE(added);
        return added.value().id;
    }

    void useTransition(TransitionType type, int durationMs)
    {
        ASSERT_TRUE(m_projects.updateTransition({type, durationMs}));
    }

    const ProgramState& lastState() const { return m_output.states.back(); }

    QTemporaryDir m_dir;
    application::ProjectManager m_projects;
    FakeOutput m_output;
    std::unique_ptr<Switcher> m_switcher;
};

} // namespace

TEST(TransitionProgress, IsLinearAndClamped)
{
    const auto start = Clock::now();
    const ActiveTransition transition{QUuid(), QUuid::createUuid(), TransitionType::Fade, start,
                                      1000ms};
    EXPECT_DOUBLE_EQ(switcher::transitionProgress(transition, start - 10ms), 0.0);
    EXPECT_DOUBLE_EQ(switcher::transitionProgress(transition, start), 0.0);
    EXPECT_NEAR(switcher::transitionProgress(transition, start + 250ms), 0.25, 1e-9);
    EXPECT_DOUBLE_EQ(switcher::transitionProgress(transition, start + 1000ms), 1.0);
    EXPECT_DOUBLE_EQ(switcher::transitionProgress(transition, start + 5s), 1.0);

    ActiveTransition instant = transition;
    instant.duration = 0ms;
    EXPECT_DOUBLE_EQ(switcher::transitionProgress(instant, start), 1.0);
}

TEST(FrameRateMeter, MeasuresBetweenSamples)
{
    switcher::FrameRateMeter meter;
    const auto t0 = Clock::now();
    EXPECT_FALSE(meter.sample(0, t0).has_value());
    const auto rate = meter.sample(60, t0 + 2s);
    ASSERT_TRUE(rate.has_value());
    EXPECT_NEAR(*rate, 30.0, 1e-9);
    EXPECT_FALSE(meter.sample(60, t0 + 2s).has_value()); // no time passed
    EXPECT_FALSE(meter.sample(10, t0 + 3s).has_value()); // counter restarted
    const auto afterRestart = meter.sample(35, t0 + 4s);
    ASSERT_TRUE(afterRestart.has_value());
    EXPECT_NEAR(*afterRestart, 25.0, 1e-9);
}

TEST(FrameRateMeter, HealthThreshold)
{
    EXPECT_TRUE(switcher::isFrameRateHealthy(30.0, 30.0));
    EXPECT_TRUE(switcher::isFrameRateHealthy(27.0, 30.0));
    EXPECT_FALSE(switcher::isFrameRateHealthy(26.9, 30.0));
    EXPECT_TRUE(switcher::isFrameRateHealthy(0.0, 0.0)); // no target
}

TEST(ProgramOutputStats, ReportsDegradedOutputAfterTwoSlowSeconds)
{
    FakeOutput output;
    output.start({1920, 1080, {30, 1}});
    QSignalSpy stats(&output, &switcher::ProgramOutput::statsChanged);
    const auto t0 = Clock::now() + 1s;

    output.render(30);
    output.measure(t0);
    output.render(30);
    output.measure(t0 + 1s);
    EXPECT_NEAR(output.measuredFrameRate(), 30.0, 1e-9);
    EXPECT_TRUE(output.isFrameRateHealthy());

    output.render(20);
    output.measure(t0 + 2s);
    EXPECT_TRUE(output.isFrameRateHealthy()); // one slow second is tolerated
    output.render(20);
    output.measure(t0 + 3s);
    EXPECT_FALSE(output.isFrameRateHealthy());

    output.render(30);
    output.measure(t0 + 4s);
    EXPECT_TRUE(output.isFrameRateHealthy());
    EXPECT_GE(stats.count(), 4);

    output.stop();
    EXPECT_DOUBLE_EQ(output.measuredFrameRate(), 0.0);
}

TEST_F(SwitcherTest, StartsOutputAtProjectFormatAndStopsOnClose)
{
    EXPECT_EQ(m_output.starts, 1);
    EXPECT_EQ(m_output.lastFormat, m_projects.currentProject()->settings.video);
    EXPECT_EQ(m_output.status(), OutputStatus::Running);

    auto changed = m_projects.currentProject()->settings;
    changed.video = {1280, 720, {50, 1}};
    ASSERT_TRUE(m_projects.updateSettings(changed));
    EXPECT_EQ(m_output.lastFormat, changed.video);

    m_projects.closeProject();
    EXPECT_EQ(m_output.stops, 1);
}

TEST_F(SwitcherTest, FirstInputGoesToPreviewAndProgramStartsBlack)
{
    QSignalSpy preview(m_switcher.get(), &Switcher::previewChanged);
    const QUuid a = addInput(QStringLiteral("A"));
    addInput(QStringLiteral("B"));
    EXPECT_EQ(m_switcher->preview(), a);
    EXPECT_TRUE(m_switcher->program().isNull());
    EXPECT_EQ(preview.count(), 1);
    ASSERT_FALSE(m_output.states.empty());
    EXPECT_TRUE(lastState().program.isNull());
}

TEST_F(SwitcherTest, PreviewSelectionDoesNotChangeProgram)
{
    const QUuid a = addInput(QStringLiteral("A"));
    const QUuid b = addInput(QStringLiteral("B"));
    m_switcher->cut(); // A on program
    const std::size_t published = m_output.states.size();
    QSignalSpy program(m_switcher.get(), &Switcher::programChanged);

    EXPECT_TRUE(m_switcher->setPreview(b));
    EXPECT_EQ(m_switcher->preview(), b);
    EXPECT_EQ(m_switcher->program(), a);
    EXPECT_EQ(program.count(), 0);
    EXPECT_EQ(m_output.states.size(), published);

    EXPECT_FALSE(m_switcher->setPreview(QUuid::createUuid()));
    EXPECT_EQ(m_switcher->preview(), b);
}

TEST_F(SwitcherTest, CutSwapsPreviewAndProgram)
{
    const QUuid a = addInput(QStringLiteral("A"));
    const QUuid b = addInput(QStringLiteral("B"));

    m_switcher->cut();
    EXPECT_EQ(m_switcher->program(), a);
    EXPECT_EQ(m_switcher->preview(), a); // nothing was on program before
    EXPECT_EQ(lastState(), (ProgramState{a, std::nullopt}));

    m_switcher->setPreview(b);
    m_switcher->cut();
    EXPECT_EQ(m_switcher->program(), b);
    EXPECT_EQ(m_switcher->preview(), a);
    EXPECT_EQ(lastState(), (ProgramState{b, std::nullopt}));

    m_switcher->cut(); // back again
    EXPECT_EQ(m_switcher->program(), a);
    EXPECT_EQ(m_switcher->preview(), b);
}

TEST_F(SwitcherTest, CutWithPreviewEqualToProgramDoesNothing)
{
    addInput(QStringLiteral("A"));
    m_switcher->cut();
    const std::size_t published = m_output.states.size();
    QSignalSpy program(m_switcher.get(), &Switcher::programChanged);
    m_switcher->cut();
    EXPECT_EQ(program.count(), 0);
    EXPECT_EQ(m_output.states.size(), published);
}

TEST_F(SwitcherTest, AutoFadeRunsForTheConfiguredDuration)
{
    const QUuid a = addInput(QStringLiteral("A"));
    const QUuid b = addInput(QStringLiteral("B"));
    m_switcher->cut();
    m_switcher->setPreview(b);
    useTransition(TransitionType::Fade, 200);

    QSignalSpy transition(m_switcher.get(), &Switcher::transitionChanged);
    const auto before = Clock::now();
    m_switcher->autoTransition();
    ASSERT_TRUE(m_switcher->isTransitioning());
    EXPECT_EQ(m_switcher->program(), a); // program changes when the fade completes

    ASSERT_TRUE(lastState().transition.has_value());
    const ActiveTransition& running = *lastState().transition;
    EXPECT_EQ(running.from, a);
    EXPECT_EQ(running.to, b);
    EXPECT_EQ(running.type, TransitionType::Fade);
    EXPECT_EQ(running.duration, 200ms);
    EXPECT_GE(running.start, before);

    m_switcher->autoTransition(); // ignored while running
    EXPECT_EQ(transition.count(), 1);

    ASSERT_TRUE(QTest::qWaitFor([&]() { return !m_switcher->isTransitioning(); }, 2000));
    EXPECT_GE(Clock::now() - before, 190ms);
    EXPECT_EQ(m_switcher->program(), b);
    EXPECT_EQ(m_switcher->preview(), a);
    EXPECT_EQ(lastState(), (ProgramState{b, std::nullopt}));
    EXPECT_EQ(transition.count(), 2);
}

TEST_F(SwitcherTest, ProgressFollowsTheClock)
{
    addInput(QStringLiteral("A"));
    const QUuid b = addInput(QStringLiteral("B"));
    m_switcher->cut();
    m_switcher->setPreview(b);
    useTransition(TransitionType::Fade, 1000);

    auto now = Clock::now();
    m_switcher->setTimeSource([&now]() { return now; });
    m_switcher->autoTransition();
    EXPECT_DOUBLE_EQ(m_switcher->transitionProgress(), 0.0);
    now += 400ms;
    EXPECT_NEAR(m_switcher->transitionProgress(), 0.4, 1e-9);
}

TEST_F(SwitcherTest, AutoWithCutTypeSwitchesInstantly)
{
    addInput(QStringLiteral("A"));
    const QUuid b = addInput(QStringLiteral("B"));
    m_switcher->cut();
    m_switcher->setPreview(b);
    useTransition(TransitionType::Cut, 1000);

    m_switcher->autoTransition();
    EXPECT_FALSE(m_switcher->isTransitioning());
    EXPECT_EQ(m_switcher->program(), b);
}

TEST_F(SwitcherTest, TBarMovesTheTransitionByHand)
{
    const QUuid a = addInput(QStringLiteral("A"));
    const QUuid b = addInput(QStringLiteral("B"));
    m_switcher->cut(); // A on Program
    ASSERT_TRUE(m_switcher->setPreview(b));
    useTransition(TransitionType::Cut, 1000); // the T-bar fades all the same
    QSignalSpy transition(m_switcher.get(), &Switcher::transitionChanged);
    QSignalSpy moved(m_switcher.get(), &Switcher::manualPositionChanged);

    EXPECT_FALSE(m_switcher->moveTransition(0.0)) << "nothing to start at 0";
    ASSERT_TRUE(m_switcher->moveTransition(0.3));
    EXPECT_TRUE(m_switcher->isManualTransition());
    ASSERT_TRUE(lastState().transition.has_value());
    EXPECT_EQ(lastState().transition->from, a);
    EXPECT_EQ(lastState().transition->to, b);
    EXPECT_EQ(lastState().transition->type, TransitionType::Fade);
    EXPECT_DOUBLE_EQ(transitionProgress(*lastState().transition, Clock::now() + 10s), 0.3)
        << "time does not move it";
    EXPECT_EQ(transition.count(), 1);

    ASSERT_TRUE(m_switcher->moveTransition(0.6));
    EXPECT_DOUBLE_EQ(m_switcher->transitionProgress(), 0.6);
    EXPECT_EQ(moved.count(), 1);
    EXPECT_EQ(transition.count(), 1);
    QTest::qWait(50);
    EXPECT_TRUE(m_switcher->isTransitioning()) << "held where the T-bar is";

    // Back to the start: no switch.
    ASSERT_TRUE(m_switcher->moveTransition(0.0));
    EXPECT_FALSE(m_switcher->isTransitioning());
    EXPECT_EQ(m_switcher->program(), a);
    EXPECT_EQ(m_switcher->preview(), b);
    EXPECT_EQ(transition.count(), 2);

    // With a transition chosen, the T-bar moves that one.
    useTransition(TransitionType::PushLeft, 1000);
    ASSERT_TRUE(m_switcher->moveTransition(0.4));
    ASSERT_TRUE(lastState().transition.has_value());
    EXPECT_EQ(lastState().transition->type, TransitionType::PushLeft);
    ASSERT_TRUE(m_switcher->moveTransition(0.0));

    // All the way: switched, as with AUTO.
    ASSERT_TRUE(m_switcher->moveTransition(0.5));
    ASSERT_TRUE(m_switcher->moveTransition(1.0));
    EXPECT_FALSE(m_switcher->isTransitioning());
    EXPECT_EQ(m_switcher->program(), b);
    EXPECT_EQ(m_switcher->preview(), a);
    EXPECT_EQ(lastState(), (ProgramState{b, std::nullopt}));
}

TEST_F(SwitcherTest, AutoOrCutFinishTheTBarTransitionAndTheTBarWaitsForAuto)
{
    const QUuid a = addInput(QStringLiteral("A"));
    const QUuid b = addInput(QStringLiteral("B"));
    m_switcher->cut();
    ASSERT_TRUE(m_switcher->setPreview(b));
    useTransition(TransitionType::Fade, 1000);

    auto now = Clock::now();
    m_switcher->setTimeSource([&now]() { return now; });
    ASSERT_TRUE(m_switcher->moveTransition(0.75));
    m_switcher->autoTransition(); // runs the last quarter in time
    EXPECT_FALSE(m_switcher->isManualTransition());
    ASSERT_TRUE(m_switcher->isTransitioning());
    EXPECT_NEAR(m_switcher->transitionProgress(), 0.75, 1e-6);
    now += 100ms;
    EXPECT_NEAR(m_switcher->transitionProgress(), 0.85, 1e-6);
    EXPECT_FALSE(m_switcher->moveTransition(0.2)) << "AUTO runs: the T-bar waits";
    m_switcher->setTimeSource([]() { return Clock::now(); });
    ASSERT_TRUE(QTest::qWaitFor([&]() { return !m_switcher->isTransitioning(); }, 2000));
    EXPECT_EQ(m_switcher->program(), b);

    ASSERT_TRUE(m_switcher->moveTransition(0.4)); // B to A by hand
    m_switcher->cut();
    EXPECT_FALSE(m_switcher->isTransitioning());
    EXPECT_EQ(m_switcher->program(), a);
}

TEST_F(SwitcherTest, CutDuringFadeCompletesIt)
{
    const QUuid a = addInput(QStringLiteral("A"));
    const QUuid b = addInput(QStringLiteral("B"));
    m_switcher->cut();
    m_switcher->setPreview(b);
    useTransition(TransitionType::Fade, 5000);

    m_switcher->autoTransition();
    m_switcher->cut();
    EXPECT_FALSE(m_switcher->isTransitioning());
    EXPECT_EQ(m_switcher->program(), b);
    EXPECT_EQ(m_switcher->preview(), a);
    EXPECT_EQ(lastState(), (ProgramState{b, std::nullopt}));
}

TEST_F(SwitcherTest, FadeFromBlack)
{
    const QUuid a = addInput(QStringLiteral("A"));
    useTransition(TransitionType::Fade, 5000);
    m_switcher->autoTransition();
    ASSERT_TRUE(lastState().transition.has_value());
    EXPECT_TRUE(lastState().transition->from.isNull());
    EXPECT_EQ(lastState().transition->to, a);
}

TEST_F(SwitcherTest, RemovingProgramInputGoesToBlack)
{
    const QUuid a = addInput(QStringLiteral("A"));
    const QUuid b = addInput(QStringLiteral("B"));
    m_switcher->cut();
    m_switcher->setPreview(b);

    ASSERT_TRUE(m_projects.removeInput(a));
    EXPECT_TRUE(m_switcher->program().isNull());
    EXPECT_EQ(m_switcher->preview(), b);
    EXPECT_EQ(lastState(), ProgramState{});
}

TEST_F(SwitcherTest, RemovingPreviewInputSelectsFirstInput)
{
    const QUuid a = addInput(QStringLiteral("A"));
    const QUuid b = addInput(QStringLiteral("B"));
    m_switcher->setPreview(b);
    ASSERT_TRUE(m_projects.removeInput(b));
    EXPECT_EQ(m_switcher->preview(), a);
    ASSERT_TRUE(m_projects.removeInput(a));
    EXPECT_TRUE(m_switcher->preview().isNull());
}

TEST_F(SwitcherTest, RemovingInputDuringFadeEndsIt)
{
    const QUuid a = addInput(QStringLiteral("A"));
    const QUuid b = addInput(QStringLiteral("B"));
    m_switcher->cut();
    m_switcher->setPreview(b);
    useTransition(TransitionType::Fade, 5000);
    m_switcher->autoTransition();

    ASSERT_TRUE(m_projects.removeInput(b));
    EXPECT_FALSE(m_switcher->isTransitioning());
    EXPECT_TRUE(m_switcher->program().isNull());
    EXPECT_EQ(m_switcher->preview(), a);
    EXPECT_FALSE(lastState().transition.has_value());
    EXPECT_TRUE(lastState().program.isNull());
}

TEST_F(SwitcherTest, ShutdownStopsOutputAndIgnoresLaterChanges)
{
    addInput(QStringLiteral("A"));
    m_switcher->shutdown();
    EXPECT_EQ(m_output.stops, 1);
    const std::size_t published = m_output.states.size();
    m_projects.closeProject();
    EXPECT_EQ(m_output.stops, 1);
    EXPECT_EQ(m_output.states.size(), published);
}

namespace {

class RecoveringOutput : public FakeOutput {
public:
    int recoveries = 0;

protected:
    void recover() override { ++recoveries; }
};

} // namespace

TEST(ProgramOutputStats, RecoversAfterThreeSecondsWithoutFrames)
{
    RecoveringOutput output;
    output.start({1920, 1080, {60, 1}});
    // start() takes the first counter sample; each measure() covers one second.
    const auto t0 = Clock::now() + 1s;
    output.measure(t0);
    output.measure(t0 + 1s);
    EXPECT_EQ(output.recoveries, 0);
    output.measure(t0 + 2s);
    EXPECT_EQ(output.recoveries, 1);

    // Frames flowing again: no further recovery.
    output.render(60);
    output.measure(t0 + 4s);
    output.measure(t0 + 5s);
    EXPECT_EQ(output.recoveries, 1);
}

TEST(ProgramOutputStats, StoppedOutputIsNotRecovered)
{
    RecoveringOutput output;
    const auto t0 = Clock::now() + 1s;
    for (int i = 0; i < 5; ++i) {
        output.measure(t0 + std::chrono::seconds(i));
    }
    EXPECT_EQ(output.recoveries, 0);
}

TEST_F(SwitcherTest, ProgramGetsThePicturePlacementOfItsInputs)
{
    const QUuid a = addInput(QStringLiteral("A"));
    const QUuid b = addInput(QStringLiteral("B"));
    const auto place = [&](const QUuid& id, application::PictureFit fit) {
        application::InputDefinition input = *m_projects.findInput(id);
        application::PicturePlacement placement;
        placement.fit = fit;
        application::setPicturePlacement(input, placement);
        ASSERT_TRUE(m_projects.updateInput(input));
    };
    ASSERT_TRUE(m_switcher->setPreview(a));
    m_switcher->cut();
    EXPECT_TRUE(lastState().placed.empty()) << "the whole picture needs no mention";

    place(a, application::PictureFit::Fill); // while on air
    ASSERT_EQ(lastState().placed.size(), 1u);
    EXPECT_EQ(lastState().placed[0].input, a);
    EXPECT_EQ(lastState().placed[0].placement.fit, application::PictureFit::Fill);
    const auto published = m_output.states.size();
    place(b, application::PictureFit::Custom);
    EXPECT_EQ(m_output.states.size(), published) << "not on Program";
    ASSERT_TRUE(m_switcher->toggleLayer(1, b));
    EXPECT_EQ(lastState().layers[0].placement.fit, application::PictureFit::Custom) << "a layer looks as on Preview";
    ASSERT_TRUE(m_switcher->toggleLayer(1, b));

    useTransition(TransitionType::Fade, 200);
    ASSERT_TRUE(m_switcher->setPreview(b));
    m_switcher->autoTransition();
    EXPECT_EQ(lastState().placed.size(), 2u);
    m_switcher->cut();
    ASSERT_EQ(lastState().placed.size(), 1u);
    EXPECT_EQ(lastState().placed[0].input, b);
}

TEST_F(SwitcherTest, LayersStayOverProgramThroughCutsAndAreNotSaved)
{
    const QUuid a = addInput(QStringLiteral("A"));
    const QUuid b = addInput(QStringLiteral("B"));
    const QUuid logo = addInput(QStringLiteral("Logo"));
    QSignalSpy changes(m_switcher.get(), &Switcher::layersChanged);

    EXPECT_TRUE(m_switcher->toggleLayer(3, logo));
    EXPECT_EQ(m_switcher->layerOf(logo), 3);
    EXPECT_EQ(lastState().layers[2].input, logo);
    EXPECT_TRUE(m_switcher->program().isNull()) << "Program itself does not change";
    ASSERT_TRUE(m_switcher->setPreview(a));
    m_switcher->cut();
    ASSERT_TRUE(m_switcher->setPreview(b));
    m_switcher->cut();
    EXPECT_EQ(lastState().program, b);
    EXPECT_EQ(lastState().layers[2].input, logo);

    // One layer per input; a layer takes one input.
    EXPECT_TRUE(m_switcher->toggleLayer(5, logo));
    EXPECT_EQ(m_switcher->layerOf(logo), 5);
    EXPECT_TRUE(lastState().layers[2].input.isNull());
    EXPECT_TRUE(m_switcher->toggleLayer(5, a));
    EXPECT_EQ(m_switcher->layerOf(logo), 0);
    EXPECT_EQ(m_switcher->layerInputs(), std::vector<QUuid>{a});
    EXPECT_TRUE(m_switcher->toggleLayer(5, a)) << "pressed again: off";
    EXPECT_TRUE(m_switcher->layerInputs().empty());
    EXPECT_EQ(changes.count(), 4);

    EXPECT_FALSE(m_switcher->toggleLayer(0, a));
    EXPECT_FALSE(m_switcher->toggleLayer(9, a));
    EXPECT_FALSE(m_switcher->toggleLayer(1, QUuid::createUuid()));
    const QUuid mic = m_projects.addInput(application::makeInputDefinition(
        InputType::AudioDevice, QStringLiteral("Mic"),
        QJsonObject{{QLatin1String(application::input_settings::kDeviceId), QStringLiteral("m")}})).value().id;
    EXPECT_FALSE(m_switcher->toggleLayer(1, mic)) << "no picture";

    // A new position reaches the output; a removed input leaves its layer.
    EXPECT_TRUE(m_switcher->toggleLayer(1, logo));
    auto definition = *m_projects.findInput(logo);
    definition.settings.insert(QLatin1String(application::input_settings::kLayerPosition), QStringLiteral("top-left"));
    ASSERT_TRUE(m_projects.updateInput(definition));
    EXPECT_EQ(lastState().layers[0].position, application::LayerPosition::TopLeft);
    ASSERT_TRUE(m_projects.removeInput(logo));
    EXPECT_TRUE(lastState().layers[0].input.isNull());

    EXPECT_TRUE(m_switcher->toggleLayer(1, a));
    ASSERT_TRUE(m_projects.saveProject());
    ASSERT_TRUE(m_projects.openProject(m_dir.filePath(QStringLiteral("show.flsproj"))));
    EXPECT_TRUE(m_switcher->layerInputs().empty());
    EXPECT_EQ(lastState(), ProgramState{});
}

TEST_F(SwitcherTest, InputLeavesItsLayerWhenItGoesToProgram)
{
    const QUuid a = addInput(QStringLiteral("A"));
    const QUuid b = addInput(QStringLiteral("B"));
    const QUuid logo = addInput(QStringLiteral("Logo"));
    ASSERT_TRUE(m_switcher->setPreview(a));
    m_switcher->cut();
    ASSERT_TRUE(m_switcher->toggleLayer(2, b));
    ASSERT_TRUE(m_switcher->toggleLayer(4, logo));
    QSignalSpy changes(m_switcher.get(), &Switcher::layersChanged);

    // CUT: off its layer at once; the other layer stays.
    ASSERT_TRUE(m_switcher->setPreview(b));
    m_switcher->cut();
    EXPECT_EQ(m_switcher->program(), b);
    EXPECT_EQ(m_switcher->layerOf(b), 0);
    EXPECT_EQ(m_switcher->layerOf(logo), 4);
    EXPECT_TRUE(lastState().layers[1].input.isNull());
    EXPECT_EQ(lastState().layers[3].input, logo);
    EXPECT_EQ(changes.count(), 1);

    // AUTO: the layer stays while the transition runs, so the picture does not jump.
    useTransition(TransitionType::Fade, 200);
    ASSERT_TRUE(m_switcher->setPreview(logo));
    m_switcher->autoTransition();
    ASSERT_TRUE(m_switcher->isTransitioning());
    EXPECT_EQ(m_switcher->layerOf(logo), 4);
    EXPECT_EQ(lastState().layers[3].input, logo);
    ASSERT_TRUE(QTest::qWaitFor([&]() { return !m_switcher->isTransitioning(); }, 2000));
    EXPECT_EQ(m_switcher->program(), logo);
    EXPECT_EQ(m_switcher->layerOf(logo), 0);
    EXPECT_TRUE(lastState().layers[3].input.isNull());
    EXPECT_EQ(changes.count(), 2);

    // An input that is not on a layer changes nothing.
    ASSERT_TRUE(m_switcher->setPreview(a));
    m_switcher->cut();
    EXPECT_EQ(changes.count(), 2);
}

TEST_F(SwitcherTest, LayersAreKeptAndRestoredWithOneClick)
{
    const QUuid a = addInput(QStringLiteral("A"));
    const QUuid ticker = addInput(QStringLiteral("Ticker"));
    const QUuid clock = addInput(QStringLiteral("Clock"));
    const QUuid logo = addInput(QStringLiteral("Logo"));
    EXPECT_FALSE(m_switcher->canRestoreLayers());
    EXPECT_FALSE(m_switcher->restoreLayers());

    // The operator's arrangement goes into the project.
    ASSERT_TRUE(m_switcher->toggleLayer(1, ticker));
    ASSERT_TRUE(m_switcher->toggleLayer(2, clock));
    ASSERT_TRUE(m_switcher->toggleLayer(4, logo));
    EXPECT_EQ(m_switcher->savedLayerCount(), 3);
    EXPECT_FALSE(m_switcher->canRestoreLayers()) << "they are on air already";

    // Layers Off keeps it, and Restore Layers shows it again.
    QSignalSpy saved(m_switcher.get(), &Switcher::savedLayersChanged);
    m_switcher->clearLayers();
    EXPECT_GE(saved.count(), 1);
    EXPECT_EQ(m_switcher->savedLayerCount(), 3);
    EXPECT_TRUE(m_switcher->canRestoreLayers());
    ASSERT_TRUE(m_switcher->restoreLayers());
    EXPECT_EQ(m_switcher->layerOf(ticker), 1);
    EXPECT_EQ(m_switcher->layerOf(clock), 2);
    EXPECT_EQ(m_switcher->layerOf(logo), 4);
    EXPECT_EQ(lastState().layers[3].input, logo);

    // Taking one off by hand changes the arrangement; going to Program does not.
    ASSERT_TRUE(m_switcher->toggleLayer(4, logo));
    EXPECT_EQ(m_switcher->savedLayerCount(), 2);
    ASSERT_TRUE(m_switcher->setPreview(clock));
    m_switcher->cut();
    EXPECT_EQ(m_switcher->layerOf(clock), 0);
    EXPECT_EQ(m_switcher->savedLayerCount(), 2);
    EXPECT_FALSE(m_switcher->canRestoreLayers()) << "Clock is on Program: it stays off its layer";

    // Saved with the project; opening it shows no layer until Restore Layers.
    ASSERT_TRUE(m_projects.saveProject());
    ASSERT_TRUE(m_projects.openProject(m_dir.filePath(QStringLiteral("show.flsproj"))));
    EXPECT_TRUE(m_switcher->layerInputs().empty());
    EXPECT_EQ(m_switcher->savedLayerCount(), 2);
    EXPECT_FALSE(m_projects.isDirty());
    ASSERT_TRUE(m_switcher->canRestoreLayers());
    ASSERT_TRUE(m_switcher->restoreLayers());
    EXPECT_EQ(m_switcher->layerInputs(), (std::vector<QUuid>{ticker, clock}));
    EXPECT_FALSE(m_projects.isDirty()) << "restoring changes nothing to keep";
    Q_UNUSED(a);
}

TEST_F(SwitcherTest, InputIsFrozenOnlyOnAirAndLiveAgainOffAir)
{
    const QUuid a = addInput(QStringLiteral("A"));
    const QUuid b = addInput(QStringLiteral("B"));
    QSignalSpy held(m_switcher.get(), &Switcher::heldChanged);
    EXPECT_FALSE(m_switcher->setHeld(a, true)); // on Preview only
    EXPECT_FALSE(m_switcher->isHeld(a));

    m_switcher->cut(); // A on Program
    ASSERT_TRUE(m_switcher->setHeld(a, true));
    EXPECT_TRUE(m_switcher->isHeld(a));
    EXPECT_EQ(lastState().held, std::vector<QUuid>{a});
    EXPECT_EQ(held.count(), 1);

    // On a layer an input is on air too.
    ASSERT_TRUE(m_switcher->toggleLayer(1, b));
    ASSERT_TRUE(m_switcher->setHeld(b, true));
    EXPECT_EQ(lastState().held, (std::vector<QUuid>{a, b}));
    ASSERT_TRUE(m_switcher->setHeld(b, false));
    EXPECT_EQ(lastState().held, std::vector<QUuid>{a});
    m_switcher->clearLayers();

    // Cut away: A is no longer on air, so it is no longer frozen.
    ASSERT_TRUE(m_switcher->setPreview(b));
    m_switcher->cut();
    EXPECT_EQ(m_switcher->program(), b);
    EXPECT_FALSE(m_switcher->isHeld(a));
    EXPECT_TRUE(lastState().held.empty());
    EXPECT_TRUE(QTest::qWaitFor([&]() { return held.count() >= 4; }, 1000));
}
