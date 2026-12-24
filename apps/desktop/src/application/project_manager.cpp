#include "application/project_manager.h"

#include "application/text_input.h"

#include "application/project_repository.h"
#include "application/project_serializer.h"
#include "core/logging.h"
#include "storage/database.h"
#include "storage/migrations.h"

#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QTimeZone>
#include <QUuid>

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>

namespace fusion::application {

using core::ErrorCode;
using core::makeError;
using core::Result;

namespace {

constexpr auto kModule = "application.project_manager";

QString absolutePath(const QString& filePath)
{
    return QFileInfo(filePath).absoluteFilePath();
}

// Opens an existing project file, upgrading its schema if needed.
Result<std::unique_ptr<storage::Database>> openProjectDatabase(const QString& filePath)
{
    auto opened = storage::Database::open(filePath, storage::OpenMode::OpenExisting);
    if (!opened) {
        return opened.error();
    }
    storage::Database& db = *opened.value();

    // Never write migrations into a database that we did not create.
    auto managed = storage::isManagedDatabase(db);
    if (!managed) {
        return managed.error();
    }
    if (!managed.value()) {
        return makeError(ErrorCode::InvalidData, kModule,
                         QStringLiteral("'%1' is not a Fusion Live Studio project.").arg(filePath),
                         QStringLiteral("Choose a project file (*.flsproj)."));
    }

    auto migrations = storage::loadBuiltInMigrations();
    if (!migrations) {
        return migrations.error();
    }
    if (auto migrated = storage::applyMigrations(db, migrations.value()); !migrated) {
        return migrated.error();
    }
    return std::move(opened).value();
}

// Creates a complete project database at filePath (which must not exist).
Result<void> populateNewProjectFile(const QString& filePath, const Project& project)
{
    auto opened = storage::Database::open(filePath, storage::OpenMode::CreateNew);
    if (!opened) {
        return opened.error();
    }
    storage::Database& db = *opened.value();

    auto migrations = storage::loadBuiltInMigrations();
    if (!migrations) {
        return migrations.error();
    }
    if (auto migrated = storage::applyMigrations(db, migrations.value()); !migrated) {
        return migrated;
    }
    return db.runInTransaction([&]() { return insertProject(db, project); });
}

// Writes a new project file next to the target and atomically replaces the target.
Result<void> writeProjectFile(const QString& targetPath, const Project& project)
{
    const QFileInfo target(targetPath);
    if (!target.absoluteDir().exists()) {
        return makeError(ErrorCode::NotFound, kModule,
                         QStringLiteral("Directory '%1' does not exist.").arg(target.absolutePath()));
    }

    const QString tempPath =
        target.absoluteFilePath() + QStringLiteral(".tmp-") +
        QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);

    // The database connection is closed when populateNewProjectFile returns.
    if (auto written = populateNewProjectFile(tempPath, project); !written) {
        QFile::remove(tempPath);
        return written;
    }

    std::error_code errorCode;
    std::filesystem::rename(QFileInfo(tempPath).filesystemAbsoluteFilePath(),
                            target.filesystemAbsoluteFilePath(), errorCode);
    if (errorCode) {
        QFile::remove(tempPath);
        return makeError(ErrorCode::IoError, kModule,
                         QStringLiteral("Cannot write '%1': %2")
                             .arg(target.absoluteFilePath(),
                                  QString::fromStdString(errorCode.message())),
                         QStringLiteral("Check that the location is writable."));
    }
    return {};
}

QDateTime nowWithMilliseconds()
{
    return QDateTime::fromMSecsSinceEpoch(QDateTime::currentMSecsSinceEpoch(), QTimeZone::UTC);
}

Result<void> logged(Result<void> result)
{
    if (!result) {
        qCWarning(lcApplication).noquote() << result.error().toString();
    }
    return result;
}

} // namespace

ProjectManager::ProjectManager(QObject* parent) : QObject(parent) {}

