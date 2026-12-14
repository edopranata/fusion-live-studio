#include "application/project_manager.h"
#include "application/project_recovery.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <gtest/gtest.h>

using namespace fusion;
using application::FrameRate;
using application::ProjectManager;
using application::ProjectRecovery;
using application::ProjectSettings;

namespace {

ProjectSettings settings(const QString& name)
{
    ProjectSettings s;
    s.name = name;
    s.video = {1920, 1080, FrameRate{30, 1}};
    return s;
}

// A timer that never fires in a test: copies are written with writeNow().
constexpr int kNoTimer = 3'600'000;

class ProjectRecoveryTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_dir.isValid());
        ProjectManager manager;
        ASSERT_TRUE(manager.createProject(projectPath(), settings(QStringLiteral("Saved"))));
        // The copies must be newer than the file.
        QFile file(projectPath());
        ASSERT_TRUE(file.open(QIODevice::ReadWrite));
        ASSERT_TRUE(file.setFileTime(QDateTime::currentDateTime().addSecs(-60), QFileDevice::FileModificationTime));
    }

    QString projectPath() const { return m_dir.filePath(QStringLiteral("show.flsproj")); }
    QString recoveryFolder() const { return m_dir.filePath(QStringLiteral("recovery")); }
    QStringList copies() const
    {
        return QDir(recoveryFolder()).entryList({QStringLiteral("*.flsproj")}, QDir::Files);
    }

    // A run that changes the name and writes a copy, then ends without saving.
    void runThatEndsUnsaved()
    {
        ProjectManager manager;
        ProjectRecovery recovery(manager, recoveryFolder(), kNoTimer);
        ASSERT_TRUE(manager.openProject(projectPath()));
        ASSERT_TRUE(manager.updateSettings(settings(QStringLiteral("Changed"))));
        ASSERT_TRUE(recovery.writeNow());
    }

    QTemporaryDir m_dir;
};

} // namespace

TEST_F(ProjectRecoveryTest, NothingIsWrittenWithoutChanges)
{
    ProjectManager manager;
    ProjectRecovery recovery(manager, recoveryFolder(), kNoTimer);
    ASSERT_TRUE(manager.openProject(projectPath()));
    EXPECT_TRUE(recovery.writeNow());
    EXPECT_TRUE(copies().isEmpty());
}

TEST_F(ProjectRecoveryTest, ChangesAreCopiedAndTheProjectFileStaysAsSaved)
{
    runThatEndsUnsaved();
    EXPECT_EQ(copies().size(), 1);

    ProjectManager reader;
    ASSERT_TRUE(reader.openProject(projectPath()));
    EXPECT_EQ(reader.currentProject()->settings.name, QStringLiteral("Saved"));
}

TEST_F(ProjectRecoveryTest, ACopyLeftIsOfferedAndRestoredWhenTheProjectIsOpenedAgain)
{
    runThatEndsUnsaved();

    ProjectManager manager;
    ProjectRecovery recovery(manager, recoveryFolder(), kNoTimer);
    QSignalSpy offered(&recovery, &ProjectRecovery::availableChanged);
    ASSERT_TRUE(manager.openProject(projectPath()));
    ASSERT_TRUE(recovery.available().has_value());
    EXPECT_EQ(offered.count(), 1);
    EXPECT_EQ(manager.currentProject()->settings.name, QStringLiteral("Saved"));

    const auto restored = recovery.restore();
    ASSERT_TRUE(restored) << restored.error().toString().toStdString();
    EXPECT_EQ(manager.currentProject()->settings.name, QStringLiteral("Changed"));
    EXPECT_TRUE(manager.isDirty());
    EXPECT_EQ(manager.currentFilePath(), projectPath());
    EXPECT_FALSE(recovery.available().has_value());
    // Until saved, the copy stays: the application may end again.
    EXPECT_EQ(copies().size(), 1);

    ASSERT_TRUE(manager.saveProject());
    EXPECT_TRUE(copies().isEmpty());
}

