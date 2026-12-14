#include "application/project_serializer.h"

#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace fusion;
using application::FrameRate;
using application::ProjectSettings;

namespace {

application::Project sampleProject()
{
    ProjectSettings settings;
    settings.name = QStringLiteral("Live Production");
    settings.video = {1920, 1080, FrameRate{60, 1}};
    return application::makeProject(settings);
}

} // namespace

TEST(ProjectSerializer, WritesSpecifiedLayout)
{
    const QJsonObject json = application::projectToJson(sampleProject());
    EXPECT_EQ(json.value(QStringLiteral("format")).toString(),
              QStringLiteral("fusion-live-studio-project"));

    const QJsonObject project = json.value(QStringLiteral("project")).toObject();
    EXPECT_EQ(project.value(QStringLiteral("name")).toString(), QStringLiteral("Live Production"));
    EXPECT_EQ(project.value(QStringLiteral("resolution")).toObject().value(QStringLiteral("width")).toInt(),
              1920);
    EXPECT_EQ(project.value(QStringLiteral("fps")).toDouble(), 60.0);
    EXPECT_EQ(json.value(QStringLiteral("audio")).toObject().value(QStringLiteral("sample_rate")).toInt(),
              48000);
}

TEST(ProjectSerializer, RoundTripsSettings)
{
    application::Project project = sampleProject();
    project.settings.video.frameRate = FrameRate{30000, 1001};

    auto parsed = application::projectSettingsFromJson(application::projectToJson(project));
    ASSERT_TRUE(parsed) << parsed.error().toString().toStdString();
    EXPECT_EQ(parsed.value(), project.settings);
}

TEST(ProjectSerializer, AcceptsIntegerFpsFromBlueprintExample)
{
    // Shape of the example in the master specification, section 5.3.
    const QByteArray example = R"({
        "project": { "name": "Live Production",
                     "resolution": { "width": 1920, "height": 1080 },
                     "fps": 60 },
        "audio": { "sample_rate": 48000, "master_bus": "master" }
    })";
    auto parsed = application::projectSettingsFromJson(QJsonDocument::fromJson(example).object());
    ASSERT_TRUE(parsed) << parsed.error().toString().toStdString();
    EXPECT_EQ(parsed.value().video.frameRate, (FrameRate{60, 1}));
    EXPECT_EQ(parsed.value().audioSampleRate, 48000);
}

TEST(ProjectSerializer, RejectsMissingOrInvalidFields)
{
    EXPECT_FALSE(application::projectSettingsFromJson(QJsonObject{}));

    const QByteArray noResolution = R"({ "project": { "name": "x", "fps": 30 } })";
    EXPECT_FALSE(application::projectSettingsFromJson(QJsonDocument::fromJson(noResolution).object()));

    const QByteArray fractionalFps =
        R"({ "project": { "name": "x", "resolution": { "width": 1920, "height": 1080 }, "fps": 29.97 } })";
    EXPECT_FALSE(application::projectSettingsFromJson(QJsonDocument::fromJson(fractionalFps).object()));
}

TEST(ProjectSerializer, RejectsNewerFormatVersion)
{
    QJsonObject json = application::projectToJson(sampleProject());
    json.insert(QStringLiteral("format_version"), 99);
    const auto parsed = application::projectSettingsFromJson(json);
    ASSERT_FALSE(parsed);
    EXPECT_EQ(parsed.error().code, core::ErrorCode::UnsupportedVersion);
}

TEST(ProjectSerializer, ExportsToFile)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("config.json"));
    ASSERT_TRUE(application::exportProjectJson(sampleProject(), path));

    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    ASSERT_TRUE(document.isObject());
    EXPECT_TRUE(application::projectSettingsFromJson(document.object()));
}
