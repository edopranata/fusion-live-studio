#include "viewmodels/ptz_view_model.h"

#include "application/input_definition.h"
#include "application/project_manager.h"
#include "core/logging.h"
#include "core/secret_store.h"
#include "ptz/onvif_discovery.h"
#include "ptz/ptz_manager.h"

#include <QJsonObject>
#include <QVariantMap>

#include <algorithm>
#include <vector>

namespace fusion::ui {

using application::PtzCameraDefinition;
namespace keys = application::input_settings;

namespace {

QUuid parseId(const QString& text)
{
    return QUuid::fromString(text);
}

} // namespace

PtzViewModel::PtzViewModel(application::ProjectManager& projectManager, ptz::PtzManager& manager,
                           core::SecretStore& secrets, QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_manager(manager), m_secrets(secrets),
      m_discovery(new ptz::OnvifDiscovery(this))
{
    connect(&m_projectManager, &application::ProjectManager::ptzCamerasChanged, this, [this]() {
        emit camerasChanged();
        emit selectionChanged();
    });
    connect(&m_projectManager, &application::ProjectManager::inputsChanged, this,
            &PtzViewModel::camerasChanged);
    connect(&m_manager, &ptz::PtzManager::selectedCameraChanged, this, &PtzViewModel::selectionChanged);
    connect(&m_manager, &ptz::PtzManager::selectedCameraChanged, this, &PtzViewModel::imageSettingsChanged);
    connect(&m_manager, &ptz::PtzManager::imageSettingsChanged, this, [this](const QUuid& cameraId) {
        if (cameraId == m_manager.selectedCamera()) {
            emit imageSettingsChanged();
        }
    });
    connect(&m_manager, &ptz::PtzManager::cameraStateChanged, this, &PtzViewModel::onCameraState);
    connect(&m_manager, &ptz::PtzManager::commandFailed, this,
            [this](const QUuid& cameraId, const QString& message) {
                const PtzCameraDefinition* camera = m_projectManager.findPtzCamera(cameraId);
                emit errorOccurred(camera ? tr("PTZ camera '%1': %2").arg(camera->name, message) : message,
                                  cameraId.toString(QUuid::WithoutBraces));
            });
    connect(m_discovery, &ptz::OnvifDiscovery::camerasChanged, this, &PtzViewModel::discoveryChanged);
    connect(m_discovery, &ptz::OnvifDiscovery::finished, this, &PtzViewModel::discoveryChanged);
}

PtzViewModel::~PtzViewModel() = default;

bool PtzViewModel::hasProject() const
{
    return m_projectManager.hasProject();
}

QVariantList PtzViewModel::cameras() const
{
    QVariantList list;
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        return list;
    }
    for (const PtzCameraDefinition& camera : project->ptzCameras) {
        const ptz::PtzAdapter* adapter = m_manager.adapter(camera.id);
        const application::InputDefinition* input =
            camera.inputId.isNull() ? nullptr : m_projectManager.findInput(camera.inputId);
        list.append(QVariantMap{
            {QStringLiteral("id"), camera.id.toString(QUuid::WithoutBraces)},
            {QStringLiteral("name"), camera.name},
            {QStringLiteral("address"), camera.address},
            {QStringLiteral("endpoint"), application::ptzCameraEndpoint(camera.address)},
            {QStringLiteral("label"), QStringLiteral("%1  —  %2").arg(camera.name, application::ptzCameraEndpoint(camera.address))},
            {QStringLiteral("username"), camera.username},
            {QStringLiteral("inputId"), input ? camera.inputId.toString(QUuid::WithoutBraces) : QString()},
            {QStringLiteral("inputName"), input ? input->name : QString()},
            {QStringLiteral("panTiltSpeed"), camera.panTiltSpeed},
            {QStringLiteral("zoomSpeed"), camera.zoomSpeed},
            {QStringLiteral("state"), adapter ? ptz::ptzConnectionStateName(adapter->state())
                                              : QStringLiteral("disconnected")},
            {QStringLiteral("error"), adapter ? adapter->error() : QString()}});
    }
    return list;
}

QString PtzViewModel::selectedId() const
{
    return m_manager.selectedCamera().isNull() ? QString()
                                               : m_manager.selectedCamera().toString(QUuid::WithoutBraces);
}

QVariantMap PtzViewModel::selected() const
{
    const QString id = selectedId();
    for (const QVariant& camera : cameras()) {
        if (camera.toMap().value(QStringLiteral("id")).toString() == id) {
            return camera.toMap();
        }
    }
    return {};
}

namespace {

QVariantList presetList(const ptz::PtzAdapter* adapter)
{
    QVariantList list;
    if (adapter) {
        for (const ptz::PtzPreset& preset : adapter->presets()) {
            list.append(QVariantMap{{QStringLiteral("token"), preset.token},
                                    {QStringLiteral("name"), preset.name.isEmpty() ? preset.token : preset.name}});
        }
    }
    return list;
}

} // namespace

QVariantList PtzViewModel::presets() const
{
    return presetList(m_manager.adapter(m_manager.selectedCamera()));
}

namespace {

bool connectedWith(const ptz::PtzAdapter* adapter, bool ptz::PtzCapabilities::*capability)
{
    return adapter && adapter->state() == ptz::PtzConnectionState::Connected &&
           adapter->capabilities().*capability;
}

} // namespace

bool PtzViewModel::canPanTilt() const
{
    return connectedWith(m_manager.adapter(m_manager.selectedCamera()), &ptz::PtzCapabilities::panTilt);
}

bool PtzViewModel::canZoom() const
{
    return connectedWith(m_manager.adapter(m_manager.selectedCamera()), &ptz::PtzCapabilities::zoom);
}

bool PtzViewModel::canFocus() const
{
    return connectedWith(m_manager.adapter(m_manager.selectedCamera()), &ptz::PtzCapabilities::focus);
}

bool PtzViewModel::canUsePresets() const
{
    return connectedWith(m_manager.adapter(m_manager.selectedCamera()), &ptz::PtzCapabilities::presets);
}

namespace {

QString choiceLabel(const QString& key, const QString& value)
{
    namespace k = ptz::image_settings;
    if (key == QLatin1String(k::kDayNight)) {
        if (value == QLatin1String("ON")) {
            return PtzViewModel::tr("Day (IR filter in)");
        }
        if (value == QLatin1String("OFF")) {
            return PtzViewModel::tr("Night (IR filter out)");
        }
    }
    if (value == QLatin1String("AUTO")) {
        return PtzViewModel::tr("Auto");
    }
    if (value == QLatin1String("MANUAL")) {
        return PtzViewModel::tr("Manual");
    }
    if (value == QLatin1String("ON")) {
        return PtzViewModel::tr("On");
    }
    if (value == QLatin1String("OFF")) {
        return PtzViewModel::tr("Off");
    }
    return value.left(1).toUpper() + value.mid(1).toLower(); // other modes as the camera names them
}

struct SettingText {
    const char* key;
    const char* group;
    const char* label;
};

// Groups and labels in the order shown.
const std::vector<SettingText>& settingTexts()
{
    namespace k = ptz::image_settings;
    static const std::vector<SettingText> texts{
        {k::kBrightness, QT_TRANSLATE_NOOP("PtzViewModel", "Image"), QT_TRANSLATE_NOOP("PtzViewModel", "Brightness")},
        {k::kContrast, QT_TRANSLATE_NOOP("PtzViewModel", "Image"), QT_TRANSLATE_NOOP("PtzViewModel", "Contrast")},
        {k::kSaturation, QT_TRANSLATE_NOOP("PtzViewModel", "Image"), QT_TRANSLATE_NOOP("PtzViewModel", "Saturation")},
        {k::kSharpness, QT_TRANSLATE_NOOP("PtzViewModel", "Image"), QT_TRANSLATE_NOOP("PtzViewModel", "Sharpness")},
        {k::kWhiteBalance, QT_TRANSLATE_NOOP("PtzViewModel", "White balance"), QT_TRANSLATE_NOOP("PtzViewModel", "Mode")},
        {k::kRedGain, QT_TRANSLATE_NOOP("PtzViewModel", "White balance"), QT_TRANSLATE_NOOP("PtzViewModel", "Red gain")},
        {k::kBlueGain, QT_TRANSLATE_NOOP("PtzViewModel", "White balance"), QT_TRANSLATE_NOOP("PtzViewModel", "Blue gain")},
        {k::kExposure, QT_TRANSLATE_NOOP("PtzViewModel", "Exposure"), QT_TRANSLATE_NOOP("PtzViewModel", "Mode")},
        {k::kExposureTime, QT_TRANSLATE_NOOP("PtzViewModel", "Exposure"), QT_TRANSLATE_NOOP("PtzViewModel", "Shutter")},
        {k::kGain, QT_TRANSLATE_NOOP("PtzViewModel", "Exposure"), QT_TRANSLATE_NOOP("PtzViewModel", "Gain")},
        {k::kIris, QT_TRANSLATE_NOOP("PtzViewModel", "Exposure"), QT_TRANSLATE_NOOP("PtzViewModel", "Iris")},
        {k::kBacklight, QT_TRANSLATE_NOOP("PtzViewModel", "Backlight"), QT_TRANSLATE_NOOP("PtzViewModel", "Compensation")},
        {k::kBacklightLevel, QT_TRANSLATE_NOOP("PtzViewModel", "Backlight"), QT_TRANSLATE_NOOP("PtzViewModel", "Level")},
        {k::kWideDynamicRange, QT_TRANSLATE_NOOP("PtzViewModel", "Wide dynamic range"), QT_TRANSLATE_NOOP("PtzViewModel", "WDR")},
        {k::kWideDynamicRangeLevel, QT_TRANSLATE_NOOP("PtzViewModel", "Wide dynamic range"), QT_TRANSLATE_NOOP("PtzViewModel", "Level")},
        {k::kDayNight, QT_TRANSLATE_NOOP("PtzViewModel", "Day / night"), QT_TRANSLATE_NOOP("PtzViewModel", "IR filter")},
    };
    return texts;
}

} // namespace

QVariantList PtzViewModel::imageSettings() const
{
    namespace k = ptz::image_settings;
    QVariantList list;
    const ptz::PtzAdapter* adapter = m_manager.adapter(m_manager.selectedCamera());
    if (!adapter || adapter->state() != ptz::PtzConnectionState::Connected) {
        return list;
    }
    const auto& settings = adapter->imageSettings();
    const auto choiceOf = [&](const char* key) {
        for (const ptz::PtzImageSetting& setting : settings) {
            if (setting.key == QLatin1String(key)) {
                return setting.choice;
            }
        }
        return QString();
    };
    // A setting that only counts in one mode of another: gains with manual white balance.
    const auto usedNow = [&](const QString& key) {
        if (key == QLatin1String(k::kRedGain) || key == QLatin1String(k::kBlueGain)) {
            return choiceOf(k::kWhiteBalance) != QLatin1String("AUTO");
        }
        if (key == QLatin1String(k::kExposureTime) || key == QLatin1String(k::kGain) ||
            key == QLatin1String(k::kIris)) {
            return choiceOf(k::kExposure) != QLatin1String("AUTO");
        }
        if (key == QLatin1String(k::kBacklightLevel)) {
            return choiceOf(k::kBacklight) != QLatin1String("OFF");
        }
        if (key == QLatin1String(k::kWideDynamicRangeLevel)) {
            return choiceOf(k::kWideDynamicRange) != QLatin1String("OFF");
        }
        return true;
    };
    for (const SettingText& text : settingTexts()) {
        const auto setting = std::find_if(settings.begin(), settings.end(), [&](const ptz::PtzImageSetting& s) {
            return s.key == QLatin1String(text.key);
        });
        if (setting == settings.end()) {
            continue;
        }
        QVariantMap item{{QStringLiteral("key"), setting->key},
                         {QStringLiteral("group"), tr(text.group)},
                         {QStringLiteral("label"), tr(text.label)},
                         {QStringLiteral("enabled"), usedNow(setting->key)}};
        if (setting->isChoice()) {
            QVariantList choices;
            for (const QString& choice : setting->choices) {
                choices.append(QVariantMap{{QStringLiteral("value"), choice},
                                           {QStringLiteral("label"), choiceLabel(setting->key, choice)}});
            }
            item.insert(QStringLiteral("kind"), QStringLiteral("choice"));
            item.insert(QStringLiteral("choices"), choices);
            item.insert(QStringLiteral("choice"), setting->choice);
        } else {
            const double span = setting->max - setting->min;
            item.insert(QStringLiteral("kind"), QStringLiteral("range"));
            item.insert(QStringLiteral("min"), setting->min);
            item.insert(QStringLiteral("max"), setting->max);
            item.insert(QStringLiteral("step"), span >= 20 ? 1.0 : span / 100.0);
            item.insert(QStringLiteral("value"), setting->value);
        }
        list.append(item);
    }
    return list;
}

bool PtzViewModel::autoFocus() const
{
    if (const ptz::PtzAdapter* adapter = m_manager.adapter(m_manager.selectedCamera())) {
        for (const ptz::PtzImageSetting& setting : adapter->imageSettings()) {
            if (setting.key == QLatin1String(ptz::image_settings::kFocus)) {
                return setting.choice != QLatin1String("MANUAL");
            }
        }
    }
    return true;
}

void PtzViewModel::setImageSetting(const QString& key, const QVariant& value)
{
    m_manager.setImageSetting(key, value);
}

void PtzViewModel::refreshImageSettings()
{
    m_manager.refreshImageSettings();
}

QVariantMap PtzViewModel::cameraForInput(const QString& inputId) const
{
    const QUuid cameraId = m_manager.cameraForInput(parseId(inputId));
    const PtzCameraDefinition* camera =
        cameraId.isNull() ? nullptr : m_projectManager.findPtzCamera(cameraId);
    if (!camera) {
        return {};
    }
    const ptz::PtzAdapter* adapter = m_manager.adapter(cameraId);
    return QVariantMap{
        {QStringLiteral("id"), cameraId.toString(QUuid::WithoutBraces)},
        {QStringLiteral("name"), camera->name},
        {QStringLiteral("state"), adapter ? ptz::ptzConnectionStateName(adapter->state())
                                          : QStringLiteral("disconnected")},
        {QStringLiteral("canPanTilt"), connectedWith(adapter, &ptz::PtzCapabilities::panTilt)},
        {QStringLiteral("canZoom"), connectedWith(adapter, &ptz::PtzCapabilities::zoom)},
        {QStringLiteral("canUsePresets"), connectedWith(adapter, &ptz::PtzCapabilities::presets)},
        {QStringLiteral("presets"), presetList(adapter)}};
}

void PtzViewModel::moveCamera(const QString& id, double pan, double tilt)
{
    m_manager.moveCamera(parseId(id), pan, tilt);
}

void PtzViewModel::zoomCamera(const QString& id, double direction)
{
    m_manager.zoomCamera(parseId(id), direction);
}

void PtzViewModel::stopCamera(const QString& id)
{
    m_manager.stopCamera(parseId(id));
}

void PtzViewModel::gotoPresetOn(const QString& id, const QString& token)
{
    m_manager.gotoPresetOn(parseId(id), token);
}

void PtzViewModel::homeCamera(const QString& id)
{
    m_manager.homeCamera(parseId(id));
}

bool PtzViewModel::selectForInput(const QString& inputId)
{
    const QUuid id = parseId(inputId);
    const auto& project = m_projectManager.currentProject();
    if (!project || id.isNull()) {
        return false;
    }
    for (const PtzCameraDefinition& camera : project->ptzCameras) {
        if (camera.inputId == id) {
            m_manager.selectCamera(camera.id);
            return true;
        }
    }
    return false;
}

bool PtzViewModel::followPreview() const
{
    return m_manager.followsPreview();
}

void PtzViewModel::setFollowPreview(bool follow)
{
    if (follow == m_manager.followsPreview()) {
        return;
    }
    m_manager.setFollowsPreview(follow);
    emit followPreviewChanged();
}

QVariantList PtzViewModel::videoInputs() const
{
    QVariantList list;
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        return list;
    }
    for (const application::InputDefinition& input : project->inputs) {
        if (application::hasVideo(input) && input.type != application::InputType::Replay) {
            list.append(QVariantMap{{QStringLiteral("id"), input.id.toString(QUuid::WithoutBraces)},
                                    {QStringLiteral("name"), input.name}});
        }
    }
    return list;
}

