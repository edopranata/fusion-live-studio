#include "audio/mix_state.h"

#include <algorithm>

namespace fusion::audio {

namespace {

bool contains(const std::vector<QUuid>& ids, const QUuid& id)
{
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

} // namespace

bool MixState::anySolo() const
{
    return std::any_of(channels.begin(), channels.end(), [](const ChannelMix& c) { return c.solo; });
}

double afvFactor(const MixState& state, const ChannelMix& channel, Clock::time_point now)
{
    if (!channel.followsVideo) {
        return 1.0;
    }
    if (!state.fade) {
        return contains(state.onAir, channel.id) ? 1.0 : 0.0;
    }
    const AfvFade& fade = *state.fade;
    const bool inFrom = contains(fade.from, channel.id);
    const bool inTo = contains(fade.to, channel.id);
    if (inFrom && inTo) {
        return 1.0;
    }
    if (!inFrom && !inTo) {
        return 0.0;
    }
    double progress = 1.0;
    if (fade.position) {
        progress = std::clamp(*fade.position, 0.0, 1.0);
    } else if (fade.duration.count() > 0) {
        const auto elapsed = std::chrono::duration<double, std::milli>(now - fade.start).count();
        progress = std::clamp(elapsed / static_cast<double>(fade.duration.count()), 0.0, 1.0);
    }
    return inTo ? progress : 1.0 - progress;
}

double busFactor(const MixState& state, const ChannelMix& channel, application::AudioBus bus,
                 Clock::time_point now)
{
    return channel.routedTo(bus) ? channel.gain * afvFactor(state, channel, now) : 0.0;
}

double masterFactor(const MixState& state, const ChannelMix& channel, Clock::time_point now)
{
    return busFactor(state, channel, application::AudioBus::Master, now);
}

double monitorFactor(const MixState& state, const ChannelMix& channel, Clock::time_point now)
{
    if (state.anySolo()) {
        return channel.solo ? channel.trim : 0.0;
    }
    return busFactor(state, channel, state.monitorBus, now) * state.busGain(state.monitorBus);
}

double mixMinusFactor(const MixState& state, const ChannelMix& channel, const QUuid& guest, Clock::time_point now)
{
    if (channel.id == guest) {
        return 0.0;
    }
    return masterFactor(state, channel, now) * state.busGain(application::AudioBus::Master);
}

} // namespace fusion::audio
