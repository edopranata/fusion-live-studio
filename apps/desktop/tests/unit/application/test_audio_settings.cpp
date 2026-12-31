#include "application/audio_settings.h"
#include "application/input_definition.h"
#include "application/project_manager.h"
#include "storage/database.h"
#include "storage/migrations.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <cmath>

using namespace fusion;
using application::ChannelAudio;
using application::InputDefinition;
using application::InputType;
using application::MasterAudio;
using application::ProjectManager;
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

class AudioSettingsTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        application::ProjectSettings settings;
        settings.name = QStringLiteral("Show");
        ASSERT_TRUE(m_manager.createProject(path(), settings));
    }

    QString path() const { return m_dir.filePath(QStringLiteral("show.flsproj")); }

    InputDefinition add(InputType type, const QJsonObject& settings = {})
    {
        auto added = m_manager.addInput(
            application::makeInputDefinition(type, QStringLiteral("Input"), settings));
        EXPECT_TRUE(added) << added.error().toString().toStdString();
        return added.value();
    }

    QTemporaryDir m_dir;
    ProjectManager m_manager;
};

} // namespace

TEST(ChannelAudio, DecibelConversions)
{
    EXPECT_DOUBLE_EQ(application::decibelsToAmplitude(0.0), 1.0);
    EXPECT_NEAR(application::decibelsToAmplitude(-20.0), 0.1, 1e-12);
    EXPECT_NEAR(application::amplitudeToDecibels(application::kMaxVolume), 10.0, 1e-6);
    EXPECT_TRUE(std::isinf(application::amplitudeToDecibels(0.0)));
    EXPECT_EQ(application::decibelsToAmplitude(-INFINITY), 0.0);
}

TEST(ChannelAudio, GainCombinesTrimFaderAndMute)
{
    ChannelAudio audio;
    EXPECT_DOUBLE_EQ(application::channelGain(audio), 1.0);
    audio.gainDb = 20.0;
    audio.volume = 0.5;
    EXPECT_NEAR(application::channelGain(audio), 5.0, 1e-9);
    audio.muted = true;
    EXPECT_EQ(application::channelGain(audio), 0.0);
}

TEST(ChannelAudio, Validation)
{
    EXPECT_TRUE(application::validateChannelAudio({}));
    EXPECT_FALSE(application::validateChannelAudio(channelAudio(-0.1, 0.0, false, true)));
    EXPECT_FALSE(application::validateChannelAudio(channelAudio(application::kMaxVolume + 0.1, 0.0, false, true)));
    EXPECT_FALSE(application::validateChannelAudio(channelAudio(1.0, 25.0, false, true)));
    EXPECT_FALSE(application::validateChannelAudio(channelAudio(1.0, NAN, false, true)));
    EXPECT_TRUE(application::validateMasterAudio({0.0, true}));
    EXPECT_FALSE(application::validateMasterAudio({5.0, false}));
}

TEST(ChannelAudio, WhichInputsHaveAudioAndVideo)
{
    using application::makeInputDefinition;
    const auto pattern = makeInputDefinition(InputType::TestPattern, QStringLiteral("Bars"));
    EXPECT_FALSE(application::hasAudio(pattern));
    EXPECT_TRUE(application::hasVideo(pattern));
    const auto tone = makeInputDefinition(InputType::TestPattern, QStringLiteral("Tone"),
                                          QJsonObject{{QLatin1String(keys::kTone), true}});
    EXPECT_TRUE(application::hasAudio(tone));
    const auto mic = makeInputDefinition(InputType::AudioDevice, QStringLiteral("Mic"),
                                         QJsonObject{{QLatin1String(keys::kDeviceId), QStringLiteral("mic")}});
    EXPECT_TRUE(application::hasAudio(mic));
    EXPECT_FALSE(application::hasVideo(mic));
    EXPECT_FALSE(mic.audio.followsVideo) << "a microphone is always live by default";
    EXPECT_TRUE(application::validateInputDefinition(mic));
    EXPECT_FALSE(application::validateInputDefinition(
        makeInputDefinition(InputType::AudioDevice, QStringLiteral("Mic"))))
        << "an audio input needs a device";
    EXPECT_FALSE(application::hasAudio(makeInputDefinition(InputType::Camera, QStringLiteral("Cam"))));
    EXPECT_TRUE(application::hasAudio(makeInputDefinition(InputType::VideoFile, QStringLiteral("Clip"))));
    // A web page is silent unless its sound is asked for.
    EXPECT_FALSE(application::hasAudio(makeInputDefinition(InputType::Browser, QStringLiteral("Page"))));
    EXPECT_TRUE(application::hasAudio(makeInputDefinition(InputType::Browser, QStringLiteral("Page"),
                                                          QJsonObject{{QLatin1String(keys::kPageAudio), true}})));
}