QVariantList PtzViewModel::discovered() const
{
    QVariantList list;
    for (const auto& camera : m_discovery->cameras()) {
        list.append(QVariantMap{{QStringLiteral("address"), camera.address},
                                {QStringLiteral("name"), camera.name},
                                {QStringLiteral("hardware"), camera.hardware}});
    }
    return list;
}

bool PtzViewModel::discovering() const
{
    return m_discovery->isRunning();
}

int PtzViewModel::minSpeed() const
{
    return application::kMinPtzSpeed;
}

int PtzViewModel::maxSpeed() const
{
    return application::kMaxPtzSpeed;
}

void PtzViewModel::selectCamera(const QString& id)
{
    m_manager.selectCamera(parseId(id));
}

void PtzViewModel::discover()
{
    m_discovery->start();
    emit discoveryChanged();
}

bool PtzViewModel::addCamera(const QString& name, const QString& address, const QString& username,
                             const QString& password, bool addVideoInput)
{
    PtzCameraDefinition camera;
    camera.id = QUuid::createUuid();
    camera.name = name.trimmed();
    camera.address = address.trimmed();
    camera.username = username.trimmed();
    if (auto valid = application::validatePtzCamera(camera); !valid) {
        emit errorOccurred(valid.error().userMessage(), QString());
        return false;
    }
    // The password is stored before the camera is added, so the first connection uses it.
    QPointer<PtzViewModel> self(this);
    m_secrets.writeSecret(application::ptzPasswordAccount(camera.id), password,
                          [self, camera, addVideoInput](core::Result<void> stored) {
                              if (!self) {
                                  return;
                              }
                              if (!stored) {
                                  emit self->errorOccurred(stored.error().userMessage(), QString());
                                  return;
                              }
                              if (addVideoInput) {
                                  self->m_pendingVideoInput = camera.id;
                              }
                              auto added = self->m_projectManager.addPtzCamera(camera);
                              if (!added) {
                                  self->m_pendingVideoInput = QUuid();
                                  emit self->errorOccurred(added.error().userMessage(), QString());
                                  return;
                              }
                              self->m_manager.selectCamera(camera.id);
                          });
    return true;
}

