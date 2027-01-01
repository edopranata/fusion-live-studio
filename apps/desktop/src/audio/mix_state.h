#pragma once

#include "application/project.h"
#include "switcher/program_state.h"

#include <QUuid>

#include <optional>
#include <vector>

namespace fusion::audio {

using Clock = switcher::Clock;

// One input's channel as the engine mixes it.
struct ChannelMix {
    QUuid id;
    double gain = 1.0;         // trim × fader, 0 when muted (application::channelGain)
    double trim = 1.0;         // trim only: solo (pre-fader listen) ignores fader and mute
    bool followsVideo = true;  // AFV
    bool solo = false;
    // Milestone 7c: buses the channel feeds (post-fader), its delay and its processing
    // (pan, eq, compressor and gate fields of the input's ChannelAudio).
    std::array<bool, application::kAudioBusCount> routes{true, false, false};
    int delayMs = 0;
    // Arrival jitter its sound is allowed (application::soundJitterMs): played that much later.
    int jitterMs = 0;
    // Its sound comes over the network (application::soundComesOverNetwork).
    bool networkSound = false;
    application::ChannelAudio processing{};

    [[nodiscard]] bool routedTo(application::AudioBus bus) const
    {
        return routes[static_cast<std::size_t>(application::busIndex(bus))];
    }
    bool operator==(const ChannelMix&) const = default;
};

// A fade between two sets of on-air inputs (AFV during an AUTO transition).
struct AfvFade {
    std::vector<QUuid> from;
    std::vector<QUuid> to;
    Clock::time_point start;
    std::chrono::milliseconds duration{0};
    // T-bar: progress set by hand (0–1), in place of start and duration.
    std::optional<double> position{};

    bool operator==(const AfvFade&) const = default;
};

// Everything the audio engine needs to mix master and monitor. Like ProgramState, a fade is
// described by its timing, so the engine computes AFV gains on its own threads.
struct MixState {
    std::vector<ChannelMix> channels;
    // Bus faders (master, A, B), 0 when muted, and their limiters.
    std::array<double, application::kAudioBusCount> busGains{1.0, 1.0, 1.0};
    std::array<bool, application::kAudioBusCount> limiters{false, false, false};
    // Bus heard on the monitor (solo overrides it).
    application::AudioBus monitorBus = application::AudioBus::Master;
    std::vector<QUuid> onAir;    // inputs on Program when no fade runs
    std::optional<AfvFade> fade; // running AUTO fade
    // Remote guests (sorted): each hears the master without its own channel (mix-minus),
    // published to the audio hub under application::mixMinusHubId.
    std::vector<QUuid> mixMinus;

    [[nodiscard]] bool anySolo() const;
    [[nodiscard]] double busGain(application::AudioBus bus) const
    {
        return busGains[static_cast<std::size_t>(application::busIndex(bus))];
    }
    [[nodiscard]] bool limiterOn(application::AudioBus bus) const
    {
        return limiters[static_cast<std::size_t>(application::busIndex(bus))];
    }
    bool operator==(const MixState&) const = default;
};

// Inputs heard through AFV when the source is on Program (see application::onAirInputs).
using application::onAirInputs;

// AFV factor (0–1) of a channel at time now. Channels without AFV are always 1. During a
// fade, an input in both sets stays at 1, one only in "from" fades out, one only in "to"
// fades in.
[[nodiscard]] double afvFactor(const MixState& state, const ChannelMix& channel, Clock::time_point now);

// Factor of the channel in a bus mix (before the bus fader): channel gain × AFV when the
// channel is routed to the bus, else 0.
[[nodiscard]] double busFactor(const MixState& state, const ChannelMix& channel,
                               application::AudioBus bus, Clock::time_point now);

// Factor of the channel in the master mix (before the master fader).
[[nodiscard]] double masterFactor(const MixState& state, const ChannelMix& channel, Clock::time_point now);

// Factor of the channel in the monitor mix: the monitored bus (with its fader), or with any
// channel soloed only the soloed channels at their trim (pre-fader listen).
[[nodiscard]] double monitorFactor(const MixState& state, const ChannelMix& channel, Clock::time_point now);

// Factor of the channel in the mix-minus of a remote guest: as in the master (with the
// master fader), and 0 for the guest's own channel.
[[nodiscard]] double mixMinusFactor(const MixState& state, const ChannelMix& channel, const QUuid& guest,
                                    Clock::time_point now);

} // namespace fusion::audio
