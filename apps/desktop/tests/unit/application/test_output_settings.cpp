#include "application/output_settings.h"
#include "application/project_manager.h"
#include "core/logging.h"
#include "storage/database.h"
#include "storage/migrations.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace fusion;
using application::OutputSettings;
using application::RecordingFormat;
using application::StreamProtocol;
using application::StreamSettings;
using application::VideoEncoderChoice;

TEST(OutputSettings, DefaultsAreValid)
{
    EXPECT_TRUE(application::validateOutputSettings({}));
    EXPECT_EQ(OutputSettings{}.recording.format, RecordingFormat::Mkv);
    EXPECT_EQ(OutputSettings{}.stream.encoder, VideoEncoderChoice::Auto);
}

TEST(OutputSettings, ValidatesServerUrlAgainstProtocol)
{
    StreamSettings s;
    s.serverUrl = QStringLiteral("rtmp://live.example.com/app");
    EXPECT_TRUE(application::validateStreamSettings(s));
    s.protocol = StreamProtocol::Rtmps;
    EXPECT_FALSE(application::validateStreamSettings(s));
    s.serverUrl = QStringLiteral("rtmps://live.example.com:443/app");
    EXPECT_TRUE(application::validateStreamSettings(s));
    s.protocol = StreamProtocol::Srt;
    s.serverUrl = QStringLiteral("srt://ingest.example.com");
    EXPECT_FALSE(application::validateStreamSettings(s)); // no port
    s.serverUrl = QStringLiteral("srt://ingest.example.com:9000");
    EXPECT_TRUE(application::validateStreamSettings(s));
    s.serverUrl = QStringLiteral("not a url");
    EXPECT_FALSE(application::validateStreamSettings(s));
}

TEST(OutputSettings, ValidatesBitratesAndKeyframes)
{
    StreamSettings s;
    s.videoBitrateKbps = 100;
    EXPECT_FALSE(application::validateStreamSettings(s));
    s = {};
    s.audioBitrateKbps = 1000;
    EXPECT_FALSE(application::validateStreamSettings(s));
    s = {};
    s.keyframeIntervalSec = 0;
    EXPECT_FALSE(application::validateStreamSettings(s));
    application::RecordingSettings r;
    r.videoBitrateKbps = 200000;
    EXPECT_FALSE(application::validateRecordingSettings(r));
}

TEST(OutputSettings, BuildsTargetUrlWithKey)
{
    StreamSettings s;
    s.serverUrl = QStringLiteral("rtmp://live.example.com/app/");
    EXPECT_EQ(application::streamTargetUrl(s, QStringLiteral("abc-123")),
              QStringLiteral("rtmp://live.example.com/app/abc-123"));
    EXPECT_EQ(application::streamTargetUrl(s, {}), QStringLiteral("rtmp://live.example.com/app/"));

    s.protocol = StreamProtocol::Srt;
    s.serverUrl = QStringLiteral("srt://ingest.example.com:9000?latency=200");
    const QString srt = application::streamTargetUrl(s, QStringLiteral("key with space"));
    EXPECT_TRUE(srt.startsWith(QStringLiteral("srt://ingest.example.com:9000?"))) << srt.toStdString();
    EXPECT_TRUE(srt.contains(QStringLiteral("latency=200")));
    EXPECT_TRUE(srt.contains(QStringLiteral("streamid=key%20with%20space"))) << srt.toStdString();
}

TEST(OutputSettings, RedactedUrlHasNoCredentialsOrQuery)
{
    EXPECT_EQ(application::redactedServerUrl(QStringLiteral("rtmp://user:pw@live.example.com/app")),
              QStringLiteral("rtmp://live.example.com/app"));
    EXPECT_EQ(application::redactedServerUrl(QStringLiteral("srt://h.example.com:9000?streamid=SECRET")),
              QStringLiteral("srt://h.example.com:9000"));
}

TEST(OutputSettings, LogRedactsSrtStreamId)
{
    const QString redacted = core::logging::redactSecrets(
        QStringLiteral("connecting to srt://h.example.com:9000?streamid=SECRET&latency=200"));
    EXPECT_FALSE(redacted.contains(QStringLiteral("SECRET"))) << redacted.toStdString();
}

