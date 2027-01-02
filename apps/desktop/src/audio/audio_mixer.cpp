#include "audio/audio_mixer.h"

#include "application/project_manager.h"
#include "core/logging.h"
#include "switcher/switcher.h"

#include <algorithm>

namespace fusion::audio {

AudioMixer::AudioMixer(application::ProjectManager& projectManager, switcher::Switcher& switcher,
                       AudioEngine& engine, QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_switcher(switcher), m_engine(engine)
{
    using application::ProjectManager;
    connect(&m_projectManager, &ProjectManager::projectChanged, this, &AudioMixer::onProjectChanged);
    connect(&m_projectManager, &ProjectManager::inputsChanged, this, &AudioMixer::publish);
    connect(&m_projectManager, &ProjectManager::audioChanged, this, &AudioMixer::publish);
    connect(&m_projectManager, &ProjectManager::scenesChanged, this, &AudioMixer::publish);
    connect(&m_switcher, &switcher::Switcher::programChanged, this, &AudioMixer::publish);
    connect(&m_switcher, &switcher::Switcher::transitionChanged, this, &AudioMixer::publish);
    connect(&m_switcher, &switcher::Switcher::manualPositionChanged, this, &AudioMixer::publish);
    connect(&m_switcher, &switcher::Switcher::layersChanged, this, &AudioMixer::publish);
    connect(&m_engine, &AudioEngine::exclusiveRefused, this, [this](const QString& deviceId) {
        if (!m_exclusiveRefused.contains(deviceId)) {
            m_exclusiveRefused.append(deviceId);
        }
        emit exclusiveRefusedDevice(deviceId);
    });
    onProjectChanged();
}

AudioMixer::~AudioMixer() = default;

void AudioMixer::setSolo(const QUuid& inputId, bool solo)
{
    const bool changed = solo ? !m_solo.contains(inputId) : m_solo.contains(inputId);
    if (!changed) {
        return;
    }
    if (solo) {
        m_solo.insert(inputId);
    } else {
        m_solo.remove(inputId);
    }
    publish();
}

void AudioMixer::setMonitor(const MonitorSettings& monitor)
{
    if (monitor == m_monitor) {
        return;
    }
    // Logged when it is switched, moved to another device or bus, not for each step of its volume
    // slider (dozens a second while it is dragged).
    if (monitor.enabled != m_monitor.enabled || monitor.deviceId != m_monitor.deviceId
        || monitor.source != m_monitor.source || monitor.exclusive != m_monitor.exclusive) {
        qCInfo(lcAudio).noquote() << "Monitor" << (monitor.enabled ? "on" : "off")
                                  << (monitor.deviceId.isEmpty() ? QStringLiteral("(default output)") : monitor.deviceId)
                                  << (monitor.exclusive ? "exclusive" : "shared");
    }
    m_monitor = monitor;
    if (!m_shutDown) {
        m_engine.setMonitor(m_monitor);
    }
    publish(); // the monitored bus is part of the mix state
    emit monitorChanged();
}

void AudioMixer::setMasterOutput(const OutputSettings& output)
{
    if (output == m_masterOutput) {
        return;
    }
    // Logged when it is switched or moved to another device, not for each step of its volume
    // slider (dozens a second while it is dragged).
    if (output.enabled != m_masterOutput.enabled || output.deviceId != m_masterOutput.deviceId ||
        output.exclusive != m_masterOutput.exclusive) {
        qCInfo(lcAudio).noquote() << "Master output" << (output.enabled ? "on" : "off")
                                  << (output.deviceId.isEmpty() ? QStringLiteral("(default output)") : output.deviceId)
                                  << (output.exclusive ? "exclusive" : "shared");
    }
    m_masterOutput = output;
    if (!m_shutDown) {
        m_engine.setMasterOutput(m_masterOutput);
    }
    emit masterOutputChanged();
}

void AudioMixer::setExclusiveRefused(const QStringList& deviceIds)
{
    if (deviceIds == m_exclusiveRefused) {
        return;
    }
    m_exclusiveRefused = deviceIds;
    if (!m_shutDown) {
        m_engine.setExclusiveRefused(m_exclusiveRefused);
    }
}

void AudioMixer::shutdown()
{
    m_shutDown = true;
    m_engine.stopBlocking();
}

void AudioMixer::onProjectChanged()
{
    if (m_shutDown) {
        return;
    }
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        m_sampleRate = 0;
        m_solo.clear();
        m_engine.stop();
        publish();
        return;
    }
    if (project->settings.audioSampleRate != m_sampleRate) {
        m_sampleRate = project->settings.audioSampleRate;
        m_engine.setMonitor(m_monitor);
        m_engine.setMasterOutput(m_masterOutput);
        m_engine.start(m_sampleRate);
    }
    publish();
}

void AudioMixer::publish()
{
    MixState next;
    next.monitorBus = m_monitor.source;
    const auto& project = m_projectManager.currentProject();
    if (project) {
        QSet<QUuid> present;
        for (const auto& input : project->inputs) {
            if (!application::hasAudio(input)) {
                continue;
            }
            present.insert(input.id);
            ChannelMix channel;
            channel.id = input.id;
            channel.gain = application::channelGain(input.audio);
            channel.trim = application::decibelsToAmplitude(input.audio.gainDb);
            channel.followsVideo = input.audio.followsVideo;
            channel.solo = m_solo.contains(input.id);
            channel.routes = input.audio.routes;
            // Its own sound waits as long as its picture (e.g. a camera's microphone).
            channel.delayMs = input.audio.delayMs + application::pictureDelayMs(input);
            channel.jitterMs = application::soundJitterMs(input);
            channel.networkSound = application::soundComesOverNetwork(input);
            channel.processing = input.audio;
            next.channels.push_back(std::move(channel));
            if (input.type == application::InputType::RemoteGuest) {
                next.mixMinus.push_back(input.id);
            }
        }
        std::sort(next.mixMinus.begin(), next.mixMinus.end());
        m_solo.intersect(present); // solo of removed channels ends
        for (application::AudioBus bus : application::kAudioBuses) {
            const application::BusAudio& settings = application::busAudio(*project, bus);
            const auto index = static_cast<std::size_t>(application::busIndex(bus));
            next.busGains[index] = settings.muted ? 0.0 : settings.volume;
            next.limiters[index] = settings.limiter;
        }
        // Inputs on Program layers are on air all the time, whatever Program shows.
        const auto withLayers = [this](std::vector<QUuid> ids) {
            for (const QUuid& id : m_switcher.layerInputs()) {
                if (std::find(ids.begin(), ids.end(), id) == ids.end()) {
                    ids.push_back(id);
                }
            }
            return ids;
        };
        if (const auto& transition = m_switcher.transition()) {
            next.fade = AfvFade{withLayers(onAirInputs(*project, transition->from)),
                                withLayers(onAirInputs(*project, transition->to)), transition->start,
                                transition->duration, transition->position};
        } else {
            next.onAir = withLayers(onAirInputs(*project, m_switcher.program()));
        }
    }
    if (next == m_state) {
        return;
    }
    // Delays set by hand (and by the picture's delay) in the log: the sound's real timing is
    // then known (the engine logs the total with the jitter allowance).
    if (project) {
        for (const ChannelMix& channel : next.channels) {
            const auto before = std::find_if(m_state.channels.begin(), m_state.channels.end(),
                                             [&](const ChannelMix& old) { return old.id == channel.id; });
            const int was = before == m_state.channels.end() ? 0 : before->delayMs;
            if (channel.delayMs != was) {
                const auto input = std::find_if(project->inputs.begin(), project->inputs.end(),
                                                [&](const auto& candidate) { return candidate.id == channel.id; });
                qCInfo(lcAudio).noquote() << "Audio delay of"
                                          << (input == project->inputs.end() ? channel.id.toString(QUuid::WithoutBraces)
                                                                              : input->name)
                                          << ":" << channel.delayMs << "ms (was" << was << "ms)";
            }
        }
    }
    m_state = std::move(next);
    if (!m_shutDown) {
        m_engine.setState(m_state); // stored while stopped: a reopened project starts clean
    }
    emit stateChanged();
}

} // namespace fusion::audio
