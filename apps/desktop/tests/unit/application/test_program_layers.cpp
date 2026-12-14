#include "application/project_manager.h"
#include "application/project_serializer.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace fusion;
using application::InputType;
using application::ProjectManager;
using application::SavedLayer;
namespace keys = application::input_settings;

namespace {

class ProgramLayersTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        application::ProjectSettings settings;
        settings.name = QStringLiteral("Show");
        ASSERT_TRUE(m_manager.createProject(path(), settings));
        for (const char* name : {"Ticker", "Clock", "Logo"}) {
            auto added = m_manager.addInput(
                application::makeInputDefinition(InputType::TestPattern, QString::fromLatin1(name)));
            ASSERT_TRUE(added);
            m_ids.append(added.value().id);
        }
        auto mic = m_manager.addInput(application::makeInputDefinition(
            InputType::AudioDevice, QStringLiteral("Mic"),
            QJsonObject{{QLatin1String(keys::kDeviceId), QStringLiteral("m")}}));
        ASSERT_TRUE(mic);
        m_mic = mic.value().id;
    }

    QString path() const { return m_dir.filePath(QStringLiteral("show.flsproj")); }

    QTemporaryDir m_dir;
    ProjectManager m_manager;
    QList<QUuid> m_ids; // Ticker, Clock, Logo
    QUuid m_mic;
};

} // namespace

TEST_F(ProgramLayersTest, LayersAreSavedWithTheProjectAndComeBackWhenOpened)
{
    ASSERT_TRUE(m_manager.saveProject());
    QSignalSpy changed(&m_manager, &ProjectManager::programLayersChanged);
    ASSERT_TRUE(m_manager.setProgramLayers({{3, m_ids[2]}, {1, m_ids[0]}, {2, m_ids[1]}}));
    EXPECT_TRUE(m_manager.isDirty());
    EXPECT_EQ(changed.count(), 1);
    EXPECT_EQ(m_manager.currentProject()->programLayers,
              (std::vector<SavedLayer>{{1, m_ids[0]}, {2, m_ids[1]}, {3, m_ids[2]}}))
        << "sorted by layer";
    ASSERT_TRUE(m_manager.setProgramLayers({{1, m_ids[0]}, {2, m_ids[1]}, {3, m_ids[2]}}));
    EXPECT_EQ(changed.count(), 1) << "the same layers change nothing";

    ASSERT_TRUE(m_manager.saveProject());
    ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(path()));
    EXPECT_EQ(reopened.currentProject()->programLayers,
              (std::vector<SavedLayer>{{1, m_ids[0]}, {2, m_ids[1]}, {3, m_ids[2]}}));
    EXPECT_FALSE(reopened.isDirty());

    const QJsonObject exported = application::projectToJson(*reopened.currentProject());
    const QJsonArray layers = exported.value(QStringLiteral("program_layers")).toArray();
    ASSERT_EQ(layers.size(), 3);
    EXPECT_EQ(layers[0].toObject().value(QStringLiteral("layer")).toInt(), 1);
    EXPECT_EQ(layers[0].toObject().value(QStringLiteral("input_id")).toString(),
              m_ids[0].toString(QUuid::WithoutBraces));
}

TEST_F(ProgramLayersTest, OnlyValidLayersAreKept)
{
    ASSERT_TRUE(m_manager.setProgramLayers({
        {0, m_ids[0]},                 // no layer 0
        {9, m_ids[0]},                 // nor 9
        {1, QUuid::createUuid()},      // not an input of the project
        {2, m_mic},                    // no picture
        {4, m_ids[1]},
        {4, m_ids[2]},                 // layer taken
        {5, m_ids[1]},                 // input taken
        {8, m_ids[0]},
    }));
    EXPECT_EQ(m_manager.currentProject()->programLayers,
              (std::vector<SavedLayer>{{4, m_ids[1]}, {8, m_ids[0]}}));
}

TEST_F(ProgramLayersTest, ARemovedInputLeavesItsLayerAlsoInTheFile)
{
    ASSERT_TRUE(m_manager.setProgramLayers({{1, m_ids[0]}, {2, m_ids[1]}}));
    QSignalSpy changed(&m_manager, &ProjectManager::programLayersChanged);
    ASSERT_TRUE(m_manager.removeInput(m_ids[0]));
    EXPECT_EQ(changed.count(), 1);
    EXPECT_EQ(m_manager.currentProject()->programLayers, (std::vector<SavedLayer>{{2, m_ids[1]}}));
    ASSERT_TRUE(m_manager.removeInput(m_ids[2]));
    EXPECT_EQ(changed.count(), 1) << "Logo was on no layer";

    ASSERT_TRUE(m_manager.saveProject());
    ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(path()));
    EXPECT_EQ(reopened.currentProject()->programLayers, (std::vector<SavedLayer>{{2, m_ids[1]}}));
}
