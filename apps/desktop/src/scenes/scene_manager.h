#pragma once

#include "application/project.h"
#include "application/scene_definition.h"

#include <QObject>
#include <QSet>
#include <QUuid>

#include <memory>
#include <vector>

namespace fusion::application {
class ProjectManager;
}
namespace fusion::switcher {
class Switcher;
}

namespace fusion::scenes {

class SceneSource;
class SceneSourceFactory;

// Runs a SceneSource for each scene that is in use: on Preview, on Program, or part of a
// running transition. Idle scenes cost nothing; a scene starts when it is selected.
//
// Changes to a running scene's definition are forwarded to its source (live editing).
// A change of the project video format recreates all running sources.
class SceneManager : public QObject {
    Q_OBJECT

public:
    SceneManager(application::ProjectManager& projectManager, switcher::Switcher& switcher,
                 SceneSourceFactory& factory, QObject* parent = nullptr);
    ~SceneManager() override;

    // Running source of the scene, or nullptr when the scene is not in use.
    [[nodiscard]] SceneSource* source(const QUuid& sceneId) const;
    [[nodiscard]] std::size_t sourceCount() const { return m_entries.size(); }

    // Stops all sources synchronously. Call before the application exits.
    void shutdown();
    // Hands the running scenes their definition again, after an input changed what it
    // delivers (a browser input's transparency): a scene rebuilds only if it has to.
    void refresh();

signals:
    // A source was created or destroyed for the given scene.
    void sourceReplaced(const QUuid& sceneId);

private:
    struct Entry {
        application::SceneDefinition definition;
        std::unique_ptr<SceneSource> source;
    };

    void reconcile();
    [[nodiscard]] QSet<QUuid> activeScenes() const;

    application::ProjectManager& m_projectManager;
    switcher::Switcher& m_switcher;
    SceneSourceFactory& m_factory;
    application::VideoFormat m_format;
    std::vector<Entry> m_entries;
    bool m_shutDown = false;
};

} // namespace fusion::scenes