bool PtzViewModel::updateCamera(const QString& id, const QString& name, const QString& address,
                                const QString& username, const QString& password, bool clearPassword,
                                const QString& inputId, int panTiltSpeed, int zoomSpeed)
{
    const PtzCameraDefinition* existing = m_projectManager.findPtzCamera(parseId(id));
    if (!existing) {
        return false;
    }
    PtzCameraDefinition camera = *existing;
    camera.name = name;
    camera.address = address;
    camera.username = username;
    camera.inputId = parseId(inputId);
    camera.panTiltSpeed = panTiltSpeed;
    camera.zoomSpeed = zoomSpeed;
    if (auto updated = m_projectManager.updatePtzCamera(camera); !updated) {
        emit errorOccurred(updated.error().userMessage(), QString());
        return false;
    }
    if (!password.isEmpty() || clearPassword) {
        m_manager.setPassword(camera.id, clearPassword ? QString() : password,
                              [self = QPointer<PtzViewModel>(this)](core::Result<void> result) {
                                  if (self && !result) {
                                      emit self->errorOccurred(result.error().userMessage(), QString());
                                  }
                              });
    }
    return true;
}

bool PtzViewModel::setSpeeds(const QString& id, int panTiltSpeed, int zoomSpeed)
{
    const PtzCameraDefinition* existing = m_projectManager.findPtzCamera(parseId(id));
    if (!existing) {
        return false;
    }
    PtzCameraDefinition camera = *existing;
    camera.panTiltSpeed = panTiltSpeed;
    camera.zoomSpeed = zoomSpeed;
    if (auto updated = m_projectManager.updatePtzCamera(camera); !updated) {
        emit errorOccurred(updated.error().userMessage(), QString());
        return false;
    }
    return true;
}

