#include "audio_mixer_model.h"

#include "application/project_manager.h"
#include "audio/audio_engine.h"
#include "audio/audio_mixer.h"
#include "core/app_settings.h"
#include "core/logging.h"
#include "gstreamer/device_monitor.h"

#include <algorithm>
#include <cmath>

namespace fusion::ui {

namespace {

// Meters move in steps at this rate, without an animation between them: a 60 ms animation
// after every 50 ms poll never ended, so the window was drawn at the screen's full rate
// (143 fps on a 144 Hz laptop screen, 2027-01-01), keeping the UI thread busy, which delayed
// a browser input's page sound.
constexpr int kLevelPollMs = 33;
// Meter changes smaller than this are not sent to QML.
constexpr double kMeterResolutionDb = 0.5;

double meterValue(double decibels)
{
    return std::isfinite(decibels) ? std::max(decibels, AudioMixerModel::kMeterFloorDb)
                                   : AudioMixerModel::kMeterFloorDb;
}

QString typeLabel(application::InputType type)
{
    switch (type) {
    case application::InputType::VideoFile:
        return QObject::tr("Video");
    case application::InputType::AudioDevice:
        return QObject::tr("Audio");
    case application::InputType::Replay:
        return QObject::tr("Replay");
    case application::InputType::Ndi:
        return QObject::tr("NDI");
    case application::InputType::IpCamera:
        return QObject::tr("IP Cam");
    case application::InputType::Window:
        return QObject::tr("Window");
    case application::InputType::TestPattern:
        return QObject::tr("Tone");
    case application::InputType::Playlist:
        return QObject::tr("Playlist");
    case application::InputType::Visualizer:
        return QObject::tr("Audio Visualizer");
    case application::InputType::RemoteGuest:
        return QObject::tr("Guest");
    case application::InputType::Camera:
    case application::InputType::Image:
    case application::InputType::Browser:
    case application::InputType::Text:
    case application::InputType::Document:
    case application::InputType::Slideshow:
        break;
    }
    return {};
}

} // namespace

AudioMixerModel::AudioMixerModel(application::ProjectManager& projectManager,
                                 audio::AudioMixer& mixer, audio::AudioEngine& engine,
                                 core::AppSettings& settings, media::DeviceMonitor* outputMonitor,
                                 QObject* parent)
    : QAbstractListModel(parent), m_projectManager(projectManager), m_mixer(mixer),
      m_engine(engine), m_settings(settings), m_outputMonitor(outputMonitor)
{
    connect(&m_mixer, &audio::AudioMixer::stateChanged, this, &AudioMixerModel::onMixChanged);
    connect(&m_mixer, &audio::AudioMixer::monitorChanged, this, &AudioMixerModel::monitorChanged);
    connect(&m_mixer, &audio::AudioMixer::masterOutputChanged, this, &AudioMixerModel::masterOutputChanged);
    // The warning about one device for both depends on the monitor too.
    connect(&m_mixer, &audio::AudioMixer::monitorChanged, this, &AudioMixerModel::masterOutputChanged);
    connect(&m_projectManager, &application::ProjectManager::inputsChanged, this,
            &AudioMixerModel::onMixChanged);
    connect(&m_projectManager, &application::ProjectManager::projectChanged, this,
            &AudioMixerModel::masterChanged);
    connect(&m_engine, &audio::AudioEngine::statusChanged, this, &AudioMixerModel::statusChanged);
    if (m_outputMonitor) {
        connect(m_outputMonitor, &media::DeviceMonitor::devicesChanged, this,
                &AudioMixerModel::monitorChanged);
        connect(m_outputMonitor, &media::DeviceMonitor::devicesChanged, this,
                &AudioMixerModel::masterOutputChanged);
    }
    m_levelTimer.setInterval(kLevelPollMs);
    connect(&m_levelTimer, &QTimer::timeout, this, &AudioMixerModel::pollLevels);

    const core::AppSettingsData& data = m_settings.data();
    m_mixer.setExclusiveRefused(data.exclusiveRefusedDevices);
    connect(&m_mixer, &audio::AudioMixer::exclusiveRefusedDevice, this, [this]() {
        m_settings.setExclusiveRefusedDevices(m_mixer.exclusiveRefused());
        if (auto saved = m_settings.save(); !saved) {
            qCWarning(lcUi).noquote() << saved.error().toString();
        }
        emit monitorChanged();
        emit masterOutputChanged();
    });
    m_mixer.setMonitor({data.monitorEnabled, data.monitorDeviceId, data.monitorVolume,
                        application::audioBusFromName(data.monitorSource)
                            .value_or(application::AudioBus::Master),
                        data.monitorExclusive});
    m_mixer.setMasterOutput({data.masterOutEnabled, data.masterOutDeviceId, data.masterOutVolume,
                             data.masterOutExclusive});
    rebuildRows();
}

int AudioMixerModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant AudioMixerModel::data(const QModelIndex& index, int role) const
{
    const auto& project = m_projectManager.currentProject();
    if (!index.isValid() || index.row() >= m_rows.size() || !project) {
        return {};
    }
    const Row& row = m_rows.at(index.row());
    const auto input = std::find_if(project->inputs.begin(), project->inputs.end(),
                                    [&row](const auto& candidate) { return candidate.id == row.id; });
    if (input == project->inputs.end()) {
        return {};
    }
    switch (role) {
    case InputIdRole:
        return row.id.toString(QUuid::WithoutBraces);
    case NameRole:
        return input->name;
    case TypeLabelRole:
        return typeLabel(input->type);
    case VolumeDbRole:
        return faderDb(input->audio.volume);
    case GainDbRole:
        return input->audio.gainDb;
    case MutedRole:
        return input->audio.muted;
    case SoloRole:
        return m_mixer.isSolo(row.id);
    case FollowsVideoRole:
        return input->audio.followsVideo;
    case OnAirRole: {
        const audio::MixState& state = m_mixer.state();
        if (!input->audio.followsVideo) {
            return true;
        }
        const auto contains = [&row](const std::vector<QUuid>& ids) {
            return std::find(ids.begin(), ids.end(), row.id) != ids.end();
        };
        return state.fade ? contains(state.fade->from) || contains(state.fade->to)
                          : contains(state.onAir);
    }
    case PeakLeftRole:
        return row.peak[0];
    case PeakRightRole:
        return row.peak[1];
    case PanRole:
        return input->audio.pan;
    case DelayMsRole:
        return input->audio.delayMs;
    case RouteMasterRole:
        return input->audio.routes[0];
    case RouteARole:
        return input->audio.routes[1];
    case RouteBRole:
        return input->audio.routes[2];
    case FxActiveRole:
        return input->audio.eq.enabled || input->audio.compressor.enabled ||
               input->audio.gate.enabled || input->audio.delayMs > 0 ||
               input->audio.channels != application::InputChannels::Stereo;
    default:
        return {};
    }
}

QHash<int, QByteArray> AudioMixerModel::roleNames() const
{
    return {{InputIdRole, "inputId"},     {NameRole, "name"},
            {TypeLabelRole, "typeLabel"}, {VolumeDbRole, "volumeDb"},
            {GainDbRole, "gainDb"},       {MutedRole, "muted"},
            {SoloRole, "solo"},           {FollowsVideoRole, "followsVideo"},
            {OnAirRole, "onAir"},         {PeakLeftRole, "peakLeft"},
            {PeakRightRole, "peakRight"}, {PanRole, "pan"},
            {DelayMsRole, "delayMs"},     {RouteMasterRole, "routeMaster"},
            {RouteARole, "routeA"},       {RouteBRole, "routeB"},
            {FxActiveRole, "fxActive"}};
}

bool AudioMixerModel::hasProject() const
{
    return m_projectManager.currentProject().has_value();
}

double AudioMixerModel::minFaderDb()
{
    return application::kMinFaderDb;
}

double AudioMixerModel::maxFaderDb()
{
    return application::amplitudeToDecibels(application::kMaxVolume);
}

double AudioMixerModel::minGainDb()
{
    return application::kMinGainDb;
}

double AudioMixerModel::maxGainDb()
{
    return application::kMaxGainDb;
}

double AudioMixerModel::faderDb(double amplitude)
{
    const double decibels = application::amplitudeToDecibels(amplitude);
    return std::isfinite(decibels) ? std::max(decibels, application::kMinFaderDb)
                                   : application::kMinFaderDb;
}

double AudioMixerModel::faderAmplitude(double decibels)
{
    if (decibels <= application::kMinFaderDb) {
        return 0.0;
    }
    return std::min(application::decibelsToAmplitude(decibels), application::kMaxVolume);
}

double AudioMixerModel::masterVolumeDb() const
{
    const auto& project = m_projectManager.currentProject();
    return faderDb(project ? project->masterAudio.volume : 1.0);
}

bool AudioMixerModel::masterMuted() const
{
    const auto& project = m_projectManager.currentProject();
    return project && project->masterAudio.muted;
}

bool AudioMixerModel::masterLimiter() const
{
    const auto& project = m_projectManager.currentProject();
    return project && project->masterAudio.limiter;
}

QVariantList AudioMixerModel::buses() const
{
    QVariantList list;
    const auto& project = m_projectManager.currentProject();
    for (application::AudioBus bus : {application::AudioBus::A, application::AudioBus::B}) {
        const application::BusAudio audio =
            project ? application::busAudio(*project, bus) : application::BusAudio{};
        list.append(QVariantMap{{QStringLiteral("name"), application::audioBusName(bus)},
                                {QStringLiteral("label"), application::audioBusLabel(bus)},
                                {QStringLiteral("volumeDb"), faderDb(audio.volume)},
                                {QStringLiteral("muted"), audio.muted},
                                {QStringLiteral("limiter"), audio.limiter}});
    }
    return list;
}

QVariantList AudioMixerModel::busPeaks() const
{
    QVariantList list;
    for (const auto& peak : m_auxPeaks) {
        list.append(QVariant::fromValue(QVariantList{peak[0], peak[1]}));
    }
    return list;
}

QString AudioMixerModel::monitorSource() const
{
    return application::audioBusName(m_mixer.monitor().source);
}

bool AudioMixerModel::monitorEnabled() const
{
    return m_mixer.monitor().enabled;
}

double AudioMixerModel::monitorVolume() const
{
    return m_mixer.monitor().volume;
}

QStringList AudioMixerModel::monitorDevices() const
{
    QStringList names{tr("Default output")};
    if (m_outputMonitor) {
        for (const media::MediaDevice& device : m_outputMonitor->devices()) {
            names.append(device.displayName);
        }
    }
    return names;
}

int AudioMixerModel::monitorDeviceIndex() const
{
    return deviceIndex(m_mixer.monitor().deviceId);
}

bool AudioMixerModel::masterOutEnabled() const
{
    return m_mixer.masterOutput().enabled;
}

double AudioMixerModel::masterOutVolume() const
{
    return m_mixer.masterOutput().volume;
}

int AudioMixerModel::masterOutDeviceIndex() const
{
    return deviceIndex(m_mixer.masterOutput().deviceId);
}

bool AudioMixerModel::outputsShareDevice() const
{
    return m_mixer.masterOutput().enabled && m_mixer.monitor().enabled &&
           masterOutDeviceIndex() == monitorDeviceIndex();
}

int AudioMixerModel::deviceIndex(const QString& id) const
{
    if (id.isEmpty() || !m_outputMonitor) {
        return 0;
    }
    const auto devices = m_outputMonitor->devices();
    for (int i = 0; i < devices.size(); ++i) {
        if (devices.at(i).id == id) {
            return i + 1;
        }
    }
    return 0; // saved device not connected: the default output is used
}

bool AudioMixerModel::monitorExclusive() const
{
    return m_mixer.monitor().exclusive;
}

bool AudioMixerModel::monitorExclusiveAvailable() const
{
    return exclusiveCapable(m_mixer.monitor().deviceId);
}

bool AudioMixerModel::masterOutExclusive() const
{
    return m_mixer.masterOutput().exclusive;
}

bool AudioMixerModel::masterOutExclusiveAvailable() const
{
    return exclusiveCapable(m_mixer.masterOutput().deviceId);
}

bool AudioMixerModel::monitorExclusiveRefused() const
{
    return m_mixer.monitor().exclusive && m_mixer.exclusiveRefused().contains(m_mixer.monitor().deviceId);
}

bool AudioMixerModel::masterOutExclusiveRefused() const
{
    return m_mixer.masterOutput().exclusive &&
           m_mixer.exclusiveRefused().contains(m_mixer.masterOutput().deviceId);
}

void AudioMixerModel::retryExclusive(const QString& deviceId)
{
    QStringList refused = m_mixer.exclusiveRefused();
    if (refused.removeAll(deviceId) == 0) {
        return;
    }
    qCInfo(lcUi).noquote() << "Exclusive mode is tried again on" << deviceId;
    m_mixer.setExclusiveRefused(refused);
    m_settings.setExclusiveRefusedDevices(refused);
}

bool AudioMixerModel::keepsExclusive(bool wasEnabled, const QString& previousId, bool enabled,
                                     const QString& deviceId) const
{
    if (wasEnabled && !enabled) {
        return false; // switched off: it comes back shared
    }
    // Another device that cannot be exclusive (an ASIO driver's outputs, the default output):
    // the box is ticked again for a device that can, on purpose (user request 2027-01-02).
    return deviceId == previousId || exclusiveCapable(deviceId);
}

bool AudioMixerModel::exclusiveCapable(const QString& id) const
{
    if (id.isEmpty() || !m_outputMonitor) {
        return false;
    }
    const auto device = m_outputMonitor->find(id, {});
    return device && device->exclusiveCapable;
}

QString AudioMixerModel::deviceIdAt(int index) const
{
    if (index > 0 && m_outputMonitor) {
        const auto devices = m_outputMonitor->devices();
        if (index - 1 < devices.size()) {
            return devices.at(index - 1).id;
        }
    }
    return {};
}

QString AudioMixerModel::statusText() const
{
    switch (m_engine.status()) {
    case audio::AudioStatus::Stopped:
        return tr("Stopped");
    case audio::AudioStatus::Starting:
        return tr("Starting…");
    case audio::AudioStatus::Running:
        return m_engine.statusMessage().isEmpty() ? tr("Running") : m_engine.statusMessage();
    case audio::AudioStatus::Error:
        return m_engine.statusMessage().isEmpty() ? tr("Error") : m_engine.statusMessage();
    }
    return {};
}

bool AudioMixerModel::hasError() const
{
    return m_engine.status() == audio::AudioStatus::Error;
}

bool AudioMixerModel::updateChannel(const QString& inputId,
                                    const std::function<void(application::ChannelAudio&)>& edit)
{
    const QUuid id(inputId);
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        return false;
    }
    const auto input = std::find_if(project->inputs.begin(), project->inputs.end(),
                                    [&id](const auto& candidate) { return candidate.id == id; });
    if (input == project->inputs.end()) {
        return report(false, tr("The input no longer exists."));
    }
    application::ChannelAudio audio = input->audio;
    edit(audio);
    if (audio == input->audio) {
        return true;
    }
    auto result = m_projectManager.updateInputAudio(id, audio);
    return report(result.hasValue(), result ? QString() : result.error().userMessage());
}