TEST(OutputSettings, NamesRoundTrip)
{
    for (auto p : {StreamProtocol::Rtmp, StreamProtocol::Rtmps, StreamProtocol::Srt}) {
        EXPECT_EQ(application::streamProtocolFromName(application::streamProtocolName(p)), p);
    }
    for (auto e : {VideoEncoderChoice::Auto, VideoEncoderChoice::Hardware, VideoEncoderChoice::Software}) {
        EXPECT_EQ(application::videoEncoderChoiceFromName(application::videoEncoderChoiceName(e)), e);
    }
    for (auto f : {RecordingFormat::Mkv, RecordingFormat::Mp4}) {
        EXPECT_EQ(application::recordingFormatFromName(application::recordingFormatName(f)), f);
    }
    EXPECT_FALSE(application::streamProtocolFromName(QStringLiteral("ftp")));
}

TEST(OutputSettings, PersistWithProjectAndExportWithoutKey)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("show.flsproj"));
    OutputSettings outputs;
    outputs.stream.protocol = StreamProtocol::Srt;
    outputs.stream.serverUrl = QStringLiteral("srt://ingest.example.com:9000");
    outputs.stream.videoBitrateKbps = 4500;
    outputs.stream.audioBitrateKbps = 128;
    outputs.stream.encoder = VideoEncoderChoice::Software;
    outputs.stream.keyframeIntervalSec = 1;
    outputs.recording.format = RecordingFormat::Mp4;
    outputs.recording.directory = dir.filePath(QStringLiteral("rec"));
    outputs.recording.videoBitrateKbps = 30000;
    outputs.recording.encoder = VideoEncoderChoice::Hardware;
    outputs.recording.convertToMp4 = true;
    {
        application::ProjectManager manager;
        application::ProjectSettings settings;
        settings.name = QStringLiteral("Show");
        ASSERT_TRUE(manager.createProject(path, settings));
        QSignalSpy changed(&manager, &application::ProjectManager::outputsChanged);
        ASSERT_TRUE(manager.updateOutputSettings(outputs));
        EXPECT_EQ(changed.count(), 1);
        EXPECT_TRUE(manager.isDirty());
        StreamSettings invalid = outputs.stream;
        invalid.videoBitrateKbps = 1;
        EXPECT_FALSE(manager.updateOutputSettings({invalid, {}, outputs.recording}));
        ASSERT_TRUE(manager.saveProject());

        const QString exported = dir.filePath(QStringLiteral("config.json"));
        ASSERT_TRUE(manager.exportConfiguration(exported));
        QFile file(exported);
        ASSERT_TRUE(file.open(QIODevice::ReadOnly));
        const QJsonObject stream = QJsonDocument::fromJson(file.readAll())
                                       .object()
                                       .value(QStringLiteral("outputs"))
                                       .toObject()
                                       .value(QStringLiteral("stream"))
                                       .toObject();
        EXPECT_EQ(stream.value(QStringLiteral("protocol")).toString(), QStringLiteral("srt"));
        EXPECT_FALSE(stream.contains(QStringLiteral("stream_key")));
    }
    application::ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(path));
    EXPECT_EQ(reopened.currentProject()->outputs, outputs);
}

TEST(OutputSettings, ProjectFromSchemaVersionFiveGetsDefaults)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("old.flsproj"));
    {
        auto db = storage::Database::open(path, storage::OpenMode::CreateNew);
        ASSERT_TRUE(db);
        auto migrations = storage::loadBuiltInMigrations();
        ASSERT_TRUE(migrations);
        std::vector<storage::Migration> firstFive(migrations.value().begin(),
                                                  migrations.value().begin() + 5);
        ASSERT_TRUE(storage::applyMigrations(*db.value(), firstFive));
        ASSERT_TRUE(db.value()->exec(QStringLiteral(
            "INSERT INTO projects (id, name, video_width, video_height, frame_rate_num, "
            "frame_rate_den, audio_sample_rate, created_at, modified_at) VALUES "
            "('5b1c1f3e-8f7e-4a43-9a52-0c3f6f1d2a10', 'Old', 1920, 1080, 30, 1, 48000, "
            "'2026-01-01T00:00:00.000Z', '2026-01-01T00:00:00.000Z')")));
    }
    application::ProjectManager manager;
    const auto opened = manager.openProject(path);
    ASSERT_TRUE(opened) << opened.error().toString().toStdString();
    EXPECT_EQ(manager.currentProject()->outputs, OutputSettings{});
}

