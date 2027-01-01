#pragma once

#include "application/audio_settings.h"
#include "audio/loudness_meter.h"

#include <QAbstractListModel>
#include <QList>
#include <QPointer>
#include <QQmlEngine>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QUuid>

#include <array>
#include <functional>

namespace fusion::application {
class ProjectManager;
}
namespace fusion::audio {
class AudioEngine;
class AudioMixer;
}
namespace fusion::core {
class AppSettings;
}
namespace fusion::media {
class DeviceMonitor;
}

namespace fusion::ui {

// QML model of the audio mixer: one row per input with audio (fader, trim, mute, solo,
// AFV and meters), plus the master bus and the monitor output as properties.
//
// Faders and meters are in dBFS; a fader at or below minFaderDb is off. Meters are polled
// from the engine about 20 times per second while a project is open.
class AudioMixerModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("AudioMixerModel is provided by the application.")

    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(bool hasProject READ hasProject NOTIFY masterChanged)
    Q_PROPERTY(double minFaderDb READ minFaderDb CONSTANT)
    Q_PROPERTY(double maxFaderDb READ maxFaderDb CONSTANT)
    Q_PROPERTY(double minGainDb READ minGainDb CONSTANT)
    Q_PROPERTY(double maxGainDb READ maxGainDb CONSTANT)
    Q_PROPERTY(double masterVolumeDb READ masterVolumeDb NOTIFY masterChanged)
    Q_PROPERTY(bool masterMuted READ masterMuted NOTIFY masterChanged)
    Q_PROPERTY(bool masterLimiter READ masterLimiter NOTIFY masterChanged)
    // Auxiliary buses: [{name, label, volumeDb, muted, limiter}] (Bus A, Bus B).
    Q_PROPERTY(QVariantList buses READ buses NOTIFY masterChanged)
    // Peaks of the auxiliary buses: [[left, right], [left, right]].
    Q_PROPERTY(QVariantList busPeaks READ busPeaks NOTIFY levelsChanged)
    // Bus heard on the monitor: "master", "bus_a" or "bus_b".
    Q_PROPERTY(QString monitorSource READ monitorSource NOTIFY monitorChanged)
    Q_PROPERTY(int maxDelayMs READ maxDelayMs CONSTANT)
    Q_PROPERTY(double masterPeakLeft READ masterPeakLeft NOTIFY levelsChanged)
    Q_PROPERTY(double masterPeakRight READ masterPeakRight NOTIFY levelsChanged)
    // Loudness of the master in LUFS (EBU R128; kMeterFloorDb for silence): momentary
    // (400 ms), short-term (3 s) and integrated (since the stream started or resetLoudness).
    Q_PROPERTY(double loudnessMomentary READ loudnessMomentary NOTIFY loudnessChanged)
    Q_PROPERTY(double loudnessShortTerm READ loudnessShortTerm NOTIFY loudnessChanged)
    Q_PROPERTY(double loudnessIntegrated READ loudnessIntegrated NOTIFY loudnessChanged)
    Q_PROPERTY(bool monitorEnabled READ monitorEnabled NOTIFY monitorChanged)
    Q_PROPERTY(double monitorVolume READ monitorVolume NOTIFY monitorChanged)
    // "Default output" followed by the output devices; index of the chosen one.
    Q_PROPERTY(QStringList monitorDevices READ monitorDevices NOTIFY monitorChanged)
    Q_PROPERTY(int monitorDeviceIndex READ monitorDeviceIndex NOTIFY monitorChanged)
    // The master on an output device (the venue's sound system); the devices are
    // monitorDevices (0: the system's default output).
    Q_PROPERTY(bool masterOutEnabled READ masterOutEnabled NOTIFY masterOutputChanged)
    Q_PROPERTY(double masterOutVolume READ masterOutVolume NOTIFY masterOutputChanged)
    Q_PROPERTY(int masterOutDeviceIndex READ masterOutDeviceIndex NOTIFY masterOutputChanged)
    // Master output and monitor on the same device: both are heard there.
    Q_PROPERTY(bool outputsShareDevice READ outputsShareDevice NOTIFY masterOutputChanged)
    // Windows: the output's device opened exclusively (audio::OutputSettings::exclusive);
    // ...Available: the chosen device can be (a device Windows lists by name, not ASIO).
    Q_PROPERTY(bool monitorExclusive READ monitorExclusive NOTIFY monitorChanged)
    Q_PROPERTY(bool monitorExclusiveAvailable READ monitorExclusiveAvailable NOTIFY monitorChanged)
    Q_PROPERTY(bool masterOutExclusive READ masterOutExclusive NOTIFY masterOutputChanged)
    Q_PROPERTY(bool masterOutExclusiveAvailable READ masterOutExclusiveAvailable NOTIFY masterOutputChanged)
    // The chosen device did not keep its rate in exclusive mode: it plays shared (ticking the
    // box again tries once more).
    Q_PROPERTY(bool monitorExclusiveRefused READ monitorExclusiveRefused NOTIFY monitorChanged)
    Q_PROPERTY(bool masterOutExclusiveRefused READ masterOutExclusiveRefused NOTIFY masterOutputChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    Q_PROPERTY(bool hasError READ hasError NOTIFY statusChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

public:
    // Meters report this for silence (QML gets a finite number).
    static constexpr double kMeterFloorDb = -100.0;

    enum Role {
        InputIdRole = Qt::UserRole + 1,
        NameRole,
        TypeLabelRole,
        VolumeDbRole,
        GainDbRole,
        MutedRole,
        SoloRole,
        FollowsVideoRole,
        OnAirRole, // heard on the master now (AFV)
        PeakLeftRole,
        PeakRightRole,
        PanRole,
        DelayMsRole,
        RouteMasterRole,
        RouteARole,
        RouteBRole,
        FxActiveRole, // a filter is on or the channel is delayed
    };
    Q_ENUM(Role)

    AudioMixerModel(application::ProjectManager& projectManager, audio::AudioMixer& mixer,
                    audio::AudioEngine& engine, core::AppSettings& settings,
                    media::DeviceMonitor* outputMonitor, QObject* parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] bool hasProject() const;
    [[nodiscard]] static double minFaderDb();
    [[nodiscard]] static double maxFaderDb();
    [[nodiscard]] static double minGainDb();
    [[nodiscard]] static double maxGainDb();
    [[nodiscard]] double masterVolumeDb() const;
    [[nodiscard]] bool masterMuted() const;
    [[nodiscard]] bool masterLimiter() const;
    [[nodiscard]] QVariantList buses() const;
    [[nodiscard]] QVariantList busPeaks() const;
    [[nodiscard]] QString monitorSource() const;
    [[nodiscard]] static int maxDelayMs() { return application::kMaxDelayMs; }
    [[nodiscard]] double masterPeakLeft() const { return m_masterPeak[0]; }
    [[nodiscard]] double masterPeakRight() const { return m_masterPeak[1]; }
    [[nodiscard]] double loudnessMomentary() const { return m_loudness.momentary; }
    [[nodiscard]] double loudnessShortTerm() const { return m_loudness.shortTerm; }
    [[nodiscard]] double loudnessIntegrated() const { return m_loudness.integrated; }
    [[nodiscard]] bool monitorEnabled() const;
    [[nodiscard]] double monitorVolume() const;
    [[nodiscard]] QStringList monitorDevices() const;
    [[nodiscard]] int monitorDeviceIndex() const;
    [[nodiscard]] bool masterOutEnabled() const;
    [[nodiscard]] double masterOutVolume() const;
    [[nodiscard]] int masterOutDeviceIndex() const;
    [[nodiscard]] bool monitorExclusive() const;
    [[nodiscard]] bool monitorExclusiveAvailable() const;
    [[nodiscard]] bool masterOutExclusive() const;
    [[nodiscard]] bool masterOutExclusiveAvailable() const;
    [[nodiscard]] bool monitorExclusiveRefused() const;
    [[nodiscard]] bool masterOutExclusiveRefused() const;
    [[nodiscard]] bool outputsShareDevice() const;
    [[nodiscard]] QString statusText() const;
    [[nodiscard]] bool hasError() const;
    [[nodiscard]] const QString& lastError() const { return m_lastError; }

    // Louder channel of an input's peak meter in dB (kMeterFloorDb without a channel), for
    // views outside the mixer (multiview). Changes are signalled by channelLevelsChanged().
    [[nodiscard]] Q_INVOKABLE double peakOf(const QString& inputId) const;
    Q_INVOKABLE bool setVolumeDb(const QString& inputId, double decibels);
    Q_INVOKABLE bool setGainDb(const QString& inputId, double decibels);
    Q_INVOKABLE bool setMuted(const QString& inputId, bool muted);
    Q_INVOKABLE bool setFollowsVideo(const QString& inputId, bool followsVideo);
    Q_INVOKABLE void setSolo(const QString& inputId, bool solo);
    Q_INVOKABLE bool setPan(const QString& inputId, double pan);
    Q_INVOKABLE bool setDelayMs(const QString& inputId, int delayMs);
    // busName: "master", "bus_a" or "bus_b".
    Q_INVOKABLE bool setRoute(const QString& inputId, const QString& busName, bool routed);
    // {delayMs, channels ("stereo", "left", "right"), eq: {enabled, lowDb, midDb, highDb},
    // compressor: {enabled, thresholdDb, ratio, makeupDb}, gate: {enabled, thresholdDb}} of a
    // channel.
    [[nodiscard]] Q_INVOKABLE QVariantMap channelFilters(const QString& inputId) const;
    Q_INVOKABLE bool setChannelFilters(const QString& inputId, const QVariantMap& filters);
    Q_INVOKABLE bool setBusVolumeDb(const QString& busName, double decibels);
    Q_INVOKABLE bool setBusMuted(const QString& busName, bool muted);
    Q_INVOKABLE bool setBusLimiter(const QString& busName, bool limiter);
    Q_INVOKABLE void setMonitorSource(const QString& busName);
    Q_INVOKABLE bool setMasterVolumeDb(double decibels);
    Q_INVOKABLE bool setMasterMuted(bool muted);
    Q_INVOKABLE void setMonitorEnabled(bool enabled);
    Q_INVOKABLE void setMonitorDeviceIndex(int index);
    Q_INVOKABLE void setMonitorVolume(double volume);
    Q_INVOKABLE void setMasterOutEnabled(bool enabled);
    Q_INVOKABLE void setMasterOutDeviceIndex(int index);
    Q_INVOKABLE void setMasterOutVolume(double volume);
    Q_INVOKABLE void setMonitorExclusive(bool exclusive);
    Q_INVOKABLE void setMasterOutExclusive(bool exclusive);
    Q_INVOKABLE void clearError();
    // Starts the integrated loudness again.
    Q_INVOKABLE void resetLoudness();

    // Fader position (dB) for an amplitude, at least minFaderDb.
    [[nodiscard]] static double faderDb(double amplitude);
    // Amplitude for a fader position; at or below minFaderDb it is 0.
    [[nodiscard]] static double faderAmplitude(double decibels);

signals:
    void channelLevelsChanged();
    void countChanged();
    void masterChanged();
    void levelsChanged();
    void loudnessChanged();
    void monitorChanged();
    void masterOutputChanged();
    void statusChanged();
    void lastErrorChanged();

private:
    void rebuildRows();
    void onMixChanged();
    void pollLevels();
    void applyMonitor(bool enabled, const QString& deviceId, double volume);
    void applyMasterOutput(bool enabled, const QString& deviceId, double volume);
    [[nodiscard]] int deviceIndex(const QString& id) const;
    [[nodiscard]] QString deviceIdAt(int index) const;
    // A listed device that can be opened exclusively (media::MediaDevice::exclusiveCapable).
    [[nodiscard]] bool exclusiveCapable(const QString& id) const;
    // Whether an output's Exclusive box stays ticked when it is switched or moved: not when it
    // is switched off, nor on a device that cannot be exclusive.
    [[nodiscard]] bool keepsExclusive(bool wasEnabled, const QString& previousId, bool enabled,
                                      const QString& deviceId) const;
    // Forgets a refused device (the Exclusive box ticked again): it is tried once more.
    void retryExclusive(const QString& deviceId);
    bool updateChannel(const QString& inputId,
                       const std::function<void(application::ChannelAudio&)>& edit);
    bool updateBus(const QString& busName, const std::function<void(application::BusAudio&)>& edit);
    bool report(bool ok, const QString& message);

    struct Row {
        QUuid id;
        std::array<double, 2> peak{kMeterFloorDb, kMeterFloorDb};
    };

    application::ProjectManager& m_projectManager;
    audio::AudioMixer& m_mixer;
    audio::AudioEngine& m_engine;
    core::AppSettings& m_settings;
    QPointer<media::DeviceMonitor> m_outputMonitor;
    QList<Row> m_rows;
    std::array<double, 2> m_masterPeak{kMeterFloorDb, kMeterFloorDb};
    audio::Loudness m_loudness{kMeterFloorDb, kMeterFloorDb, kMeterFloorDb};
    std::array<std::array<double, 2>, 2> m_auxPeaks{{{kMeterFloorDb, kMeterFloorDb},
                                                     {kMeterFloorDb, kMeterFloorDb}}};
    QTimer m_levelTimer;
    QString m_lastError;
};

} // namespace fusion::ui
