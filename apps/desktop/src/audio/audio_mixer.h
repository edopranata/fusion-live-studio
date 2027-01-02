#pragma once

#include "audio/audio_engine.h"
#include "audio/mix_state.h"

#include <QObject>
#include <QSet>
#include <QUuid>

namespace fusion::application {
class ProjectManager;
}
namespace fusion::switcher {
class Switcher;
}

namespace fusion::audio {

// Audio mixer: turns the project's channel and master settings, the switcher state (for
// audio-follows-video) and the operator's solo and monitor choices into the MixState of the
// AudioEngine. Starts the engine when a project is open and stops it when it closes.
//
// Channels exist for inputs that have audio (application::hasAudio), in input order.
// Solo is live state (not saved) and only affects the monitor mix. Use from the UI thread.
class AudioMixer : public QObject {
    Q_OBJECT

public:
    AudioMixer(application::ProjectManager& projectManager, switcher::Switcher& switcher,
               AudioEngine& engine, QObject* parent = nullptr);
    ~AudioMixer() override;

    [[nodiscard]] const MixState& state() const { return m_state; }

    void setSolo(const QUuid& inputId, bool solo);
    [[nodiscard]] bool isSolo(const QUuid& inputId) const { return m_solo.contains(inputId); }

    void setMonitor(const MonitorSettings& monitor);
    [[nodiscard]] const MonitorSettings& monitor() const { return m_monitor; }
    void setMasterOutput(const OutputSettings& output);
    [[nodiscard]] const OutputSettings& masterOutput() const { return m_masterOutput; }
    // AudioEngine::setExclusiveRefused.
    void setExclusiveRefused(const QStringList& deviceIds);
    [[nodiscard]] const QStringList& exclusiveRefused() const { return m_exclusiveRefused; }

    // Stops the engine synchronously (application shutdown).
    void shutdown();

signals:
    // The channel list, a channel setting, solo, or master settings changed.
    void stateChanged();
    void monitorChanged();
    void masterOutputChanged();
    // AudioEngine::exclusiveRefused (the device is already in exclusiveRefused()).
    void exclusiveRefusedDevice(const QString& deviceId);

private:
    void onProjectChanged();
    void publish();

    application::ProjectManager& m_projectManager;
    switcher::Switcher& m_switcher;
    AudioEngine& m_engine;
    QSet<QUuid> m_solo;
    MonitorSettings m_monitor;
    OutputSettings m_masterOutput;
    QStringList m_exclusiveRefused;
    MixState m_state;
    int m_sampleRate = 0;
    bool m_shutDown = false;
};

} // namespace fusion::audio