Result<void> ProjectManager::createProject(const QString& filePath, const ProjectSettings& settings)
{
    if (auto valid = validateProjectSettings(settings); !valid) {
        return logged(valid);
    }
    const Project project = makeProject(settings);
    const QString path = absolutePath(filePath);
    if (auto written = writeProjectFile(path, project); !written) {
        return logged(written);
    }
    qCInfo(lcApplication) << "Created project" << project.settings.name << "at" << path;
    setCurrent(project, path);
    return {};
}

Result<void> ProjectManager::openProject(const QString& filePath)
{
    const QString path = absolutePath(filePath);
    Result<Project> loaded = [&]() -> Result<Project> {
        auto opened = openProjectDatabase(path);
        if (!opened) {
            return opened.error();
        }
        return loadProject(*opened.value());
    }();
    if (!loaded) {
        return logged(loaded.error());
    }
    qCInfo(lcApplication) << "Opened project" << loaded.value().settings.name << "from" << path;
    m_project = std::move(loaded).value();
    m_filePath = path;
    emit projectOpened();
    setCurrent(*m_project, path);
    return {};
}

Result<void> ProjectManager::saveProject()
{
    if (!m_project) {
        return logged(makeError(ErrorCode::NoActiveProject, kModule,
                                QStringLiteral("There is no open project to save.")));
    }

    Project updated = *m_project;
    updated.modifiedAt = nowWithMilliseconds();

    Result<void> saved = [&]() -> Result<void> {
        if (!QFileInfo::exists(m_filePath)) {
            // The file was moved or deleted while open: write it again.
            qCWarning(lcApplication) << "Project file disappeared; recreating" << m_filePath;
            return writeProjectFile(m_filePath, updated);
        }
        auto opened = openProjectDatabase(m_filePath);
        if (!opened) {
            return opened.error();
        }
        storage::Database& db = *opened.value();
        return db.runInTransaction([&]() { return updateProject(db, updated); });
    }();
    if (!saved) {
        return logged(saved);
    }

    m_project = std::move(updated);
    setDirty(false);
    emit projectChanged();
    qCInfo(lcApplication) << "Saved project to" << m_filePath;
    emit projectSaved();
    return {};
}

Result<void> ProjectManager::saveProjectAs(const QString& filePath)
{
    if (!m_project) {
        return logged(makeError(ErrorCode::NoActiveProject, kModule,
                                QStringLiteral("There is no open project to save.")));
    }
    Project updated = *m_project;
    updated.modifiedAt = nowWithMilliseconds();

    const QString path = absolutePath(filePath);
    if (auto written = writeProjectFile(path, updated); !written) {
        return logged(written);
    }
    qCInfo(lcApplication) << "Saved project as" << path;
    setCurrent(std::move(updated), path);
    emit projectSaved();
    return {};
}

Result<void> ProjectManager::updateSettings(const ProjectSettings& settings)
{
    if (!m_project) {
        return logged(makeError(ErrorCode::NoActiveProject, kModule,
                                QStringLiteral("There is no open project.")));
    }
    if (auto valid = validateProjectSettings(settings); !valid) {
        return logged(valid);
    }
    ProjectSettings normalized = settings;
    normalized.name = settings.name.trimmed();
    if (normalized == m_project->settings) {
        return {};
    }
    m_project->settings = std::move(normalized);
    setDirty(true);
    emit projectChanged();
    return {};
}

Result<void> ProjectManager::exportConfiguration(const QString& filePath) const
{
    if (!m_project) {
        return logged(makeError(ErrorCode::NoActiveProject, kModule,
                                QStringLiteral("There is no open project to export.")));
    }
    return logged(exportProjectJson(*m_project, filePath));
}

Result<void> ProjectManager::writeRecoveryCopy(const QString& filePath) const
{
    if (!m_project) {
        return makeError(ErrorCode::NoActiveProject, kModule, QStringLiteral("There is no open project."));
    }
    return writeProjectFile(absolutePath(filePath), *m_project);
}

