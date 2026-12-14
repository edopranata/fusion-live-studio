#include "application/project.h"

#include <gtest/gtest.h>

using namespace fusion;
using application::FrameRate;
using application::ProjectSettings;
using application::validateProjectSettings;

namespace {

ProjectSettings validSettings()
{
    ProjectSettings settings;
    settings.name = QStringLiteral("Sunday Service");
    return settings;
}

} // namespace

TEST(ProjectSettings, DefaultsAreValid)
{
    EXPECT_TRUE(validateProjectSettings(validSettings()));
}

TEST(ProjectSettings, AcceptsCommonFormats)
{
    ProjectSettings settings = validSettings();
    settings.video = {3840, 2160, FrameRate{60, 1}};
    EXPECT_TRUE(validateProjectSettings(settings));
    settings.video = {1280, 720, FrameRate{30000, 1001}};
    EXPECT_TRUE(validateProjectSettings(settings));
}

TEST(ProjectSettings, RejectsEmptyName)
{
    ProjectSettings settings = validSettings();
    settings.name = QStringLiteral("   ");
    const auto result = validateProjectSettings(settings);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, core::ErrorCode::InvalidArgument);
}

TEST(ProjectSettings, RejectsInvalidResolution)
{
    ProjectSettings settings = validSettings();
    settings.video.width = 0;
    EXPECT_FALSE(validateProjectSettings(settings));
    settings.video.width = 1921; // odd
    EXPECT_FALSE(validateProjectSettings(settings));
    settings.video.width = 10000;
    EXPECT_FALSE(validateProjectSettings(settings));
}

TEST(ProjectSettings, RejectsInvalidFrameRate)
{
    ProjectSettings settings = validSettings();
    settings.video.frameRate = {0, 1};
    EXPECT_FALSE(validateProjectSettings(settings));
    settings.video.frameRate = {30, 0};
    EXPECT_FALSE(validateProjectSettings(settings));
    settings.video.frameRate = {1000, 1};
    EXPECT_FALSE(validateProjectSettings(settings));
}

TEST(ProjectSettings, RejectsUnsupportedSampleRate)
{
    ProjectSettings settings = validSettings();
    settings.audioSampleRate = 22050;
    EXPECT_FALSE(validateProjectSettings(settings));
}

TEST(Project, MakeProjectAssignsIdentityAndTrimsName)
{
    ProjectSettings settings = validSettings();
    settings.name = QStringLiteral("  Concert  ");
    const auto project = application::makeProject(settings);
    EXPECT_FALSE(project.id.isNull());
    EXPECT_EQ(project.settings.name, QStringLiteral("Concert"));
    EXPECT_TRUE(project.createdAt.isValid());
    EXPECT_EQ(project.createdAt, project.modifiedAt);
}

TEST(FrameRate, ConvertsToDouble)
{
    EXPECT_DOUBLE_EQ((FrameRate{60, 1}.toDouble()), 60.0);
    EXPECT_NEAR((FrameRate{30000, 1001}.toDouble()), 29.97, 0.001);
}