bool AudioMixerModel::setVolumeDb(const QString& inputId, double decibels)
{
    return updateChannel(inputId, [decibels](application::ChannelAudio& audio) {
        audio.volume = faderAmplitude(decibels);
    });
}

bool AudioMixerModel::setGainDb(const QString& inputId, double decibels)
{
    return updateChannel(inputId, [decibels](application::ChannelAudio& audio) {
        audio.gainDb = std::clamp(decibels, application::kMinGainDb, application::kMaxGainDb);
    });
}

bool AudioMixerModel::setMuted(const QString& inputId, bool muted)
{
    return updateChannel(inputId, [muted](application::ChannelAudio& audio) { audio.muted = muted; });
}

bool AudioMixerModel::setFollowsVideo(const QString& inputId, bool followsVideo)
{
    return updateChannel(inputId, [followsVideo](application::ChannelAudio& audio) {
        audio.followsVideo = followsVideo;
    });
}

void AudioMixerModel::setSolo(const QString& inputId, bool solo)
{
    m_mixer.setSolo(QUuid(inputId), solo);
}

bool AudioMixerModel::setPan(const QString& inputId, double pan)
{
    return updateChannel(inputId, [pan](application::ChannelAudio& audio) {
        audio.pan = std::clamp(pan, -application::kMaxPan, application::kMaxPan);
    });
}