Result<void> ProjectManager::restoreFrom(const QString& recoveryFilePath)
{
    if (auto active = requireProject(); !active) {
        return active;
    }
    Result<Project> loaded = [&]() -> Result<Project> {
        auto opened = openProjectDatabase(absolutePath(recoveryFilePath));
        if (!opened) {
            return opened.error();
        }
        return loadProject(*opened.value());
    }();
    if (!loaded) {
        return logged(loaded.error());
    }
    if (loaded.value().id != m_project->id) {
        return logged(makeError(ErrorCode::InvalidArgument, kModule,
                                QStringLiteral("The recovery copy belongs to another project.")));
    }
    qCInfo(lcApplication) << "Restored unsaved changes of" << m_filePath;
    m_project = std::move(loaded).value();
    // Runtime state starts afresh, as after opening the file.
    emit projectOpened();
    setCurrent(*m_project, m_filePath);
    setDirty(true);
    return {};
}

Result<void> ProjectManager::updateTransition(const TransitionSettings& transition)
{
    if (auto active = requireProject(); !active) {
        return active;
    }
    if (auto valid = validateTransitionSettings(transition); !valid) {
        return logged(valid);
    }
    if (transition == m_project->transition) {
        return {};
    }
    m_project->transition = transition;
    setDirty(true);
    emit transitionChanged();
    return {};
}

Result<void> ProjectManager::updateInputAudio(const QUuid& inputId, const ChannelAudio& audio)
{
    if (auto active = requireProject(); !active) {
        return active;
    }
    if (auto valid = validateChannelAudio(audio); !valid) {
        return logged(valid);
    }
    for (InputDefinition& input : m_project->inputs) {
        if (input.id == inputId) {
            if (input.audio == audio) {
                return {};
            }
            input.audio = audio;
            setDirty(true);
            emit audioChanged();
            return {};
        }
    }
    return logged(makeError(ErrorCode::NotFound, kModule,
                            QStringLiteral("Input %1 does not exist.")
                                .arg(inputId.toString(QUuid::WithoutBraces))));
}

Result<void> ProjectManager::updateMasterAudio(const MasterAudio& audio)
{
    return updateBusAudio(AudioBus::Master, audio);
}

Result<void> ProjectManager::updateBusAudio(AudioBus bus, const BusAudio& audio)
{
    if (auto active = requireProject(); !active) {
        return active;
    }
    if (auto valid = validateBusAudio(audio); !valid) {
        return logged(valid);
    }
    BusAudio& current = busAudio(*m_project, bus);
    if (audio == current) {
        return {};
    }
    current = audio;
    setDirty(true);
    emit audioChanged();
    return {};
}

Result<void> ProjectManager::updateOutputSettings(const OutputSettings& outputs)
{
    if (auto active = requireProject(); !active) {
        return active;
    }
    if (auto valid = validateOutputSettings(outputs); !valid) {
        return logged(valid);
    }
    if (outputs == m_project->outputs) {
        return {};
    }
    m_project->outputs = outputs;
    setDirty(true);
    emit outputsChanged();
    return {};
}

void ProjectManager::closeProject()
{
    if (!m_project) {
        return;
    }
    qCInfo(lcApplication) << "Closed project" << m_filePath;
    m_project.reset();
    m_filePath.clear();
    setDirty(false);
    emit projectChanged();
    emit inputsChanged();
    emit transitionChanged();
    emit scenesChanged();
    emit audioChanged();
    emit outputsChanged();
    emit ptzCamerasChanged();
    emit inputGroupsChanged();
    emit programLayersChanged();
}

