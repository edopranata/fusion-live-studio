#include "input_list_model.h"

#include "clip_controls.h"

#include "application/project_manager.h"
#include "application/playlist.h"
#include "application/slideshow.h"
#include "application/text_input.h"
#include "core/logging.h"
#include "core/secret_store.h"
#include "gstreamer/camera_sound.h"
#include "gstreamer/device_in_use.h"
#include "gstreamer/device_monitor.h"
#include "gstreamer/gst_ndi.h"
#include "gstreamer/webrtc_guest.h"
#include "gstreamer/window_capture.h"
#include "guest/guest_link.h"
#include "guest/guest_server.h"
#include "inputs/input_manager.h"
#include "inputs/input_source.h"
#include "inputs/page_keys.h"
#include "slideshow/slide_thumbnails.h"
#include "switcher/switcher.h"

#include <QCollator>
#include <QDesktopServices>
#include <QDir>
#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <QVideoSink>

#include <algorithm>
#include <optional>

namespace fusion::ui {

using application::InputDefinition;
using application::InputType;
namespace keys = application::input_settings;

namespace {

QString typeLabel(InputType type)
{
    switch (type) {
    case InputType::TestPattern:
        return QObject::tr("Test Pattern");
    case InputType::Camera:
        return QObject::tr("Camera");
    case InputType::VideoFile:
        return QObject::tr("Video");
    case InputType::Image:
        return QObject::tr("Image");
    case InputType::AudioDevice:
        return QObject::tr("Audio");
    case InputType::Replay:
        return QObject::tr("Replay");
    case InputType::Ndi:
        return QObject::tr("NDI");
    case InputType::IpCamera:
        return QObject::tr("IP Camera");
    case InputType::Browser:
        return QObject::tr("Browser");
    case InputType::Text:
        return QObject::tr("Text");
    case InputType::Window:
        return QObject::tr("Window");
    case InputType::Document:
        return QObject::tr("PDF");
    case InputType::Slideshow:
        return QObject::tr("Slideshow");
    case InputType::Playlist:
        return QObject::tr("Playlist");
    case InputType::Visualizer:
        return QObject::tr("Audio Visualizer");
    case InputType::RemoteGuest:
        return QObject::tr("Remote Guest");
    }
    return {};
}

QUuid parseId(const QString& text)
{
    return QUuid::fromString(text);
}

QString idText(const QUuid& id)
{
    return id.toString(QUuid::WithoutBraces);
}

QString localPath(const QUrl& url)
{
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

} // namespace

InputListModel::InputListModel(application::ProjectManager& projectManager,
                               inputs::InputManager& inputManager, switcher::Switcher& switcher,
                               media::DeviceMonitor* cameraMonitor,
                               media::DeviceMonitor* audioMonitor, QObject* parent)
    : QAbstractListModel(parent), m_projectManager(projectManager), m_inputManager(inputManager),
      m_switcher(switcher), m_cameraMonitor(cameraMonitor), m_audioMonitor(audioMonitor)
{
    connect(&m_switcher, &switcher::Switcher::previewChanged, this, &InputListModel::onTallyChanged);
    connect(&m_switcher, &switcher::Switcher::programChanged, this, &InputListModel::onTallyChanged);
    connect(&m_switcher, &switcher::Switcher::layersChanged, this, [this]() {
        onTallyChanged();
        emit layersChanged();
    });
    connect(&m_switcher, &switcher::Switcher::savedLayersChanged, this,
            &InputListModel::savedLayersChanged);
    connect(&m_projectManager, &application::ProjectManager::inputsChanged, this,
            &InputListModel::onInputsChanged);
    connect(&m_inputManager, &inputs::InputManager::sourceReplaced, this,
            &InputListModel::onSourceReplaced);
    connect(&m_inputManager, &inputs::InputManager::sourceStatusChanged, this,
            &InputListModel::onSourceStatusChanged);
    connect(&m_inputManager, &inputs::InputManager::sourcePlaybackChanged, this,
            &InputListModel::onSourcePlaybackChanged);
    connect(&m_switcher, &switcher::Switcher::heldChanged, this, &InputListModel::onHeldChanged);
    connect(&m_projectManager, &application::ProjectManager::inputGroupsChanged, this, [this]() {
        emit groupsChanged();
        if (!m_ids.isEmpty()) {
            emit dataChanged(index(0), index(static_cast<int>(m_ids.size()) - 1), {GroupsRole});
        }
    });
    connect(&m_projectManager, &application::ProjectManager::ptzCamerasChanged, this, [this]() {
        if (!m_ids.isEmpty()) {
            emit dataChanged(index(0), index(static_cast<int>(m_ids.size()) - 1), {HasPtzRole});
        }
    });
    // Mute is shown on clip tiles.
    connect(&m_projectManager, &application::ProjectManager::audioChanged, this, [this]() {
        if (!m_ids.isEmpty()) {
            emit dataChanged(index(0), index(static_cast<int>(m_ids.size()) - 1), {AudioMutedRole});
        }
    });
    if (m_cameraMonitor) {
        connect(m_cameraMonitor, &media::DeviceMonitor::devicesChanged, this,
                &InputListModel::cameraDevicesChanged);
    }
    if (m_audioMonitor) {
        connect(m_audioMonitor, &media::DeviceMonitor::devicesChanged, this,
                &InputListModel::audioDevicesChanged);
        // Cameras show whether they have sound (their audio input).
        connect(m_audioMonitor, &media::DeviceMonitor::devicesChanged, this,
                &InputListModel::cameraDevicesChanged);
    }
    onInputsChanged();
}

int InputListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_ids.size());
}

QVariant InputListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_ids.size()) {
        return {};
    }
    const QUuid id = m_ids.at(index.row());
    const InputDefinition* input = m_projectManager.findInput(id);
    if (!input) {
        return {};
    }
    const inputs::InputSource* source = m_inputManager.source(id);

    switch (role) {
    case InputIdRole:
        return idText(id);
    case NameRole:
        return input->name;
    case TypeRole:
        return application::inputTypeName(input->type);
    case TypeLabelRole:
        return input->type == InputType::Document &&
                       application::isPresentationFile(input->settings.value(QLatin1String(keys::kFilePath)).toString())
                   ? tr("PowerPoint")
                   : typeLabel(input->type);
    case StatusRole:
        if (!input->enabled) {
            return QStringLiteral("disabled");
        }
        return source ? inputs::inputStatusName(source->status()) : QStringLiteral("stopped");
    case StatusMessageRole:
        return source ? source->statusMessage() : QString();
    case EnabledRole:
        return input->enabled;
    case IsPreviewRole:
        return id == m_switcher.preview();
    case IsProgramRole:
        return id == m_switcher.program() || m_switcher.layerOf(id) > 0;
    case LayerRole:
        return m_switcher.layerOf(id);
    case FrozenRole:
        return m_switcher.isHeld(id);
    case MiniRole:
        return input->settings.value(QLatin1String(keys::kMini)).toBool(false);
    case GroupsRole: {
        QStringList groups;
        for (const application::InputGroup& group : m_projectManager.currentProject()->inputGroups) {
            if (std::find(group.inputIds.begin(), group.inputIds.end(), id) != group.inputIds.end()) {
                groups.append(idText(group.id));
            }
        }
        return groups;
    }
    case HasPtzRole: {
        const auto& cameras = m_projectManager.currentProject()->ptzCameras;
        return std::any_of(cameras.begin(), cameras.end(),
                           [&](const application::PtzCameraDefinition& camera) { return camera.inputId == id; });
    }
    case ShortcutRole:
        return index.row() < 9 ? QString::number(index.row() + 1) : QString();
    case HasVideoRole:
        return application::hasVideo(*input);
    case HasAudioRole:
        return application::hasAudio(*input);
    case ToneRole:
        return input->type == InputType::TestPattern && application::hasAudio(*input);
    case HasPlaybackRole:
        return application::hasPlayback(*input);
    case PlayingRole:
        return source && source->playback().playing;
    case EndedRole:
        return source && source->playback().ended;
    case PositionMsRole:
        return source ? static_cast<double>(source->playback().positionMs) : 0.0;
    case DurationMsRole:
        return source ? static_cast<double>(source->playback().durationMs) : 0.0;
    case LoopRole:
        return application::loops(*input);
    case AutoPlayRole:
        return application::autoPlays(*input);
    case AutoPauseRole:
        return application::autoPauses(*input);
    case AudioMutedRole:
        return input->audio.muted;
    case PageRole:
        if (input->type == InputType::Document) {
            return clip::shownPage(*input, source);
        }
        return (input->type == InputType::Slideshow || input->type == InputType::Playlist) && source
                   ? source->playback().page
                   : 0;
    case PageCountRole:
        return source ? source->playback().pageCount : 0;
    case TrackTitleRole:
        return input->type == InputType::Playlist && source ? source->playback().title : QString();
    default:
        return {};
    }
}

