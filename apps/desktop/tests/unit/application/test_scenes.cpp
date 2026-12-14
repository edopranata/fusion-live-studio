#include "application/project_manager.h"
#include "application/project_serializer.h"
#include "storage/database.h"
#include "storage/migrations.h"

#include <QJsonArray>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace fusion;
using application::ChromaKey;
using application::InputType;
using application::KeyColor;
using application::LayoutPreset;
using application::ProjectManager;
using application::SceneDefinition;
using application::SceneItem;

namespace {

class ScenesTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        application::ProjectSettings settings;
        settings.name = QStringLiteral("Show");
        m_path = m_dir.filePath(QStringLiteral("show.flsproj"));
        ASSERT_TRUE(m_projects.createProject(m_path, settings));
        m_camera = addInput(QStringLiteral("Camera"));
        m_slides = addInput(QStringLiteral("Slides"));
    }

    QUuid addInput(const QString& name)
    {
        auto added = m_projects.addInput(
            application::makeInputDefinition(InputType::TestPattern, name));
        EXPECT_TRUE(added);
        return added.value().id;
    }

    SceneDefinition pipScene()
    {
        SceneDefinition scene = application::makeSceneDefinition(QStringLiteral("Interview"));
        scene.items.push_back(application::makeSceneItem(m_slides));
        SceneItem pip = application::makeSceneItem(m_camera);
        application::applyLayoutPreset(pip, LayoutPreset::PipBottomRight);
        pip.opacity = 0.8;
        pip.cropLeft = 0.1;
        pip.cropBottom = 0.05;
        pip.chromaKey = ChromaKey{true, KeyColor::Custom, QStringLiteral("#10e020"), 35, 4.5};
        scene.items.push_back(pip);
        return scene;
    }

    QTemporaryDir m_dir;
    QString m_path;
    ProjectManager m_projects;
    QUuid m_camera;
    QUuid m_slides;
};

} // namespace

TEST(SceneDefinition, Validation)
{
    const QUuid source = QUuid::createUuid();
    SceneDefinition scene = application::makeSceneDefinition(QStringLiteral("  Main  "));
    EXPECT_EQ(scene.name, QStringLiteral("Main"));
    scene.items.push_back(application::makeSceneItem(source));
    EXPECT_TRUE(application::validateSceneDefinition(scene));

    SceneDefinition unnamed = scene;
    unnamed.name = QStringLiteral("   ");
    EXPECT_FALSE(application::validateSceneDefinition(unnamed));

    SceneDefinition duplicateItem = scene;
    duplicateItem.items.push_back(duplicateItem.items.front());
    EXPECT_FALSE(application::validateSceneDefinition(duplicateItem));

    SceneItem item = application::makeSceneItem(source);
    item.width = 0.0;
    EXPECT_FALSE(application::validateSceneItem(item));
    item = application::makeSceneItem(source);
    item.opacity = 1.5;
    EXPECT_FALSE(application::validateSceneItem(item));
    item = application::makeSceneItem(source);
    item.cropLeft = 0.5;
    item.cropRight = 0.5;
    EXPECT_FALSE(application::validateSceneItem(item));
    item = application::makeSceneItem(source);
    item.chromaKey.customColor = QStringLiteral("green");
    EXPECT_FALSE(application::validateSceneItem(item));
    item = application::makeSceneItem(source);
    item.chromaKey.similarity = 0;
    EXPECT_FALSE(application::validateSceneItem(item));
    item = application::makeSceneItem(source);
    item.x = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(application::validateSceneItem(item));
}

TEST(SceneDefinition, LayoutPresets)
{
    SceneItem item = application::makeSceneItem(QUuid::createUuid());
    application::applyLayoutPreset(item, LayoutPreset::PipTopRight);
    EXPECT_NEAR(item.x, 0.67, 1e-9);
    EXPECT_NEAR(item.y, 0.03, 1e-9);
    EXPECT_NEAR(item.width, 0.3, 1e-9);
    EXPECT_NEAR(item.height, 0.3, 1e-9);
    application::applyLayoutPreset(item, LayoutPreset::RightHalf);
    EXPECT_NEAR(item.x, 0.5, 1e-9);
    EXPECT_NEAR(item.y, 0.25, 1e-9);
    application::applyLayoutPreset(item, LayoutPreset::FullScreen);
    EXPECT_EQ(item.x, 0.0);
    EXPECT_EQ(item.width, 1.0);

    EXPECT_EQ(application::layoutPresetFromName(QStringLiteral("pip-bottom-left")),
              LayoutPreset::PipBottomLeft);
    EXPECT_FALSE(application::layoutPresetFromName(QStringLiteral("diagonal")).has_value());
}