bool PtzViewModel::removeCamera(const QString& id)
{
    const QUuid cameraId = parseId(id);
    if (auto removed = m_projectManager.removePtzCamera(cameraId); !removed) {
        emit errorOccurred(removed.error().userMessage(), QString());
        return false;
    }
    // The stored password stays: the removal is only final once the project is saved, and
    // reopening the unsaved project must still find it.
    if (m_pendingVideoInput == cameraId) {
        m_pendingVideoInput = QUuid();
    }
    return true;
}

void PtzViewModel::reconnect(const QString& id)
{
    m_manager.reconnect(parseId(id));
}

void PtzViewModel::onCameraState(const QUuid& cameraId)
{
    emit camerasChanged();
    if (cameraId == m_manager.selectedCamera()) {
        emit selectionChanged();
    }
    if (cameraId != m_pendingVideoInput) {
        return;
    }
    const ptz::PtzAdapter* adapter = m_manager.adapter(cameraId);
    if (!adapter) {
        return;
    }
    if (adapter->state() == ptz::PtzConnectionState::Connected) {
        m_pendingVideoInput = QUuid();
        if (adapter->streamUrl().isEmpty()) {
            emit errorOccurred(tr("The camera did not report a video stream address. Add its video "
                                  "as an IP camera input with the RTSP address from its manual."), QString());
            return;
        }
        addVideoInputFor(cameraId);
    } else if (adapter->state() == ptz::PtzConnectionState::Error) {
        m_pendingVideoInput = QUuid(); // the error itself is reported by commandFailed
    }
}