Result<InputDefinition> ProjectManager::addInput(InputDefinition input)
{
    if (auto has = requireProject(); !has) {
        return has.error();
    }
    if (input.id.isNull()) {
        input.id = QUuid::createUuid();
    }
    input.name = input.name.trimmed();
    if (auto valid = validateInputDefinition(input); !valid) {
        return logged(valid).error();
    }
    if (findInput(input.id)) {
        return makeError(ErrorCode::AlreadyExists, kModule,
                         QStringLiteral("An input with id %1 already exists.")
                             .arg(input.id.toString(QUuid::WithoutBraces)));
    }
    m_project->inputs.push_back(input);
    qCInfo(lcApplication) << "Added input" << input.name << inputTypeName(input.type);
    setDirty(true);
    emit inputsChanged();
    return input;
}

Result<void> ProjectManager::updateInput(const InputDefinition& input)
{
    if (auto has = requireProject(); !has) {
        return has;
    }
    InputDefinition normalized = input;
    normalized.name = input.name.trimmed();
    if (auto valid = validateInputDefinition(normalized); !valid) {
        // A text kind of a newer version may be renamed, enabled or moved; its settings stay.
        const InputDefinition* stored = findInput(normalized.id);
        const bool keptAsItWas = stored && isTextFromNewerVersion(*stored) && stored->settings == normalized.settings &&
                                 !normalized.name.isEmpty();
        if (!keptAsItWas) {
            return logged(valid);
        }
    }
    for (InputDefinition& existing : m_project->inputs) {
        if (existing.id == normalized.id) {
            if (existing == normalized) {
                return {};
            }
            const bool audioDiffers = !(existing.audio == normalized.audio);
            existing = std::move(normalized);
            setDirty(true);
            emit inputsChanged();
            if (audioDiffers) {
                emit audioChanged();
            }
            return {};
        }
    }
    return logged(makeError(ErrorCode::NotFound, kModule,
                            QStringLiteral("Input %1 does not exist.")
                                .arg(input.id.toString(QUuid::WithoutBraces))));
}

Result<void> ProjectManager::removeInput(const QUuid& inputId)
{
    if (auto has = requireProject(); !has) {
        return has;
    }
    auto& inputs = m_project->inputs;
    const auto it = std::find_if(inputs.begin(), inputs.end(),
                                 [&](const InputDefinition& input) { return input.id == inputId; });
    if (it == inputs.end()) {
        return logged(makeError(ErrorCode::NotFound, kModule,
                                QStringLiteral("Input %1 does not exist.")
                                    .arg(inputId.toString(QUuid::WithoutBraces))));
    }
    qCInfo(lcApplication) << "Removed input" << it->name;
    inputs.erase(it);

    // Layers showing the input go with it.
    bool scenesTouched = false;
    for (SceneDefinition& scene : m_project->scenes) {
        const auto removed = std::erase_if(
            scene.items, [&](const SceneItem& item) { return item.sourceId == inputId; });
        scenesTouched = scenesTouched || removed > 0;
    }
    // PTZ cameras showing the input keep their control but lose the link.
    bool camerasTouched = false;
    for (PtzCameraDefinition& camera : m_project->ptzCameras) {
        if (camera.inputId == inputId) {
            camera.inputId = QUuid();
            camerasTouched = true;
        }
    }
    setDirty(true);
    emit inputsChanged();
    if (scenesTouched) {
        emit scenesChanged();
    }
    if (camerasTouched) {
        emit ptzCamerasChanged();
    }
    bool groupsTouched = false;
    for (InputGroup& group : m_project->inputGroups) {
        groupsTouched = std::erase(group.inputIds, inputId) > 0 || groupsTouched;
    }
    if (groupsTouched) {
        emit inputGroupsChanged();
    }
    if (std::erase_if(m_project->programLayers,
                      [&](const SavedLayer& saved) { return saved.inputId == inputId; }) > 0) {
        emit programLayersChanged();
    }
    return {};
}

