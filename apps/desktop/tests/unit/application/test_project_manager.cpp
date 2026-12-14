#include "application/project_manager.h"
#include "storage/database.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace fusion;
using application::FrameRate;
using application::ProjectManager;
using application::ProjectSettings;

namespace {

ProjectSettings settings(const QString& name = QStringLiteral("Conference"))
{
    ProjectSettings s;
    s.name = name;
    s.video = {1920, 1080, FrameRate{30, 1}};
    return s;
}

class ProjectManagerTest : public ::testing::Test {
protected:
    QString path(const QString& name) const { return m_dir.filePath(name); }

    QStringList filesInDir() const
    {
        return QDir(m_dir.path()).entryList(QDir::Files | QDir::Hidden);
    }

    QTemporaryDir m_dir;
};

} // namespace

TEST_F(ProjectManagerTest, CreatesProjectFile)
{
    ProjectManager manager;
    const auto result = manager.createProject(path(QStringLiteral("show.flsproj")), settings());
    ASSERT_TRUE(result) << result.error().toString().toStdString();

    EXPECT_TRUE(manager.hasProject());
    EXPECT_FALSE(manager.isDirty());
    EXPECT_TRUE(QFile::exists(path(QStringLiteral("show.flsproj"))));
    EXPECT_EQ(manager.currentFilePath(), path(QStringLiteral("show.flsproj")));
    // No temporary files are left behind.
    EXPECT_EQ(filesInDir(), QStringList{QStringLiteral("show.flsproj")});
}

TEST_F(ProjectManagerTest, CreatedProjectCanBeReopened)
{
    application::Project created;
    {
        ProjectManager manager;
        ASSERT_TRUE(manager.createProject(path(QStringLiteral("show.flsproj")), settings()));
        created = *manager.currentProject();
    }

    ProjectManager reopened;
    const auto result = reopened.openProject(path(QStringLiteral("show.flsproj")));
    ASSERT_TRUE(result) << result.error().toString().toStdString();
    EXPECT_EQ(*reopened.currentProject(), created);
}

TEST_F(ProjectManagerTest, SavedChangesPersist)
{
    {
        ProjectManager manager;
        ASSERT_TRUE(manager.createProject(path(QStringLiteral("show.flsproj")), settings()));

        ProjectSettings changed = settings(QStringLiteral("Renamed"));
        changed.video = {3840, 2160, FrameRate{60, 1}};
        ASSERT_TRUE(manager.updateSettings(changed));
        EXPECT_TRUE(manager.isDirty());

        const auto saved = manager.saveProject();
        ASSERT_TRUE(saved) << saved.error().toString().toStdString();
        EXPECT_FALSE(manager.isDirty());
    }

    ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(path(QStringLiteral("show.flsproj"))));
    const auto& project = *reopened.currentProject();
    EXPECT_EQ(project.settings.name, QStringLiteral("Renamed"));
    EXPECT_EQ(project.settings.video.width, 3840);
    EXPECT_EQ(project.settings.video.frameRate, (FrameRate{60, 1}));
    EXPECT_GE(project.modifiedAt, project.createdAt);
}

TEST_F(ProjectManagerTest, UnsavedChangesAreNotPersisted)
{
    {
        ProjectManager manager;
        ASSERT_TRUE(manager.createProject(path(QStringLiteral("show.flsproj")), settings()));
        ASSERT_TRUE(manager.updateSettings(settings(QStringLiteral("Not saved"))));
    }
    ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(path(QStringLiteral("show.flsproj"))));
    EXPECT_EQ(reopened.currentProject()->settings.name, QStringLiteral("Conference"));
}

TEST_F(ProjectManagerTest, SaveAsWritesNewFileAndSwitchesToIt)
{
    ProjectManager manager;
    ASSERT_TRUE(manager.createProject(path(QStringLiteral("a.flsproj")), settings()));
    ASSERT_TRUE(manager.updateSettings(settings(QStringLiteral("Copy"))));

    const auto result = manager.saveProjectAs(path(QStringLiteral("b.flsproj")));
    ASSERT_TRUE(result) << result.error().toString().toStdString();
    EXPECT_EQ(manager.currentFilePath(), path(QStringLiteral("b.flsproj")));
    EXPECT_FALSE(manager.isDirty());

    ProjectManager original;
    ASSERT_TRUE(original.openProject(path(QStringLiteral("a.flsproj"))));
    EXPECT_EQ(original.currentProject()->settings.name, QStringLiteral("Conference"));

    ProjectManager copy;
    ASSERT_TRUE(copy.openProject(path(QStringLiteral("b.flsproj"))));
    EXPECT_EQ(copy.currentProject()->settings.name, QStringLiteral("Copy"));
}

TEST_F(ProjectManagerTest, CreateReplacesExistingFile)
{
    {
        ProjectManager manager;
        ASSERT_TRUE(manager.createProject(path(QStringLiteral("show.flsproj")), settings()));
    }
    ProjectManager manager;
    ASSERT_TRUE(
        manager.createProject(path(QStringLiteral("show.flsproj")), settings(QStringLiteral("New"))));

    ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(path(QStringLiteral("show.flsproj"))));
    EXPECT_EQ(reopened.currentProject()->settings.name, QStringLiteral("New"));
}

