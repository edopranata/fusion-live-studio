#pragma once

#include "application/project.h"
#include "core/result.h"

#include <QObject>
#include <QString>

#include <optional>

namespace fusion::application {

// Owns the currently open project and its persistence.
//
// The project is kept in memory; the project file (SQLite) is only touched on
// create, open, save and save-as. New files are written to a temporary file and
// moved into place, so an existing file is never left half-written.
//
// Threading: use from one thread (the UI thread). File operations are small and
// synchronous in Milestone 1; see ARCHITECTURE.md for the plan to move them off
// the UI thread once projects grow.
class ProjectManager : public QObject {
    Q_OBJECT

public:
    explicit ProjectManager(QObject* parent = nullptr);

    core::Result<void> createProject(const QString& filePath, const ProjectSettings& settings);
    core::Result<void> openProject(const QString& filePath);
    core::Result<void> saveProject();
    core::Result<void> saveProjectAs(const QString& filePath);
    core::Result<void> updateSettings(const ProjectSettings& settings);
    core::Result<void> exportConfiguration(const QString& filePath) const;
    // Writes the project as it is in memory, unsaved changes included, to another file
    // (a recovery copy); the project's own file, path and unsaved state stay as they are.
    core::Result<void> writeRecoveryCopy(const QString& filePath) const;
    // Takes over the project of a recovery copy of the open project (same project id): its
    // definitions replace those in memory, the project's file stays the one to save to,
    // and the project counts as changed until it is saved.
    core::Result<void> restoreFrom(const QString& recoveryFilePath);
    void closeProject();

    // Input definitions. Each change marks the project dirty and emits inputsChanged().
    // A null id in addInput is replaced by a fresh one; the stored definition is returned.
    core::Result<InputDefinition> addInput(InputDefinition input);
    core::Result<void> updateInput(const InputDefinition& input);
    core::Result<void> removeInput(const QUuid& inputId);
    [[nodiscard]] const InputDefinition* findInput(const QUuid& inputId) const;
    // Moves the input to a position in the input list (clamped).
    core::Result<void> moveInput(const QUuid& inputId, int newIndex);

    // Groups of the Inputs panel. Each change marks the project dirty and emits
    // inputGroupsChanged(); removing an input takes it out of every group.
    core::Result<InputGroup> addInputGroup(const QString& name);
    core::Result<void> renameInputGroup(const QUuid& groupId, const QString& name);
    core::Result<void> removeInputGroup(const QUuid& groupId);
    core::Result<void> moveInputGroup(const QUuid& groupId, int newIndex);
    core::Result<void> setInputInGroup(const QUuid& groupId, const QUuid& inputId, bool member);
    [[nodiscard]] const InputGroup* findInputGroup(const QUuid& groupId) const;

    // Layers over Program to restore (Restore Layers): the switcher keeps them up to date
    // as the operator puts inputs on layers. Marks the project dirty and emits
    // programLayersChanged(); entries that are not valid (isValidSavedLayer) are left out.
    // Removing an input takes it off.
    core::Result<void> setProgramLayers(std::vector<SavedLayer> layers);

    // Scenes. Each change marks the project dirty and emits scenesChanged(). Items may only
    // show inputs of the project; removing an input removes its items from all scenes.
    // A null scene id in addScene is replaced by a fresh one.
    core::Result<SceneDefinition> addScene(SceneDefinition scene);
    core::Result<void> updateScene(const SceneDefinition& scene);
    core::Result<void> removeScene(const QUuid& sceneId);
    // Copies the scene (new ids for the scene and its items) right after the original.
    core::Result<SceneDefinition> duplicateScene(const QUuid& sceneId, const QString& name);
    // Moves the scene to a position in the scene list (clamped).
    core::Result<void> moveScene(const QUuid& sceneId, int newIndex);
    [[nodiscard]] const SceneDefinition* findScene(const QUuid& sceneId) const;

    // Transition for the switcher's AUTO command. Marks the project dirty.
    core::Result<void> updateTransition(const TransitionSettings& transition);

    // Audio mixer settings. Each change marks the project dirty and emits audioChanged()
    // (not inputsChanged(): a fader move must not restart anything).
    core::Result<void> updateInputAudio(const QUuid& inputId, const ChannelAudio& audio);
    core::Result<void> updateMasterAudio(const MasterAudio& audio);
    core::Result<void> updateBusAudio(AudioBus bus, const BusAudio& audio);

    // Streaming and recording profiles. Marks the project dirty and emits outputsChanged().
    core::Result<void> updateOutputSettings(const OutputSettings& outputs);

    // PTZ cameras. Each change marks the project dirty and emits ptzCamerasChanged(). A
    // camera may be linked to an input of the project; removing the input clears the link.
    // A null id in addPtzCamera is replaced by a fresh one. Passwords are not part of the
    // definition: callers keep them in the credential store (ptzPasswordAccount).
    core::Result<PtzCameraDefinition> addPtzCamera(PtzCameraDefinition camera);
    core::Result<void> updatePtzCamera(const PtzCameraDefinition& camera);
    core::Result<void> removePtzCamera(const QUuid& cameraId);
    [[nodiscard]] const PtzCameraDefinition* findPtzCamera(const QUuid& cameraId) const;

    [[nodiscard]] bool hasProject() const { return m_project.has_value(); }
    [[nodiscard]] const std::optional<Project>& currentProject() const { return m_project; }
    [[nodiscard]] const QString& currentFilePath() const { return m_filePath; }
    [[nodiscard]] bool isDirty() const { return m_dirty; }

signals:
    // A project file was opened (not created, saved or saved as). Emitted before the
    // change signals below: runtime state starts afresh, also when the file is the one
    // that was already open, whose inputs would otherwise look unchanged.
    void projectOpened();
    void projectChanged();
    void dirtyChanged(bool dirty);
    // The project was written to its file (save or save as).
    void projectSaved();
    // Emitted when the input list or any input definition changes, and when a project is
    // opened, created or closed.
    void inputsChanged();
    // Emitted when the transition settings change, and when a project is opened, created
    // or closed.
    void transitionChanged();
    // Emitted when the scene list or any scene changes, and when a project is opened,
    // created or closed.
    void scenesChanged();
    // Emitted when channel or master audio settings change, and when a project is opened,
    // created or closed.
    void audioChanged();
    // Emitted when the output profiles change, and when a project is opened, created or
    // closed.
    void outputsChanged();
    // Emitted when the PTZ camera list or any camera changes, and when a project is opened,
    // created or closed.
    void ptzCamerasChanged();
    // Emitted when the groups or their members change, and when a project is opened,
    // created or closed.
    void inputGroupsChanged();
    // Emitted when the layers to restore change, and when a project is opened, created or
    // closed.
    void programLayersChanged();

private:
    void setCurrent(Project project, QString filePath);
    void setDirty(bool dirty);
    core::Result<void> requireProject() const;
    core::Result<void> validateScene(const SceneDefinition& scene) const;
    std::vector<SceneDefinition>::iterator sceneIterator(const QUuid& sceneId);
    core::Result<PtzCameraDefinition> normalizedPtzCamera(PtzCameraDefinition camera) const;
    std::vector<InputGroup>::iterator groupIterator(const QUuid& groupId);
    core::Result<void> groupNotFound(const QUuid& groupId) const;

    std::optional<Project> m_project;
    QString m_filePath;
    bool m_dirty = false;
};

} // namespace fusion::application
