#include "application/audio_settings.h"

#include <cmath>
#include <limits>

namespace fusion::application {

using core::ErrorCode;
using core::makeError;

namespace {

constexpr auto kModule = "application.audio";

bool inRange(double value, double low, double high)
{
    return std::isfinite(value) && value >= low && value <= high;
}

} // namespace

core::Result<void> validateChannelAudio(const ChannelAudio& audio)
{
    if (!inRange(audio.volume, 0.0, kMaxVolume)) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Channel volume %1 is outside 0 … +10 dB.").arg(audio.volume));
    }
    if (!inRange(audio.gainDb, kMinGainDb, kMaxGainDb)) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Channel gain %1 dB is outside %2 … %3 dB.")
                             .arg(audio.gainDb)
                             .arg(kMinGainDb)
                             .arg(kMaxGainDb));
    }
    if (!inRange(audio.pan, -kMaxPan, kMaxPan)) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Pan %1 is outside −1 … +1.").arg(audio.pan));
    }
    if (audio.delayMs < 0 || audio.delayMs > kMaxDelayMs) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Delay %1 ms is outside 0 … %2 ms.")
                             .arg(audio.delayMs)
                             .arg(kMaxDelayMs));
    }
    for (double band : {audio.eq.lowDb, audio.eq.midDb, audio.eq.highDb}) {
        if (!inRange(band, kMinEqDb, kMaxEqDb)) {
            return makeError(ErrorCode::InvalidArgument, kModule,
                             QStringLiteral("Equalizer gain %1 dB is outside %2 … +%3 dB.")
                                 .arg(band)
                                 .arg(kMinEqDb)
                                 .arg(kMaxEqDb));
        }
    }
    if (!inRange(audio.compressor.thresholdDb, kMinCompressorThresholdDb,
                 kMaxCompressorThresholdDb) ||
        !inRange(audio.compressor.ratio, kMinCompressorRatio, kMaxCompressorRatio) ||
        !inRange(audio.compressor.makeupDb, 0.0, kMaxMakeupDb)) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Compressor settings are out of range (threshold "
                                        "−60…0 dB, ratio 1…20, make-up 0…24 dB)."));
    }
    if (!inRange(audio.gate.thresholdDb, kMinGateThresholdDb, kMaxGateThresholdDb)) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Gate threshold %1 dB is outside −80 … 0 dB.")
                             .arg(audio.gate.thresholdDb));
    }
    return {};
}

core::Result<void> validateBusAudio(const BusAudio& audio)
{
    if (!inRange(audio.volume, 0.0, kMaxVolume)) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Bus volume %1 is outside 0 … +10 dB.").arg(audio.volume));
    }
    return {};
}

QString audioBusName(AudioBus bus)
{
    switch (bus) {
    case AudioBus::Master: return QStringLiteral("master");
    case AudioBus::A: return QStringLiteral("bus_a");
    case AudioBus::B: return QStringLiteral("bus_b");
    }
    return QStringLiteral("master");
}

std::optional<AudioBus> audioBusFromName(const QString& name)
{
    for (AudioBus bus : kAudioBuses) {
        if (name == audioBusName(bus)) {
            return bus;
        }
    }
    return std::nullopt;
}

QString inputChannelsName(InputChannels channels)
{
    switch (channels) {
    case InputChannels::Left: return QStringLiteral("left");
    case InputChannels::Right: return QStringLiteral("right");
    case InputChannels::Stereo: break;
    }
    return QStringLiteral("stereo");
}

std::optional<InputChannels> inputChannelsFromName(const QString& name)
{
    for (InputChannels channels : {InputChannels::Stereo, InputChannels::Left, InputChannels::Right}) {
        if (name == inputChannelsName(channels)) {
            return channels;
        }
    }
    return std::nullopt;
}

QString audioBusLabel(AudioBus bus)
{
    switch (bus) {
    case AudioBus::Master: return QStringLiteral("Master");
    case AudioBus::A: return QStringLiteral("Bus A");
    case AudioBus::B: return QStringLiteral("Bus B");
    }
    return QStringLiteral("Master");
}

QUuid audioBusHubId(AudioBus bus)
{
    // The master id predates the auxiliary buses (Milestone 5) and stays the same.
    static const std::array<QUuid, kAudioBusCount> ids{
        QUuid::createUuidV5(QUuid(), QStringLiteral("fusion.audio.master")),
        QUuid::createUuidV5(QUuid(), QStringLiteral("fusion.audio.bus_a")),
        QUuid::createUuidV5(QUuid(), QStringLiteral("fusion.audio.bus_b"))};
    return ids[static_cast<std::size_t>(busIndex(bus))];
}

QUuid mixMinusHubId(const QUuid& guestInput)
{
    return QUuid::createUuidV5(guestInput, QStringLiteral("fusion.audio.mix_minus"));
}

double decibelsToAmplitude(double decibels)
{
    if (!std::isfinite(decibels)) {
        return decibels > 0 ? std::numeric_limits<double>::infinity() : 0.0;
    }
    return std::pow(10.0, decibels / 20.0);
}

double amplitudeToDecibels(double amplitude)
{
    return amplitude > 0.0 ? 20.0 * std::log10(amplitude) : -std::numeric_limits<double>::infinity();
}

double channelGain(const ChannelAudio& audio)
{
    return audio.muted ? 0.0 : decibelsToAmplitude(audio.gainDb) * audio.volume;
}

} // namespace fusion::application