TEST(SceneDefinition, ChromaKeyJsonRoundTrip)
{
    const ChromaKey key{true, KeyColor::Blue, QStringLiteral("#0000ff"), 42, 7.5};
    EXPECT_EQ(application::chromaKeyFromJson(application::chromaKeyToJson(key)), key);
    EXPECT_EQ(application::chromaKeyFromJson(QJsonObject{}), ChromaKey{});
    EXPECT_FALSE(application::chromaKeyFromJson(
                     QJsonObject{{QStringLiteral("color"), QStringLiteral("purple")}})
                     .has_value());
}

TEST_F(ScenesTest, ScenesAndLayersPersist)
{
    auto added = m_projects.addScene(pipScene());
    ASSERT_TRUE(added) << added.error().toString().toStdString();
    ASSERT_TRUE(m_projects.addScene(application::makeSceneDefinition(QStringLiteral("Empty"))));
    ASSERT_TRUE(m_projects.saveProject());

    ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(m_path));
    ASSERT_EQ(reopened.currentProject()->scenes.size(), 2u);
    EXPECT_EQ(reopened.currentProject()->scenes, m_projects.currentProject()->scenes);
    EXPECT_EQ(reopened.currentProject()->scenes.front().items.back().chromaKey.customColor,
              QStringLiteral("#10e020"));
}

TEST_F(ScenesTest, LayerOrderPersists)
{
    SceneDefinition scene = pipScene();
    ASSERT_TRUE(m_projects.addScene(scene));
    std::swap(scene.items[0], scene.items[1]);
    ASSERT_TRUE(m_projects.updateScene(scene));
    ASSERT_TRUE(m_projects.saveProject());

    ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(m_path));
    const auto& items = reopened.findScene(scene.id)->items;
    ASSERT_EQ(items.size(), 2u);
    EXPECT_EQ(items[0].sourceId, m_camera);
    EXPECT_EQ(items[1].sourceId, m_slides);
}

TEST_F(ScenesTest, ChangesMarkDirtyAndNotify)
{
    ASSERT_TRUE(m_projects.saveProject());
    QSignalSpy changed(&m_projects, &ProjectManager::scenesChanged);

    auto added = m_projects.addScene(pipScene());
    ASSERT_TRUE(added);
    EXPECT_TRUE(m_projects.isDirty());
    EXPECT_EQ(changed.count(), 1);

    SceneDefinition moved = added.value();
    moved.items.back().x = 0.1;
    ASSERT_TRUE(m_projects.updateScene(moved));
    EXPECT_EQ(changed.count(), 2);
    ASSERT_TRUE(m_projects.updateScene(moved)); // unchanged
    EXPECT_EQ(changed.count(), 2);
    EXPECT_EQ(m_projects.findScene(moved.id)->items.back().x, 0.1);
}

TEST_F(ScenesTest, RejectsUnknownSourcesAndInvalidScenes)
{
    SceneDefinition scene = application::makeSceneDefinition(QStringLiteral("Bad"));
    scene.items.push_back(application::makeSceneItem(QUuid::createUuid()));
    const auto unknown = m_projects.addScene(scene);
    ASSERT_FALSE(unknown);
    EXPECT_EQ(unknown.error().code, core::ErrorCode::NotFound);

    const auto unnamed = m_projects.addScene(application::makeSceneDefinition(QString()));
    ASSERT_FALSE(unnamed);
    EXPECT_EQ(unnamed.error().code, core::ErrorCode::InvalidArgument);
    EXPECT_TRUE(m_projects.currentProject()->scenes.empty());

    const auto missing = m_projects.updateScene(pipScene());
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code, core::ErrorCode::NotFound);
}

TEST_F(ScenesTest, DuplicateGetsNewIdsAndFollowsOriginal)
{
    auto first = m_projects.addScene(pipScene());
    ASSERT_TRUE(first);
    ASSERT_TRUE(m_projects.addScene(application::makeSceneDefinition(QStringLiteral("Last"))));

    auto copy = m_projects.duplicateScene(first.value().id, QStringLiteral("Interview 2"));
    ASSERT_TRUE(copy);
    const auto& scenes = m_projects.currentProject()->scenes;
    ASSERT_EQ(scenes.size(), 3u);
    EXPECT_EQ(scenes[1].id, copy.value().id);
    EXPECT_EQ(scenes[1].name, QStringLiteral("Interview 2"));
    EXPECT_NE(copy.value().id, first.value().id);
    ASSERT_EQ(copy.value().items.size(), 2u);
    EXPECT_NE(copy.value().items[0].id, first.value().items[0].id);
    EXPECT_EQ(copy.value().items[1].sourceId, m_camera);
    EXPECT_EQ(copy.value().items[1].x, first.value().items[1].x);
}