TEST_F(ProjectRecoveryTest, SavingDeletesTheCopy)
{
    ProjectManager manager;
    ProjectRecovery recovery(manager, recoveryFolder(), kNoTimer);
    ASSERT_TRUE(manager.openProject(projectPath()));
    ASSERT_TRUE(manager.updateSettings(settings(QStringLiteral("Changed"))));
    ASSERT_TRUE(recovery.writeNow());
    ASSERT_EQ(copies().size(), 1);
    ASSERT_TRUE(manager.saveProject());
    EXPECT_TRUE(copies().isEmpty());
}

TEST_F(ProjectRecoveryTest, DiscardedChangesAreNotOfferedAgain)
{
    runThatEndsUnsaved();
    {
        ProjectManager manager;
        ProjectRecovery recovery(manager, recoveryFolder(), kNoTimer);
        ASSERT_TRUE(manager.openProject(projectPath()));
        ASSERT_TRUE(recovery.available().has_value());
        recovery.discard();
        EXPECT_FALSE(recovery.available().has_value());
        EXPECT_TRUE(copies().isEmpty());
    }
    ProjectManager manager;
    ProjectRecovery recovery(manager, recoveryFolder(), kNoTimer);
    ASSERT_TRUE(manager.openProject(projectPath()));
    EXPECT_FALSE(recovery.available().has_value());
}

TEST_F(ProjectRecoveryTest, NotOfferedWhenTheFileIsNewerThanTheCopy)
{
    runThatEndsUnsaved();
    QFile file(projectPath());
    ASSERT_TRUE(file.open(QIODevice::ReadWrite));
    ASSERT_TRUE(file.setFileTime(QDateTime::currentDateTime().addSecs(60), QFileDevice::FileModificationTime));
    file.close();

    ProjectManager manager;
    ProjectRecovery recovery(manager, recoveryFolder(), kNoTimer);
    ASSERT_TRUE(manager.openProject(projectPath()));
    EXPECT_FALSE(recovery.available().has_value());
}

TEST_F(ProjectRecoveryTest, NotOfferedForACopyOfTheProjectFileElsewhere)
{
    runThatEndsUnsaved();
    const QString other = m_dir.filePath(QStringLiteral("copy.flsproj"));
    ASSERT_TRUE(QFile::copy(projectPath(), other));
    QFile file(other);
    ASSERT_TRUE(file.open(QIODevice::ReadWrite));
    ASSERT_TRUE(file.setFileTime(QDateTime::currentDateTime().addSecs(-60), QFileDevice::FileModificationTime));
    file.close();

    ProjectManager manager;
    ProjectRecovery recovery(manager, recoveryFolder(), kNoTimer);
    ASSERT_TRUE(manager.openProject(other));
    EXPECT_FALSE(recovery.available().has_value());
}

TEST_F(ProjectRecoveryTest, SwitchedOffWritesNoCopies)
{
    ProjectManager manager;
    ProjectRecovery recovery(manager, recoveryFolder(), kNoTimer);
    recovery.setEnabled(false);
    ASSERT_TRUE(manager.openProject(projectPath()));
    ASSERT_TRUE(manager.updateSettings(settings(QStringLiteral("Changed"))));
    EXPECT_TRUE(recovery.writeNow());
    EXPECT_TRUE(copies().isEmpty());
}

TEST_F(ProjectRecoveryTest, TheTimerWritesTheCopy)
{
    ProjectManager manager;
    ProjectRecovery recovery(manager, recoveryFolder(), 1000);
    ASSERT_TRUE(manager.openProject(projectPath()));
    ASSERT_TRUE(manager.updateSettings(settings(QStringLiteral("Changed"))));
    EXPECT_TRUE(QTest::qWaitFor([&]() { return copies().size() == 1; }, 5000));
}