QHash<int, QByteArray> InputListModel::roleNames() const
{
    return {
        {InputIdRole, "inputId"},
        {NameRole, "name"},
        {TypeRole, "type"},
        {TypeLabelRole, "typeLabel"},
        {StatusRole, "status"},
        {StatusMessageRole, "statusMessage"},
        {EnabledRole, "enabled"},
        {IsPreviewRole, "isPreview"},
        {IsProgramRole, "isProgram"},
        {LayerRole, "programLayer"},
        {FrozenRole, "frozen"},
        {MiniRole, "mini"},
        {GroupsRole, "groups"},
        {HasPtzRole, "hasPtz"},
        {ShortcutRole, "shortcut"},
        {HasVideoRole, "hasVideo"},
        {HasAudioRole, "hasAudio"},
        {ToneRole, "tone"},
        {HasPlaybackRole, "hasPlayback"},
        {PlayingRole, "playing"},
        {EndedRole, "ended"},
        {PositionMsRole, "positionMs"},
        {DurationMsRole, "durationMs"},
        {LoopRole, "loop"},
        {AutoPlayRole, "autoPlay"},
        {AutoPauseRole, "autoPause"},
        {AudioMutedRole, "audioMuted"},
        {PageRole, "page"},
        {PageCountRole, "pageCount"},
        {TrackTitleRole, "trackTitle"},
    };
}

namespace {

QVariantList deviceList(const media::DeviceMonitor* monitor)
{
    QVariantList devices;
    if (!monitor) {
        return devices;
    }
    for (const media::MediaDevice& device : monitor->devices()) {
        devices.append(QVariantMap{{QStringLiteral("id"), device.id},
                                   {QStringLiteral("name"), device.displayName}});
    }
    return devices;
}

} // namespace

QVariantList InputListModel::cameraDevices() const
{
    QVariantList cameras;
    if (!m_cameraMonitor) {
        return cameras;
    }
    const QList<media::MediaDevice> audioInputs = m_audioMonitor ? m_audioMonitor->devices() : QList<media::MediaDevice>{};
    for (const media::MediaDevice& camera : m_cameraMonitor->devices()) {
        const std::optional<media::MediaDevice> sound = media::audioOfCamera(camera, audioInputs);
        cameras.append(QVariantMap{{QStringLiteral("id"), camera.id},
                                   {QStringLiteral("name"), camera.displayName},
                                   {QStringLiteral("sound"), sound ? sound->displayName : QString()},
                                   {QStringLiteral("soundId"), sound ? sound->id : QString()}});
    }
    return cameras;
}

QVariantList InputListModel::audioDevices() const
{
    return deviceList(m_audioMonitor);
}

QVariantList InputListModel::ndiSources() const
{
    return m_ndiMonitor && m_ndiMonitor->isStarted() ? deviceList(m_ndiMonitor) : QVariantList{};
}

void InputListModel::setNdiMonitor(media::DeviceMonitor* monitor)
{
    m_ndiMonitor = monitor;
    if (m_ndiMonitor) {
        connect(m_ndiMonitor, &media::DeviceMonitor::devicesChanged, this, &InputListModel::ndiSourcesChanged);
    }
}

void InputListModel::discoverNdiSources()
{
    if (!m_ndiMonitor || m_ndiMonitor->isStarted()) {
        return;
    }
    if (auto started = m_ndiMonitor->start(); !started) {
        const core::Error& error = started.error();
        m_ndiStatus = error.recoverySuggestion.isEmpty() ? error.userMessage()
                                                          : error.description + QLatin1Char(' ') + error.recoverySuggestion;
        m_ndiRuntimeMissing = media::ndiRuntimeMissing();
    } else {
        m_ndiStatus.clear();
        m_ndiRuntimeMissing = false;
    }
    emit ndiSourcesChanged();
}

void InputListModel::getNdiRuntime()
{
    const QUrl url(media::ndiRuntimeDownloadUrl());
    qCInfo(lcUi).noquote() << "Opening the NDI runtime download" << url.toString();
    if (!QDesktopServices::openUrl(url)) {
        report(false, tr("Could not open %1 in the browser.").arg(url.toString()));
    }
}

bool InputListModel::addNdi(const QString& sourceName)
{
    return addInput(static_cast<int>(InputType::Ndi), sourceName,
                    QJsonObject{{QLatin1String(keys::kNdiName), sourceName}});
}

bool InputListModel::addIpCamera(const QString& name, const QString& url, const QString& username,
                                 const QString& password)
{
    application::InputDefinition input = application::makeInputDefinition(
        InputType::IpCamera, uniqueName(name.trimmed().isEmpty() ? tr("IP Camera") : name.trimmed()),
        QJsonObject{{QLatin1String(keys::kUrl), url.trimmed()},
                    {QLatin1String(keys::kUsername), username.trimmed()}});
    if (auto valid = application::validateInputDefinition(input); !valid) {
        return report(false, valid.error().userMessage());
    }
    if (!m_secrets) {
        auto added = m_projectManager.addInput(input);
        return report(static_cast<bool>(added), added ? QString() : added.error().userMessage());
    }
    // Stored first, so the input's first start finds the password.
    QPointer<InputListModel> self(this);
    m_secrets->writeSecret(application::inputPasswordAccount(input.id), password,
                           [self, input](core::Result<void> stored) {
                               if (!self) {
                                   return;
                               }
                               if (!stored) {
                                   self->report(false, stored.error().userMessage());
                                   return;
                               }
                               auto added = self->m_projectManager.addInput(input);
                               self->report(static_cast<bool>(added),
                                            added ? QString() : added.error().userMessage());
                           });
    return true;
}

QVariantMap InputListModel::ipCameraSettings(const QString& inputId) const
{
    const InputDefinition* input = m_projectManager.findInput(parseId(inputId));
    const QJsonObject s = input && input->type == InputType::IpCamera ? input->settings : QJsonObject{};
    return {
        {QStringLiteral("name"), input ? input->name : QString()},
        {QStringLiteral("url"), s.value(QLatin1String(keys::kUrl)).toString()},
        {QStringLiteral("username"), s.value(QLatin1String(keys::kUsername)).toString()},
    };
}

bool InputListModel::saveIpCamera(const QString& inputId, const QVariantMap& values)
{
    const InputDefinition* input = m_projectManager.findInput(parseId(inputId));
    if (!input || input->type != InputType::IpCamera) {
        return report(false, tr("The input no longer exists."));
    }
    InputDefinition changed = *input;
    const QString name = values.value(QStringLiteral("name")).toString().trimmed();
    changed.name = name.isEmpty() ? changed.name : name;
    changed.settings.insert(QLatin1String(keys::kUrl), values.value(QStringLiteral("url")).toString().trimmed());
    changed.settings.insert(QLatin1String(keys::kUsername), values.value(QStringLiteral("username")).toString().trimmed());
    if (auto valid = application::validateInputDefinition(changed); !valid) {
        return report(false, valid.error().userMessage());
    }
    const QString password = values.value(QStringLiteral("password")).toString();
    if (password.isEmpty() || !m_secrets) {
        const auto result = m_projectManager.updateInput(changed);
        return report(static_cast<bool>(result), result ? QString() : result.error().userMessage());
    }
    // The password first: a restart for a changed address then finds the new one. With
    // the same address and user the camera is reconnected to use it.
    const bool restarts = changed.settings != input->settings;
    QPointer<InputListModel> self(this);
    m_secrets->writeSecret(application::inputPasswordAccount(changed.id), password,
                           [self, changed, restarts](core::Result<void> stored) {
                               if (!self) {
                                   return;
                               }
                               if (!stored) {
                                   self->report(false, stored.error().userMessage());
                                   return;
                               }
                               const auto result = self->m_projectManager.updateInput(changed);
                               if (result && !restarts) {
                                   self->m_inputManager.reconnect(changed.id);
                               }
                               self->report(static_cast<bool>(result),
                                            result ? QString() : result.error().userMessage());
                           });
    return true;
}

