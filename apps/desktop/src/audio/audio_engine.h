#pragma once

#include "audio/loudness_meter.h"
#include "audio/mix_state.h"

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUuid>

#include <array>
#include <limits>

namespace fusion::audio {

enum class AudioStatus { Stopped, Starting, Running, Error };

// How long the engine holds the mix before the outputs play it (Settings › Application ›
// Sound, core::AppSettingsData::audioLatency): Normal about 55 ms, Low about 35 ms, Lowest
// about 15 ms (for sound cards' ASIO drivers; inputs in larger blocks are played later).
enum class Latency { Normal, Low, Lowest };

[[nodiscard]] inline Latency latencyFromSetting(const QString& value)
{
    if (value == QLatin1String("lowest")) {
        return Latency::Lowest;
    }
    return value == QLatin1String("low") ? Latency::Low : Latency::Normal;
}

[[nodiscard]] QString audioStatusName(AudioStatus status);

// Level of a stereo signal in dBFS (−∞ for silence), measured over the last interval.
struct Level {
    static constexpr double kSilence = -std::numeric_limits<double>::infinity();
    std::array<double, 2> peak{kSilence, kSilence};
    std::array<double, 2> rms{kSilence, kSilence};
};

// Post-fader levels of the channels (by input id) and of the buses (after their fader
// and limiter).
struct AudioLevels {
    QHash<QUuid, Level> channels;
    Level master;
    Level busA;
    Level busB;

    [[nodiscard]] const Level& bus(application::AudioBus which) const
    {
        switch (which) {
        case application::AudioBus::A: return busA;
        case application::AudioBus::B: return busB;
        case application::AudioBus::Master: break;
        }
        return master;
    }
};

// Where and how loud the monitor mix is heard (headphones/speakers). A machine setting,
// not part of the project.
struct MonitorSettings {
    bool enabled = false;
    QString deviceId; // empty: system default output
    double volume = 1.0;
    // Bus heard on the monitor (Milestone 7c).
    application::AudioBus source = application::AudioBus::Master;
    // OutputSettings::exclusive.
    bool exclusive = false;

    bool operator==(const MonitorSettings&) const = default;
};

// The master mix played on an output device of this computer (a sound card, a mixing desk
// over USB, the headphone jack): the sound system of the venue. The master as streamed, after
// its fader and limiter; solo does not change it.
struct OutputSettings {
    bool enabled = false;
    QString deviceId; // empty: the system's default output
    double volume = 1.0;
    // Windows: the device is opened in WASAPI exclusive mode, past Windows' own mixer (a
    // shorter buffer: 5 ms instead of 22 ms on a laptop's speakers), and no other program is
    // heard on it meanwhile. Only for a device chosen by name that Windows lists (not the
    // default output, not ASIO); a device that refuses it plays shared instead.
    bool exclusive = false;

    bool operator==(const OutputSettings&) const = default;
};

// Mixes input audio into the master bus (and the monitor). Implemented by the media
// integration; tests use fakes. Use from the UI thread; implementations do their real-time
// work on their own threads and must never block it on the UI thread.
class AudioEngine : public QObject {
    Q_OBJECT

public:
    explicit AudioEngine(QObject* parent = nullptr) : QObject(parent) {}

    // Starts mixing at the sample rate (silence until channels are set). Must not block.
    virtual void start(int sampleRate) = 0;
    virtual void stop() = 0;
    virtual void stopBlocking() { stop(); }
    // Channels, gains and AFV. Gain changes apply at once; a changed channel set may rebuild.
    virtual void setState(const MixState& state) = 0;
    virtual void setMonitor(const MonitorSettings& monitor) = 0;
    virtual void setMasterOutput(const OutputSettings& output) { Q_UNUSED(output) }
    // How soon the outputs play the mix (core::AppSettingsData::audioLatency); sound from the
    // network keeps the normal allowance. A running engine is built again (a short break in
    // the sound).
    virtual void setLatency(Latency latency) { Q_UNUSED(latency) }
    // Output devices that did not keep their rate in exclusive mode (exclusiveRefused): they
    // are opened shared even where OutputSettings::exclusive asks otherwise.
    virtual void setExclusiveRefused(const QStringList& deviceIds) { Q_UNUSED(deviceIds) }
    // Newest measured levels. Safe to call often (meters poll it).
    [[nodiscard]] virtual AudioLevels levels() const = 0;
    // Loudness of the master (EBU R128), measured on what the encoders get. Engines that
    // do not measure it report silence.
    [[nodiscard]] virtual Loudness masterLoudness() const { return {}; }
    // Starts the master's integrated loudness again (a new show or stream).
    virtual void resetLoudness() {}

    [[nodiscard]] AudioStatus status() const { return m_status; }
    [[nodiscard]] const QString& statusMessage() const { return m_statusMessage; }

signals:
    void statusChanged();
    // An output device opened exclusively did not keep its rate: it now plays shared, and is
    // to be remembered (setExclusiveRefused).
    void exclusiveRefused(const QString& deviceId);

protected:
    void setStatus(AudioStatus status, const QString& message = {});

private:
    AudioStatus m_status = AudioStatus::Stopped;
    QString m_statusMessage;
};

} // namespace fusion::audio