bool AudioMixerModel::setDelayMs(const QString& inputId, int delayMs)
{
    return updateChannel(inputId, [delayMs](application::ChannelAudio& audio) {
        audio.delayMs = std::clamp(delayMs, 0, application::kMaxDelayMs);
    });
}

bool AudioMixerModel::setRoute(const QString& inputId, const QString& busName, bool routed)
{
    const auto bus = application::audioBusFromName(busName);
    if (!bus) {
        return report(false, tr("Unknown audio bus '%1'.").arg(busName));
    }
    return updateChannel(inputId, [bus, routed](application::ChannelAudio& audio) {
        audio.routes[static_cast<std::size_t>(application::busIndex(*bus))] = routed;
    });
}

QVariantMap AudioMixerModel::channelFilters(const QString& inputId) const
{
    const auto& project = m_projectManager.currentProject();
    const application::InputDefinition* input =
        project ? m_projectManager.findInput(QUuid(inputId)) : nullptr;
    const application::ChannelAudio audio = input ? input->audio : application::ChannelAudio{};
    return {
        {QStringLiteral("delayMs"), audio.delayMs},
        {QStringLiteral("channels"), application::inputChannelsName(audio.channels)},
        {QStringLiteral("eq"), QVariantMap{{QStringLiteral("enabled"), audio.eq.enabled},
                                           {QStringLiteral("lowDb"), audio.eq.lowDb},
                                           {QStringLiteral("midDb"), audio.eq.midDb},
                                           {QStringLiteral("highDb"), audio.eq.highDb}}},
        {QStringLiteral("compressor"),
         QVariantMap{{QStringLiteral("enabled"), audio.compressor.enabled},
                     {QStringLiteral("thresholdDb"), audio.compressor.thresholdDb},
                     {QStringLiteral("ratio"), audio.compressor.ratio},
                     {QStringLiteral("makeupDb"), audio.compressor.makeupDb}}},
        {QStringLiteral("gate"), QVariantMap{{QStringLiteral("enabled"), audio.gate.enabled},
                                             {QStringLiteral("thresholdDb"), audio.gate.thresholdDb}}},
    };
}

