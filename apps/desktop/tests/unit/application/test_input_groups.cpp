#include "application/project_manager.h"

#include <QSignalSpy>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace fusion;
using application::InputType;
using application::ProjectManager;
namespace keys = application::input_settings;

namespace {

class InputGroupsTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        application::ProjectSettings settings;
        settings.name = QStringLiteral("Show");
        ASSERT_TRUE(m_manager.createProject(path(), settings));
        for (const char* name : {"A", "B", "C", "D"}) {
            auto added = m_manager.addInput(
                application::makeInputDefinition(InputType::TestPattern, QString::fromLatin1(name)));
            ASSERT_TRUE(added);
            m_ids.append(added.value().id);
        }
    }

    QString path() const { return m_dir.filePath(QStringLiteral("show.flsproj")); }

    QStringList names(const ProjectManager& manager) const
    {
        QStringList list;
        for (const auto& input : manager.currentProject()->inputs) {
            list.append(input.name);
        }
        return list;
    }

    QTemporaryDir m_dir;
    ProjectManager m_manager;
    QList<QUuid> m_ids; // A, B, C, D
};

} // namespace

TEST_F(InputGroupsTest, InputsMoveToAnotherPlaceAndTheOrderIsSaved)
{
    QSignalSpy changed(&m_manager, &ProjectManager::inputsChanged);
    ASSERT_TRUE(m_manager.moveInput(m_ids[3], 0)); // D to the front
    EXPECT_EQ(names(m_manager), (QStringList{"D", "A", "B", "C"}));
    ASSERT_TRUE(m_manager.moveInput(m_ids[0], 3)); // A to the end
    EXPECT_EQ(names(m_manager), (QStringList{"D", "B", "C", "A"}));
    ASSERT_TRUE(m_manager.moveInput(m_ids[1], 99)); // clamped
    EXPECT_EQ(names(m_manager), (QStringList{"D", "C", "A", "B"}));
    EXPECT_EQ(changed.count(), 3);
    EXPECT_FALSE(m_manager.moveInput(QUuid::createUuid(), 0));
    ASSERT_TRUE(m_manager.saveProject());

    ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(path()));
    EXPECT_EQ(names(reopened), (QStringList{"D", "C", "A", "B"}));
}

TEST_F(InputGroupsTest, GroupsAreAddedRenamedMovedAndRemoved)
{
    QSignalSpy changed(&m_manager, &ProjectManager::inputGroupsChanged);
    auto video = m_manager.addInputGroup(QStringLiteral(" Video "));
    ASSERT_TRUE(video);
    EXPECT_EQ(video.value().name, QStringLiteral("Video"));
    auto bumper = m_manager.addInputGroup(QStringLiteral("Bumper"));
    ASSERT_TRUE(bumper);
    EXPECT_FALSE(m_manager.addInputGroup(QStringLiteral("  ")));
    EXPECT_FALSE(m_manager.addInputGroup(QString(41, QLatin1Char('x'))));

    ASSERT_TRUE(m_manager.renameInputGroup(bumper.value().id, QStringLiteral("Bumpers")));
    EXPECT_FALSE(m_manager.renameInputGroup(bumper.value().id, QString()));
    ASSERT_TRUE(m_manager.moveInputGroup(bumper.value().id, 0));
    const auto& groups = m_manager.currentProject()->inputGroups;
    ASSERT_EQ(groups.size(), 2u);
    EXPECT_EQ(groups[0].name, QStringLiteral("Bumpers"));
    EXPECT_EQ(groups[1].name, QStringLiteral("Video"));

    ASSERT_TRUE(m_manager.removeInputGroup(video.value().id));
    EXPECT_EQ(m_manager.currentProject()->inputGroups.size(), 1u);
    EXPECT_EQ(m_manager.currentProject()->inputs.size(), 4u); // the inputs stay
    EXPECT_FALSE(m_manager.removeInputGroup(video.value().id));
    EXPECT_EQ(changed.count(), 5);
}

TEST_F(InputGroupsTest, AnInputCanBeInSeveralGroupsAndLeavesThemWhenRemoved)
{
    const QUuid video = m_manager.addInputGroup(QStringLiteral("Video")).value().id;
    const QUuid file = m_manager.addInputGroup(QStringLiteral("File")).value().id;
    ASSERT_TRUE(m_manager.setInputInGroup(video, m_ids[0], true));
    ASSERT_TRUE(m_manager.setInputInGroup(video, m_ids[0], true)); // once only
    ASSERT_TRUE(m_manager.setInputInGroup(file, m_ids[0], true));
    ASSERT_TRUE(m_manager.setInputInGroup(video, m_ids[1], true));
    EXPECT_EQ(m_manager.findInputGroup(video)->inputIds, (std::vector<QUuid>{m_ids[0], m_ids[1]}));
    EXPECT_FALSE(m_manager.setInputInGroup(video, QUuid::createUuid(), true));

    ASSERT_TRUE(m_manager.setInputInGroup(video, m_ids[1], false));
    EXPECT_EQ(m_manager.findInputGroup(video)->inputIds, (std::vector<QUuid>{m_ids[0]}));

    QSignalSpy changed(&m_manager, &ProjectManager::inputGroupsChanged);
    ASSERT_TRUE(m_manager.removeInput(m_ids[0]));
    EXPECT_TRUE(m_manager.findInputGroup(video)->inputIds.empty());
    EXPECT_TRUE(m_manager.findInputGroup(file)->inputIds.empty());
    EXPECT_EQ(changed.count(), 1);
}

TEST_F(InputGroupsTest, GroupsMembersAndTheDoneMarkAreSaved)
{
    const QUuid video = m_manager.addInputGroup(QStringLiteral("Video")).value().id;
    const QUuid bumper = m_manager.addInputGroup(QStringLiteral("Bumper")).value().id;
    ASSERT_TRUE(m_manager.setInputInGroup(video, m_ids[0], true));
    ASSERT_TRUE(m_manager.setInputInGroup(video, m_ids[2], true));
    ASSERT_TRUE(m_manager.setInputInGroup(bumper, m_ids[2], true));
    auto done = *m_manager.findInput(m_ids[3]);
    done.settings.insert(QLatin1String(keys::kMini), true);
    ASSERT_TRUE(m_manager.updateInput(done));
    ASSERT_TRUE(m_manager.saveProject());

    ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(path()));
    EXPECT_EQ(reopened.currentProject()->inputGroups, m_manager.currentProject()->inputGroups);
    EXPECT_TRUE(reopened.findInput(m_ids[3])->settings.value(QLatin1String(keys::kMini)).toBool());

    // Removing a group and saving drops its rows; the other group keeps its members.
    ASSERT_TRUE(reopened.removeInputGroup(video));
    ASSERT_TRUE(reopened.removeInput(m_ids[2]));
    ASSERT_TRUE(reopened.saveProject());
    ProjectManager again;
    ASSERT_TRUE(again.openProject(path()));
    ASSERT_EQ(again.currentProject()->inputGroups.size(), 1u);
    EXPECT_EQ(again.currentProject()->inputGroups[0].name, QStringLiteral("Bumper"));
    EXPECT_TRUE(again.currentProject()->inputGroups[0].inputIds.empty());
}
