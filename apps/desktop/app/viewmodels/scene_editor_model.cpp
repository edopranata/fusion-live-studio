#include "scene_editor_model.h"

#include "application/project_manager.h"
#include "core/logging.h"
#include "switcher/switcher.h"

#include <QVariantMap>

#include <algorithm>
#include <cmath>

namespace fusion::ui {

using application::SceneDefinition;
using application::SceneItem;

namespace {

QString idText(const QUuid& id)
{
    return id.isNull() ? QString() : id.toString(QUuid::WithoutBraces);
}

double clampFinite(double value, double low, double high)
{
    return std::isfinite(value) ? std::clamp(value, low, high) : low;
}

// Keeps opposite crops within the per-axis limit by reducing the one being changed.
double clampCrop(double value, double opposite)
{
    return clampFinite(value, 0.0, std::max(0.0, application::kMaxCropPerAxis - opposite));
}

} // namespace

SceneEditorModel::SceneEditorModel(application::ProjectManager& projectManager,
                                   switcher::Switcher& switcher, QObject* parent)
    : QAbstractListModel(parent), m_projectManager(projectManager), m_switcher(switcher)
{
    connect(&m_projectManager, &application::ProjectManager::scenesChanged, this,
            &SceneEditorModel::refresh);
    connect(&m_projectManager, &application::ProjectManager::inputsChanged, this, [this]() {
        emit sourcesChanged();
        refresh();
    });
    connect(&m_switcher, &switcher::Switcher::previewChanged, this, &SceneEditorModel::refresh);
    refresh();
}

int SceneEditorModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_layerIds.size());
}

QVariant SceneEditorModel::data(const QModelIndex& index, int role) const
{
    const SceneItem* item = index.isValid() ? itemAt(index.row()) : nullptr;
    if (!item) {
        return {};
    }
    switch (role) {
    case LayerIdRole:
        return idText(item->id);
    case SourceIdRole:
        return idText(item->sourceId);
    case SourceNameRole: {
        const auto* input = m_projectManager.findInput(item->sourceId);
        return input ? input->name : QString();
    }
    case XRole:
        return item->x;
    case YRole:
        return item->y;
    case WidthRole:
        return item->width;
    case HeightRole:
        return item->height;
    case OpacityRole:
        return item->opacity;
    case CropLeftRole:
        return item->cropLeft;
    case CropTopRole:
        return item->cropTop;
    case CropRightRole:
        return item->cropRight;
    case CropBottomRole:
        return item->cropBottom;
    case LayerVisibleRole:
        return item->visible;
    case ChromaEnabledRole:
        return item->chromaKey.enabled;
    case ChromaColorRole:
        return application::keyColorName(item->chromaKey.color);
    case CustomColorRole:
        return item->chromaKey.customColor;
    case SimilarityRole:
        return item->chromaKey.similarity;
    case SmoothnessRole:
        return item->chromaKey.smoothness;
    case SelectedRole:
        return item->id == m_selectedLayerId;
    default:
        return {};
    }
}

QHash<int, QByteArray> SceneEditorModel::roleNames() const
{
    return {{LayerIdRole, "layerId"},
            {SourceIdRole, "sourceId"},
            {SourceNameRole, "sourceName"},
            {XRole, "layerX"},
            {YRole, "layerY"},
            {WidthRole, "layerWidth"},
            {HeightRole, "layerHeight"},
            {OpacityRole, "opacity"},
            {CropLeftRole, "cropLeft"},
            {CropTopRole, "cropTop"},
            {CropRightRole, "cropRight"},
            {CropBottomRole, "cropBottom"},
            {LayerVisibleRole, "layerVisible"},
            {ChromaEnabledRole, "chromaEnabled"},
            {ChromaColorRole, "chromaColor"},
            {CustomColorRole, "customColor"},
            {SimilarityRole, "similarity"},
            {SmoothnessRole, "smoothness"},
            {SelectedRole, "selected"}};
}

QString SceneEditorModel::sceneId() const
{
    return idText(m_sceneId);
}

QString SceneEditorModel::sceneName() const
{
    const SceneDefinition* current = scene();
    return current ? current->name : QString();
}

QString SceneEditorModel::selectedLayerId() const
{
    return idText(m_selectedLayerId);
}

void SceneEditorModel::setSelectedLayerId(const QString& layerId)
{
    const QUuid id = QUuid::fromString(layerId);
    const QUuid next = m_layerIds.contains(id) ? id : QUuid();
    if (next == m_selectedLayerId) {
        return;
    }
    m_selectedLayerId = next;
    if (!m_layerIds.isEmpty()) {
        emit dataChanged(index(0), index(static_cast<int>(m_layerIds.size()) - 1), {SelectedRole});
    }
    emit selectedLayerChanged();
}