bool AudioMixerModel::setChannelFilters(const QString& inputId, const QVariantMap& filters)
{
    return updateChannel(inputId, [&filters](application::ChannelAudio& audio) {
        audio.delayMs = std::clamp(filters.value(QStringLiteral("delayMs"), audio.delayMs).toInt(), 0,
                                   application::kMaxDelayMs);
        if (filters.contains(QStringLiteral("channels"))) {
            audio.channels = application::inputChannelsFromName(
                                 filters.value(QStringLiteral("channels")).toString())
                                 .value_or(audio.channels);
        }
        const QVariantMap eq = filters.value(QStringLiteral("eq")).toMap();
        if (!eq.isEmpty()) {
            const auto band = [&eq](const char* key, double current) {
                return std::clamp(eq.value(QLatin1String(key), current).toDouble(),
                                  application::kMinEqDb, application::kMaxEqDb);
            };
            audio.eq = {eq.value(QStringLiteral("enabled"), audio.eq.enabled).toBool(),
                        band("lowDb", audio.eq.lowDb), band("midDb", audio.eq.midDb),
                        band("highDb", audio.eq.highDb)};
        }
        const QVariantMap comp = filters.value(QStringLiteral("compressor")).toMap();
        if (!comp.isEmpty()) {
            audio.compressor = {
                comp.value(QStringLiteral("enabled"), audio.compressor.enabled).toBool(),
                std::clamp(comp.value(QStringLiteral("thresholdDb"), audio.compressor.thresholdDb).toDouble(),
                           application::kMinCompressorThresholdDb, application::kMaxCompressorThresholdDb),
                std::clamp(comp.value(QStringLiteral("ratio"), audio.compressor.ratio).toDouble(),
                           application::kMinCompressorRatio, application::kMaxCompressorRatio),
                std::clamp(comp.value(QStringLiteral("makeupDb"), audio.compressor.makeupDb).toDouble(),
                           0.0, application::kMaxMakeupDb)};
        }
        const QVariantMap gate = filters.value(QStringLiteral("gate")).toMap();
        if (!gate.isEmpty()) {
            audio.gate = {gate.value(QStringLiteral("enabled"), audio.gate.enabled).toBool(),
                          std::clamp(gate.value(QStringLiteral("thresholdDb"), audio.gate.thresholdDb).toDouble(),
                                     application::kMinGateThresholdDb, application::kMaxGateThresholdDb)};
        }
    });
}