TEST(OutputSettings, ProjectFromSchemaVersionSixDoesNotConvert)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("v6.flsproj"));
    {
        auto db = storage::Database::open(path, storage::OpenMode::CreateNew);
        ASSERT_TRUE(db);
        auto migrations = storage::loadBuiltInMigrations();
        ASSERT_TRUE(migrations);
        std::vector<storage::Migration> firstSix(migrations.value().begin(), migrations.value().begin() + 6);
        ASSERT_TRUE(storage::applyMigrations(*db.value(), firstSix));
        ASSERT_TRUE(db.value()->exec(QStringLiteral(
            "INSERT INTO projects (id, name, video_width, video_height, frame_rate_num, "
            "frame_rate_den, audio_sample_rate, created_at, modified_at) VALUES "
            "('5b1c1f3e-8f7e-4a43-9a52-0c3f6f1d2a10', 'Six', 1920, 1080, 30, 1, 48000, "
            "'2026-01-01T00:00:00.000Z', '2026-01-01T00:00:00.000Z')")));
        ASSERT_TRUE(db.value()->exec(QStringLiteral(
            "INSERT INTO recording_profiles (id, project_id, name, format, directory, "
            "video_bitrate_kbps, audio_bitrate_kbps, encoder) VALUES ('r', "
            "'5b1c1f3e-8f7e-4a43-9a52-0c3f6f1d2a10', 'Recording', 'mkv', '', 15000, 192, 'auto')")));
    }
    application::ProjectManager manager;
    const auto opened = manager.openProject(path);
    ASSERT_TRUE(opened) << opened.error().toString().toStdString();
    EXPECT_EQ(manager.currentProject()->outputs.recording.videoBitrateKbps, 15000);
    EXPECT_FALSE(manager.currentProject()->outputs.recording.convertToMp4);
}

namespace {

application::StreamDestination extraDestination(const QString& name)
{
    application::StreamDestination d;
    d.id = QUuid::createUuid();
    d.name = name;
    d.settings.serverUrl = QStringLiteral("rtmp://live.example.com/") + name.toLower();
    return d;
}

} // namespace

TEST(OutputSettings, ValidatesAdditionalStreamDestinations)
{
    OutputSettings outputs;
    outputs.extraStreams = {extraDestination(QStringLiteral("Facebook"))};
    EXPECT_TRUE(application::validateOutputSettings(outputs));

    OutputSettings unnamed = outputs;
    unnamed.extraStreams[0].name = QStringLiteral("  ");
    EXPECT_FALSE(application::validateOutputSettings(unnamed));

    OutputSettings noId = outputs;
    noId.extraStreams[0].id = QUuid();
    EXPECT_FALSE(application::validateOutputSettings(noId));

    OutputSettings twice = outputs;
    twice.extraStreams.push_back(outputs.extraStreams[0]);
    EXPECT_FALSE(application::validateOutputSettings(twice));

    OutputSettings badUrl = outputs;
    badUrl.extraStreams[0].settings.serverUrl = QStringLiteral("srt://wrong-protocol:9000");
    EXPECT_FALSE(application::validateOutputSettings(badUrl));

    OutputSettings tooMany;
    for (int i = 0; i <= application::kMaxExtraStreams; ++i) {
        tooMany.extraStreams.push_back(extraDestination(QStringLiteral("D%1").arg(i)));
    }
    EXPECT_FALSE(application::validateOutputSettings(tooMany));
    tooMany.extraStreams.pop_back();
    EXPECT_TRUE(application::validateOutputSettings(tooMany));

    const QUuid project = QUuid::createUuid();
    const QUuid id = QUuid::createUuid();
    EXPECT_EQ(application::streamKeyAccount(project),
              QStringLiteral("stream-key/") + project.toString(QUuid::WithoutBraces));
    EXPECT_EQ(application::streamKeyAccount(project, id),
              QStringLiteral("stream-key/%1/%2").arg(project.toString(QUuid::WithoutBraces),
                                                    id.toString(QUuid::WithoutBraces)));
}