Result<void> ProjectManager::moveInput(const QUuid& inputId, int newIndex)
{
    if (auto has = requireProject(); !has) {
        return has;
    }
    auto& inputs = m_project->inputs;
    const auto it = std::find_if(inputs.begin(), inputs.end(),
                                 [&](const InputDefinition& input) { return input.id == inputId; });
    if (it == inputs.end()) {
        return logged(makeError(ErrorCode::NotFound, kModule,
                                QStringLiteral("Input %1 does not exist.")
                                    .arg(inputId.toString(QUuid::WithoutBraces))));
    }
    const auto from = static_cast<int>(it - inputs.begin());
    const int to = std::clamp(newIndex, 0, static_cast<int>(inputs.size()) - 1);
    if (from == to) {
        return {};
    }
    InputDefinition moved = std::move(*it);
    inputs.erase(it);
    inputs.insert(inputs.begin() + to, std::move(moved));
    setDirty(true);
    emit inputsChanged();
    return {};
}

std::vector<InputGroup>::iterator ProjectManager::groupIterator(const QUuid& groupId)
{
    auto& groups = m_project->inputGroups;
    return std::find_if(groups.begin(), groups.end(),
                        [&](const InputGroup& group) { return group.id == groupId; });
}

Result<void> ProjectManager::groupNotFound(const QUuid& groupId) const
{
    return logged(makeError(ErrorCode::NotFound, kModule,
                            QStringLiteral("Input group %1 does not exist.")
                                .arg(groupId.toString(QUuid::WithoutBraces))));
}

Result<InputGroup> ProjectManager::addInputGroup(const QString& name)
{
    if (auto has = requireProject(); !has) {
        return has.error();
    }
    InputGroup group{QUuid::createUuid(), name.trimmed(), {}};
    if (auto valid = logged(validateInputGroup(group)); !valid) {
        return valid.error();
    }
    m_project->inputGroups.push_back(group);
    qCInfo(lcApplication) << "Added input group" << group.name;
    setDirty(true);
    emit inputGroupsChanged();
    return group;
}

Result<void> ProjectManager::renameInputGroup(const QUuid& groupId, const QString& name)
{
    if (auto has = requireProject(); !has) {
        return has;
    }
    const auto it = groupIterator(groupId);
    if (it == m_project->inputGroups.end()) {
        return groupNotFound(groupId);
    }
    InputGroup renamed = *it;
    renamed.name = name.trimmed();
    if (auto valid = logged(validateInputGroup(renamed)); !valid) {
        return valid;
    }
    if (renamed == *it) {
        return {};
    }
    *it = std::move(renamed);
    setDirty(true);
    emit inputGroupsChanged();
    return {};
}

Result<void> ProjectManager::removeInputGroup(const QUuid& groupId)
{
    if (auto has = requireProject(); !has) {
        return has;
    }
    const auto it = groupIterator(groupId);
    if (it == m_project->inputGroups.end()) {
        return groupNotFound(groupId);
    }
    qCInfo(lcApplication) << "Removed input group" << it->name;
    m_project->inputGroups.erase(it);
    setDirty(true);
    emit inputGroupsChanged();
    return {};
}

Result<void> ProjectManager::moveInputGroup(const QUuid& groupId, int newIndex)
{
    if (auto has = requireProject(); !has) {
        return has;
    }
    auto& groups = m_project->inputGroups;
    const auto it = groupIterator(groupId);
    if (it == groups.end()) {
        return groupNotFound(groupId);
    }
    const auto from = static_cast<int>(it - groups.begin());
    const int to = std::clamp(newIndex, 0, static_cast<int>(groups.size()) - 1);
    if (from == to) {
        return {};
    }
    InputGroup moved = std::move(*it);
    groups.erase(it);
    groups.insert(groups.begin() + to, std::move(moved));
    setDirty(true);
    emit inputGroupsChanged();
    return {};
}