TEST_F(ProjectManagerTest, SaveRecreatesDeletedFile)
{
    ProjectManager manager;
    ASSERT_TRUE(manager.createProject(path(QStringLiteral("show.flsproj")), settings()));
    ASSERT_TRUE(QFile::remove(path(QStringLiteral("show.flsproj"))));

    ASSERT_TRUE(manager.saveProject());
    ProjectManager reopened;
    EXPECT_TRUE(reopened.openProject(path(QStringLiteral("show.flsproj"))));
}

TEST_F(ProjectManagerTest, InvalidSettingsAreRejected)
{
    ProjectManager manager;
    const auto result = manager.createProject(path(QStringLiteral("bad.flsproj")), settings(QString()));
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, core::ErrorCode::InvalidArgument);
    EXPECT_FALSE(manager.hasProject());
    EXPECT_TRUE(filesInDir().isEmpty());
}

TEST_F(ProjectManagerTest, CreateInMissingDirectoryFails)
{
    ProjectManager manager;
    const auto result =
        manager.createProject(path(QStringLiteral("missing/show.flsproj")), settings());
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, core::ErrorCode::NotFound);
}

TEST_F(ProjectManagerTest, OpenMissingFileFails)
{
    ProjectManager manager;
    const auto result = manager.openProject(path(QStringLiteral("missing.flsproj")));
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, core::ErrorCode::NotFound);
    EXPECT_FALSE(manager.hasProject());
}

TEST_F(ProjectManagerTest, OpenNonDatabaseFileFails)
{
    QFile file(path(QStringLiteral("text.flsproj")));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("this is not a project");
    file.close();

    ProjectManager manager;
    const auto result = manager.openProject(path(QStringLiteral("text.flsproj")));
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, core::ErrorCode::InvalidData);
}

TEST_F(ProjectManagerTest, OpenForeignSqliteDatabaseFailsWithoutModifyingIt)
{
    const QString foreignPath = path(QStringLiteral("foreign.db"));
    {
        auto db = storage::Database::open(foreignPath, storage::OpenMode::CreateNew);
        ASSERT_TRUE(db);
        ASSERT_TRUE(db.value()->exec(QStringLiteral("CREATE TABLE other (x INTEGER)")));
    }

    ProjectManager manager;
    const auto result = manager.openProject(foreignPath);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, core::ErrorCode::InvalidData);

    auto db = storage::Database::open(foreignPath, storage::OpenMode::OpenExisting);
    ASSERT_TRUE(db);
    auto hasMigrations = db.value()->tableExists(QStringLiteral("schema_migrations"));
    ASSERT_TRUE(hasMigrations);
    EXPECT_FALSE(hasMigrations.value());
}

TEST_F(ProjectManagerTest, OpenProjectWithInvalidDataFails)
{
    {
        ProjectManager manager;
        ASSERT_TRUE(manager.createProject(path(QStringLiteral("show.flsproj")), settings()));
    }
    {
        auto db = storage::Database::open(path(QStringLiteral("show.flsproj")),
                                          storage::OpenMode::OpenExisting);
        ASSERT_TRUE(db);
        ASSERT_TRUE(db.value()->exec(QStringLiteral("UPDATE projects SET video_width = 3")));
    }
    ProjectManager manager;
    const auto result = manager.openProject(path(QStringLiteral("show.flsproj")));
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, core::ErrorCode::InvalidData);
}

TEST_F(ProjectManagerTest, OperationsWithoutProjectFail)
{
    ProjectManager manager;
    EXPECT_EQ(manager.saveProject().error().code, core::ErrorCode::NoActiveProject);
    EXPECT_EQ(manager.saveProjectAs(path(QStringLiteral("x.flsproj"))).error().code,
              core::ErrorCode::NoActiveProject);
    EXPECT_EQ(manager.updateSettings(settings()).error().code, core::ErrorCode::NoActiveProject);
    EXPECT_EQ(manager.exportConfiguration(path(QStringLiteral("x.json"))).error().code,
              core::ErrorCode::NoActiveProject);
}

TEST_F(ProjectManagerTest, EmitsSignals)
{
    ProjectManager manager;
    QSignalSpy projectChanged(&manager, &ProjectManager::projectChanged);
    QSignalSpy dirtyChanged(&manager, &ProjectManager::dirtyChanged);

    ASSERT_TRUE(manager.createProject(path(QStringLiteral("show.flsproj")), settings()));
    EXPECT_EQ(projectChanged.count(), 1);

    ASSERT_TRUE(manager.updateSettings(settings(QStringLiteral("Changed"))));
    EXPECT_EQ(dirtyChanged.count(), 1);

    // Identical settings do not mark the project dirty again.
    ASSERT_TRUE(manager.updateSettings(settings(QStringLiteral("Changed"))));
    EXPECT_EQ(projectChanged.count(), 2);

    ASSERT_TRUE(manager.saveProject());
    EXPECT_EQ(dirtyChanged.count(), 2);

    manager.closeProject();
    EXPECT_FALSE(manager.hasProject());
    EXPECT_EQ(projectChanged.count(), 4);
}