bool AudioMixerModel::updateBus(const QString& busName,
                                const std::function<void(application::BusAudio&)>& edit)
{
    const auto& project = m_projectManager.currentProject();
    const auto bus = application::audioBusFromName(busName);
    if (!project || !bus) {
        return false;
    }
    application::BusAudio audio = application::busAudio(*project, *bus);
    edit(audio);
    auto result = m_projectManager.updateBusAudio(*bus, audio);
    emit masterChanged();
    return report(result.hasValue(), result ? QString() : result.error().userMessage());
}

bool AudioMixerModel::setBusVolumeDb(const QString& busName, double decibels)
{
    return updateBus(busName, [decibels](application::BusAudio& audio) {
        audio.volume = faderAmplitude(decibels);
    });
}

bool AudioMixerModel::setBusMuted(const QString& busName, bool muted)
{
    return updateBus(busName, [muted](application::BusAudio& audio) { audio.muted = muted; });
}

bool AudioMixerModel::setBusLimiter(const QString& busName, bool limiter)
{
    return updateBus(busName, [limiter](application::BusAudio& audio) { audio.limiter = limiter; });
}

void AudioMixerModel::setMonitorSource(const QString& busName)
{
    audio::MonitorSettings monitor = m_mixer.monitor();
    monitor.source = application::audioBusFromName(busName).value_or(application::AudioBus::Master);
    m_mixer.setMonitor(monitor);
    m_settings.setMonitorSource(application::audioBusName(monitor.source));
    if (auto saved = m_settings.save(); !saved) {
        qCWarning(lcUi).noquote() << saved.error().toString();
    }
}

