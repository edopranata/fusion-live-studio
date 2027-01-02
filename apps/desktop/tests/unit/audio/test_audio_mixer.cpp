#include "application/project_manager.h"
#include "audio/audio_engine.h"
#include "audio/audio_mixer.h"
#include "audio/mix_state.h"
#include "switcher/program_output.h"
#include "switcher/switcher.h"

#include <QJsonObject>
#include <QSignalSpy>
#include <QStringList>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace fusion;
using application::InputType;
using audio::AfvFade;
using audio::AudioMixer;
using audio::ChannelMix;
using audio::Clock;
using audio::MixState;
namespace keys = application::input_settings;

namespace {

// Channel settings with the Milestone 5 fields set and the rest at their defaults.
application::ChannelAudio channelAudio(double volume, double gainDb, bool muted, bool followsVideo)
{
    application::ChannelAudio audio;
    audio.volume = volume;
    audio.gainDb = gainDb;
    audio.muted = muted;
    audio.followsVideo = followsVideo;
    return audio;
}

class NullOutput : public switcher::ProgramOutput {
public:
    void start(const application::VideoFormat&) override {}
    void stop() override {}
    void setState(const switcher::ProgramState&) override {}

protected:
    std::uint64_t renderedFrameCount() const override { return 0; }
};

class FakeEngine : public audio::AudioEngine {
public:
    void start(int sampleRate) override
    {
        running = true;
        rate = sampleRate;
        ++starts;
    }
    void stop() override { running = false; }
    void setState(const MixState& next) override
    {
        state = next;
        ++updates;
    }
    void setMonitor(const audio::MonitorSettings& next) override { monitor = next; }
    void setExclusiveRefused(const QStringList& deviceIds) override { refused = deviceIds; }
    audio::AudioLevels levels() const override { return {}; }

    bool running = false;
    int rate = 0;
    int starts = 0;
    int updates = 0;
    MixState state;
    audio::MonitorSettings monitor;
    QStringList refused;
};

ChannelMix channel(const QUuid& id, double gain = 1.0, bool afv = true, bool solo = false)
{
    return ChannelMix{id, gain, 1.0, afv, solo};
}

class AudioMixerTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        application::ProjectSettings settings;
        settings.name = QStringLiteral("Show");
        ASSERT_TRUE(m_projects.createProject(m_dir.filePath(QStringLiteral("show.flsproj")), settings));
        m_camera = addInput(InputType::Camera, QJsonObject{{QLatin1String(keys::kDeviceId), QStringLiteral("cam")}});
        m_clip = addInput(InputType::VideoFile,
                          QJsonObject{{QLatin1String(keys::kFilePath), QStringLiteral("/a.mp4")}});
        m_mic = addInput(InputType::AudioDevice,
                         QJsonObject{{QLatin1String(keys::kDeviceId), QStringLiteral("mic")}});
        m_switcher = std::make_unique<switcher::Switcher>(m_projects, m_output);
        m_mixer = std::make_unique<AudioMixer>(m_projects, *m_switcher, m_engine);
    }

    QUuid addInput(InputType type, const QJsonObject& settings)
    {
        auto added = m_projects.addInput(
            application::makeInputDefinition(type, QStringLiteral("Input"), settings));
        EXPECT_TRUE(added) << added.error().toString().toStdString();
        return added.value().id;
    }

    const ChannelMix* find(const QUuid& id) const
    {
        for (const ChannelMix& c : m_engine.state.channels) {
            if (c.id == id) {
                return &c;
            }
        }
        return nullptr;
    }

    QTemporaryDir m_dir;
    application::ProjectManager m_projects;
    NullOutput m_output;
    FakeEngine m_engine;
    std::unique_ptr<switcher::Switcher> m_switcher;
    std::unique_ptr<AudioMixer> m_mixer;
    QUuid m_camera;
    QUuid m_clip;
    QUuid m_mic;
};

} // namespace

