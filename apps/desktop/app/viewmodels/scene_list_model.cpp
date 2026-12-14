#include "scene_list_model.h"

#include "application/project_manager.h"
#include "core/logging.h"
#include "switcher/switcher.h"

#include <algorithm>

namespace fusion::ui {

namespace {

QString idText(const QUuid& id)
{
    return id.toString(QUuid::WithoutBraces);
}

} // namespace

SceneListModel::SceneListModel(application::ProjectManager& projectManager,
                               switcher::Switcher& switcher, QObject* parent)
    : QAbstractListModel(parent), m_projectManager(projectManager), m_switcher(switcher)
{
    connect(&m_projectManager, &application::ProjectManager::scenesChanged, this,
            &SceneListModel::onScenesChanged);
    connect(&m_switcher, &switcher::Switcher::previewChanged, this, &SceneListModel::onTallyChanged);
    connect(&m_switcher, &switcher::Switcher::programChanged, this, &SceneListModel::onTallyChanged);
    onScenesChanged();
}

int SceneListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_ids.size());
}

QVariant SceneListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= m_ids.size()) {
        return {};
    }
    const QUuid id = m_ids.at(index.row());
    const application::SceneDefinition* scene = m_projectManager.findScene(id);
    if (!scene) {
        return {};
    }
    switch (role) {
    case SceneIdRole:
        return idText(id);
    case NameRole:
        return scene->name;
    case LayerCountRole:
        return static_cast<int>(scene->items.size());
    case IsPreviewRole:
        return m_switcher.preview() == id;
    case IsProgramRole:
        return m_switcher.program() == id;
    default:
        return {};
    }
}

QHash<int, QByteArray> SceneListModel::roleNames() const
{
    return {{SceneIdRole, "sceneId"},
            {NameRole, "name"},
            {LayerCountRole, "layerCount"},
            {IsPreviewRole, "isPreview"},
            {IsProgramRole, "isProgram"}};
}

QString SceneListModel::addScene()
{
    if (!m_projectManager.hasProject()) {
        return {};
    }
    auto added = m_projectManager.addScene(
        application::makeSceneDefinition(uniqueName(tr("Scene"))));
    if (!report(added.hasValue(), added ? QString() : added.error().userMessage())) {
        return {};
    }
    m_switcher.setPreview(added.value().id);
    return idText(added.value().id);
}

bool SceneListModel::rename(const QString& sceneId, const QString& name)
{
    const application::SceneDefinition* existing = m_projectManager.findScene(QUuid::fromString(sceneId));
    if (!existing) {
        return false;
    }
    application::SceneDefinition scene = *existing;
    scene.name = name.trimmed();
    const auto result = m_projectManager.updateScene(scene);
    return report(result.hasValue(), result ? QString() : result.error().userMessage());
}

bool SceneListModel::duplicate(const QString& sceneId)
{
    const application::SceneDefinition* existing = m_projectManager.findScene(QUuid::fromString(sceneId));
    if (!existing) {
        return false;
    }
    const auto result =
        m_projectManager.duplicateScene(existing->id, uniqueName(existing->name));
    return report(result.hasValue(), result ? QString() : result.error().userMessage());
}

bool SceneListModel::remove(const QString& sceneId)
{
    const auto result = m_projectManager.removeScene(QUuid::fromString(sceneId));
    return report(result.hasValue(), result ? QString() : result.error().userMessage());
}

bool SceneListModel::move(const QString& sceneId, int delta)
{
    const QUuid id = QUuid::fromString(sceneId);
    const int row = rowOf(id);
    if (row < 0 || row + delta < 0 || row + delta >= m_ids.size()) {
        return false;
    }
    const auto result = m_projectManager.moveScene(id, row + delta);
    return report(result.hasValue(), result ? QString() : result.error().userMessage());
}

void SceneListModel::setPreviewScene(const QString& sceneId)
{
    m_switcher.setPreview(QUuid::fromString(sceneId));
}

void SceneListModel::cutToProgram(const QString& sceneId)
{
    if (m_switcher.setPreview(QUuid::fromString(sceneId))) {
        m_switcher.cut();
    }
}

void SceneListModel::clearError()
{
    report(true, {});
}

void SceneListModel::onScenesChanged()
{
    QList<QUuid> ids;
    if (const auto& project = m_projectManager.currentProject()) {
        for (const auto& scene : project->scenes) {
            ids.push_back(scene.id);
        }
    }
    if (ids != m_ids) {
        const bool countDiffers = ids.size() != m_ids.size();
        beginResetModel();
        m_ids = ids;
        endResetModel();
        if (countDiffers) {
            emit countChanged();
        }
    } else if (!m_ids.isEmpty()) {
        emit dataChanged(index(0), index(static_cast<int>(m_ids.size()) - 1));
    }
}

void SceneListModel::onTallyChanged()
{
    if (!m_ids.isEmpty()) {
        emit dataChanged(index(0), index(static_cast<int>(m_ids.size()) - 1),
                         {IsPreviewRole, IsProgramRole});
    }
}

int SceneListModel::rowOf(const QUuid& sceneId) const
{
    return static_cast<int>(m_ids.indexOf(sceneId));
}

QString SceneListModel::uniqueName(const QString& base) const
{
    const auto taken = [this](const QString& name) {
        const auto& project = m_projectManager.currentProject();
        return project && std::any_of(project->scenes.begin(), project->scenes.end(),
                                      [&](const auto& scene) { return scene.name == name; });
    };
    for (int n = 1;; ++n) {
        const QString candidate = QStringLiteral("%1 %2").arg(base).arg(n);
        if (!taken(candidate)) {
            return candidate;
        }
    }
}

bool SceneListModel::report(bool ok, const QString& message)
{
    if (!ok) {
        qCWarning(lcUi).noquote() << "Scene operation failed:" << message;
    }
    const QString next = ok ? QString() : message;
    if (next != m_lastError) {
        m_lastError = next;
        emit lastErrorChanged();
    }
    return ok;
}

} // namespace fusion::ui