Result<void> ProjectManager::setInputInGroup(const QUuid& groupId, const QUuid& inputId, bool member)
{
    if (auto has = requireProject(); !has) {
        return has;
    }
    const auto it = groupIterator(groupId);
    if (it == m_project->inputGroups.end()) {
        return groupNotFound(groupId);
    }
    if (!findInput(inputId)) {
        return logged(makeError(ErrorCode::NotFound, kModule,
                                QStringLiteral("Input %1 does not exist.")
                                    .arg(inputId.toString(QUuid::WithoutBraces))));
    }
    auto& ids = it->inputIds;
    const bool is = std::find(ids.begin(), ids.end(), inputId) != ids.end();
    if (is == member) {
        return {};
    }
    if (member) {
        ids.push_back(inputId);
    } else {
        std::erase(ids, inputId);
    }
    setDirty(true);
    emit inputGroupsChanged();
    return {};
}

Result<void> ProjectManager::setProgramLayers(std::vector<SavedLayer> layers)
{
    if (auto has = requireProject(); !has) {
        return has;
    }
    std::sort(layers.begin(), layers.end(),
              [](const SavedLayer& a, const SavedLayer& b) { return a.layer < b.layer; });
    std::vector<SavedLayer> valid;
    for (const SavedLayer& layer : layers) {
        if (isValidSavedLayer(*m_project, valid, layer)) {
            valid.push_back(layer);
        }
    }
    if (valid == m_project->programLayers) {
        return {};
    }
    m_project->programLayers = std::move(valid);
    setDirty(true);
    emit programLayersChanged();
    return {};
}

const InputGroup* ProjectManager::findInputGroup(const QUuid& groupId) const
{
    if (!m_project) {
        return nullptr;
    }
    for (const InputGroup& group : m_project->inputGroups) {
        if (group.id == groupId) {
            return &group;
        }
    }
    return nullptr;
}

Result<void> ProjectManager::validateScene(const SceneDefinition& scene) const
{
    if (auto valid = validateSceneDefinition(scene); !valid) {
        return logged(valid);
    }
    for (const SceneItem& item : scene.items) {
        const InputDefinition* input = findInput(item.sourceId);
        if (!input) {
            return logged(makeError(ErrorCode::NotFound, kModule,
                                    QStringLiteral("Scene '%1' shows a source that does not exist.")
                                        .arg(scene.name),
                                    QStringLiteral("Add the input to the project first.")));
        }
        if (!hasVideo(*input)) {
            return logged(makeError(ErrorCode::InvalidArgument, kModule,
                                    QStringLiteral("Input '%1' has no video and cannot be a scene "
                                                   "layer.")
                                        .arg(input->name),
                                    QStringLiteral("Choose a camera, video, image or test pattern.")));
        }
    }
    return {};
}

std::vector<SceneDefinition>::iterator ProjectManager::sceneIterator(const QUuid& sceneId)
{
    return std::find_if(m_project->scenes.begin(), m_project->scenes.end(),
                        [&](const SceneDefinition& scene) { return scene.id == sceneId; });
}

Result<SceneDefinition> ProjectManager::addScene(SceneDefinition scene)
{
    if (auto has = requireProject(); !has) {
        return has.error();
    }
    if (scene.id.isNull()) {
        scene.id = QUuid::createUuid();
    }
    scene.name = scene.name.trimmed();
    if (auto valid = validateScene(scene); !valid) {
        return valid.error();
    }
    if (findScene(scene.id) || findInput(scene.id)) {
        return makeError(ErrorCode::AlreadyExists, kModule,
                         QStringLiteral("A source with id %1 already exists.")
                             .arg(scene.id.toString(QUuid::WithoutBraces)));
    }
    m_project->scenes.push_back(scene);
    qCInfo(lcApplication) << "Added scene" << scene.name;
    setDirty(true);
    emit scenesChanged();
    return scene;
}

Result<void> ProjectManager::updateScene(const SceneDefinition& scene)
{
    if (auto has = requireProject(); !has) {
        return has;
    }
    SceneDefinition normalized = scene;
    normalized.name = scene.name.trimmed();
    if (auto valid = validateScene(normalized); !valid) {
        return valid;
    }
    const auto it = sceneIterator(scene.id);
    if (it == m_project->scenes.end()) {
        return logged(makeError(ErrorCode::NotFound, kModule,
                                QStringLiteral("Scene %1 does not exist.")
                                    .arg(scene.id.toString(QUuid::WithoutBraces))));
    }
    if (*it == normalized) {
        return {};
    }
    *it = std::move(normalized);
    setDirty(true);
    emit scenesChanged();
    return {};
}