QString PtzViewModel::uniqueInputName(const QString& base) const
{
    const auto& project = m_projectManager.currentProject();
    const auto taken = [&](const QString& candidate) {
        if (!project) {
            return false;
        }
        for (const application::InputDefinition& input : project->inputs) {
            if (input.name.compare(candidate, Qt::CaseInsensitive) == 0) {
                return true;
            }
        }
        return false;
    };
    if (!taken(base)) {
        return base;
    }
    for (int n = 2;; ++n) {
        const QString candidate = QStringLiteral("%1 %2").arg(base).arg(n);
        if (!taken(candidate)) {
            return candidate;
        }
    }
}

void PtzViewModel::addVideoInputFor(const QUuid& cameraId)
{
    const PtzCameraDefinition* camera = m_projectManager.findPtzCamera(cameraId);
    const ptz::PtzAdapter* adapter = m_manager.adapter(cameraId);
    if (!camera || !adapter) {
        return;
    }
    application::InputDefinition input = application::makeInputDefinition(
        application::InputType::IpCamera, uniqueInputName(camera->name),
        QJsonObject{{QLatin1String(keys::kUrl), adapter->streamUrl()},
                    {QLatin1String(keys::kUsername), camera->username}});
    // The input uses the camera's password: copy it to the input's account first, so the
    // first start of the input finds it.
    QPointer<PtzViewModel> self(this);
    m_secrets.readSecret(application::ptzPasswordAccount(cameraId), [self, cameraId, input](core::Result<QString> password) {
        if (!self || !password) {
            if (self) {
                emit self->errorOccurred(password.error().userMessage(), QString());
            }
            return;
        }
        self->m_secrets.writeSecret(
            application::inputPasswordAccount(input.id), password.value(),
            [self, cameraId, input](core::Result<void> stored) {
                if (!self) {
                    return;
                }
                if (!stored) {
                    emit self->errorOccurred(stored.error().userMessage(), QString());
                    return;
                }
                auto added = self->m_projectManager.addInput(input);
                if (!added) {
                    emit self->errorOccurred(added.error().userMessage(), QString());
                    return;
                }
                if (const PtzCameraDefinition* current = self->m_projectManager.findPtzCamera(cameraId)) {
                    PtzCameraDefinition linked = *current;
                    linked.inputId = added.value().id;
                    if (auto updated = self->m_projectManager.updatePtzCamera(linked); !updated) {
                        emit self->errorOccurred(updated.error().userMessage(), QString());
                    }
                }
            });
    });
}

void PtzViewModel::move(double pan, double tilt)
{
    m_manager.move(pan, tilt);
}

void PtzViewModel::zoom(double direction)
{
    m_manager.zoom(direction);
}

void PtzViewModel::stop()
{
    m_manager.stop();
}

void PtzViewModel::focus(double direction)
{
    m_manager.focus(direction);
}

void PtzViewModel::setAutoFocus(bool enabled)
{
    m_manager.setAutoFocus(enabled);
}

void PtzViewModel::gotoPreset(const QString& token)
{
    m_manager.gotoPreset(token);
}

void PtzViewModel::gotoPresetAt(int index)
{
    const ptz::PtzAdapter* adapter = m_manager.adapter(m_manager.selectedCamera());
    if (!adapter || index < 0 || index >= static_cast<int>(adapter->presets().size())) {
        return;
    }
    m_manager.gotoPreset(adapter->presets()[static_cast<std::size_t>(index)].token);
}

void PtzViewModel::savePreset(const QString& token, const QString& name)
{
    m_manager.savePreset(token, name);
}

void PtzViewModel::home()
{
    m_manager.home();
}

} // namespace fusion::ui