QVariantMap InputListModel::browserSettings(const QString& inputId) const
{
    const InputDefinition* input = m_projectManager.findInput(parseId(inputId));
    const QJsonObject s = input && input->type == InputType::Browser ? input->settings : QJsonObject{};
    return {
        {QStringLiteral("name"), input ? input->name : tr("Browser")},
        {QStringLiteral("url"), s.value(QLatin1String(keys::kUrl)).toString()},
        {QStringLiteral("width"), s.value(QLatin1String(keys::kPageWidth)).toInt(0)},
        {QStringLiteral("height"), s.value(QLatin1String(keys::kPageHeight)).toInt(0)},
        {QStringLiteral("fps"), s.value(QLatin1String(keys::kPageFps)).toInt(application::kDefaultPageFps)},
        {QStringLiteral("transparent"), s.value(QLatin1String(keys::kTransparent)).toBool(false)},
        {QStringLiteral("css"), s.value(QLatin1String(keys::kCustomCss)).toString()},
        {QStringLiteral("sound"), s.value(QLatin1String(keys::kPageAudio)).toBool(false)},
    };
}

bool InputListModel::saveBrowser(const QString& inputId, const QVariantMap& values)
{
    QString address = values.value(QStringLiteral("url")).toString().trimmed();
    if (QDir::isAbsolutePath(address)) {
        address = QUrl::fromLocalFile(address).toString(QUrl::FullyEncoded);
    } else if (!address.isEmpty() && !address.contains(QStringLiteral("://"))) {
        address.prepend(QStringLiteral("https://"));
    }
    const QJsonObject settings{
        {QLatin1String(keys::kUrl), address},
        {QLatin1String(keys::kPageWidth), values.value(QStringLiteral("width")).toInt()},
        {QLatin1String(keys::kPageHeight), values.value(QStringLiteral("height")).toInt()},
        {QLatin1String(keys::kPageFps), values.value(QStringLiteral("fps"), application::kDefaultPageFps).toInt()},
        {QLatin1String(keys::kTransparent), values.value(QStringLiteral("transparent"), false).toBool()},
        {QLatin1String(keys::kCustomCss), values.value(QStringLiteral("css")).toString()},
        {QLatin1String(keys::kPageAudio), values.value(QStringLiteral("sound"), false).toBool()},
    };
    const QString name = values.value(QStringLiteral("name")).toString().trimmed();
    if (inputId.isEmpty()) {
        return addInput(static_cast<int>(InputType::Browser), name.isEmpty() ? tr("Browser") : name, settings);
    }
    return changeInput(inputId, InputType::Browser, name, settings);
}

// An empty name keeps the present one; other options (layer position) stay.
bool InputListModel::changeInput(const QString& inputId, InputType type, const QString& name, const QJsonObject& settings)
{
    const InputDefinition* input = m_projectManager.findInput(parseId(inputId));
    if (!input || input->type != type) {
        return report(false, tr("The input no longer exists."));
    }
    InputDefinition changed = *input;
    changed.name = name.isEmpty() ? changed.name : name;
    for (auto it = settings.begin(); it != settings.end(); ++it) {
        changed.settings.insert(it.key(), it.value());
    }
    const auto result = m_projectManager.updateInput(changed);
    return report(static_cast<bool>(result), result ? QString() : result.error().userMessage());
}

void InputListModel::refreshWindows()
{
    if (!m_windowSystem) {
        return;
    }
    m_windowSystem->listWindows([self = QPointer<InputListModel>(this)](core::Result<QList<media::CapturableWindow>> found) {
        if (!self) {
            return;
        }
        self->m_windows.clear();
        self->m_windowStatus.clear();
        if (!found) {
            const core::Error& error = found.error();
            self->m_windowStatus = (error.description + QLatin1Char(' ') + error.recoverySuggestion).trimmed();
        } else {
            QList<media::CapturableWindow> windows = found.value();
            std::stable_sort(windows.begin(), windows.end(), [](const auto& a, const auto& b) {
                return QString::localeAwareCompare(a.appName, b.appName) < 0;
            });
            for (const media::CapturableWindow& window : std::as_const(windows)) {
                self->m_windows.append(QVariantMap{
                    {QStringLiteral("app"), window.app},
                    {QStringLiteral("appName"), window.appName},
                    {QStringLiteral("title"), window.title},
                    {QStringLiteral("size"), QStringLiteral("%1 × %2").arg(window.size.width()).arg(window.size.height())}});
            }
            if (windows.isEmpty()) {
                self->m_windowStatus = tr("No open windows found.");
            }
        }
        emit self->windowsChanged();
    });
}

QVariantMap InputListModel::windowSettings(const QString& inputId) const
{
    const InputDefinition* input = m_projectManager.findInput(parseId(inputId));
    const QJsonObject s = input && input->type == InputType::Window ? input->settings : QJsonObject{};
    return {
        {QStringLiteral("name"), input ? input->name : QString()},
        {QStringLiteral("app"), s.value(QLatin1String(keys::kWindowApp)).toString()},
        {QStringLiteral("title"), s.value(QLatin1String(keys::kWindowTitle)).toString()},
        {QStringLiteral("sound"), s.value(QLatin1String(keys::kWindowAudio)).toBool(true)},
        {QStringLiteral("cursor"), s.value(QLatin1String(keys::kWindowCursor)).toBool(false)},
    };
}

bool InputListModel::saveWindow(const QString& inputId, const QVariantMap& values)
{
    const QJsonObject settings{
        {QLatin1String(keys::kWindowApp), values.value(QStringLiteral("app")).toString()},
        {QLatin1String(keys::kWindowTitle), values.value(QStringLiteral("title")).toString()},
        {QLatin1String(keys::kWindowAudio), values.value(QStringLiteral("sound"), true).toBool()},
        {QLatin1String(keys::kWindowCursor), values.value(QStringLiteral("cursor"), false).toBool()},
    };
    const QString name = values.value(QStringLiteral("name")).toString().trimmed();
    if (inputId.isEmpty()) {
        return addInput(static_cast<int>(InputType::Window), name.isEmpty() ? tr("Window") : name, settings);
    }
    return changeInput(inputId, InputType::Window, name, settings);
}

QString InputListModel::addText(const QString& kind)
{
    static const QHash<QString, QString> kNames = {
        {QStringLiteral("ticker"), tr("Ticker")},       {QStringLiteral("highlight"), tr("Highlight")},
        {QStringLiteral("lower_third"), tr("Lower Third")}, {QStringLiteral("plain"), tr("Text")},
        {QStringLiteral("timer"), tr("Timer")},         {QStringLiteral("countdown"), tr("Countdown")},
        {QStringLiteral("clock"), tr("Clock")},         {QStringLiteral("credits"), tr("Credits")},
    };
    const InputDefinition input = application::makeInputDefinition(
        InputType::Text, uniqueName(kNames.value(kind, tr("Text"))), application::defaultTextSettings(kind));
    const auto added = m_projectManager.addInput(input);
    report(static_cast<bool>(added), added ? QString() : added.error().userMessage());
    return added ? idText(added.value().id) : QString();
}

QVariantMap InputListModel::textSettings(const QString& inputId) const
{
    const InputDefinition* input = m_projectManager.findInput(parseId(inputId));
    return input && input->type == InputType::Text ? application::textSettings(*input).toVariantMap() : QVariantMap{};
}

bool InputListModel::saveText(const QString& inputId, const QVariantMap& values)
{
    const InputDefinition* input = m_projectManager.findInput(parseId(inputId));
    if (!input || input->type != InputType::Text) {
        return report(false, tr("The input no longer exists."));
    }
    if (application::isTextFromNewerVersion(*input)) {
        // Saving would turn it into another kind: it stays as the newer version made it.
        return report(false, tr("This text input was made with a newer version of Fusion Live Studio. Update the application to edit it."));
    }
    InputDefinition changed = *input;
    for (auto it = values.begin(); it != values.end(); ++it) {
        changed.settings.insert(it.key(), QJsonValue::fromVariant(it.value()));
    }
    // Stored as checked, so the file never keeps a value the picture does not show.
    const QJsonObject checked = application::textSettings(changed);
    for (auto it = checked.begin(); it != checked.end(); ++it) {
        changed.settings.insert(it.key(), it.value());
    }
    if (changed == *input) {
        return true;
    }
    const auto result = m_projectManager.updateInput(changed);
    return report(static_cast<bool>(result), result ? QString() : result.error().userMessage());
}

QRectF InputListModel::textBox(const QString& inputId) const
{
    const inputs::InputSource* s = source(inputId);
    return s ? s->contentBox() : QRectF();
}

void InputListModel::textCommand(const QString& inputId, const QString& command)
{
    using Command = inputs::InputSource::TextCommand;
    static const QHash<QString, Command> kCommands = {
        {QStringLiteral("start"), Command::Start}, {QStringLiteral("pause"), Command::Pause},
        {QStringLiteral("reset"), Command::Reset}, {QStringLiteral("show"), Command::Show},
        {QStringLiteral("hide"), Command::Hide},
    };
    inputs::InputSource* s = source(inputId);
    const auto it = kCommands.find(command);
    if (s && it != kCommands.end()) {
        s->textCommand(*it);
    }
}

