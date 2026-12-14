#pragma once

#include "application/input_definition.h"
#include "application/project.h"
#include "inputs/input_source.h"

#include <QObject>
#include <QUuid>

#include <memory>
#include <vector>

namespace fusion::application {
class ProjectManager;
}

namespace fusion::inputs {

class InputSourceFactory;

// Keeps one running InputSource per enabled input of the open project.
//
// The project (ProjectManager) is the source of truth; InputManager reconciles its
// runtime sources whenever the inputs or the project format change:
// new inputs are created and started, removed inputs are stopped and destroyed,
// inputs whose type/settings changed are recreated, and enabling/disabling starts/stops.
class InputManager : public QObject {
    Q_OBJECT

public:
    InputManager(application::ProjectManager& projectManager, InputSourceFactory& factory,
                 QObject* parent = nullptr);
    ~InputManager() override;

    [[nodiscard]] InputSource* source(const QUuid& inputId) const;
    [[nodiscard]] std::size_t sourceCount() const { return m_entries.size(); }

    // Restarts the source (e.g. after an error).
    void reconnect(const QUuid& inputId);

    // Stops all sources synchronously. Call before the application exits.
    void shutdown();

    // Frames a second of the tiles' pictures, for every source now and later (application
    // settings: fewer frames, less work for many inputs).
    void setThumbnailFps(int fps);
    [[nodiscard]] int thumbnailFps() const { return m_thumbnailFps; }

signals:
    // A source was created or destroyed for the given input.
    void sourceReplaced(const QUuid& inputId);
    void sourceStatusChanged(const QUuid& inputId);
    // Play state or position of a clip changed.
    void sourcePlaybackChanged(const QUuid& inputId);

private:
    struct Entry {
        application::InputDefinition definition;
        std::unique_ptr<InputSource> source;
    };

    void reconcile();
    void clear();
    void createSource(Entry& entry); // not started yet, see reconcile()

    application::ProjectManager& m_projectManager;
    InputSourceFactory& m_factory;
    application::VideoFormat m_format;
    std::vector<Entry> m_entries;
    int m_thumbnailFps = kThumbnailFps;
    bool m_shutDown = false;
};

} // namespace fusion::inputs