bool AudioMixerModel::setMasterVolumeDb(double decibels)
{
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        return false;
    }
    application::MasterAudio master = project->masterAudio;
    master.volume = faderAmplitude(decibels);
    if (master == project->masterAudio) {
        return true;
    }
    auto result = m_projectManager.updateMasterAudio(master);
    emit masterChanged();
    return report(result.hasValue(), result ? QString() : result.error().userMessage());
}

bool AudioMixerModel::setMasterMuted(bool muted)
{
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        return false;
    }
    application::MasterAudio master = project->masterAudio;
    master.muted = muted;
    auto result = m_projectManager.updateMasterAudio(master);
    emit masterChanged();
    return report(result.hasValue(), result ? QString() : result.error().userMessage());
}

void AudioMixerModel::setMonitorEnabled(bool enabled)
{
    const audio::MonitorSettings& current = m_mixer.monitor();
    applyMonitor(enabled, current.deviceId, current.volume);
}

void AudioMixerModel::setMonitorDeviceIndex(int index)
{
    QString deviceId;
    if (index > 0 && m_outputMonitor) {
        const auto devices = m_outputMonitor->devices();
        if (index - 1 < devices.size()) {
            deviceId = devices.at(index - 1).id;
        }
    }
    const audio::MonitorSettings& current = m_mixer.monitor();
    applyMonitor(current.enabled, deviceId, current.volume);
}

