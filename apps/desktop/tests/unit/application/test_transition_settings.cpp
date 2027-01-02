#include "application/project_manager.h"
#include "application/project_serializer.h"
#include "storage/database.h"
#include "storage/migrations.h"

#include <QSignalSpy>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace fusion;
using application::ProjectManager;
using application::TransitionSettings;
using application::TransitionType;

namespace {

application::ProjectSettings settings()
{
    application::ProjectSettings s;
    s.name = QStringLiteral("Show");
    return s;
}

} // namespace

TEST(TransitionSettings, TypeNamesRoundTrip)
{
    ASSERT_EQ(application::transitionTypes().size(), 17u);
    for (const TransitionType type : application::transitionTypes()) {
        EXPECT_EQ(application::transitionTypeFromName(application::transitionTypeName(type)), type);
    }
    // The names of a slideshow's transitions, as stored.
    EXPECT_EQ(application::transitionTypeFromName(QStringLiteral("fade_black")), TransitionType::FadeThroughBlack);
    EXPECT_EQ(application::transitionTypeFromName(QStringLiteral("push_left")), TransitionType::PushLeft);
    EXPECT_EQ(application::transitionTypeFromName(QStringLiteral("zoom_in")), TransitionType::ZoomIn);
    EXPECT_EQ(application::transitionTypeFromName(QStringLiteral("cover_up")), TransitionType::CoverUp);
    EXPECT_EQ(application::transitionTypeFromName(QStringLiteral("uncover_down")), TransitionType::UncoverDown);
    EXPECT_FALSE(application::transitionTypeFromName(QStringLiteral("wipe_left")).has_value());
}

TEST(TransitionSettings, DurationLimits)
{
    EXPECT_TRUE(application::validateTransitionSettings({TransitionType::Fade, 100}));
    EXPECT_TRUE(application::validateTransitionSettings({TransitionType::Fade, 10000}));
    EXPECT_FALSE(application::validateTransitionSettings({TransitionType::Fade, 99}));
    EXPECT_FALSE(application::validateTransitionSettings({TransitionType::Cut, 10001}));
}

TEST(TransitionSettings, NewProjectUsesOneSecondFade)
{
    QTemporaryDir dir;
    ProjectManager manager;
    ASSERT_TRUE(manager.createProject(dir.filePath(QStringLiteral("a.flsproj")), settings()));
    EXPECT_EQ(manager.currentProject()->transition, (TransitionSettings{TransitionType::Fade, 1000}));
}

TEST(TransitionSettings, ChangesMarkDirtyAndPersist)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("a.flsproj"));
    {
        ProjectManager manager;
        ASSERT_TRUE(manager.createProject(path, settings()));
        QSignalSpy changed(&manager, &ProjectManager::transitionChanged);

        ASSERT_TRUE(manager.updateTransition({TransitionType::Cut, 2500}));
        EXPECT_TRUE(manager.isDirty());
        EXPECT_EQ(changed.count(), 1);
        ASSERT_TRUE(manager.updateTransition({TransitionType::Cut, 2500})); // unchanged
        EXPECT_EQ(changed.count(), 1);

        const auto invalid = manager.updateTransition({TransitionType::Fade, 5});
        ASSERT_FALSE(invalid);
        EXPECT_EQ(invalid.error().code, core::ErrorCode::InvalidArgument);
        ASSERT_TRUE(manager.saveProject());
    }
    ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(path));
    EXPECT_EQ(reopened.currentProject()->transition, (TransitionSettings{TransitionType::Cut, 2500}));
}

TEST(TransitionSettings, RequiresOpenProject)
{
    ProjectManager manager;
    const auto result = manager.updateTransition({TransitionType::Fade, 500});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, core::ErrorCode::NoActiveProject);
}

TEST(TransitionSettings, ExportedInConfiguration)
{
    QTemporaryDir dir;
    ProjectManager manager;
    ASSERT_TRUE(manager.createProject(dir.filePath(QStringLiteral("a.flsproj")), settings()));
    ASSERT_TRUE(manager.updateTransition({TransitionType::Fade, 750}));
    const QJsonObject json = application::projectToJson(*manager.currentProject());
    const QJsonObject transition = json.value(QStringLiteral("transition")).toObject();
    EXPECT_EQ(transition.value(QStringLiteral("type")).toString(), QStringLiteral("fade"));
    EXPECT_EQ(transition.value(QStringLiteral("duration_ms")).toInt(), 750);
}

TEST(TransitionSettings, ProjectFromSchemaVersionTwoGetsDefaultTransition)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("old.flsproj"));
    {
        auto db = storage::Database::open(path, storage::OpenMode::CreateNew);
        ASSERT_TRUE(db);
        auto migrations = storage::loadBuiltInMigrations();
        ASSERT_TRUE(migrations);
        std::vector<storage::Migration> firstTwo(migrations.value().begin(),
                                                 migrations.value().begin() + 2);
        ASSERT_TRUE(storage::applyMigrations(*db.value(), firstTwo));
        ASSERT_TRUE(db.value()->exec(QStringLiteral(
            "INSERT INTO projects VALUES ('5b1c1f3e-8f7e-4a43-9a52-0c3f6f1d2a10', 'Old', 1920, "
            "1080, 30, 1, 48000, '2026-01-01T00:00:00.000Z', '2026-01-01T00:00:00.000Z')")));
    }

    ProjectManager manager;
    const auto opened = manager.openProject(path);
    ASSERT_TRUE(opened) << opened.error().toString().toStdString();
    EXPECT_EQ(manager.currentProject()->transition, TransitionSettings{});
}