TEST_F(AudioSettingsTest, ChannelAndMasterSettingsPersist)
{
    const auto clip = add(InputType::VideoFile,
                          QJsonObject{{QLatin1String(keys::kFilePath), QStringLiteral("/a.mp4")}});
    const auto mic = add(InputType::AudioDevice,
                         QJsonObject{{QLatin1String(keys::kDeviceId), QStringLiteral("mic-1")}});
    ASSERT_TRUE(m_manager.updateInputAudio(clip.id, channelAudio(0.5, -6.0, true, false)));
    ASSERT_TRUE(m_manager.updateMasterAudio({0.25, true}));
    ASSERT_TRUE(m_manager.saveProject());
    m_manager.closeProject();

    ASSERT_TRUE(m_manager.openProject(path()));
    const auto& project = *m_manager.currentProject();
    EXPECT_EQ(m_manager.findInput(clip.id)->audio, (channelAudio(0.5, -6.0, true, false)));
    EXPECT_EQ(m_manager.findInput(mic.id)->audio, (channelAudio(1.0, 0.0, false, false)));
    EXPECT_EQ(project.masterAudio, (MasterAudio{0.25, true}));

    // Saving again replaces the master bus row instead of adding one.
    ASSERT_TRUE(m_manager.updateMasterAudio({1.0, false}));
    ASSERT_TRUE(m_manager.saveProject());
    m_manager.closeProject();
    ASSERT_TRUE(m_manager.openProject(path()));
    EXPECT_EQ(m_manager.currentProject()->masterAudio, MasterAudio{});
}

TEST_F(AudioSettingsTest, AudioChangesMarkDirtyAndNotifyWithoutInputsChanged)
{
    const auto clip = add(InputType::VideoFile,
                          QJsonObject{{QLatin1String(keys::kFilePath), QStringLiteral("/a.mp4")}});
    ASSERT_TRUE(m_manager.saveProject());
    QSignalSpy audio(&m_manager, &ProjectManager::audioChanged);
    QSignalSpy inputs(&m_manager, &ProjectManager::inputsChanged);

    ASSERT_TRUE(m_manager.updateInputAudio(clip.id, channelAudio(0.5, 0.0, false, true)));
    EXPECT_TRUE(m_manager.isDirty());
    EXPECT_EQ(audio.count(), 1);
    EXPECT_EQ(inputs.count(), 0) << "a fader move must not restart inputs";

    ASSERT_TRUE(m_manager.updateMasterAudio({0.5, false}));
    EXPECT_EQ(audio.count(), 2);
}

TEST_F(AudioSettingsTest, InvalidAudioIsRejected)
{
    const auto clip = add(InputType::VideoFile,
                          QJsonObject{{QLatin1String(keys::kFilePath), QStringLiteral("/a.mp4")}});
    EXPECT_FALSE(m_manager.updateInputAudio(clip.id, channelAudio(10.0, 0.0, false, true)));
    EXPECT_FALSE(m_manager.updateInputAudio(QUuid::createUuid(), {}));
    EXPECT_FALSE(m_manager.updateMasterAudio({-1.0, false}));
    EXPECT_EQ(m_manager.findInput(clip.id)->audio, ChannelAudio{});
}

