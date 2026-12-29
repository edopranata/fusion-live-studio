#pragma once

#include "core/result.h"

#include <QString>
#include <QUuid>

#include <array>
#include <optional>

namespace fusion::application {

// Buses of the audio mixer (Milestone 7c): the master bus and two auxiliary buses. Each
// has its own fader, mute, limiter and meter; channels are routed to any of them. A bus
// can feed the stream, the recording or the monitor.
enum class AudioBus { Master, A, B };
inline constexpr int kAudioBusCount = 3;
inline constexpr std::array<AudioBus, kAudioBusCount> kAudioBuses{AudioBus::Master, AudioBus::A,
                                                                   AudioBus::B};

[[nodiscard]] inline int busIndex(AudioBus bus) { return static_cast<int>(bus); }
// "master", "bus_a", "bus_b" (database, JSON, settings).
[[nodiscard]] QString audioBusName(AudioBus bus);
[[nodiscard]] std::optional<AudioBus> audioBusFromName(const QString& name);
// "Master", "Bus A", "Bus B".
[[nodiscard]] QString audioBusLabel(AudioBus bus);
// Id under which the engine publishes the bus mix to the audio hub (encoders read it).
[[nodiscard]] QUuid audioBusHubId(AudioBus bus);
// Id under which the audio engine publishes a remote guest's mix-minus (the master without
// the guest's own sound) to the audio hub.
[[nodiscard]] QUuid mixMinusHubId(const QUuid& guestInput);

// Three-band equalizer of a channel: low shelf 120 Hz, peak 1 kHz, high shelf 8 kHz.
struct EqualizerSettings {
    bool enabled = false;
    double lowDb = 0.0;
    double midDb = 0.0;
    double highDb = 0.0;

    bool operator==(const EqualizerSettings&) const = default;
};

// Compressor of a channel (attack 10 ms, release 150 ms).
struct CompressorSettings {
    bool enabled = false;
    double thresholdDb = -18.0;
    double ratio = 4.0;
    double makeupDb = 0.0;

    bool operator==(const CompressorSettings&) const = default;
};

// Noise gate of a channel: closes (−80 dB) below the threshold (attack 1 ms, hold 100 ms,
// release 150 ms).
struct GateSettings {
    bool enabled = false;
    double thresholdDb = -50.0;

    bool operator==(const GateSettings&) const = default;
};

// Which sides of an input's sound the channel takes. A microphone on the first jack of a
// stereo sound card (Maono P2 "In 1/2") is heard on the left only: Left takes that side and
// plays it on both. Applied first, before the gate.
enum class InputChannels { Stereo, Left, Right };
// "stereo", "left", "right" (database).
[[nodiscard]] QString inputChannelsName(InputChannels channels);
[[nodiscard]] std::optional<InputChannels> inputChannelsFromName(const QString& name);

// Mixer settings of one input's audio channel. Stored with the input.
//
// The channel's contribution to the master bus is gain (trim) × volume (fader), and zero
// when muted. With followsVideo (AFV), the channel is only heard while its input is on
// Program (directly or as a layer of the Program scene) and fades with transitions.
struct ChannelAudio {
    double volume = 1.0; // fader, linear amplitude (1.0 = 0 dB)
    double gainDb = 0.0; // input trim
    bool muted = false;
    bool followsVideo = true;
    // Milestone 7c: stereo position (−1 left … +1 right), delay for lip-sync, routing to
    // the buses (post-fader, AFV applies to every bus) and the filters (gate → EQ →
    // compressor, before the fader).
    double pan = 0.0;
    int delayMs = 0;
    std::array<bool, kAudioBusCount> routes{true, false, false};
    EqualizerSettings eq;
    CompressorSettings compressor;
    GateSettings gate;
    InputChannels channels = InputChannels::Stereo;

    bool operator==(const ChannelAudio&) const = default;
};

// Bus settings (master, A, B). Stored with the project. The limiter keeps the bus output
// below −1 dBFS (fast attack, 100 ms release).
struct BusAudio {
    double volume = 1.0; // linear amplitude
    bool muted = false;
    bool limiter = false;

    bool operator==(const BusAudio&) const = default;
};
using MasterAudio = BusAudio;

inline constexpr double kMaxVolume = 3.16227766; // +10 dB
inline constexpr double kMinGainDb = -20.0;
inline constexpr double kMaxGainDb = 20.0;
// Faders show levels down to this; below it a fader is "off" (−∞ dB).
inline constexpr double kMinFaderDb = -60.0;
inline constexpr double kMaxPan = 1.0;
inline constexpr int kMaxDelayMs = 500;
inline constexpr double kMinEqDb = -15.0;
inline constexpr double kMaxEqDb = 15.0;
inline constexpr double kMinCompressorThresholdDb = -60.0;
inline constexpr double kMaxCompressorThresholdDb = 0.0;
inline constexpr double kMinCompressorRatio = 1.0;
inline constexpr double kMaxCompressorRatio = 20.0;
inline constexpr double kMaxMakeupDb = 24.0;
inline constexpr double kMinGateThresholdDb = -80.0;
inline constexpr double kMaxGateThresholdDb = 0.0;
inline constexpr double kLimiterCeilingDb = -1.0;

[[nodiscard]] core::Result<void> validateChannelAudio(const ChannelAudio& audio);
[[nodiscard]] core::Result<void> validateBusAudio(const BusAudio& audio);
[[nodiscard]] inline core::Result<void> validateMasterAudio(const MasterAudio& audio)
{
    return validateBusAudio(audio);
}

// Amplitude ↔ decibels; 0 maps to −∞ and back.
[[nodiscard]] double decibelsToAmplitude(double decibels);
[[nodiscard]] double amplitudeToDecibels(double amplitude);

// Linear factor the channel applies to its signal before the master bus (mute included,
// AFV excluded).
[[nodiscard]] double channelGain(const ChannelAudio& audio);

} // namespace fusion::application