Result<void> ProjectManager::removeScene(const QUuid& sceneId)
{
    if (auto has = requireProject(); !has) {
        return has;
    }
    const auto it = sceneIterator(sceneId);
    if (it == m_project->scenes.end()) {
        return logged(makeError(ErrorCode::NotFound, kModule,
                                QStringLiteral("Scene %1 does not exist.")
                                    .arg(sceneId.toString(QUuid::WithoutBraces))));
    }
    qCInfo(lcApplication) << "Removed scene" << it->name;
    m_project->scenes.erase(it);
    setDirty(true);
    emit scenesChanged();
    return {};
}

Result<SceneDefinition> ProjectManager::duplicateScene(const QUuid& sceneId, const QString& name)
{
    if (auto has = requireProject(); !has) {
        return has.error();
    }
    const auto it = sceneIterator(sceneId);
    if (it == m_project->scenes.end()) {
        return logged(makeError(ErrorCode::NotFound, kModule,
                                QStringLiteral("Scene %1 does not exist.")
                                    .arg(sceneId.toString(QUuid::WithoutBraces))))
            .error();
    }
    SceneDefinition copy = *it;
    copy.id = QUuid::createUuid();
    copy.name = name.trimmed();
    for (SceneItem& item : copy.items) {
        item.id = QUuid::createUuid();
    }
    if (auto valid = validateScene(copy); !valid) {
        return valid.error();
    }
    m_project->scenes.insert(it + 1, copy);
    qCInfo(lcApplication) << "Duplicated scene as" << copy.name;
    setDirty(true);
    emit scenesChanged();
    return copy;
}

Result<void> ProjectManager::moveScene(const QUuid& sceneId, int newIndex)
{
    if (auto has = requireProject(); !has) {
        return has;
    }
    auto& scenes = m_project->scenes;
    const auto it = sceneIterator(sceneId);
    if (it == scenes.end()) {
        return logged(makeError(ErrorCode::NotFound, kModule,
                                QStringLiteral("Scene %1 does not exist.")
                                    .arg(sceneId.toString(QUuid::WithoutBraces))));
    }
    const auto from = static_cast<int>(it - scenes.begin());
    const int to = std::clamp(newIndex, 0, static_cast<int>(scenes.size()) - 1);
    if (from == to) {
        return {};
    }
    SceneDefinition moved = std::move(*it);
    scenes.erase(it);
    scenes.insert(scenes.begin() + to, std::move(moved));
    setDirty(true);
    emit scenesChanged();
    return {};
}

const SceneDefinition* ProjectManager::findScene(const QUuid& sceneId) const
{
    if (!m_project || sceneId.isNull()) {
        return nullptr;
    }
    for (const SceneDefinition& scene : m_project->scenes) {
        if (scene.id == sceneId) {
            return &scene;
        }
    }
    return nullptr;
}

const InputDefinition* ProjectManager::findInput(const QUuid& inputId) const
{
    if (!m_project) {
        return nullptr;
    }
    for (const InputDefinition& input : m_project->inputs) {
        if (input.id == inputId) {
            return &input;
        }
    }
    return nullptr;
}

Result<PtzCameraDefinition> ProjectManager::normalizedPtzCamera(PtzCameraDefinition camera) const
{
    camera.name = camera.name.trimmed();
    camera.address = camera.address.trimmed();
    camera.username = camera.username.trimmed();
    if (auto valid = logged(validatePtzCamera(camera)); !valid) {
        return valid.error();
    }
    if (!camera.inputId.isNull() && !findInput(camera.inputId)) {
        return logged(makeError(ErrorCode::NotFound, kModule,
                                QStringLiteral("PTZ camera '%1' is linked to an input that does "
                                               "not exist.")
                                    .arg(camera.name),
                                QStringLiteral("Choose an input of the project or no input.")))
            .error();
    }
    return camera;
}