bool InputListModel::isOnAir(const QString& inputId) const
{
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        return false;
    }
    if (m_switcher.layerOf(parseId(inputId)) > 0) {
        return true;
    }
    const std::vector<QUuid> onAir = application::onAirInputs(*project, m_switcher.program());
    return std::find(onAir.begin(), onAir.end(), parseId(inputId)) != onAir.end();
}

int InputListModel::layersInUse() const
{
    return static_cast<int>(m_switcher.layerInputs().size());
}

void InputListModel::toggleLayer(const QString& inputId, int layer)
{
    m_switcher.toggleLayer(layer, parseId(inputId));
}

void InputListModel::clearLayers()
{
    m_switcher.clearLayers();
}

void InputListModel::restoreLayers()
{
    m_switcher.restoreLayers();
}

bool InputListModel::canRestoreLayers() const
{
    return m_switcher.canRestoreLayers();
}

int InputListModel::savedLayerCount() const
{
    return m_switcher.savedLayerCount();
}

QString InputListModel::layerInputName(int layer) const
{
    for (const QUuid& id : m_switcher.layerInputs()) {
        const InputDefinition* input = m_switcher.layerOf(id) == layer ? m_projectManager.findInput(id) : nullptr;
        if (input) {
            return input->name;
        }
    }
    return {};
}

QString InputListModel::layerPosition(const QString& inputId) const
{
    const InputDefinition* input = m_projectManager.findInput(parseId(inputId));
    return input ? application::layerPositionName(application::layerPosition(*input)) : QString();
}

bool InputListModel::setLayerPosition(const QString& inputId, const QString& position)
{
    const InputDefinition* input = m_projectManager.findInput(parseId(inputId));
    if (!input || !application::layerPositionFromName(position)) {
        return false;
    }
    InputDefinition changed = *input;
    changed.settings.insert(QLatin1String(keys::kLayerPosition), position);
    const auto result = m_projectManager.updateInput(changed);
    return report(static_cast<bool>(result), result ? QString() : result.error().userMessage());
}

QVariantList InputListModel::soundPictures() const
{
    QVariantList list;
    for (const auto picture : application::soundPictures()) {
        QString text;
        switch (picture) {
        case application::SoundPicture::LedBars: text = tr("LED Bars"); break;
        case application::SoundPicture::Bars: text = tr("Bars"); break;
        case application::SoundPicture::MirrorBars: text = tr("Mirror Bars"); break;
        case application::SoundPicture::Circle: text = tr("Circle"); break;
        case application::SoundPicture::Dots: text = tr("Dots"); break;
        case application::SoundPicture::NeonWaves: text = tr("Neon Waves"); break;
        case application::SoundPicture::Waves: text = tr("Waves"); break;
        }
        list.append(QVariantMap{{QStringLiteral("value"), application::soundPictureName(picture)},
                                {QStringLiteral("text"), text}});
    }
    return list;
}

QString InputListModel::soundPicture(const QString& inputId) const
{
    const InputDefinition* input = m_projectManager.findInput(parseId(inputId));
    return input && application::showsSoundPicture(*input)
               ? application::soundPictureName(application::soundPicture(*input))
               : QString();
}

bool InputListModel::setSoundPicture(const QString& inputId, const QString& name)
{
    const InputDefinition* input = m_projectManager.findInput(parseId(inputId));
    if (!input || !application::showsSoundPicture(*input) || !application::soundPictureFromName(name)) {
        return false;
    }
    InputDefinition changed = *input;
    changed.settings.insert(QLatin1String(keys::kSoundPicture), name);
    const auto result = m_projectManager.updateInput(changed);
    return report(static_cast<bool>(result), result ? QString() : result.error().userMessage());
}

QVariantMap InputListModel::visualizerSettings(const QString& inputId) const
{
    const InputDefinition* found = m_projectManager.findInput(parseId(inputId));
    const InputDefinition input = found && found->type == InputType::Visualizer
                                      ? *found
                                      : application::makeInputDefinition(InputType::Visualizer, tr("Audio Visualizer"));
    return {
        {QStringLiteral("name"), found ? input.name : uniqueName(tr("Audio Visualizer"))},
        {QStringLiteral("bus"), application::audioBusName(application::visualizerBus(input))},
        {QStringLiteral("soundPicture"), application::soundPictureName(application::soundPicture(input))},
        {QStringLiteral("transparent"), application::hasAlpha(input)},
    };
}

QVariantList InputListModel::audioBuses() const
{
    QVariantList list;
    for (const auto bus : application::kAudioBuses) {
        list.append(QVariantMap{{QStringLiteral("value"), application::audioBusName(bus)},
                                {QStringLiteral("text"), application::audioBusLabel(bus)}});
    }
    return list;
}

bool InputListModel::saveVisualizer(const QString& inputId, const QVariantMap& values)
{
    const auto bus = application::audioBusFromName(values.value(QStringLiteral("bus")).toString())
                         .value_or(application::AudioBus::Master);
    const auto picture = application::soundPictureFromName(values.value(QStringLiteral("soundPicture")).toString())
                             .value_or(application::SoundPicture::LedBars);
    const QJsonObject settings{
        {QLatin1String(keys::kAudioBus), application::audioBusName(bus)},
        {QLatin1String(keys::kSoundPicture), application::soundPictureName(picture)},
        {QLatin1String(keys::kTransparent), values.value(QStringLiteral("transparent"), false).toBool()},
    };
    const QString name = values.value(QStringLiteral("name")).toString().trimmed();
    if (inputId.isEmpty()) {
        return addInput(static_cast<int>(InputType::Visualizer), name.isEmpty() ? tr("Audio Visualizer") : name,
                        settings);
    }
    return changeInput(inputId, InputType::Visualizer, name, settings);
}

QVariantMap InputListModel::remoteGuestSettings(const QString& inputId) const
{
    const InputDefinition* found = m_projectManager.findInput(parseId(inputId));
    const bool known = found && found->type == InputType::RemoteGuest;
    const QString token = known ? found->settings.value(QLatin1String(keys::kGuestToken)).toString() : QString();
    const inputs::InputSource* s = known ? source(inputId) : nullptr;
    const auto available = media::webrtcAvailability();
    return {
        {QStringLiteral("name"), known ? found->name : uniqueName(tr("Guest"))},
        {QStringLiteral("quality"), QStringLiteral("%1p").arg(known ? application::guestVideo(*found).height
                                                                   : application::GuestVideo{}.height)},
        {QStringLiteral("links"), m_guestServer && !token.isEmpty() ? m_guestServer->links(token) : QStringList()},
        {QStringLiteral("port"), m_guestServer ? m_guestServer->port() : guest::GuestServer::kDefaultPort},
        {QStringLiteral("connected"), s && s->status() == inputs::InputStatus::Running},
        {QStringLiteral("waiting"), s && s->status() == inputs::InputStatus::Disconnected},
        {QStringLiteral("status"), s ? s->statusMessage() : QString()},
        {QStringLiteral("guestName"), s ? s->guestName() : QString()},
        {QStringLiteral("problem"), available ? QString() : available.error().userMessage()},
    };
}

QString InputListModel::saveRemoteGuest(const QString& inputId, const QVariantMap& values)
{
    const QString name = values.value(QStringLiteral("name")).toString().trimmed();
    QString quality = values.value(QStringLiteral("quality")).toString();
    if (!application::guestQualities().contains(quality)) {
        quality = QStringLiteral("720p");
    }
    const QJsonObject settings{{QLatin1String(keys::kGuestQuality), quality}};
    if (!inputId.isEmpty()) {
        return changeInput(inputId, InputType::RemoteGuest, name, settings) ? inputId : QString();
    }
    QJsonObject created = settings;
    created.insert(QLatin1String(keys::kGuestToken), guest::makeGuestToken());
    const InputDefinition input = application::makeInputDefinition(
        InputType::RemoteGuest, uniqueName(name.isEmpty() ? tr("Guest") : name), created);
    const auto added = m_projectManager.addInput(input);
    report(static_cast<bool>(added), added ? QString() : added.error().userMessage());
    return added ? idText(added.value().id) : QString();
}

void InputListModel::disconnectGuest(const QString& inputId)
{
    if (inputs::InputSource* s = source(inputId)) {
        s->disconnectGuest();
    }
}

void InputListModel::copyText(const QString& text) const
{
    if (QClipboard* clipboard = QGuiApplication::clipboard()) {
        clipboard->setText(text);
    }
}

QString InputListModel::fileFromUrl(const QUrl& url) const
{
    return localPath(url);
}