TEST(MixState, OnAirInputsOfInputAndScene)
{
    application::Project project;
    auto a = application::makeInputDefinition(InputType::TestPattern, QStringLiteral("A"));
    auto b = application::makeInputDefinition(InputType::TestPattern, QStringLiteral("B"));
    project.inputs = {a, b};
    auto scene = application::makeSceneDefinition(QStringLiteral("S"));
    auto visible = application::makeSceneItem(a.id);
    auto hidden = application::makeSceneItem(b.id);
    hidden.visible = false;
    scene.items = {visible, hidden, application::makeSceneItem(a.id)};
    project.scenes = {scene};

    EXPECT_EQ(audio::onAirInputs(project, a.id), std::vector<QUuid>{a.id});
    EXPECT_EQ(audio::onAirInputs(project, scene.id), std::vector<QUuid>{a.id})
        << "hidden layers are silent; a source shown twice is listed once";
    EXPECT_TRUE(audio::onAirInputs(project, QUuid()).empty());

    project.scenes.front().items.front().opacity = 0.0;
    project.scenes.front().items.back().opacity = 0.0;
    EXPECT_TRUE(audio::onAirInputs(project, scene.id).empty());
}

TEST(MixState, AfvFactors)
{
    const QUuid a = QUuid::createUuid();
    const QUuid b = QUuid::createUuid();
    MixState state;
    state.channels = {channel(a), channel(b), channel(QUuid::createUuid(), 1.0, false)};
    state.onAir = {a};
    const auto now = Clock::now();
    EXPECT_EQ(audio::afvFactor(state, state.channels[0], now), 1.0);
    EXPECT_EQ(audio::afvFactor(state, state.channels[1], now), 0.0);
    EXPECT_EQ(audio::afvFactor(state, state.channels[2], now), 1.0) << "AFV off: always on";

    state.fade = AfvFade{{a}, {b}, now, std::chrono::milliseconds(1000)};
    const auto half = now + std::chrono::milliseconds(500);
    EXPECT_NEAR(audio::afvFactor(state, state.channels[0], half), 0.5, 1e-6);
    EXPECT_NEAR(audio::afvFactor(state, state.channels[1], half), 0.5, 1e-6);
    EXPECT_EQ(audio::afvFactor(state, state.channels[1], now + std::chrono::seconds(2)), 1.0);
    EXPECT_EQ(audio::afvFactor(state, state.channels[0], now - std::chrono::seconds(1)), 1.0);

    state.fade = AfvFade{{a, b}, {b}, now, std::chrono::milliseconds(1000)};
    EXPECT_EQ(audio::afvFactor(state, state.channels[1], half), 1.0) << "in both: stays on";
}

TEST(MixState, MasterAndMonitorFactors)
{
    const QUuid a = QUuid::createUuid();
    const QUuid b = QUuid::createUuid();
    MixState state;
    state.channels = {ChannelMix{a, 0.5, 2.0, true, false}, ChannelMix{b, 0.0, 1.0, false, false}};
    state.onAir = {a};
    state.busGains[0] = 0.5;
    const auto now = Clock::now();
    EXPECT_DOUBLE_EQ(audio::masterFactor(state, state.channels[0], now), 0.5);
    EXPECT_DOUBLE_EQ(audio::masterFactor(state, state.channels[1], now), 0.0);
    EXPECT_DOUBLE_EQ(audio::monitorFactor(state, state.channels[0], now), 0.25)
        << "monitor hears the master mix";

    state.channels[1].solo = true; // pre-fader listen: muted/faded channel heard at its trim
    EXPECT_DOUBLE_EQ(audio::monitorFactor(state, state.channels[1], now), 1.0);
    EXPECT_DOUBLE_EQ(audio::monitorFactor(state, state.channels[0], now), 0.0);
    EXPECT_DOUBLE_EQ(audio::masterFactor(state, state.channels[0], now), 0.5)
        << "solo never changes the master";
}

TEST(MixState, MixMinusLeavesOutTheGuestAndKeepsTheMasterFader)
{
    const QUuid guest = QUuid::createUuid();
    const QUuid host = QUuid::createUuid();
    MixState state;
    state.channels = {ChannelMix{guest, 1.0, 1.0, true, false}, ChannelMix{host, 0.5, 1.0, false, false}};
    state.onAir = {guest};
    state.busGains[0] = 0.5;
    state.mixMinus = {guest};
    const auto now = Clock::now();
    EXPECT_DOUBLE_EQ(audio::masterFactor(state, state.channels[0], now), 1.0);
    EXPECT_DOUBLE_EQ(audio::mixMinusFactor(state, state.channels[0], guest, now), 0.0) << "not its own sound";
    EXPECT_DOUBLE_EQ(audio::mixMinusFactor(state, state.channels[1], guest, now), 0.25) << "fader × master";
    state.channels[1].routes = {false, true, false};
    EXPECT_DOUBLE_EQ(audio::mixMinusFactor(state, state.channels[1], guest, now), 0.0) << "only what the master has";
}