TEST_F(AudioSettingsTest, AudioInputCannotBeASceneLayer)
{
    const auto mic = add(InputType::AudioDevice,
                         QJsonObject{{QLatin1String(keys::kDeviceId), QStringLiteral("mic-1")}});
    auto scene = application::makeSceneDefinition(QStringLiteral("Scene"));
    scene.items.push_back(application::makeSceneItem(mic.id));
    const auto added = m_manager.addScene(scene);
    ASSERT_FALSE(added);
    EXPECT_EQ(added.error().code, core::ErrorCode::InvalidArgument);
}

TEST_F(AudioSettingsTest, ExportedInConfiguration)
{
    const auto clip = add(InputType::VideoFile,
                          QJsonObject{{QLatin1String(keys::kFilePath), QStringLiteral("/a.mp4")}});
    ASSERT_TRUE(m_manager.updateInputAudio(clip.id, channelAudio(0.5, 3.0, false, true)));
    ASSERT_TRUE(m_manager.updateMasterAudio({0.75, false}));
    const QString exported = m_dir.filePath(QStringLiteral("config.json"));
    ASSERT_TRUE(m_manager.exportConfiguration(exported));

    QFile file(exported);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    const QJsonObject master = root.value(QStringLiteral("audio")).toObject().value(QStringLiteral("master")).toObject();
    EXPECT_DOUBLE_EQ(master.value(QStringLiteral("volume")).toDouble(), 0.75);
    const QJsonObject input = root.value(QStringLiteral("inputs")).toArray().at(0).toObject();
    const QJsonObject audio = input.value(QStringLiteral("audio")).toObject();
    EXPECT_DOUBLE_EQ(audio.value(QStringLiteral("gain_db")).toDouble(), 3.0);
    EXPECT_TRUE(audio.value(QStringLiteral("follows_video")).toBool());
}

TEST(AudioMigration, ProjectFromSchemaVersionFourGetsDefaultAudio)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("old.flsproj"));
    {
        auto db = storage::Database::open(path, storage::OpenMode::CreateNew);
        ASSERT_TRUE(db);
        auto migrations = storage::loadBuiltInMigrations();
        ASSERT_TRUE(migrations);
        std::vector<storage::Migration> firstFour(migrations.value().begin(),
                                                  migrations.value().begin() + 4);
        ASSERT_TRUE(storage::applyMigrations(*db.value(), firstFour));
        ASSERT_TRUE(db.value()->exec(QStringLiteral(
            "INSERT INTO projects (id, name, video_width, video_height, frame_rate_num, "
            "frame_rate_den, audio_sample_rate, created_at, modified_at) VALUES "
            "('5b1c1f3e-8f7e-4a43-9a52-0c3f6f1d2a10', 'Old', 1920, 1080, 30, 1, 48000, "
            "'2026-01-01T00:00:00.000Z', '2026-01-01T00:00:00.000Z')")));
        ASSERT_TRUE(db.value()->exec(QStringLiteral(
            "INSERT INTO inputs (id, project_id, sort_order, type, name, enabled, settings) VALUES "
            "('7d0e2c1a-1111-4a43-9a52-0c3f6f1d2a10', '5b1c1f3e-8f7e-4a43-9a52-0c3f6f1d2a10', 0, "
            "'video_file', 'Clip', 1, '{\"file_path\":\"/a.mp4\"}')")));
    }
    ProjectManager manager;
    const auto opened = manager.openProject(path);
    ASSERT_TRUE(opened) << opened.error().toString().toStdString();
    const auto& project = *manager.currentProject();
    EXPECT_EQ(project.masterAudio, MasterAudio{});
    ASSERT_EQ(project.inputs.size(), 1U);
    EXPECT_EQ(project.inputs.front().audio, ChannelAudio{});
}

TEST(ChannelAudio, InputChannelNamesAreStable)
{
    using application::InputChannels;
    EXPECT_EQ(application::inputChannelsName(InputChannels::Stereo), QStringLiteral("stereo"));
    EXPECT_EQ(application::inputChannelsName(InputChannels::Left), QStringLiteral("left"));
    EXPECT_EQ(application::inputChannelsName(InputChannels::Right), QStringLiteral("right"));
    for (InputChannels channels : {InputChannels::Stereo, InputChannels::Left, InputChannels::Right}) {
        EXPECT_EQ(application::inputChannelsFromName(application::inputChannelsName(channels)), channels);
    }
    EXPECT_FALSE(application::inputChannelsFromName(QStringLiteral("surround")));
    EXPECT_EQ(ChannelAudio{}.channels, InputChannels::Stereo);
}