TEST_F(ScenesTest, MoveAndRemove)
{
    const QUuid a = m_projects.addScene(application::makeSceneDefinition(QStringLiteral("A"))).value().id;
    const QUuid b = m_projects.addScene(application::makeSceneDefinition(QStringLiteral("B"))).value().id;
    const QUuid c = m_projects.addScene(application::makeSceneDefinition(QStringLiteral("C"))).value().id;

    ASSERT_TRUE(m_projects.moveScene(c, 0));
    ASSERT_TRUE(m_projects.moveScene(a, 99)); // clamped to the end
    const auto& scenes = m_projects.currentProject()->scenes;
    EXPECT_EQ(scenes[0].id, c);
    EXPECT_EQ(scenes[1].id, b);
    EXPECT_EQ(scenes[2].id, a);

    ASSERT_TRUE(m_projects.removeScene(b));
    EXPECT_EQ(m_projects.currentProject()->scenes.size(), 2u);
    EXPECT_EQ(m_projects.findScene(b), nullptr);
    EXPECT_FALSE(m_projects.removeScene(b));
}

TEST_F(ScenesTest, RemovingInputRemovesItsLayers)
{
    const auto scene = m_projects.addScene(pipScene()).value();
    QSignalSpy changed(&m_projects, &ProjectManager::scenesChanged);
    ASSERT_TRUE(m_projects.removeInput(m_camera));
    EXPECT_EQ(changed.count(), 1);
    const auto& items = m_projects.findScene(scene.id)->items;
    ASSERT_EQ(items.size(), 1u);
    EXPECT_EQ(items.front().sourceId, m_slides);
}

TEST_F(ScenesTest, SceneIdMustNotCollideWithInput)
{
    SceneDefinition scene = application::makeSceneDefinition(QStringLiteral("Clash"));
    scene.id = m_camera;
    const auto result = m_projects.addScene(scene);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, core::ErrorCode::AlreadyExists);
}

TEST_F(ScenesTest, ExportedInConfiguration)
{
    ASSERT_TRUE(m_projects.addScene(pipScene()));
    const QJsonObject json = application::projectToJson(*m_projects.currentProject());
    const QJsonArray scenes = json.value(QStringLiteral("scenes")).toArray();
    ASSERT_EQ(scenes.size(), 1);
    const QJsonArray items = scenes.at(0).toObject().value(QStringLiteral("items")).toArray();
    ASSERT_EQ(items.size(), 2);
    const QJsonObject pip = items.at(1).toObject();
    EXPECT_NEAR(pip.value(QStringLiteral("x")).toDouble(), 0.67, 1e-9);
    EXPECT_TRUE(pip.value(QStringLiteral("chroma_key")).toObject().value(QStringLiteral("enabled")).toBool());
}

TEST(ScenesMigration, ProjectFromSchemaVersionThreeOpensWithoutScenes)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("old.flsproj"));
    {
        auto db = storage::Database::open(path, storage::OpenMode::CreateNew);
        ASSERT_TRUE(db);
        auto migrations = storage::loadBuiltInMigrations();
        ASSERT_TRUE(migrations);
        std::vector<storage::Migration> firstThree(migrations.value().begin(),
                                                   migrations.value().begin() + 3);
        ASSERT_TRUE(storage::applyMigrations(*db.value(), firstThree));
        ASSERT_TRUE(db.value()->exec(QStringLiteral(
            "INSERT INTO projects (id, name, video_width, video_height, frame_rate_num, "
            "frame_rate_den, audio_sample_rate, created_at, modified_at) VALUES "
            "('5b1c1f3e-8f7e-4a43-9a52-0c3f6f1d2a10', 'Old', 1920, 1080, 30, 1, 48000, "
            "'2026-01-01T00:00:00.000Z', '2026-01-01T00:00:00.000Z')")));
    }
    ProjectManager manager;
    const auto opened = manager.openProject(path);
    ASSERT_TRUE(opened) << opened.error().toString().toStdString();
    EXPECT_TRUE(manager.currentProject()->scenes.empty());
}
