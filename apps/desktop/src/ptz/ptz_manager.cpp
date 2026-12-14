#include "ptz/ptz_manager.h"

#include "core/logging.h"
#include "core/secret_store.h"

#include <QPointer>

#include <algorithm>

namespace fusion::ptz {

using application::PtzCameraDefinition;

PtzManager::PtzManager(application::ProjectManager& projectManager,
                       PtzAdapterFactory& adapterFactory, core::SecretStore& secrets,
                       QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_adapterFactory(adapterFactory),
      m_secrets(secrets)
{
    connect(&m_projectManager, &application::ProjectManager::ptzCamerasChanged, this,
            &PtzManager::syncCameras);
    syncCameras();
}

PtzManager::~PtzManager() = default;

PtzAdapter* PtzManager::adapter(const QUuid& cameraId) const
{
    const auto it = m_cameras.find(cameraId);
    return it == m_cameras.end() ? nullptr : it->second.adapter.get();
}

void PtzManager::syncCameras()
{
    const auto& project = m_projectManager.currentProject();
    const std::vector<PtzCameraDefinition> none;
    const auto& cameras = project ? project->ptzCameras : none;

    // Cameras that left the project disconnect.
    for (auto it = m_cameras.begin(); it != m_cameras.end();) {
        const bool kept = std::any_of(cameras.begin(), cameras.end(),
                                      [&](const PtzCameraDefinition& c) { return c.id == it->first; });
        if (kept) {
            ++it;
            continue;
        }
        if (it->second.adapter) {
            it->second.adapter->disconnectFrom();
        }
        it = m_cameras.erase(it);
    }

    for (const PtzCameraDefinition& camera : cameras) {
        auto it = m_cameras.find(camera.id);
        if (it == m_cameras.end()) {
            Entry entry;
            entry.definition = camera;
            entry.adapter = m_adapterFactory.create(camera.protocol);
            if (!entry.adapter) {
                qCWarning(lcPtz) << "No adapter for the protocol of PTZ camera" << camera.name;
                continue;
            }
            const QUuid id = camera.id;
            connect(entry.adapter.get(), &PtzAdapter::stateChanged, this, [this, id]() {
                if (PtzAdapter* a = adapter(id); a && a->state() == PtzConnectionState::Error) {
                    emit commandFailed(id, a->error());
                }
                emit cameraStateChanged(id);
            });
            connect(entry.adapter.get(), &PtzAdapter::presetsChanged, this,
                    [this, id]() { emit cameraStateChanged(id); });
            connect(entry.adapter.get(), &PtzAdapter::imageSettingsChanged, this,
                    [this, id]() { emit imageSettingsChanged(id); });
            connect(entry.adapter.get(), &PtzAdapter::commandFailed, this,
                    [this, id](const QString& message) { emit commandFailed(id, message); });
            it = m_cameras.emplace(camera.id, std::move(entry)).first;
            connectCamera(it->second);
            continue;
        }
        const PtzCameraDefinition previous = std::exchange(it->second.definition, camera);
        if (previous.address != camera.address || previous.username != camera.username ||
            previous.protocol != camera.protocol) {
            if (previous.protocol != camera.protocol) {
                // A new protocol needs a new adapter: drop the entry and add it again.
                m_cameras.erase(it);
                syncCameras();
                return;
            }
            connectCamera(it->second);
        }
    }

    // Keep the selection valid; follow Preview if its input is linked.
    if (!m_selected.isNull() && !m_cameras.count(m_selected)) {
        m_selected = QUuid();
        emit selectedCameraChanged();
    }
    if (m_selected.isNull() && !cameras.empty()) {
        m_selected = cameras.front().id;
        emit selectedCameraChanged();
    }
    setPreviewInput(m_previewInput);
}

void PtzManager::connectCamera(Entry& entry)
{
    const quint64 generation = m_nextGeneration++;
    entry.connectGeneration = generation;
    const QUuid id = entry.definition.id;
    QPointer<PtzManager> self(this);
    m_secrets.readSecret(application::ptzPasswordAccount(id),
                         [self, id, generation](core::Result<QString> password) {
                             if (!self) {
                                 return;
                             }
                             const auto it = self->m_cameras.find(id);
                             if (it == self->m_cameras.end() ||
                                 it->second.connectGeneration != generation) {
                                 return; // removed or reconnected meanwhile
                             }
                             if (!password) {
                                 qCWarning(lcPtz).noquote()
                                     << "Cannot read the password of PTZ camera"
                                     << it->second.definition.name << ":"
                                     << password.error().description;
                             }
                             const PtzCameraDefinition& camera = it->second.definition;
                             qCInfo(lcPtz) << "Connecting PTZ camera" << camera.name << "at"
                                           << camera.address;
                             it->second.adapter->connectTo(
                                 {camera.address, camera.username,
                                  password ? password.value() : QString()});
                         });
}

void PtzManager::selectCamera(const QUuid& cameraId)
{
    if (cameraId == m_selected || (!cameraId.isNull() && !m_cameras.count(cameraId))) {
        return;
    }
    stop(); // never leave the previous camera moving
    m_selected = cameraId;
    emit selectedCameraChanged();
}

void PtzManager::setFollowsPreview(bool follow)
{
    if (m_followPreview == follow) {
        return;
    }
    m_followPreview = follow;
    setPreviewInput(m_previewInput);
}

void PtzManager::setPreviewInput(const QUuid& inputId)
{
    m_previewInput = inputId;
    if (!m_followPreview || inputId.isNull()) {
        return;
    }
    for (const auto& [id, entry] : m_cameras) {
        if (entry.definition.inputId == inputId) {
            selectCamera(id);
            return;
        }
    }
}

PtzManager::Entry* PtzManager::selectedEntry()
{
    return entry(m_selected);
}

PtzManager::Entry* PtzManager::entry(const QUuid& cameraId)
{
    const auto it = m_cameras.find(cameraId);
    return it == m_cameras.end() ? nullptr : &it->second;
}

QUuid PtzManager::cameraForInput(const QUuid& inputId) const
{
    if (inputId.isNull()) {
        return {};
    }
    for (const auto& [id, entry] : m_cameras) {
        if (entry.definition.inputId == inputId) {
            return id;
        }
    }
    return {};
}

double PtzManager::scaled(double direction, int speedPercent)
{
    const double clamped = std::clamp(direction, -1.0, 1.0);
    return clamped * std::clamp(speedPercent, application::kMinPtzSpeed, application::kMaxPtzSpeed) /
           100.0;
}

void PtzManager::move(double pan, double tilt)
{
    moveCamera(m_selected, pan, tilt);
}

void PtzManager::zoom(double direction)
{
    zoomCamera(m_selected, direction);
}

void PtzManager::stop()
{
    stopCamera(m_selected);
}

void PtzManager::moveCamera(const QUuid& cameraId, double pan, double tilt)
{
    if (Entry* camera = entry(cameraId)) {
        const int speed = camera->definition.panTiltSpeed;
        camera->adapter->move(scaled(pan, speed), scaled(tilt, speed), 0.0);
    }
}

void PtzManager::zoomCamera(const QUuid& cameraId, double direction)
{
    if (Entry* camera = entry(cameraId)) {
        camera->adapter->move(0.0, 0.0, scaled(direction, camera->definition.zoomSpeed));
    }
}

void PtzManager::stopCamera(const QUuid& cameraId)
{
    if (Entry* camera = entry(cameraId)) {
        camera->adapter->stop();
        camera->adapter->focus(0.0);
    }
}

void PtzManager::focus(double direction)
{
    if (Entry* entry = selectedEntry()) {
        // Focus has no configured speed: a gentle fixed rate is easier to control.
        entry->adapter->focus(std::clamp(direction, -1.0, 1.0) * 0.5);
    }
}

void PtzManager::refreshImageSettings()
{
    if (Entry* entry = selectedEntry()) {
        entry->adapter->refreshImageSettings();
    }
}

void PtzManager::setImageSetting(const QString& key, const QVariant& value)
{
    if (Entry* entry = selectedEntry()) {
        entry->adapter->setImageSetting(key, value);
    }
}

void PtzManager::setAutoFocus(bool enabled)
{
    if (Entry* entry = selectedEntry()) {
        entry->adapter->setAutoFocus(enabled);
    }
}

void PtzManager::gotoPreset(const QString& token)
{
    gotoPresetOn(m_selected, token);
}

void PtzManager::gotoPresetOn(const QUuid& cameraId, const QString& token)
{
    if (Entry* camera = entry(cameraId)) {
        camera->adapter->gotoPreset(token, scaled(1.0, camera->definition.panTiltSpeed));
    }
}

void PtzManager::savePreset(const QString& token, const QString& name)
{
    if (Entry* entry = selectedEntry()) {
        entry->adapter->savePreset(token, name.trimmed());
    }
}

void PtzManager::home()
{
    homeCamera(m_selected);
}

void PtzManager::homeCamera(const QUuid& cameraId)
{
    if (Entry* camera = entry(cameraId)) {
        camera->adapter->home(scaled(1.0, camera->definition.panTiltSpeed));
    }
}

void PtzManager::setPassword(const QUuid& cameraId, const QString& password,
                             std::function<void(core::Result<void>)> done)
{
    QPointer<PtzManager> self(this);
    m_secrets.writeSecret(application::ptzPasswordAccount(cameraId), password,
                          [self, cameraId, done = std::move(done)](core::Result<void> result) {
                              if (!result) {
                                  qCWarning(lcPtz).noquote()
                                      << "Cannot store a PTZ camera password:"
                                      << result.error().description;
                              } else if (self) {
                                  self->reconnect(cameraId);
                              }
                              if (done) {
                                  done(result);
                              }
                          });
}

void PtzManager::reconnect(const QUuid& cameraId)
{
    const auto it = m_cameras.find(cameraId);
    if (it != m_cameras.end()) {
        connectCamera(it->second);
    }
}

} // namespace fusion::ptz