TEST(AudioBuses, NamesAndHubIdsAreStable)
{
    for (application::AudioBus bus : application::kAudioBuses) {
        EXPECT_EQ(application::audioBusFromName(application::audioBusName(bus)), bus);
    }
    EXPECT_FALSE(application::audioBusFromName(QStringLiteral("bus_z")));
    // The master id is the one the engine has used since Milestone 5.
    EXPECT_EQ(application::audioBusHubId(application::AudioBus::Master),
              QUuid::createUuidV5(QUuid(), QStringLiteral("fusion.audio.master")));
    EXPECT_NE(application::audioBusHubId(application::AudioBus::A),
              application::audioBusHubId(application::AudioBus::B));
}

TEST(ChannelAudio, RoutingAndFilterRangesAreValidated)
{
    ChannelAudio audio;
    audio.pan = -1.0;
    audio.delayMs = application::kMaxDelayMs;
    audio.eq = {true, -15.0, 0.0, 15.0};
    audio.compressor = {true, -60.0, 20.0, 24.0};
    audio.gate = {true, -80.0};
    EXPECT_TRUE(application::validateChannelAudio(audio));

    auto rejected = [](auto edit) {
        ChannelAudio a;
        edit(a);
        return !application::validateChannelAudio(a);
    };
    EXPECT_TRUE(rejected([](ChannelAudio& a) { a.pan = 1.5; }));
    EXPECT_TRUE(rejected([](ChannelAudio& a) { a.delayMs = -1; }));
    EXPECT_TRUE(rejected([](ChannelAudio& a) { a.delayMs = 501; }));
    EXPECT_TRUE(rejected([](ChannelAudio& a) { a.eq.midDb = 16.0; }));
    EXPECT_TRUE(rejected([](ChannelAudio& a) { a.compressor.ratio = 0.5; }));
    EXPECT_TRUE(rejected([](ChannelAudio& a) { a.compressor.makeupDb = -1.0; }));
    EXPECT_TRUE(rejected([](ChannelAudio& a) { a.gate.thresholdDb = 1.0; }));
}

TEST_F(AudioSettingsTest, RoutingFiltersAndBusesPersist)
{
    const auto clip = add(InputType::VideoFile,
                          QJsonObject{{QLatin1String(keys::kFilePath), QStringLiteral("/a.mp4")}});
    const auto plain = add(InputType::VideoFile,
                           QJsonObject{{QLatin1String(keys::kFilePath), QStringLiteral("/b.mp4")}});
    ChannelAudio audio;
    audio.pan = -0.5;
    audio.delayMs = 120;
    audio.routes = {false, true, true};
    audio.eq = {true, 3.0, -2.5, 4.0};
    audio.compressor = {true, -24.0, 6.0, 3.0};
    audio.gate = {false, -42.0}; // a disabled filter keeps its settings
    audio.channels = application::InputChannels::Left;
    ASSERT_TRUE(m_manager.updateInputAudio(clip.id, audio));
    ASSERT_TRUE(m_manager.updateBusAudio(application::AudioBus::A, {0.5, false, true}));
    ASSERT_TRUE(m_manager.updateBusAudio(application::AudioBus::B, {1.0, true, false}));
    ASSERT_TRUE(m_manager.updateMasterAudio({1.0, false, true}));
    auto outputs = m_manager.currentProject()->outputs;
    outputs.stream.audioBus = application::AudioBus::A;
    outputs.recording.audioBus = application::AudioBus::B;
    ASSERT_TRUE(m_manager.updateOutputSettings(outputs));
    ASSERT_TRUE(m_manager.saveProject());
    // Saving twice replaces the rows (no duplicate filters or buses).
    ASSERT_TRUE(m_manager.saveProject());
    m_manager.closeProject();

    ASSERT_TRUE(m_manager.openProject(path()));
    const auto& project = *m_manager.currentProject();
    EXPECT_EQ(m_manager.findInput(clip.id)->audio, audio);
    EXPECT_EQ(m_manager.findInput(plain.id)->audio, ChannelAudio{});
    EXPECT_EQ(project.busA, (application::BusAudio{0.5, false, true}));
    EXPECT_EQ(project.busB, (application::BusAudio{1.0, true, false}));
    EXPECT_TRUE(project.masterAudio.limiter);
    EXPECT_EQ(project.outputs.stream.audioBus, application::AudioBus::A);
    EXPECT_EQ(project.outputs.recording.audioBus, application::AudioBus::B);

    // Removing the input removes its filter rows with it.
    ASSERT_TRUE(m_manager.removeInput(clip.id));
    ASSERT_TRUE(m_manager.saveProject());
    auto db = storage::Database::open(path(), storage::OpenMode::OpenExisting);
    ASSERT_TRUE(db);
    QSqlQuery count(db.value()->connection());
    ASSERT_TRUE(count.exec(QStringLiteral("SELECT COUNT(*) FROM audio_filters")));
    ASSERT_TRUE(count.next());
    EXPECT_EQ(count.value(0).toInt(), 0);
}