TEST(OutputSettings, AdditionalDestinationsPersistInOrderAndExportWithoutKeys)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("multi.flsproj"));
    OutputSettings saved;
    {
        application::ProjectManager manager;
        application::ProjectSettings settings;
        settings.name = QStringLiteral("Multi");
        ASSERT_TRUE(manager.createProject(path, settings));
        OutputSettings outputs = manager.currentProject()->outputs;
        outputs.stream.serverUrl = QStringLiteral("rtmp://a.rtmp.youtube.com/live2");
        auto facebook = extraDestination(QStringLiteral("Facebook"));
        facebook.settings.videoBitrateKbps = 4000;
        auto twitch = extraDestination(QStringLiteral("Twitch"));
        twitch.enabled = false;
        twitch.settings.audioBus = application::AudioBus::A;
        outputs.extraStreams = {facebook, twitch};
        ASSERT_TRUE(manager.updateOutputSettings(outputs));
        ASSERT_TRUE(manager.saveProject());
        saved = outputs;

        const QString exported = dir.filePath(QStringLiteral("config.json"));
        ASSERT_TRUE(manager.exportConfiguration(exported));
        QFile file(exported);
        ASSERT_TRUE(file.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
        const auto extras = root.value(QStringLiteral("outputs")).toObject().value(QStringLiteral("extra_streams")).toArray();
        ASSERT_EQ(extras.size(), 2);
        EXPECT_EQ(extras[0].toObject().value(QStringLiteral("name")).toString(), QStringLiteral("Facebook"));
        EXPECT_FALSE(extras[1].toObject().value(QStringLiteral("enabled")).toBool());
        EXPECT_FALSE(extras[0].toObject().contains(QStringLiteral("key")));
    }
    application::ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(path));
    EXPECT_EQ(reopened.currentProject()->outputs, saved);
}

TEST(OutputSettings, ProjectFromSchemaVersionNineHasOnlyTheMainStream)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("v9.flsproj"));
    const QString projectId = QStringLiteral("5b1c1f3e-8f7e-4a43-9a52-0c3f6f1d2a10");
    {
        auto db = storage::Database::open(path, storage::OpenMode::CreateNew);
        ASSERT_TRUE(db);
        auto migrations = storage::loadBuiltInMigrations();
        ASSERT_TRUE(migrations);
        std::vector<storage::Migration> firstNine(migrations.value().begin(), migrations.value().begin() + 9);
        ASSERT_TRUE(storage::applyMigrations(*db.value(), firstNine));
        ASSERT_TRUE(db.value()->exec(QStringLiteral(
            "INSERT INTO projects (id, name, video_width, video_height, frame_rate_num, "
            "frame_rate_den, audio_sample_rate, created_at, modified_at) VALUES "
            "('%1', 'Nine', 1920, 1080, 30, 1, 48000, "
            "'2026-01-01T00:00:00.000Z', '2026-01-01T00:00:00.000Z')").arg(projectId)));
        // A stream row whose id is not the derived one: still the main destination.
        ASSERT_TRUE(db.value()->exec(QStringLiteral(
            "INSERT INTO stream_profiles (id, project_id, name, protocol, server_url, "
            "video_bitrate_kbps, audio_bitrate_kbps, encoder, keyframe_interval_s) VALUES ('s', "
            "'%1', 'Stream', 'rtmp', 'rtmp://live.example.com/app', 5000, 160, 'auto', 2)").arg(projectId)));
    }
    application::ProjectManager manager;
    const auto opened = manager.openProject(path);
    ASSERT_TRUE(opened) << opened.error().toString().toStdString();
    EXPECT_EQ(manager.currentProject()->outputs.stream.serverUrl, QStringLiteral("rtmp://live.example.com/app"));
    EXPECT_EQ(manager.currentProject()->outputs.stream.videoBitrateKbps, 5000);
    EXPECT_TRUE(manager.currentProject()->outputs.extraStreams.empty());
}

TEST(OutputSettings, StreamServerAddressForTheConnectionTest)
{
    using application::StreamServerAddress;
    application::StreamSettings settings;
    settings.serverUrl = QStringLiteral("rtmp://live.example.com/app");
    EXPECT_EQ(application::streamServerAddress(settings), (StreamServerAddress{QStringLiteral("live.example.com"), 1935}));
    settings.serverUrl = QStringLiteral(" rtmp://192.0.2.10:1940/live ");
    EXPECT_EQ(application::streamServerAddress(settings), (StreamServerAddress{QStringLiteral("192.0.2.10"), 1940}));
    settings.protocol = application::StreamProtocol::Rtmps;
    settings.serverUrl = QStringLiteral("rtmps://live.example.com/app");
    EXPECT_EQ(application::streamServerAddress(settings), (StreamServerAddress{QStringLiteral("live.example.com"), 443}));
    settings.serverUrl.clear();
    EXPECT_FALSE(application::streamServerAddress(settings));
    settings.protocol = application::StreamProtocol::Srt;
    settings.serverUrl = QStringLiteral("srt://192.0.2.10:9000");
    EXPECT_FALSE(application::streamServerAddress(settings)) << "UDP: no connection test";
}