void AudioMixerModel::setMonitorVolume(double volume)
{
    const audio::MonitorSettings& current = m_mixer.monitor();
    applyMonitor(current.enabled, current.deviceId, std::clamp(volume, 0.0, 1.0));
}

void AudioMixerModel::applyMonitor(bool enabled, const QString& deviceId, double volume)
{
    const audio::MonitorSettings& current = m_mixer.monitor();
    const bool exclusive = current.exclusive && keepsExclusive(current.enabled, current.deviceId, enabled, deviceId);
    if (exclusive != current.exclusive) {
        m_settings.setMonitorExclusive(exclusive);
    }
    m_mixer.setMonitor({enabled, deviceId, volume, current.source, exclusive});
    m_settings.setMonitor(enabled, deviceId, volume);
    if (auto saved = m_settings.save(); !saved) {
        qCWarning(lcUi).noquote() << saved.error().toString();
    }
}

void AudioMixerModel::setMasterOutEnabled(bool enabled)
{
    const audio::OutputSettings& current = m_mixer.masterOutput();
    applyMasterOutput(enabled, current.deviceId, current.volume);
}

void AudioMixerModel::setMasterOutDeviceIndex(int index)
{
    const audio::OutputSettings& current = m_mixer.masterOutput();
    applyMasterOutput(current.enabled, deviceIdAt(index), current.volume);
}

void AudioMixerModel::setMasterOutVolume(double volume)
{
    const audio::OutputSettings& current = m_mixer.masterOutput();
    applyMasterOutput(current.enabled, current.deviceId, std::clamp(volume, 0.0, 1.0));
}

void AudioMixerModel::applyMasterOutput(bool enabled, const QString& deviceId, double volume)
{
    const audio::OutputSettings& current = m_mixer.masterOutput();
    const bool exclusive = current.exclusive && keepsExclusive(current.enabled, current.deviceId, enabled, deviceId);
    if (exclusive != current.exclusive) {
        m_settings.setMasterOutExclusive(exclusive);
    }
    m_mixer.setMasterOutput({enabled, deviceId, volume, exclusive});
    m_settings.setMasterOutput(enabled, deviceId, volume);
    if (auto saved = m_settings.save(); !saved) {
        qCWarning(lcUi).noquote() << saved.error().toString();
    }
}

void AudioMixerModel::setMonitorExclusive(bool exclusive)
{
    audio::MonitorSettings monitor = m_mixer.monitor();
    if (exclusive) {
        retryExclusive(monitor.deviceId);
    }
    monitor.exclusive = exclusive;
    m_mixer.setMonitor(monitor);
    m_settings.setMonitorExclusive(exclusive);
    if (auto saved = m_settings.save(); !saved) {
        qCWarning(lcUi).noquote() << saved.error().toString();
    }
}

void AudioMixerModel::setMasterOutExclusive(bool exclusive)
{
    audio::OutputSettings output = m_mixer.masterOutput();
    if (exclusive) {
        retryExclusive(output.deviceId);
    }
    output.exclusive = exclusive;
    m_mixer.setMasterOutput(output);
    m_settings.setMasterOutExclusive(exclusive);
    if (auto saved = m_settings.save(); !saved) {
        qCWarning(lcUi).noquote() << saved.error().toString();
    }
}

void AudioMixerModel::clearError()
{
    report(true, {});
}

