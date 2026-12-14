#include "scenes/scene_manager.h"

#include "application/project_manager.h"
#include "core/logging.h"
#include "scenes/scene_source.h"
#include "switcher/switcher.h"

#include <algorithm>

namespace fusion::scenes {

SceneManager::SceneManager(application::ProjectManager& projectManager,
                           switcher::Switcher& switcher, SceneSourceFactory& factory,
                           QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_switcher(switcher), m_factory(factory)
{
    connect(&m_projectManager, &application::ProjectManager::scenesChanged, this,
            &SceneManager::reconcile);
    connect(&m_projectManager, &application::ProjectManager::projectChanged, this,
            &SceneManager::reconcile);
    connect(&m_switcher, &switcher::Switcher::previewChanged, this, &SceneManager::reconcile);
    connect(&m_switcher, &switcher::Switcher::programChanged, this, &SceneManager::reconcile);
    connect(&m_switcher, &switcher::Switcher::transitionChanged, this, &SceneManager::reconcile);
    reconcile();
}

SceneManager::~SceneManager() = default;

SceneSource* SceneManager::source(const QUuid& sceneId) const
{
    const auto it = std::find_if(m_entries.begin(), m_entries.end(), [&](const Entry& entry) {
        return entry.definition.id == sceneId;
    });
    return it == m_entries.end() ? nullptr : it->source.get();
}

void SceneManager::refresh()
{
    for (Entry& entry : m_entries) {
        entry.source->update(entry.definition);
    }
}

void SceneManager::shutdown()
{
    m_shutDown = true;
    for (Entry& entry : m_entries) {
        entry.source->stopBlocking();
    }
    m_entries.clear();
}

QSet<QUuid> SceneManager::activeScenes() const
{
    QSet<QUuid> active;
    const auto add = [&](const QUuid& id) {
        if (!id.isNull() && m_projectManager.findScene(id)) {
            active.insert(id);
        }
    };
    add(m_switcher.preview());
    add(m_switcher.program());
    if (const auto& transition = m_switcher.transition()) {
        add(transition->from);
        add(transition->to);
    }
    return active;
}

void SceneManager::reconcile()
{
    if (m_shutDown) {
        return;
    }
    const auto& project = m_projectManager.currentProject();
    const application::VideoFormat format =
        project ? project->settings.video : application::VideoFormat{};
    const bool formatChanged = !(format == m_format);
    m_format = format;
    const QSet<QUuid> active = project ? activeScenes() : QSet<QUuid>{};

    for (auto it = m_entries.begin(); it != m_entries.end();) {
        if (active.contains(it->definition.id) && !formatChanged) {
            ++it;
            continue;
        }
        const QUuid id = it->definition.id;
        it->source->stop();
        it = m_entries.erase(it);
        emit sourceReplaced(id);
    }

    for (const QUuid& id : active) {
        const application::SceneDefinition* scene = m_projectManager.findScene(id);
        auto existing = std::find_if(m_entries.begin(), m_entries.end(),
                                     [&](const Entry& entry) { return entry.definition.id == id; });
        if (existing != m_entries.end()) {
            if (!(existing->definition == *scene)) {
                existing->definition = *scene;
                existing->source->update(*scene);
            }
            continue;
        }
        qCInfo(lcScenes).noquote() << "Starting scene" << scene->name;
        Entry entry{*scene, m_factory.create(*scene, m_format)};
        entry.source->start();
        m_entries.push_back(std::move(entry));
        emit sourceReplaced(id);
    }
}

} // namespace fusion::scenes