Result<PtzCameraDefinition> ProjectManager::addPtzCamera(PtzCameraDefinition camera)
{
    if (auto has = requireProject(); !has) {
        return has.error();
    }
    if (camera.id.isNull()) {
        camera.id = QUuid::createUuid();
    }
    auto normalized = normalizedPtzCamera(std::move(camera));
    if (!normalized) {
        return normalized.error();
    }
    if (findPtzCamera(normalized.value().id)) {
        return makeError(ErrorCode::AlreadyExists, kModule,
                         QStringLiteral("A PTZ camera with id %1 already exists.")
                             .arg(normalized.value().id.toString(QUuid::WithoutBraces)));
    }
    m_project->ptzCameras.push_back(normalized.value());
    qCInfo(lcApplication) << "Added PTZ camera" << normalized.value().name;
    setDirty(true);
    emit ptzCamerasChanged();
    return normalized;
}

Result<void> ProjectManager::updatePtzCamera(const PtzCameraDefinition& camera)
{
    if (auto has = requireProject(); !has) {
        return has;
    }
    auto normalized = normalizedPtzCamera(camera);
    if (!normalized) {
        return normalized.error();
    }
    auto& cameras = m_project->ptzCameras;
    const auto it = std::find_if(cameras.begin(), cameras.end(),
                                 [&](const PtzCameraDefinition& c) { return c.id == camera.id; });
    if (it == cameras.end()) {
        return logged(makeError(ErrorCode::NotFound, kModule,
                                QStringLiteral("PTZ camera %1 does not exist.")
                                    .arg(camera.id.toString(QUuid::WithoutBraces))));
    }
    if (*it == normalized.value()) {
        return {};
    }
    *it = std::move(normalized).value();
    setDirty(true);
    emit ptzCamerasChanged();
    return {};
}

Result<void> ProjectManager::removePtzCamera(const QUuid& cameraId)
{
    if (auto has = requireProject(); !has) {
        return has;
    }
    auto& cameras = m_project->ptzCameras;
    const auto it = std::find_if(cameras.begin(), cameras.end(),
                                 [&](const PtzCameraDefinition& c) { return c.id == cameraId; });
    if (it == cameras.end()) {
        return logged(makeError(ErrorCode::NotFound, kModule,
                                QStringLiteral("PTZ camera %1 does not exist.")
                                    .arg(cameraId.toString(QUuid::WithoutBraces))));
    }
    qCInfo(lcApplication) << "Removed PTZ camera" << it->name;
    cameras.erase(it);
    setDirty(true);
    emit ptzCamerasChanged();
    return {};
}

const PtzCameraDefinition* ProjectManager::findPtzCamera(const QUuid& cameraId) const
{
    if (!m_project) {
        return nullptr;
    }
    for (const PtzCameraDefinition& camera : m_project->ptzCameras) {
        if (camera.id == cameraId) {
            return &camera;
        }
    }
    return nullptr;
}

Result<void> ProjectManager::requireProject() const
{
    if (!m_project) {
        return logged(makeError(ErrorCode::NoActiveProject, kModule,
                                QStringLiteral("There is no open project.")));
    }
    return {};
}

void ProjectManager::setCurrent(Project project, QString filePath)
{
    m_project = std::move(project);
    m_filePath = std::move(filePath);
    setDirty(false);
    emit projectChanged();
    emit inputsChanged();
    emit transitionChanged();
    emit scenesChanged();
    emit audioChanged();
    emit outputsChanged();
    emit ptzCamerasChanged();
    emit inputGroupsChanged();
    emit programLayersChanged();
}

void ProjectManager::setDirty(bool dirty)
{
    if (m_dirty == dirty) {
        return;
    }
    m_dirty = dirty;
    emit dirtyChanged(m_dirty);
}

} // namespace fusion::application