TEST_F(AudioSettingsTest, AChannelRoutedNowherePersists)
{
    const auto clip = add(InputType::VideoFile,
                          QJsonObject{{QLatin1String(keys::kFilePath), QStringLiteral("/a.mp4")}});
    ChannelAudio audio;
    audio.routes = {false, false, false};
    ASSERT_TRUE(m_manager.updateInputAudio(clip.id, audio));
    ASSERT_TRUE(m_manager.saveProject());
    m_manager.closeProject();

    ASSERT_TRUE(m_manager.openProject(path()));
    EXPECT_EQ(m_manager.findInput(clip.id)->audio, audio);
}

TEST_F(AudioSettingsTest, InputChannelsOfANewerVersionPlayBothSides)
{
    const auto clip = add(InputType::VideoFile,
                          QJsonObject{{QLatin1String(keys::kFilePath), QStringLiteral("/a.mp4")}});
    ChannelAudio audio;
    audio.channels = application::InputChannels::Right;
    ASSERT_TRUE(m_manager.updateInputAudio(clip.id, audio));
    ASSERT_TRUE(m_manager.saveProject());
    m_manager.closeProject();
    {
        auto db = storage::Database::open(path(), storage::OpenMode::OpenExisting);
        ASSERT_TRUE(db);
        QSqlQuery update(db.value()->connection());
        ASSERT_TRUE(update.exec(QStringLiteral(
            "UPDATE audio_filters SET settings = '{\"mode\":\"surround\"}' WHERE kind = 'channels'")));
        EXPECT_EQ(update.numRowsAffected(), 1);
    }
    ASSERT_TRUE(m_manager.openProject(path()));
    EXPECT_EQ(m_manager.findInput(clip.id)->audio.channels, application::InputChannels::Stereo);
}

TEST_F(AudioSettingsTest, RoutingAndFiltersAreExported)
{
    const auto clip = add(InputType::VideoFile,
                          QJsonObject{{QLatin1String(keys::kFilePath), QStringLiteral("/a.mp4")}});
    ChannelAudio audio;
    audio.routes = {true, false, true};
    audio.delayMs = 40;
    audio.compressor.enabled = true;
    audio.channels = application::InputChannels::Left;
    ASSERT_TRUE(m_manager.updateInputAudio(clip.id, audio));
    ASSERT_TRUE(m_manager.updateBusAudio(application::AudioBus::B, {0.5, false, true}));
    const QString exported = m_dir.filePath(QStringLiteral("config.json"));
    ASSERT_TRUE(m_manager.exportConfiguration(exported));

    QFile file(exported);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    const QJsonObject busB = root.value(QStringLiteral("audio")).toObject().value(QStringLiteral("bus_b")).toObject();
    EXPECT_TRUE(busB.value(QStringLiteral("limiter")).toBool());
    const QJsonObject channel = root.value(QStringLiteral("inputs")).toArray().at(0).toObject()
                                    .value(QStringLiteral("audio")).toObject();
    EXPECT_EQ(channel.value(QStringLiteral("routes")).toArray(),
              (QJsonArray{QStringLiteral("master"), QStringLiteral("bus_b")}));
    EXPECT_EQ(channel.value(QStringLiteral("delay_ms")).toInt(), 40);
    EXPECT_TRUE(channel.value(QStringLiteral("compressor")).toObject().value(QStringLiteral("enabled")).toBool());
    EXPECT_EQ(channel.value(QStringLiteral("channels")).toString(), QStringLiteral("left"));
}