TEST_F(AudioMixerTest, RemoteGuestGetsAMixMinus)
{
    EXPECT_TRUE(m_engine.state.mixMinus.empty());
    const QUuid guest = addInput(InputType::RemoteGuest,
                                 QJsonObject{{QLatin1String(keys::kGuestToken), QStringLiteral("AAAAAAAAAAAAAAAAAAAAAA")}});
    ASSERT_NE(find(guest), nullptr);
    EXPECT_EQ(m_engine.state.mixMinus, std::vector<QUuid>{guest});
}

TEST_F(AudioMixerTest, StartsEngineAtProjectRateWithChannelsOfInputsWithAudio)
{
    EXPECT_TRUE(m_engine.running);
    EXPECT_EQ(m_engine.rate, 48000);
    ASSERT_EQ(m_engine.state.channels.size(), 2U);
    EXPECT_EQ(m_engine.state.channels[0].id, m_clip);
    EXPECT_EQ(m_engine.state.channels[1].id, m_mic);
    EXPECT_FALSE(find(m_mic)->followsVideo);
    EXPECT_EQ(find(m_camera), nullptr);
}

// Output devices that did not keep their rate in exclusive mode are remembered (the
// application settings keep the list) and handed to the engine again.
TEST_F(AudioMixerTest, RemembersDevicesThatRefusedExclusiveMode)
{
    int reported = 0;
    QObject::connect(m_mixer.get(), &AudioMixer::exclusiveRefusedDevice, [&](const QString& id) {
        EXPECT_EQ(id, QStringLiteral("speakers"));
        ++reported;
    });
    emit m_engine.exclusiveRefused(QStringLiteral("speakers"));
    emit m_engine.exclusiveRefused(QStringLiteral("speakers"));
    EXPECT_EQ(reported, 2);
    EXPECT_EQ(m_mixer->exclusiveRefused(), QStringList{QStringLiteral("speakers")});

    m_mixer->setExclusiveRefused({QStringLiteral("a"), QStringLiteral("b")});
    EXPECT_EQ(m_engine.refused, (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
    m_mixer->setExclusiveRefused({});
    EXPECT_TRUE(m_engine.refused.isEmpty());
}

TEST_F(AudioMixerTest, TestToneAddsAChannel)
{
    const QUuid pattern = addInput(InputType::TestPattern, {});
    EXPECT_EQ(find(pattern), nullptr);
    auto changed = *m_projects.findInput(pattern);
    changed.settings.insert(QLatin1String(keys::kTone), true);
    ASSERT_TRUE(m_projects.updateInput(changed));
    EXPECT_NE(find(pattern), nullptr);
}

TEST_F(AudioMixerTest, CameraWithSoundGetsAChannel)
{
    const QUuid camera = m_camera;
    EXPECT_EQ(find(camera), nullptr);
    auto changed = *m_projects.findInput(camera);
    changed.settings.insert(QLatin1String(keys::kAudioDeviceId), QStringLiteral("capture-audio"));
    changed.settings.insert(QLatin1String(keys::kAudioDeviceName), QStringLiteral("Capture"));
    ASSERT_TRUE(m_projects.updateInput(changed));
    EXPECT_NE(find(camera), nullptr);
    changed.settings.insert(QLatin1String(keys::kAudioDeviceId), QString());
    changed.settings.insert(QLatin1String(keys::kAudioDeviceName), QString());
    ASSERT_TRUE(m_projects.updateInput(changed));
    EXPECT_EQ(find(camera), nullptr);
}

TEST_F(AudioMixerTest, ChannelSettingsReachEngine)
{
    ASSERT_TRUE(m_projects.updateInputAudio(m_clip, channelAudio(0.5, 6.0, false, true)));
    EXPECT_NEAR(find(m_clip)->gain, 0.5 * application::decibelsToAmplitude(6.0), 1e-9);
    EXPECT_NEAR(find(m_clip)->trim, application::decibelsToAmplitude(6.0), 1e-9);
    ASSERT_TRUE(m_projects.updateInputAudio(m_clip, channelAudio(0.5, 6.0, true, true)));
    EXPECT_EQ(find(m_clip)->gain, 0.0);
    ASSERT_TRUE(m_projects.updateMasterAudio({0.25, false}));
    EXPECT_DOUBLE_EQ(m_engine.state.busGain(application::AudioBus::Master), 0.25);
    ASSERT_TRUE(m_projects.updateMasterAudio({0.25, true}));
    EXPECT_EQ(m_engine.state.busGain(application::AudioBus::Master), 0.0);
    EXPECT_EQ(m_engine.starts, 1) << "settings never restart the engine";
}

TEST_F(AudioMixerTest, OnAirFollowsProgramAndScenes)
{
    EXPECT_TRUE(m_engine.state.onAir.empty());
    ASSERT_TRUE(m_switcher->setPreview(m_clip));
    m_switcher->cut();
    EXPECT_EQ(m_engine.state.onAir, std::vector<QUuid>{m_clip});

    auto scene = application::makeSceneDefinition(QStringLiteral("PiP"));
    scene.items = {application::makeSceneItem(m_camera), application::makeSceneItem(m_clip)};
    const QUuid sceneId = m_projects.addScene(scene).value().id;
    ASSERT_TRUE(m_switcher->setPreview(sceneId));
    m_switcher->cut();
    EXPECT_EQ(m_engine.state.onAir, (std::vector<QUuid>{m_camera, m_clip}));

    // Hiding the clip's layer takes its audio off air.
    auto edited = *m_projects.findScene(sceneId);
    edited.items[1].visible = false;
    ASSERT_TRUE(m_projects.updateScene(edited));
    EXPECT_EQ(m_engine.state.onAir, std::vector<QUuid>{m_camera});
}

TEST_F(AudioMixerTest, AutoTransitionDescribesAfvFade)
{
    ASSERT_TRUE(m_switcher->setPreview(m_clip));
    m_switcher->cut();
    ASSERT_TRUE(m_switcher->setPreview(m_camera));
    application::TransitionSettings fade;
    fade.type = application::TransitionType::Fade;
    fade.durationMs = 1000;
    ASSERT_TRUE(m_projects.updateTransition(fade));
    m_switcher->autoTransition();
    ASSERT_TRUE(m_switcher->isTransitioning());
    ASSERT_TRUE(m_engine.state.fade.has_value());
    EXPECT_EQ(m_engine.state.fade->from, std::vector<QUuid>{m_clip});
    EXPECT_EQ(m_engine.state.fade->to, std::vector<QUuid>{m_camera});
    EXPECT_EQ(m_engine.state.fade->duration, std::chrono::milliseconds(1000));

    m_switcher->cut(); // completes the transition
    EXPECT_FALSE(m_engine.state.fade.has_value());
    EXPECT_EQ(m_engine.state.onAir, std::vector<QUuid>{m_camera});
}

TEST_F(AudioMixerTest, AudioInputCannotBeSwitched)
{
    EXPECT_FALSE(m_switcher->setPreview(m_mic));
    EXPECT_NE(m_switcher->preview(), m_mic);
}

TEST_F(AudioMixerTest, SoloIsLiveStateAndEndsWithItsChannel)
{
    QSignalSpy changed(m_mixer.get(), &AudioMixer::stateChanged);
    m_mixer->setSolo(m_mic, true);
    EXPECT_TRUE(find(m_mic)->solo);
    EXPECT_TRUE(m_mixer->isSolo(m_mic));
    EXPECT_EQ(changed.count(), 1);

    ASSERT_TRUE(m_projects.removeInput(m_mic));
    EXPECT_FALSE(m_mixer->isSolo(m_mic));
    EXPECT_EQ(find(m_mic), nullptr);
}

TEST_F(AudioMixerTest, MonitorSettingsReachEngine)
{
    QSignalSpy changed(m_mixer.get(), &AudioMixer::monitorChanged);
    m_mixer->setMonitor({true, QStringLiteral("phones"), 0.5});
    EXPECT_EQ(m_engine.monitor, (audio::MonitorSettings{true, QStringLiteral("phones"), 0.5}));
    EXPECT_EQ(changed.count(), 1);
    m_mixer->setMonitor({true, QStringLiteral("phones"), 0.5});
    EXPECT_EQ(changed.count(), 1);
}

TEST_F(AudioMixerTest, ClosingProjectStopsEngineAndClearsState)
{
    m_mixer->setSolo(m_clip, true);
    m_projects.closeProject();
    EXPECT_FALSE(m_engine.running);
    EXPECT_TRUE(m_engine.state.channels.empty());
    EXPECT_FALSE(m_mixer->isSolo(m_clip));
}

TEST(MixState, BusFactorsFollowRoutingAndMonitorBus)
{
    using application::AudioBus;
    const QUuid a = QUuid::createUuid();
    MixState state;
    ChannelMix mix = channel(a, 0.5, false);
    mix.routes = {false, true, false}; // Bus A only
    state.channels = {mix};
    state.busGains = {1.0, 0.5, 1.0};
    const auto now = Clock::now();
    EXPECT_EQ(audio::masterFactor(state, state.channels[0], now), 0.0);
    EXPECT_DOUBLE_EQ(audio::busFactor(state, state.channels[0], AudioBus::A, now), 0.5);
    EXPECT_EQ(audio::busFactor(state, state.channels[0], AudioBus::B, now), 0.0);

    EXPECT_EQ(audio::monitorFactor(state, state.channels[0], now), 0.0) << "monitor on master";
    state.monitorBus = AudioBus::A;
    EXPECT_DOUBLE_EQ(audio::monitorFactor(state, state.channels[0], now), 0.25)
        << "monitor hears Bus A with its fader";
}

// A camera whose picture is held back (picture delay) holds its own sound back as long, on
// top of the sound's own delay; inputs that cannot be delayed keep only their sound delay.
TEST_F(AudioMixerTest, PictureDelayHoldsTheSoundOfItsInputBackToo)
{
    auto camera = *m_projects.findInput(m_camera);
    camera.settings.insert(QLatin1String(keys::kPictureDelay), 230);
    camera.settings.insert(QLatin1String(keys::kAudioDeviceId), QStringLiteral("mic")); // its microphone
    ASSERT_TRUE(m_projects.updateInput(camera));
    auto audio = camera.audio;
    audio.delayMs = 20;
    ASSERT_TRUE(m_projects.updateInputAudio(m_camera, audio));
    ASSERT_NE(find(m_camera), nullptr);
    EXPECT_EQ(find(m_camera)->delayMs, 250);

    auto clip = *m_projects.findInput(m_clip);
    clip.settings.insert(QLatin1String(keys::kPictureDelay), 230);
    ASSERT_TRUE(m_projects.updateInput(clip));
    EXPECT_EQ(find(m_clip)->delayMs, 0) << "a clip is not a live source";
}

TEST(PictureDelay, LiveSourcesOnlyAndWithinItsLimit)
{
    const auto input = [](InputType type, int ms) {
        return application::makeInputDefinition(type, QStringLiteral("Input"),
                                                QJsonObject{{QLatin1String(keys::kPictureDelay), ms}});
    };
    EXPECT_EQ(application::pictureDelayMs(input(InputType::Camera, 230)), 230);
    EXPECT_EQ(application::pictureDelayMs(input(InputType::IpCamera, 9000)), application::kMaxPictureDelayMs);
    EXPECT_EQ(application::pictureDelayMs(input(InputType::Ndi, -5)), 0);
    EXPECT_EQ(application::pictureDelayMs(input(InputType::VideoFile, 230)), 0);
    EXPECT_EQ(application::pictureDelayMs(input(InputType::Image, 230)), 0);
    EXPECT_TRUE(application::canDelayPicture(input(InputType::Window, 0)));
}

// Late sound holds the picture back alone: the sound keeps its own delay (and the picture
// delay's), the picture waits for both.
TEST_F(AudioMixerTest, SoundLateHoldsOnlyThePictureBack)
{
    auto camera = *m_projects.findInput(m_camera);
    camera.settings.insert(QLatin1String(keys::kPictureDelay), 100);
    camera.settings.insert(QLatin1String(keys::kSoundLate), 170);
    camera.settings.insert(QLatin1String(keys::kAudioDeviceId), QStringLiteral("mic"));
    ASSERT_TRUE(m_projects.updateInput(camera));
    ASSERT_NE(find(m_camera), nullptr);
    EXPECT_EQ(find(m_camera)->delayMs, 100) << "not later by the late sound";
    EXPECT_EQ(application::pictureHoldMs(*m_projects.findInput(m_camera)), 270);
}

TEST(SoundLate, LiveSourcesWithSoundOnlyAndWithinItsLimit)
{
    const auto input = [](InputType type, int ms) {
        return application::makeInputDefinition(type, QStringLiteral("Input"),
                                                QJsonObject{{QLatin1String(keys::kSoundLate), ms}});
    };
    EXPECT_EQ(application::soundLateMs(input(InputType::Camera, 170)), 170);
    EXPECT_EQ(application::soundLateMs(input(InputType::IpCamera, 9000)), application::kMaxSoundLateMs);
    EXPECT_EQ(application::soundLateMs(input(InputType::Ndi, -5)), 0);
    EXPECT_EQ(application::soundLateMs(input(InputType::TestPattern, 170)), 0) << "no sound";
    EXPECT_EQ(application::soundLateMs(input(InputType::Window, 170)), 0);
    EXPECT_EQ(application::soundLateMs(input(InputType::VideoFile, 170)), 0);
    EXPECT_EQ(application::pictureHoldMs(input(InputType::Camera, 170)), 170);
}

// A browser input's page sound arrives unevenly: the mix plays it later and continues it
// across late blocks. Every other input keeps the mix's short latency.
TEST(SoundJitter, PageSoundOnly)
{
    const auto input = [](InputType type, bool pageAudio) {
        return application::makeInputDefinition(type, QStringLiteral("Input"),
                                                QJsonObject{{QLatin1String(keys::kPageAudio), pageAudio}});
    };
    EXPECT_EQ(application::soundJitterMs(input(InputType::Browser, true)), application::kPageSoundJitterMs);
    EXPECT_EQ(application::soundJitterMs(input(InputType::Browser, false)), 0) << "no sound";
    EXPECT_EQ(application::soundJitterMs(input(InputType::Camera, true)), 0);
    EXPECT_EQ(application::soundJitterMs(input(InputType::RemoteGuest, true)), 0);
    EXPECT_EQ(application::soundJitterMs(input(InputType::VideoFile, true)), 0);
}

// Sound from the network keeps the normal allowance with the engine's low latency.
TEST(SoundJitter, NetworkSoundIsKnown)
{
    const auto input = [](InputType type) { return application::makeInputDefinition(type, QStringLiteral("Input")); };
    EXPECT_TRUE(application::soundComesOverNetwork(input(InputType::Ndi)));
    EXPECT_TRUE(application::soundComesOverNetwork(input(InputType::IpCamera)));
    EXPECT_TRUE(application::soundComesOverNetwork(input(InputType::RemoteGuest)));
    EXPECT_FALSE(application::soundComesOverNetwork(input(InputType::AudioDevice)));
    EXPECT_FALSE(application::soundComesOverNetwork(input(InputType::Camera)));
    EXPECT_FALSE(application::soundComesOverNetwork(input(InputType::VideoFile)));
    EXPECT_FALSE(application::soundComesOverNetwork(input(InputType::TestPattern))) << "no sound";
}

TEST(AudioLatency, SettingNamesTheEngineLatency)
{
    using fusion::audio::Latency;
    using fusion::audio::latencyFromSetting;
    EXPECT_EQ(latencyFromSetting(QStringLiteral("normal")), Latency::Normal);
    EXPECT_EQ(latencyFromSetting(QStringLiteral("low")), Latency::Low);
    EXPECT_EQ(latencyFromSetting(QStringLiteral("lowest")), Latency::Lowest);
    EXPECT_EQ(latencyFromSetting(QString()), Latency::Normal);
}

TEST(PictureDelay, InputsOfOneCameraAreKnownByItsDeviceOrName)
{
    const auto camera = [](const char* id, const char* name) {
        return application::makeInputDefinition(InputType::Camera, QStringLiteral("Camera"),
                                                QJsonObject{{QLatin1String(keys::kDeviceId), QLatin1String(id)},
                                                            {QLatin1String(keys::kDeviceName), QLatin1String(name)}});
    };
    EXPECT_TRUE(application::sameCamera(camera("cam-1", "USB Camera"), camera("cam-1", "USB Camera (2)")));
    EXPECT_FALSE(application::sameCamera(camera("cam-1", "USB Camera"), camera("cam-2", "USB Camera")));
    EXPECT_TRUE(application::sameCamera(camera("", "USB Camera"), camera("", "USB Camera")));
    EXPECT_FALSE(application::sameCamera(camera("", ""), camera("", "")));
    EXPECT_FALSE(application::sameCamera(camera("cam-1", ""), camera("", "")));
    auto pattern = camera("cam-1", "USB Camera");
    pattern.type = InputType::TestPattern;
    EXPECT_FALSE(application::sameCamera(pattern, camera("cam-1", "USB Camera")));
}

TEST_F(AudioMixerTest, RoutingProcessingAndBusesReachEngine)
{
    using application::AudioBus;
    auto audio = m_projects.findInput(m_clip)->audio;
    audio.routes = {true, true, false};
    audio.delayMs = 80;
    audio.pan = 0.25;
    audio.eq.enabled = true;
    ASSERT_TRUE(m_projects.updateInputAudio(m_clip, audio));
    EXPECT_EQ(find(m_clip)->routes, (std::array<bool, 3>{true, true, false}));
    EXPECT_EQ(find(m_clip)->delayMs, 80);
    EXPECT_DOUBLE_EQ(find(m_clip)->processing.pan, 0.25);
    EXPECT_TRUE(find(m_clip)->processing.eq.enabled);

    ASSERT_TRUE(m_projects.updateBusAudio(AudioBus::B, {0.5, false, true}));
    EXPECT_DOUBLE_EQ(m_engine.state.busGain(AudioBus::B), 0.5);
    EXPECT_TRUE(m_engine.state.limiterOn(AudioBus::B));
    ASSERT_TRUE(m_projects.updateBusAudio(AudioBus::A, {1.0, true, false}));
    EXPECT_EQ(m_engine.state.busGain(AudioBus::A), 0.0);

    audio::MonitorSettings monitor;
    monitor.source = AudioBus::B;
    m_mixer->setMonitor(monitor);
    EXPECT_EQ(m_engine.state.monitorBus, AudioBus::B);
    EXPECT_EQ(m_engine.starts, 1) << "routing and bus changes never restart the engine";
}

// A delay changed by hand is in the log, old and new: a gap heard while it was changed is
// then told apart from one of the input's own (user's check 2027-01-01).
TEST_F(AudioMixerTest, DelayChangesAreLogged)
{
    static QStringList messages;
    messages.clear();
    const QtMessageHandler previous = qInstallMessageHandler(
        [](QtMsgType, const QMessageLogContext&, const QString& text) { messages.append(text); });
    auto audio = m_projects.findInput(m_clip)->audio;
    audio.delayMs = 120;
    ASSERT_TRUE(m_projects.updateInputAudio(m_clip, audio));
    audio.delayMs = 0;
    ASSERT_TRUE(m_projects.updateInputAudio(m_clip, audio));
    audio.pan = 0.5; // no change of delay: no line
    ASSERT_TRUE(m_projects.updateInputAudio(m_clip, audio));
    qInstallMessageHandler(previous);

    QStringList delays;
    for (const QString& line : messages) {
        if (line.startsWith(QLatin1String("Audio delay of"))) {
            delays.append(line);
        }
    }
    ASSERT_EQ(delays.size(), 2) << delays.join(QLatin1Char('\n')).toStdString();
    const QString name = m_projects.findInput(m_clip)->name;
    EXPECT_EQ(delays[0], QStringLiteral("Audio delay of %1 : 120 ms (was 0 ms)").arg(name));
    EXPECT_EQ(delays[1], QStringLiteral("Audio delay of %1 : 0 ms (was 120 ms)").arg(name));
}

TEST_F(AudioMixerTest, InputOnALayerIsHeardWhateverIsOnProgram)
{
    ASSERT_TRUE(m_switcher->toggleLayer(2, m_clip));
    EXPECT_EQ(m_engine.state.onAir, std::vector<QUuid>{m_clip});
    ASSERT_TRUE(m_switcher->setPreview(m_camera));
    m_switcher->cut();
    EXPECT_EQ(m_engine.state.onAir, (std::vector<QUuid>{m_camera, m_clip}));
    ASSERT_TRUE(m_switcher->toggleLayer(2, m_clip));
    EXPECT_EQ(m_engine.state.onAir, std::vector<QUuid>{m_camera});
}