int SceneEditorModel::selectedRow() const
{
    return static_cast<int>(m_layerIds.indexOf(m_selectedLayerId));
}

QVariantList SceneEditorModel::sources() const
{
    QVariantList list;
    if (const auto& project = m_projectManager.currentProject()) {
        for (const auto& input : project->inputs) {
            if (!application::hasVideo(input)) {
                continue;
            }
            list.push_back(QVariantMap{{QStringLiteral("id"), idText(input.id)},
                                       {QStringLiteral("name"), input.name}});
        }
    }
    return list;
}

bool SceneEditorModel::addLayer(const QString& sourceId)
{
    SceneItem item = application::makeSceneItem(QUuid::fromString(sourceId));
    const QUuid id = item.id;
    const bool added = modifyScene([&item](SceneDefinition& scene) {
        scene.items.push_back(item);
        return true;
    });
    if (added) {
        setSelectedLayerId(idText(id));
    }
    return added;
}

bool SceneEditorModel::removeLayer(const QString& layerId)
{
    const QUuid id = QUuid::fromString(layerId);
    return modifyScene([id](SceneDefinition& scene) {
        return std::erase_if(scene.items, [id](const SceneItem& item) { return item.id == id; }) > 0;
    });
}

bool SceneEditorModel::moveLayer(const QString& layerId, int delta)
{
    const QUuid id = QUuid::fromString(layerId);
    return modifyScene([id, delta](SceneDefinition& scene) {
        const auto it = std::find_if(scene.items.begin(), scene.items.end(),
                                     [id](const SceneItem& item) { return item.id == id; });
        if (it == scene.items.end()) {
            return false;
        }
        // Items are stored bottom to top: up means a higher index.
        const auto from = static_cast<int>(it - scene.items.begin());
        const int to = from + delta;
        if (to < 0 || to >= static_cast<int>(scene.items.size())) {
            return false;
        }
        std::swap(scene.items[static_cast<std::size_t>(from)], scene.items[static_cast<std::size_t>(to)]);
        return true;
    });
}

bool SceneEditorModel::setGeometry(const QString& layerId, double x, double y, double width,
                                   double height)
{
    return modifyLayer(layerId, [=](SceneItem& item) {
        item.x = clampFinite(x, application::kMinItemPosition, application::kMaxItemPosition);
        item.y = clampFinite(y, application::kMinItemPosition, application::kMaxItemPosition);
        item.width = clampFinite(width, application::kMinItemSize, application::kMaxItemSize);
        item.height = clampFinite(height, application::kMinItemSize, application::kMaxItemSize);
        return true;
    });
}

bool SceneEditorModel::setLayerProperty(const QString& layerId, const QString& name,
                                        const QVariant& value)
{
    const double number = value.toDouble();
    return modifyLayer(layerId, [&](SceneItem& item) {
        if (name == QLatin1String("opacity")) {
            item.opacity = clampFinite(number, 0.0, 1.0);
        } else if (name == QLatin1String("visible")) {
            item.visible = value.toBool();
        } else if (name == QLatin1String("cropLeft")) {
            item.cropLeft = clampCrop(number, item.cropRight);
        } else if (name == QLatin1String("cropRight")) {
            item.cropRight = clampCrop(number, item.cropLeft);
        } else if (name == QLatin1String("cropTop")) {
            item.cropTop = clampCrop(number, item.cropBottom);
        } else if (name == QLatin1String("cropBottom")) {
            item.cropBottom = clampCrop(number, item.cropTop);
        } else if (name == QLatin1String("chromaEnabled")) {
            item.chromaKey.enabled = value.toBool();
        } else if (name == QLatin1String("chromaColor")) {
            const auto color = application::keyColorFromName(value.toString());
            if (!color) {
                return false;
            }
            item.chromaKey.color = *color;
        } else if (name == QLatin1String("customColor")) {
            item.chromaKey.customColor = value.toString().toLower();
        } else if (name == QLatin1String("similarity")) {
            item.chromaKey.similarity =
                static_cast<int>(std::lround(clampFinite(number, application::kMinKeySimilarity,
                                                         application::kMaxKeySimilarity)));
        } else if (name == QLatin1String("smoothness")) {
            item.chromaKey.smoothness = clampFinite(number, 0.0, application::kMaxKeySmoothness);
        } else if (name == QLatin1String("x")) {
            item.x = clampFinite(number, application::kMinItemPosition, application::kMaxItemPosition);
        } else if (name == QLatin1String("y")) {
            item.y = clampFinite(number, application::kMinItemPosition, application::kMaxItemPosition);
        } else if (name == QLatin1String("width")) {
            item.width = clampFinite(number, application::kMinItemSize, application::kMaxItemSize);
        } else if (name == QLatin1String("height")) {
            item.height = clampFinite(number, application::kMinItemSize, application::kMaxItemSize);
        } else {
            qCWarning(lcUi) << "Unknown layer property" << name;
            return false;
        }
        return true;
    });
}