// Add Input › Audio › Channels: one input with both sides, one jack, or two inputs (two
// microphones on a stereo input such as a Maono P2's "In 1/2").
TEST(AudioInputSides, OneOrTwoInputsTakeTheirSides)
{
    using application::AudioInputSides;
    using application::InputChannels;
    const QString device = QStringLiteral("In 1/2 (Card)");
    const auto stereo = application::makeAudioInputs(QStringLiteral("id"), device, AudioInputSides::Stereo);
    ASSERT_EQ(stereo.size(), 1U);
    EXPECT_EQ(stereo[0].name, device);
    EXPECT_EQ(stereo[0].audio.channels, InputChannels::Stereo);
    EXPECT_EQ(stereo[0].type, InputType::AudioDevice);
    EXPECT_FALSE(stereo[0].audio.followsVideo); // a microphone is always on

    const auto right = application::makeAudioInputs(QStringLiteral("id"), device, AudioInputSides::Right);
    ASSERT_EQ(right.size(), 1U);
    EXPECT_EQ(right[0].name, QStringLiteral("Input 2 \u00B7 In 1/2 (Card)"));
    EXPECT_EQ(right[0].audio.channels, InputChannels::Right);

    const auto both = application::makeAudioInputs(QStringLiteral("id"), device, AudioInputSides::Both);
    ASSERT_EQ(both.size(), 2U);
    EXPECT_EQ(both[0].name, QStringLiteral("Input 1 \u00B7 In 1/2 (Card)"));
    EXPECT_EQ(both[0].audio.channels, InputChannels::Left);
    EXPECT_EQ(both[1].audio.channels, InputChannels::Right);
    EXPECT_NE(both[0].id, both[1].id);
    for (const auto& input : both) {
        EXPECT_EQ(input.settings.value(QLatin1String(keys::kDeviceId)).toString(), QStringLiteral("id"));
        EXPECT_EQ(input.settings.value(QLatin1String(keys::kDeviceName)).toString(), device);
    }
}

TEST(AudioInputSides, NamesAreStable)
{
    using application::AudioInputSides;
    for (AudioInputSides sides : {AudioInputSides::Stereo, AudioInputSides::Left,
                                  AudioInputSides::Right, AudioInputSides::Both}) {
        EXPECT_EQ(application::audioInputSidesFromName(application::audioInputSidesName(sides)), sides);
    }
    EXPECT_EQ(application::audioInputSidesName(AudioInputSides::Both), QStringLiteral("both"));
    EXPECT_FALSE(application::audioInputSidesFromName(QStringLiteral("middle")));
}

// Both inputs keep their side when the project is opened again.
TEST_F(AudioSettingsTest, TwoMicrophonesOfOneStereoInputPersist)
{
    for (const auto& input : application::makeAudioInputs(QStringLiteral("id"), QStringLiteral("Card"),
                                                          application::AudioInputSides::Both)) {
        ASSERT_TRUE(m_manager.addInput(input));
    }
    ASSERT_TRUE(m_manager.saveProject());
    m_manager.closeProject();
    ASSERT_TRUE(m_manager.openProject(path()));
    const auto& inputs = m_manager.currentProject()->inputs;
    ASSERT_EQ(inputs.size(), 2U);
    for (const auto& input : inputs) {
        EXPECT_EQ(input.audio.channels, input.name.startsWith(QStringLiteral("Input 1"))
                                            ? application::InputChannels::Left
                                            : application::InputChannels::Right);
    }
}