void AudioMixerModel::rebuildRows()
{
    QList<Row> rows;
    for (const audio::ChannelMix& channel : m_mixer.state().channels) {
        rows.append(Row{channel.id, {kMeterFloorDb, kMeterFloorDb}});
    }
    const bool sameIds = std::equal(rows.begin(), rows.end(), m_rows.begin(), m_rows.end(),
                                    [](const Row& a, const Row& b) { return a.id == b.id; });
    if (sameIds) {
        if (!m_rows.isEmpty()) {
            emit dataChanged(index(0), index(static_cast<int>(m_rows.size()) - 1));
        }
    } else {
        beginResetModel();
        m_rows = rows;
        endResetModel();
        emit countChanged();
    }
    if (hasProject()) {
        m_levelTimer.start();
    } else {
        m_levelTimer.stop();
        m_masterPeak = {kMeterFloorDb, kMeterFloorDb};
        m_auxPeaks = {{{kMeterFloorDb, kMeterFloorDb}, {kMeterFloorDb, kMeterFloorDb}}};
        emit levelsChanged();
        m_loudness = {kMeterFloorDb, kMeterFloorDb, kMeterFloorDb};
        emit loudnessChanged();
    }
}

void AudioMixerModel::onMixChanged()
{
    rebuildRows();
    emit masterChanged();
}

void AudioMixerModel::pollLevels()
{
    const audio::AudioLevels levels = m_engine.levels();
    bool channelsChanged = false;
    for (int i = 0; i < m_rows.size(); ++i) {
        Row& row = m_rows[i];
        const audio::Level level = levels.channels.value(row.id);
        const std::array<double, 2> peak{meterValue(level.peak[0]), meterValue(level.peak[1])};
        if (std::abs(peak[0] - row.peak[0]) >= kMeterResolutionDb ||
            std::abs(peak[1] - row.peak[1]) >= kMeterResolutionDb) {
            row.peak = peak;
            channelsChanged = true;
            emit dataChanged(index(i), index(i), {PeakLeftRole, PeakRightRole});
        }
    }
    if (channelsChanged) {
        emit channelLevelsChanged();
    }
    const std::array<double, 2> master{meterValue(levels.master.peak[0]),
                                       meterValue(levels.master.peak[1])};
    const std::array<std::array<double, 2>, 2> aux{
        {{meterValue(levels.busA.peak[0]), meterValue(levels.busA.peak[1])},
         {meterValue(levels.busB.peak[0]), meterValue(levels.busB.peak[1])}}};
    if (master != m_masterPeak || aux != m_auxPeaks) {
        m_masterPeak = master;
        m_auxPeaks = aux;
        emit levelsChanged();
    }
    // Loudness is shown with one decimal: report changes of 0.1 LU and more.
    const audio::Loudness measured = m_engine.masterLoudness();
    const audio::Loudness loudness{meterValue(measured.momentary), meterValue(measured.shortTerm),
                                   meterValue(measured.integrated)};
    const auto moved = [](double a, double b) { return std::abs(a - b) >= 0.1; };
    if (moved(loudness.momentary, m_loudness.momentary) || moved(loudness.shortTerm, m_loudness.shortTerm) ||
        moved(loudness.integrated, m_loudness.integrated)) {
        m_loudness = loudness;
        emit loudnessChanged();
    }
}

void AudioMixerModel::resetLoudness()
{
    m_engine.resetLoudness();
    pollLevels();
}

double AudioMixerModel::peakOf(const QString& inputId) const
{
    const QUuid id = QUuid::fromString(inputId);
    for (const Row& row : m_rows) {
        if (row.id == id) {
            return std::max(row.peak[0], row.peak[1]);
        }
    }
    return kMeterFloorDb;
}

bool AudioMixerModel::report(bool ok, const QString& message)
{
    if (!ok) {
        qCWarning(lcUi).noquote() << "Audio mixer operation failed:" << message;
    }
    const QString next = ok ? QString() : message;
    if (next != m_lastError) {
        m_lastError = next;
        emit lastErrorChanged();
    }
    return ok;
}

} // namespace fusion::ui