bool SceneEditorModel::applyPreset(const QString& layerId, const QString& preset)
{
    const auto parsed = application::layoutPresetFromName(preset);
    if (!parsed) {
        qCWarning(lcUi) << "Unknown layout preset" << preset;
        return false;
    }
    return modifyLayer(layerId, [&](SceneItem& item) {
        application::applyLayoutPreset(item, *parsed);
        return true;
    });
}

void SceneEditorModel::clearError()
{
    report(true, {});
}

void SceneEditorModel::refresh()
{
    const QUuid previewId = m_switcher.preview();
    const SceneDefinition* current = m_projectManager.findScene(previewId);
    const QUuid sceneId = current ? previewId : QUuid();

    QList<QUuid> layerIds;
    if (current) {
        for (auto it = current->items.rbegin(); it != current->items.rend(); ++it) {
            layerIds.push_back(it->id);
        }
    }

    // Selection is decided before views are notified, so they read the final state.
    const QUuid selected = layerIds.contains(m_selectedLayerId)
                               ? m_selectedLayerId
                               : (layerIds.isEmpty() ? QUuid() : layerIds.front());
    const bool selectionChanged = selected != m_selectedLayerId;
    const bool sceneSwitched = sceneId != m_sceneId;
    if (sceneSwitched || layerIds != m_layerIds) {
        const bool countDiffers = layerIds.size() != m_layerIds.size();
        beginResetModel();
        m_sceneId = sceneId;
        m_layerIds = layerIds;
        m_selectedLayerId = selected;
        endResetModel();
        if (countDiffers) {
            emit countChanged();
        }
    } else {
        m_selectedLayerId = selected;
        if (!m_layerIds.isEmpty()) {
            // Same layers: update in place so views (and a drag in progress) keep their items.
            emit dataChanged(index(0), index(static_cast<int>(m_layerIds.size()) - 1));
        }
    }
    if (selectionChanged || sceneSwitched) {
        emit selectedLayerChanged();
    }
    emit sceneChanged();
}

const SceneDefinition* SceneEditorModel::scene() const
{
    return m_sceneId.isNull() ? nullptr : m_projectManager.findScene(m_sceneId);
}

const SceneItem* SceneEditorModel::itemAt(int row) const
{
    const SceneDefinition* current = scene();
    if (!current || row < 0 || row >= m_layerIds.size()) {
        return nullptr;
    }
    const QUuid id = m_layerIds.at(row);
    const auto it = std::find_if(current->items.begin(), current->items.end(),
                                 [id](const SceneItem& item) { return item.id == id; });
    return it == current->items.end() ? nullptr : &*it;
}

bool SceneEditorModel::modifyScene(const std::function<bool(SceneDefinition&)>& change)
{
    const SceneDefinition* current = scene();
    if (!current) {
        return false;
    }
    SceneDefinition edited = *current;
    if (!change(edited)) {
        return false;
    }
    const auto result = m_projectManager.updateScene(edited);
    return report(result.hasValue(), result ? QString() : result.error().userMessage());
}

bool SceneEditorModel::modifyLayer(const QString& layerId,
                                   const std::function<bool(SceneItem&)>& change)
{
    const QUuid id = QUuid::fromString(layerId);
    return modifyScene([&](SceneDefinition& scene) {
        const auto it = std::find_if(scene.items.begin(), scene.items.end(),
                                     [id](const SceneItem& item) { return item.id == id; });
        return it != scene.items.end() && change(*it);
    });
}

bool SceneEditorModel::report(bool ok, const QString& message)
{
    if (!ok) {
        qCWarning(lcUi).noquote() << "Scene edit failed:" << message;
    }
    const QString next = ok ? QString() : message;
    if (next != m_lastError) {
        m_lastError = next;
        emit lastErrorChanged();
    }
    return ok;
}

} // namespace fusion::ui