void InputListModel::reloadPage(const QString& inputId)
{
    if (inputs::InputSource* source = m_inputManager.source(parseId(inputId))) {
        source->reload();
    }
}

inputs::InputSource* InputListModel::source(const QString& inputId) const
{
    return m_inputManager.source(parseId(inputId));
}

bool InputListModel::hasInput(const QString& inputId) const
{
    return m_projectManager.findInput(parseId(inputId)) != nullptr;
}

void InputListModel::pageBack(const QString& inputId)
{
    if (inputs::InputSource* s = source(inputId)) {
        s->pageCommand(inputs::InputSource::PageCommand::Back);
    }
}

void InputListModel::pageForward(const QString& inputId)
{
    if (inputs::InputSource* s = source(inputId)) {
        s->pageCommand(inputs::InputSource::PageCommand::Forward);
    }
}

void InputListModel::pageHome(const QString& inputId)
{
    if (inputs::InputSource* s = source(inputId)) {
        s->pageCommand(inputs::InputSource::PageCommand::Home);
    }
}

void InputListModel::pageKey(const QString& inputId, const QString& name)
{
    if (inputs::InputSource* s = source(inputId)) {
        inputs::pressPageKey(*s, name);
    }
}

QString InputListModel::uniqueName(const QString& base) const
{
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        return base;
    }
    const auto taken = [&](const QString& candidate) {
        for (const InputDefinition& input : project->inputs) {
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

bool InputListModel::addInput(int type, const QString& name, const QJsonObject& settings)
{
    auto added = m_projectManager.addInput(
        application::makeInputDefinition(static_cast<InputType>(type), uniqueName(name), settings));
    if (!added) {
        return report(false, added.error().userMessage());
    }
    return report(true, {});
}

bool InputListModel::addTestPattern()
{
    return addInput(static_cast<int>(InputType::TestPattern), tr("Test Pattern"),
                    QJsonObject{{QLatin1String(keys::kPattern), QStringLiteral("smpte")}});
}

QStringList InputListModel::camerasInUseElsewhere() const
{
    QStringList busy;
    if (m_cameraMonitor) {
        for (const media::MediaDevice& camera : m_cameraMonitor->devices()) {
            if (media::cameraInUseElsewhere(camera.id)) {
                busy.append(camera.id);
            }
        }
    }
    return busy;
}

void InputListModel::refreshDevices()
{
    if (m_cameraMonitor) {
        m_cameraMonitor->rescan();
    }
    if (m_audioMonitor) {
        m_audioMonitor->rescan();
    }
}

bool InputListModel::addCamera(const QString& deviceId, const QString& deviceName,
                               const QVariantMap& options)
{
    if (media::cameraInUseElsewhere(deviceId)) {
        return report(false, tr("Camera '%1' is in use by another application. Close it there "
                                "(Camera Hub, OBS, Zoom, Teams…), then add it.")
                                 .arg(deviceName));
    }
    QJsonObject settings{{QLatin1String(keys::kDeviceId), deviceId},
                         {QLatin1String(keys::kDeviceName), deviceName}};
    const QString soundId = options.value(QStringLiteral("soundId"), QStringLiteral("auto")).toString();
    if (soundId != QLatin1String("auto")) {
        // Chosen by the user: another audio input, or none.
        if (!soundId.isEmpty()) {
            settings.insert(QLatin1String(keys::kAudioDeviceId), soundId);
            settings.insert(QLatin1String(keys::kAudioDeviceName), options.value(QStringLiteral("soundName")).toString());
        }
    } else if (m_audioMonitor) {
        // A capture device or camera with a microphone is also an audio input: the camera
        // takes its sound.
        if (const auto sound = media::audioOfCamera({deviceId, deviceName}, m_audioMonitor->devices())) {
            settings.insert(QLatin1String(keys::kAudioDeviceId), sound->id);
            settings.insert(QLatin1String(keys::kAudioDeviceName), sound->displayName);
            qCInfo(lcUi) << "Camera" << deviceName << "takes its sound from" << sound->displayName;
        } else {
            qCInfo(lcUi) << "Camera" << deviceName << "has no audio input: video only";
        }
    }
    const QString name = options.value(QStringLiteral("name")).toString().trimmed();
    return addInput(static_cast<int>(InputType::Camera), name.isEmpty() ? deviceName : name, settings);
}

QString InputListModel::cameraSound(const QString& inputId) const
{
    const InputDefinition* input = m_projectManager.findInput(parseId(inputId));
    if (!input || input->type != InputType::Camera) {
        return {};
    }
    const QString id = input->settings.value(QLatin1String(keys::kAudioDeviceId)).toString();
    return id.isEmpty() ? input->settings.value(QLatin1String(keys::kAudioDeviceName)).toString() : id;
}

bool InputListModel::setCameraSound(const QString& inputId, const QString& deviceId,
                                    const QString& deviceName)
{
    const InputDefinition* input = m_projectManager.findInput(parseId(inputId));
    if (!input || input->type != InputType::Camera) {
        return false;
    }
    InputDefinition changed = *input;
    changed.settings.insert(QLatin1String(keys::kAudioDeviceId), deviceId);
    changed.settings.insert(QLatin1String(keys::kAudioDeviceName), deviceName);
    const auto result = m_projectManager.updateInput(changed);
    return report(static_cast<bool>(result), result ? QString() : result.error().userMessage());
}

bool InputListModel::addAudioInput(const QString& deviceId, const QString& deviceName,
                                   const QString& sides)
{
    const auto chosen =
        application::audioInputSidesFromName(sides).value_or(application::AudioInputSides::Stereo);
    for (InputDefinition input : application::makeAudioInputs(deviceId, deviceName, chosen)) {
        input.name = uniqueName(input.name);
        if (auto added = m_projectManager.addInput(input); !added) {
            return report(false, added.error().userMessage());
        }
    }
    return report(true, {});
}

bool InputListModel::addVideoFile(const QUrl& fileUrl)
{
    const QString path = localPath(fileUrl);
    return addInput(static_cast<int>(InputType::VideoFile), QFileInfo(path).completeBaseName(),
                    QJsonObject{{QLatin1String(keys::kFilePath), path},
                                {QLatin1String(keys::kLoop), true}});
}

bool InputListModel::addImage(const QUrl& fileUrl)
{
    const QString path = localPath(fileUrl);
    return addInput(static_cast<int>(InputType::Image), QFileInfo(path).completeBaseName(),
                    QJsonObject{{QLatin1String(keys::kFilePath), path}});
}

bool InputListModel::addDocument(const QUrl& fileUrl)
{
    const QString path = localPath(fileUrl);
    return addInput(static_cast<int>(InputType::Document), QFileInfo(path).completeBaseName(),
                    QJsonObject{{QLatin1String(keys::kFilePath), path}});
}

namespace {

// picture: the slide's own placement as JSON text, empty for the slideshow's default (a
// text, as QML list models keep nested objects badly).
QVariantMap slideEntry(const QString& file, int ownDurationMs, const QString& picture = {})
{
    return {{QStringLiteral("file"), file},
            {QStringLiteral("name"), QFileInfo(file).fileName()},
            {QStringLiteral("durationMs"), ownDurationMs},
            {QStringLiteral("picture"), picture}};
}

QString placementText(const application::PicturePlacement& placement)
{
    return QString::fromUtf8(QJsonDocument(application::placementToJson(placement)).toJson(QJsonDocument::Compact));
}

// A slide's own placement from the dialog's text; nothing for the default or odd text.
std::optional<application::PicturePlacement> placementOfText(const QString& text)
{
    const QJsonObject json = QJsonDocument::fromJson(text.toUtf8()).object();
    if (json.isEmpty()) {
        return std::nullopt;
    }
    application::PicturePlacement placement = application::placementFromJson(json);
    placement.style = {};
    return placement;
}

application::PictureFit fitOfName(const QString& name)
{
    for (const application::PictureFit fit : {application::PictureFit::Fill, application::PictureFit::Custom}) {
        if (name == application::pictureFitName(fit)) {
            return fit;
        }
    }
    return application::PictureFit::Fit;
}

bool isPictureFile(const QFileInfo& info)
{
    return info.isFile() && application::imageFileExtensions().contains(info.suffix().toLower());
}

bool isSoundFile(const QFileInfo& info)
{
    return info.isFile() && application::isAudioFile(info.filePath());
}

QVariantMap trackEntry(const QString& file)
{
    return {{QStringLiteral("file"), file},
            {QStringLiteral("name"), QFileInfo(file).fileName()},
            {QStringLiteral("found"), QFileInfo(file).isFile()}};
}

// The files of a folder sorted by name as people sort them ("2" before "10").
QFileInfoList filesInNameOrder(const QString& folder)
{
    QFileInfoList files = QDir(folder).entryInfoList(QDir::Files | QDir::Readable, QDir::NoSort);
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(files.begin(), files.end(),
              [&collator](const QFileInfo& a, const QFileInfo& b) { return collator.compare(a.fileName(), b.fileName()) < 0; });
    return files;
}

} // namespace

QVariantMap InputListModel::slideshowSettings(const QString& inputId) const
{
    namespace show = application::slideshow_settings;
    const InputDefinition* found = m_projectManager.findInput(parseId(inputId));
    const InputDefinition input = found && found->type == InputType::Slideshow
                                      ? *found
                                      : application::makeInputDefinition(InputType::Slideshow, tr("Slideshow"));
    QVariantList slides;
    for (const application::Slide& slide : application::slideshowSlides(input)) {
        slides.append(slideEntry(slide.file, slide.ownDuration ? slide.durationMs : 0,
                                 slide.ownPlacement ? placementText(slide.placement) : QString()));
    }
    return {
        {QStringLiteral("name"), found ? input.name : uniqueName(tr("Slideshow"))},
        {QStringLiteral("slides"), slides},
        {QStringLiteral("defaultMs"), application::slideshowDefaultMs(input)},
        {QStringLiteral("transition"), application::slideTransitionName(application::slideshowTransition(input))},
        {QStringLiteral("transitionMs"),
         input.settings.value(QLatin1String(show::kTransitionDuration)).toInt(application::kDefaultSlideTransitionMs)},
        {QStringLiteral("fit"), application::pictureFitName(application::slideshowFit(input))},
        {QStringLiteral("shuffle"), application::slideshowShuffles(input)},
        {QStringLiteral("loop"), application::loops(input)},
    };
}

namespace {

// Upright shape (width / height) of a picture file; 16:9 if it cannot be read.
double pictureShape(const QString& file)
{
    QImageReader reader(file);
    reader.setAutoTransform(true);
    QSize size = reader.size();
    if (size.isEmpty()) {
        return 16.0 / 9.0;
    }
    if (reader.transformation().testFlag(QImageIOHandler::TransformationRotate90)) {
        size.transpose();
    }
    return static_cast<double>(size.width()) / size.height();
}

application::PicturePlacement placementOf(const QString& picture, const QString& defaultFit)
{
    if (const auto own = placementOfText(picture)) {
        return *own;
    }
    application::PicturePlacement placement;
    placement.fit = fitOfName(defaultFit);
    return placement;
}

} // namespace

double InputListModel::canvasShape() const
{
    const auto& project = m_projectManager.currentProject();
    return project && project->settings.video.height > 0
               ? static_cast<double>(project->settings.video.width) / project->settings.video.height
               : 16.0 / 9.0;
}

QVariantMap InputListModel::slidePlacement(const QString& file, const QString& picture, const QString& defaultFit) const
{
    const application::PicturePlacement p = placementOf(picture, defaultFit);
    const application::PictureGeometry g = application::pictureGeometry(p, pictureShape(file), canvasShape());
    return {{QStringLiteral("own"), placementOfText(picture).has_value()},
            {QStringLiteral("fit"), application::pictureFitName(p.fit)},
            {QStringLiteral("x"), g.x},
            {QStringLiteral("y"), g.y},
            {QStringLiteral("width"), g.width},
            {QStringLiteral("height"), g.height},
            {QStringLiteral("cropLeft"), p.cropLeft},
            {QStringLiteral("cropRight"), p.cropRight},
            {QStringLiteral("cropTop"), p.cropTop},
            {QStringLiteral("cropBottom"), p.cropBottom}};
}

QString InputListModel::editSlidePlacement(const QString& file, const QString& picture, const QString& defaultFit,
                                           const QString& edit, double a, double b, double c, double d) const
{
    using application::CropEdge;
    using application::PictureFit;
    application::PicturePlacement p = placementOf(picture, defaultFit);
    if (edit == QLatin1String("default")) {
        return {};
    } else if (edit == QLatin1String("fit")) {
        p = application::placementWithFit(p, PictureFit::Fit);
    } else if (edit == QLatin1String("fill")) {
        p = application::placementWithFit(p, PictureFit::Fill);
    } else if (edit == QLatin1String("stretch")) {
        p = application::placementWithFit(p, PictureFit::Custom);
    } else if (edit == QLatin1String("box")) {
        p = application::placementWithBox(p, pictureShape(file), canvasShape(), a, b, c, d);
    } else if (edit == QLatin1String("crop_left")) {
        p = application::placementWithCrop(p, CropEdge::Left, a);
    } else if (edit == QLatin1String("crop_right")) {
        p = application::placementWithCrop(p, CropEdge::Right, a);
    } else if (edit == QLatin1String("crop_top")) {
        p = application::placementWithCrop(p, CropEdge::Top, a);
    } else if (edit == QLatin1String("crop_bottom")) {
        p = application::placementWithCrop(p, CropEdge::Bottom, a);
    } else {
        qCWarning(lcUi) << "Unknown slide picture edit" << edit;
        return picture;
    }
    p.style = {};
    return placementText(p);
}

QString InputListModel::slidePreview(const QString& file, const QString& picture, const QString& defaultFit) const
{
    slideshow::SlidePreview preview;
    preview.file = file;
    if (const auto own = placementOfText(picture)) {
        preview.placement = *own;
    } else {
        preview.placement.fit = fitOfName(defaultFit);
    }
    if (const auto& project = m_projectManager.currentProject()) {
        preview.frame = QSize(project->settings.video.width, project->settings.video.height);
    }
    return QStringLiteral("image://%1/%2")
        .arg(QLatin1String(slideshow::SlideThumbnailProvider::kName), slideshow::slidePreviewKey(preview));
}

bool InputListModel::saveSlideshow(const QString& inputId, const QVariantMap& values)
{
    namespace show = application::slideshow_settings;
    QJsonArray slides;
    for (const QVariant& value : values.value(QStringLiteral("slides")).toList()) {
        const QVariantMap entry = value.toMap();
        const QString file = entry.value(QStringLiteral("file")).toString();
        if (file.isEmpty()) {
            continue;
        }
        QJsonObject slide{{QLatin1String(show::kSlideFile), file}};
        if (const int own = entry.value(QStringLiteral("durationMs")).toInt(); own > 0) {
            slide.insert(QLatin1String(show::kSlideDuration), std::clamp(own, application::kMinSlideMs, application::kMaxSlideMs));
        }
        if (const auto placement = placementOfText(entry.value(QStringLiteral("picture")).toString())) {
            slide.insert(QLatin1String(show::kSlidePicture), application::placementToJson(*placement));
        }
        slides.append(slide);
    }
    if (slides.isEmpty()) {
        return report(false, tr("Add at least one picture to the slideshow."));
    }
    const QString transition = values.value(QStringLiteral("transition")).toString();
    const QJsonObject settings{
        {QLatin1String(show::kSlides), slides},
        {QLatin1String(show::kDefaultDuration),
         std::clamp(values.value(QStringLiteral("defaultMs"), application::kDefaultSlideMs).toInt(), application::kMinSlideMs,
                    application::kMaxSlideMs)},
        {QLatin1String(show::kTransition),
         application::slideTransitionFromName(transition) ? transition : QStringLiteral("fade")},
        {QLatin1String(show::kTransitionDuration),
         std::clamp(values.value(QStringLiteral("transitionMs"), application::kDefaultSlideTransitionMs).toInt(),
                    application::kMinSlideTransitionMs, application::kMaxSlideTransitionMs)},
        {QLatin1String(show::kFit), application::pictureFitName(fitOfName(values.value(QStringLiteral("fit")).toString()))},
        {QLatin1String(show::kShuffle), values.value(QStringLiteral("shuffle"), false).toBool()},
        {QLatin1String(keys::kLoop), values.value(QStringLiteral("loop"), true).toBool()},
        {QLatin1String(keys::kSoundPicture),
         application::soundPictureName(
             application::soundPictureFromName(values.value(QStringLiteral("soundPicture")).toString())
                 .value_or(application::SoundPicture::LedBars))},
    };
    const QString name = values.value(QStringLiteral("name")).toString().trimmed();
    if (inputId.isEmpty()) {
        return addInput(static_cast<int>(InputType::Slideshow), name.isEmpty() ? tr("Slideshow") : name, settings);
    }
    return changeInput(inputId, InputType::Slideshow, name, settings);
}

QVariantList InputListModel::slidesFromFiles(const QList<QUrl>& fileUrls) const
{
    QVariantList slides;
    for (const QUrl& url : fileUrls) {
        const QFileInfo info(localPath(url));
        if (isPictureFile(info)) {
            slides.append(slideEntry(info.absoluteFilePath(), 0));
        }
    }
    return slides;
}

QVariantList InputListModel::slidesFromFolder(const QUrl& folderUrl) const
{
    QVariantList slides;
    for (const QFileInfo& info : filesInNameOrder(localPath(folderUrl))) {
        if (isPictureFile(info) && slides.size() < application::kMaxSlides) {
            slides.append(slideEntry(info.absoluteFilePath(), 0));
        }
    }
    return slides;
}

QVariantMap InputListModel::playlistSettings(const QString& inputId) const
{
    const InputDefinition* found = m_projectManager.findInput(parseId(inputId));
    const InputDefinition input = found && found->type == InputType::Playlist
                                      ? *found
                                      : application::makeInputDefinition(InputType::Playlist, tr("Playlist"));
    QVariantList tracks;
    for (const QString& file : application::playlistTracks(input)) {
        tracks.append(trackEntry(file));
    }
    return {
        {QStringLiteral("name"), found ? input.name : uniqueName(tr("Playlist"))},
        {QStringLiteral("tracks"), tracks},
        {QStringLiteral("loop"), application::loops(input)},
        {QStringLiteral("shuffle"), application::playlistShuffles(input)},
        {QStringLiteral("soundPicture"), application::soundPictureName(application::soundPicture(input))},
    };
}

bool InputListModel::savePlaylist(const QString& inputId, const QVariantMap& values)
{
    namespace list = application::playlist_settings;
    QJsonArray tracks;
    for (const QVariant& value : values.value(QStringLiteral("tracks")).toList()) {
        const QString file = value.toMap().value(QStringLiteral("file")).toString();
        if (!file.isEmpty() && tracks.size() < application::kMaxTracks) {
            tracks.append(QJsonObject{{QLatin1String(list::kTrackFile), file}});
        }
    }
    if (tracks.isEmpty()) {
        return report(false, tr("Add at least one sound file to the playlist."));
    }
    const QJsonObject settings{
        {QLatin1String(list::kTracks), tracks},
        {QLatin1String(list::kShuffle), values.value(QStringLiteral("shuffle"), false).toBool()},
        {QLatin1String(keys::kLoop), values.value(QStringLiteral("loop"), true).toBool()},
        {QLatin1String(keys::kSoundPicture),
         application::soundPictureName(
             application::soundPictureFromName(values.value(QStringLiteral("soundPicture")).toString())
                 .value_or(application::SoundPicture::LedBars))},
    };
    const QString name = values.value(QStringLiteral("name")).toString().trimmed();
    if (inputId.isEmpty()) {
        return addInput(static_cast<int>(InputType::Playlist), name.isEmpty() ? tr("Playlist") : name, settings);
    }
    return changeInput(inputId, InputType::Playlist, name, settings);
}

QVariantList InputListModel::tracksFromFiles(const QList<QUrl>& fileUrls) const
{
    QVariantList tracks;
    for (const QUrl& url : fileUrls) {
        const QFileInfo info(localPath(url));
        if (isSoundFile(info)) {
            tracks.append(trackEntry(info.absoluteFilePath()));
        }
    }
    return tracks;
}

QVariantList InputListModel::tracksFromFolder(const QUrl& folderUrl) const
{
    QVariantList tracks;
    for (const QFileInfo& info : filesInNameOrder(localPath(folderUrl))) {
        if (isSoundFile(info) && tracks.size() < application::kMaxTracks) {
            tracks.append(trackEntry(info.absoluteFilePath()));
        }
    }
    return tracks;
}

bool InputListModel::showPage(const QString& inputId, int page)
{
    const QString error = clip::showPage(m_projectManager, m_inputManager, parseId(inputId), page);
    return report(error.isEmpty(), error);
}

void InputListModel::addFiles(const QList<QUrl>& fileUrls)
{
    report(true, {}); // the same message again must be shown again
    QStringList unsupported;
    QStringList failures;
    for (const QUrl& url : fileUrls) {
        const QString path = url.isLocalFile() ? url.toLocalFile() : QString();
        const QFileInfo info(path);
        const auto type = info.isFile() ? application::inputTypeForFile(path) : std::nullopt;
        if (!type) {
            // Never the whole address of a web page: it may hold a key.
            unsupported << (path.isEmpty() ? tr("(not a file)") : info.fileName());
            continue;
        }
        const bool added = *type == InputType::Image      ? addImage(url)
                           : *type == InputType::Document ? addDocument(url)
                                                          : addVideoFile(url);
        if (!added) {
            failures << m_lastError;
        }
    }
    failures.removeDuplicates();
    if (!unsupported.isEmpty()) {
        constexpr qsizetype kMaxNamed = 5;
        QString names = unsupported.first(std::min(kMaxNamed, unsupported.size())).join(QStringLiteral(", "));
        if (unsupported.size() > kMaxNamed) {
            names += tr(" and %1 more").arg(unsupported.size() - kMaxNamed);
        }
        failures << tr("Not added: %1. Video, audio, image, PDF and PowerPoint files can be dropped here.").arg(names);
    }
    report(failures.isEmpty(), failures.join(u'\n'));
}

QString InputListModel::filePatterns(const QString& kind) const
{
    const QStringList& extensions = kind == QStringLiteral("video")   ? application::videoFileExtensions()
                                    : kind == QStringLiteral("audio") ? application::audioFileExtensions()
                                    : kind == QStringLiteral("document") ? application::documentFileExtensions()
                                                                      : application::imageFileExtensions();
    return QStringLiteral("*.") + extensions.join(QStringLiteral(" *."));
}

bool InputListModel::hasReplay() const
{
    const auto& project = m_projectManager.currentProject();
    return project && std::any_of(project->inputs.begin(), project->inputs.end(),
                                  [](const InputDefinition& input) { return input.type == InputType::Replay; });
}

bool InputListModel::addReplay()
{
    if (hasReplay()) {
        return report(false, tr("The project already has a replay input."));
    }
    return addInput(static_cast<int>(InputType::Replay), tr("Replay"), {});
}

bool InputListModel::rename(const QString& inputId, const QString& name)
{
    const InputDefinition* input = m_projectManager.findInput(parseId(inputId));
    if (!input) {
        return false;
    }
    InputDefinition changed = *input;
    changed.name = name;
    const auto result = m_projectManager.updateInput(changed);
    return report(static_cast<bool>(result), result ? QString() : result.error().userMessage());
}

bool InputListModel::setEnabled(const QString& inputId, bool enabled)
{
    const InputDefinition* input = m_projectManager.findInput(parseId(inputId));
    if (!input) {
        return false;
    }
    InputDefinition changed = *input;
    changed.enabled = enabled;
    const auto result = m_projectManager.updateInput(changed);
    return report(static_cast<bool>(result), result ? QString() : result.error().userMessage());
}

bool InputListModel::setLoop(const QString& inputId, bool loop)
{
    const QString error = clip::setOption(m_projectManager, parseId(inputId), keys::kLoop, loop);
    return report(error.isEmpty(), error);
}

bool InputListModel::setAutoPlay(const QString& inputId, bool autoPlay)
{
    const QString error =
        clip::setOption(m_projectManager, parseId(inputId), keys::kAutoPlay, autoPlay);
    return report(error.isEmpty(), error);
}

bool InputListModel::setAutoPause(const QString& inputId, bool autoPause)
{
    const QString error =
        clip::setOption(m_projectManager, parseId(inputId), keys::kAutoPause, autoPause);
    return report(error.isEmpty(), error);
}

bool InputListModel::setAudioMuted(const QString& inputId, bool muted)
{
    const QString error = clip::setAudioMuted(m_projectManager, parseId(inputId), muted);
    return report(error.isEmpty(), error);
}

void InputListModel::togglePlay(const QString& inputId)
{
    clip::togglePlay(m_inputManager.source(parseId(inputId)));
}

void InputListModel::restart(const QString& inputId)
{
    clip::restart(m_inputManager.source(parseId(inputId)));
}

void InputListModel::seek(const QString& inputId, double positionMs)
{
    if (inputs::InputSource* source = m_inputManager.source(parseId(inputId))) {
        source->seek(static_cast<qint64>(positionMs));
    }
}

bool InputListModel::setTone(const QString& inputId, bool tone)
{
    const InputDefinition* input = m_projectManager.findInput(parseId(inputId));
    if (!input || input->type != InputType::TestPattern) {
        return false;
    }
    InputDefinition changed = *input;
    changed.settings.insert(QLatin1String(keys::kTone), tone);
    const auto result = m_projectManager.updateInput(changed);
    return report(static_cast<bool>(result), result ? QString() : result.error().userMessage());
}

bool InputListModel::remove(const QString& inputId)
{
    const QUuid id = parseId(inputId);
    const auto result = m_projectManager.removeInput(id);
    return report(static_cast<bool>(result), result ? QString() : result.error().userMessage());
}

void InputListModel::reconnect(const QString& inputId)
{
    const QUuid id = parseId(inputId);
    m_inputManager.reconnect(id);
    emit reconnectRequested(id);
}

bool InputListModel::moveInput(const QString& inputId, const QString& toInputId)
{
    const int to = rowOf(parseId(toInputId));
    if (to < 0) {
        return false;
    }
    const auto result = m_projectManager.moveInput(parseId(inputId), to);
    return report(static_cast<bool>(result), result ? QString() : result.error().userMessage());
}

bool InputListModel::setMini(const QString& inputId, bool mini)
{
    const InputDefinition* input = m_projectManager.findInput(parseId(inputId));
    if (!input) {
        return false;
    }
    InputDefinition changed = *input;
    if (mini) {
        changed.settings.insert(QLatin1String(keys::kMini), true);
    } else {
        changed.settings.remove(QLatin1String(keys::kMini));
    }
    const auto result = m_projectManager.updateInput(changed);
    return report(static_cast<bool>(result), result ? QString() : result.error().userMessage());
}

QVariantList InputListModel::groups() const
{
    QVariantList list;
    if (const auto& project = m_projectManager.currentProject()) {
        for (const application::InputGroup& group : project->inputGroups) {
            list.append(QVariantMap{{QStringLiteral("id"), idText(group.id)},
                                    {QStringLiteral("name"), group.name}});
        }
    }
    return list;
}

QString InputListModel::addGroup(const QString& name)
{
    const auto result = m_projectManager.addInputGroup(name);
    report(static_cast<bool>(result), result ? QString() : result.error().userMessage());
    return result ? idText(result.value().id) : QString();
}

bool InputListModel::renameGroup(const QString& groupId, const QString& name)
{
    const auto result = m_projectManager.renameInputGroup(parseId(groupId), name);
    return report(static_cast<bool>(result), result ? QString() : result.error().userMessage());
}

bool InputListModel::removeGroup(const QString& groupId)
{
    const auto result = m_projectManager.removeInputGroup(parseId(groupId));
    return report(static_cast<bool>(result), result ? QString() : result.error().userMessage());
}

bool InputListModel::moveGroup(const QString& groupId, int index)
{
    const auto result = m_projectManager.moveInputGroup(parseId(groupId), index);
    return report(static_cast<bool>(result), result ? QString() : result.error().userMessage());
}

bool InputListModel::setInGroup(const QString& groupId, const QString& inputId, bool member)
{
    const auto result = m_projectManager.setInputInGroup(parseId(groupId), parseId(inputId), member);
    return report(static_cast<bool>(result), result ? QString() : result.error().userMessage());
}

bool InputListModel::setFrozen(const QString& inputId, bool frozen)
{
    if (!m_switcher.setHeld(parseId(inputId), frozen)) {
        return report(false, tr("Freeze works while the input is on air (Program or a layer)."));
    }
    return true;
}

void InputListModel::onHeldChanged()
{
    // The source keeps its sound out while Program holds its picture.
    for (const QUuid& id : std::as_const(m_ids)) {
        if (inputs::InputSource* source = m_inputManager.source(id)) {
            source->setFrozen(m_switcher.isHeld(id));
        }
    }
    if (!m_ids.isEmpty()) {
        emit dataChanged(index(0), index(static_cast<int>(m_ids.size()) - 1), {FrozenRole});
    }
}

void InputListModel::setPreviewInput(const QString& inputId)
{
    m_switcher.setPreview(parseId(inputId));
}

void InputListModel::cutToProgram(const QString& inputId)
{
    if (m_switcher.setPreview(parseId(inputId))) {
        m_switcher.cut();
    }
}

void InputListModel::setPreviewInputAt(int row)
{
    if (row >= 0 && row < m_ids.size()) {
        setPreviewInput(idText(m_ids.at(row)));
    }
}

inputs::InputSource::SinkKind InputListModel::sinkKind(QVideoSink* sink) const
{
    return m_thumbnailSinks.contains(sink) ? inputs::InputSource::SinkKind::Thumbnail
                                           : inputs::InputSource::SinkKind::Full;
}

void InputListModel::attachSink(const QString& inputId, QVideoSink* sink, bool thumbnail)
{
    const QUuid id = parseId(inputId);
    if (!sink || id.isNull()) {
        return;
    }
    if (thumbnail) {
        m_thumbnailSinks.insert(sink);
    } else {
        m_thumbnailSinks.remove(sink);
    }
    auto& sinks = m_sinks[id];
    if (!sinks.contains(sink)) {
        sinks.append(sink);
    }
    if (inputs::InputSource* source = m_inputManager.source(id)) {
        source->addVideoSink(sink, sinkKind(sink));
    }
}

void InputListModel::detachSink(const QString& inputId, QVideoSink* sink)
{
    const QUuid id = parseId(inputId);
    m_thumbnailSinks.remove(sink);
    if (auto it = m_sinks.find(id); it != m_sinks.end()) {
        it->removeIf([sink](const QPointer<QVideoSink>& s) { return s.isNull() || s == sink; });
    }
    if (inputs::InputSource* source = m_inputManager.source(id)) {
        source->removeVideoSink(sink);
    }
}

void InputListModel::clearError()
{
    report(true, {});
}

void InputListModel::onInputsChanged()
{
    QList<QUuid> ids;
    if (const auto& project = m_projectManager.currentProject()) {
        for (const InputDefinition& input : project->inputs) {
            ids.append(input.id);
        }
    }

    const auto sorted = [](QList<QUuid> list) {
        std::sort(list.begin(), list.end());
        return list;
    };
    if (ids != m_ids && ids.size() == m_ids.size() && sorted(ids) == sorted(m_ids)) {
        // Same inputs in another order (drag and drop): move the rows, so the tiles stay.
        for (int i = 0; i < ids.size(); ++i) {
            const int from = static_cast<int>(m_ids.indexOf(ids.at(i)));
            if (from != i) {
                beginMoveRows({}, from, from, {}, i);
                m_ids.move(from, i);
                endMoveRows();
            }
        }
    }
    if (ids == m_ids) {
        // Same rows: names, settings, enabled state or order changed.
        if (!m_ids.isEmpty()) {
            emit dataChanged(index(0), index(static_cast<int>(m_ids.size()) - 1));
        }
    } else {
        beginResetModel();
        m_ids = ids;
        endResetModel();
        emit countChanged();
    }

    // Forget sinks of inputs that no longer exist.
    for (auto it = m_sinks.begin(); it != m_sinks.end();) {
        it = m_ids.contains(it.key()) ? std::next(it) : m_sinks.erase(it);
    }
}

void InputListModel::onSourceReplaced(const QUuid& inputId)
{
    inputs::InputSource* source = m_inputManager.source(inputId);
    if (!source) {
        return;
    }
    for (const QPointer<QVideoSink>& sink : m_sinks.value(inputId)) {
        if (sink) {
            source->addVideoSink(sink, sinkKind(sink));
        }
    }
    source->setFrozen(m_switcher.isHeld(inputId)); // a reconnected input frozen on air
    onSourceStatusChanged(inputId);
}

void InputListModel::onTallyChanged()
{
    if (!m_ids.isEmpty()) {
        emit dataChanged(index(0), index(static_cast<int>(m_ids.size()) - 1),
                         {IsPreviewRole, IsProgramRole, LayerRole});
    }
}

void InputListModel::onSourcePlaybackChanged(const QUuid& inputId)
{
    const int row = rowOf(inputId);
    if (row >= 0) {
        emit dataChanged(index(row), index(row),
                         {PlayingRole, EndedRole, PositionMsRole, DurationMsRole, PageRole, PageCountRole, TrackTitleRole});
    }
}

void InputListModel::onSourceStatusChanged(const QUuid& inputId)
{
    const int row = rowOf(inputId);
    // A removed input stops (and says so) before its row goes: nothing to show for it.
    if (row >= 0 && m_projectManager.findInput(inputId)) {
        emit dataChanged(index(row), index(row), {StatusRole, StatusMessageRole, FrozenRole});
    }
}

int InputListModel::rowOf(const QUuid& inputId) const
{
    return inputId.isNull() ? -1 : static_cast<int>(m_ids.indexOf(inputId));
}

bool InputListModel::report(bool ok, const QString& message)
{
    const QString next = ok ? QString() : message;
    if (next != m_lastError) {
        m_lastError = next;
        emit lastErrorChanged();
    }
    return ok;
}

} // namespace fusion::ui
