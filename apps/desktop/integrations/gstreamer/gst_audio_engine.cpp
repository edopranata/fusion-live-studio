#include "gstreamer/gst_audio_engine.h"

#include "audio/channel_dsp.h"
#include "core/lag_stats.h"
#include "core/logging.h"
#include "gstreamer/audio_thread_priority.h"
#include "gstreamer/device_monitor.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/gst_utils.h"

#include <QMetaObject>

#include <gst/app/gstappsink.h>
#include <gst/app/gstappsrc.h>
#include <gst/audio/audio.h>
#include <gst/base/gstbasesink.h>
#include <gst/gst.h>

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <chrono>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace fusion::media {

using core::ErrorCode;
using core::makeError;
using core::Result;

namespace {

constexpr auto kModule = "media.audio";
constexpr auto kStateChangeFailed = "fusion-state-change-failed";
// A channel could not be added to the running mix: the pipeline is built anew.
constexpr auto kRebuildNeeded = "fusion-audio-rebuild";
constexpr auto kMonitorPrefix = "monitor-out-";
constexpr auto kMasterOutPrefix = "master-out-";
// Between the master mix and its output device: a device that stalls loses sound here, it
// never holds up the master (stream, recording).
constexpr GstClockTime kMasterOutQueueTime = 200 * GST_MSECOND;
// Delays of the tries to bring back an output device that failed: 1, 3, 10, 30 s, then every
// minute. Each try rebuilds the mix (a short gap in the sound), so they become rare.
constexpr int kOutputRetryMs[] = {1000, 3000, 10000, 30000, 60000};
// An output that refused exclusive mode is opened shared this soon (after the failed
// attempt's messages are through).
constexpr int kSharedRetryMs = 500;
// Extra time the mixers wait for input blocks: absorbs scheduling jitter of the inputs. Input
// blocks are stamped at their arrival (pushSample), so the mixers wait only for blocks that
// come later than the continuation of the previous one, never for a block's own length. It
// is part of what the monitor and the master output wait before they play (the pipeline's
// latency): 40 ms until 2026-12-29, when a microphone heard on the monitor came about 110 ms
// late on Windows. Not lower than 30 ms: it must stay above kResyncThreshold.
constexpr GstClockTime kMixerLatency = 30 * GST_MSECOND;
// An input block whose arrival time deviates more than this from the continuation of the
// previous block is restamped at its arrival time (below kMixerLatency, so it is never late).
// Above one block of a network source: a remote guest's sound comes in 20 ms Opus blocks, one
// of which often arrives a block late over Wi-Fi; at 15 ms each of those was a restamp, heard
// as a small click (up to 54 in 10 s, user's check 2026-12-30).
constexpr GstClockTime kResyncThreshold = 25 * GST_MSECOND;
// An input whose sound stops coming for longer than this (a failing source, a muted remote
// microphone) is filled with silence up to the present, every output block, until its sound
// comes back: the mixers would otherwise wait their whole latency for it on every block.
// Not lower than 30 ms: a busy computer delivers blocks that much apart now and then (the
// macOS CI runners, 2026-12-30), and every stall adds silence ahead of the input's sound, so
// its delay grew to a quarter of a second at 15 ms. A block later than kMixerLatency is
// restamped at its arrival instead (kResyncThreshold).
constexpr GstClockTime kStallThreshold = 30 * GST_MSECOND;
// Breaks in an input's sound (restamps) are logged at most this often per input.
constexpr GstClockTime kBreakReportInterval = 10 * GST_SECOND;
constexpr GstClockTime kOutputBlock = 10 * GST_MSECOND;
// Blocks of the mixers' silence sources: their length is part of the pipeline's latency
// (a live source's latency), and they drive the stall fill (onMixTick).
constexpr GstClockTime kSilenceBlock = 5 * GST_MSECOND;
// Time an output device's sink gets to process a block before it plays it (basesink's
// processing deadline, 20 ms by default, part of the pipeline's latency). Only a queue, a
// volume and a converter come before it.
constexpr GstClockTime kOutputDeadline = 10 * GST_MSECOND;
// Buffer a low-latency sound device asks for (audiobasesink's buffer-time, 200 ms by default).
// A device opened by its id gets the shortest buffer of IAudioClient3 anyway (22 ms on a USB
// sound card); the default output (Windows' default device, followed when it changes) has no
// IAudioClient3 and took the 200 ms: the monitor came that much later on the default output
// than on the same card chosen by name (user's check 2026-12-30). 20 ms gives it 22 ms too.
constexpr gint64 kLowLatencyBufferUs = 20000;
// The engine's timing. Normal: the constants above (the outputs join the mix 55 ms after its
// sound: silence block 5 + mixer 30 + output block 10 + deadline 10). Low
// (core::AppSettingsData::audioLatency, user request 2027-01-01: a microphone heard through
// Fusion on a sound card's ASIO driver came 60–65 ms late): 35 ms. Lowest: 15 ms (silence
// block 2.5 + mixer 8 + output block 2.5 + deadline 2), for sound cards' ASIO drivers, which
// give their sound in small blocks (Maono P2 2.7 ms, Focusrite Scarlett 2i2 4 ms): under a
// full build the P2's microphone came at most 3 ms late (user's check 2027-01-01). An input
// whose blocks are longer than largeBlock (a computer's own sound chip or any device on
// Windows' shared sound gives 10 ms, clips their codec's frames) is played its block's length
// later on Lowest, so it does not click. Sound from the network (ChannelMix::networkSound)
// keeps the normal allowance for its late blocks on Low and Lowest: it is played
// networkJitter later, and continues across blocks that late.
struct EngineTiming {
    GstClockTime silenceBlock;
    GstClockTime mixerLatency;
    GstClockTime resyncThreshold;
    GstClockTime stallThreshold;
    GstClockTime outputBlock;
    GstClockTime outputDeadline;
    GstClockTime networkJitter;
    GstClockTime largeBlock; // 0: every block size fits the mixer's wait
    const char* name;
};
constexpr EngineTiming kNormalTiming{kSilenceBlock,   kMixerLatency, kResyncThreshold, kStallThreshold, kOutputBlock,
                                     kOutputDeadline, 0,             0,                "normal"};
constexpr EngineTiming kLowTiming{kSilenceBlock,   20 * GST_MSECOND, 15 * GST_MSECOND, 20 * GST_MSECOND, 5 * GST_MSECOND,
                                  5 * GST_MSECOND, kResyncThreshold, 0,                "low"};
constexpr EngineTiming kLowestTiming{2500 * GST_USECOND, 8 * GST_MSECOND,  6 * GST_MSECOND, 8 * GST_MSECOND,
                                     2500 * GST_USECOND, 2 * GST_MSECOND,  kResyncThreshold, 5 * GST_MSECOND,
                                     "lowest"};
static_assert(kLowTiming.resyncThreshold < kLowTiming.mixerLatency, "a restamped block must never be late");
static_assert(kLowestTiming.resyncThreshold < kLowestTiming.mixerLatency, "a restamped block must never be late");
// The most a large block makes its input later (the network's allowance).
constexpr GstClockTime kLargestBlockAllowance = kResyncThreshold;

const EngineTiming& timingFor(audio::Latency latency)
{
    switch (latency) {
    case audio::Latency::Low:
        return kLowTiming;
    case audio::Latency::Lowest:
        return kLowestTiming;
    case audio::Latency::Normal:
        break;
    }
    return kNormalTiming;
}
constexpr GstClockTime kLevelInterval = 50 * GST_MSECOND;
// Meters fall back to silence when their level element has not reported for this long.
constexpr auto kLevelStale = std::chrono::milliseconds(300);
constexpr double kMaxPadVolume = 10.0;
// Queues between a channel and the bus mixers hold the channel delay (up to 500 ms) plus
// the mixer latency.
constexpr GstClockTime kBranchQueueTime = 1000 * GST_MSECOND;
constexpr std::size_t kBusCount = application::kAudioBusCount;

using SteadyClock = std::chrono::steady_clock;

struct MeasuredLevel {
    audio::Level level;
    SteadyClock::time_point at;
};

} // namespace

struct GstAudioEngine::Shared {
    struct Channel {
        GstElement* appSrc = nullptr;      // owned reference
        std::array<GstPad*, kBusCount> busPads{}; // owned references (master, A, B)
        GstPad* monitorPad = nullptr;      // owned reference, or null
        QHash<QUuid, GstPad*> minusPads;   // owned references, per remote guest's mix-minus
        GstCaps* caps = nullptr;           // caps last set on appSrc; owned reference
        GstClockTime next = GST_CLOCK_TIME_NONE; // running time where the next block continues
        bool stalled = false;              // filled with silence until its sound comes back
        // Arrival jitter its newest block carried (soundJitterOf), or its blocks' length where
        // they are larger than the timing's largeBlock; allowed beyond the mix state's.
        GstClockTime sampleJitter = 0;
        GstClockTime blockAllowance = 0; // the longest large block so far
        // How much later than it arrives its sound is played (delay + jitter allowance), as
        // last logged; NONE until its first block.
        GstClockTime playedLater = GST_CLOCK_TIME_NONE;
        // Restamps since the last report (each one is a gap or an overlap: a click).
        int breaks = 0;
        GstClockTime largestBreak = 0;
        GstClockTime lastBreakReport = GST_CLOCK_TIME_NONE;
        GstElement* level = nullptr;       // identity only
        GstElement* tee = nullptr;         // identity only: its sound to every mixer
        std::vector<GstElement*> elements; // owned references, upstream first

        // Drops the references (the pipeline keeps the elements while they are in it).
        void release()
        {
            if (appSrc) {
                gst_object_unref(std::exchange(appSrc, nullptr));
            }
            for (GstPad*& pad : busPads) {
                if (pad) {
                    gst_object_unref(std::exchange(pad, nullptr));
                }
            }
            if (monitorPad) {
                gst_object_unref(std::exchange(monitorPad, nullptr));
            }
            for (GstPad* pad : std::as_const(minusPads)) {
                gst_object_unref(pad);
            }
            minusPads.clear();
            if (caps) {
                gst_caps_unref(std::exchange(caps, nullptr));
            }
            for (GstElement* element : elements) {
                gst_object_unref(element);
            }
            elements.clear();
        }
    };

    std::mutex mutex;
    GstAudioEngine* owner = nullptr; // cleared on teardown; guarded by mutex
    GstElement* pipeline = nullptr;  // owned reference
    SampleHub* audioHub = nullptr;   // outlives the pipeline
    QHash<QUuid, Channel> channels;
    int sampleRate = 0;
    const EngineTiming* timing = &kNormalTiming; // static storage
    std::array<GstElement*, kBusCount> mixers{}; // identity only (the pipeline holds them)
    GstElement* monitorMixer = nullptr;          // identity only, or null
    QHash<QUuid, GstElement*> minusMixers;       // identity only: mix-minus per remote guest
    QHash<QUuid, std::vector<GstElement*>> minusElements; // owned references: each mix-minus's own
    std::array<GstElement*, kBusCount> busVolumes{}; // owned references
    QHash<GstElement*, QUuid> levelElements; // borrowed keys (identity only)
    std::array<GstElement*, kBusCount> busLevels{}; // identity only
    audio::MixState state;
    QHash<QUuid, MeasuredLevel> channelLevels;
    std::array<MeasuredLevel, kBusCount> busLevelValues;

    std::mutex pushMutex; // serializes caps changes and pushes

    Shared() = default;
    Shared(const Shared&) = delete;
    Shared& operator=(const Shared&) = delete;
    ~Shared()
    {
        for (Channel& channel : channels) {
            channel.release();
        }
        for (const std::vector<GstElement*>& elements : std::as_const(minusElements)) {
            for (GstElement* element : elements) {
                gst_object_unref(element);
            }
        }
        for (GstElement* volume : busVolumes) {
            if (volume) {
                gst_object_unref(volume);
            }
        }
        if (pipeline) {
            gst_object_unref(pipeline);
        }
    }
};

namespace {

using SharedPtr = std::shared_ptr<GstAudioEngine::Shared>;
using Channel = GstAudioEngine::Shared::Channel;

void deleteShared(gpointer data, GClosure* = nullptr)
{
    delete static_cast<SharedPtr*>(data);
}

void deleteSharedNotify(gpointer data)
{
    deleteShared(data);
}

GstCaps* mixCaps(int sampleRate)
{
    return gst_caps_new_simple("audio/x-raw", "format", G_TYPE_STRING, GST_AUDIO_NE(F32), "layout",
                               G_TYPE_STRING, "interleaved", "channels", G_TYPE_INT, 2, "rate",
                               G_TYPE_INT, sampleRate, nullptr);
}

double clampVolume(double volume)
{
    return std::clamp(volume, 0.0, kMaxPadVolume);
}

// Current running time of the pipeline, or GST_CLOCK_TIME_NONE before it has a clock.
GstClockTime runningTime(GstElement* pipeline)
{
    GstClock* clock = gst_element_get_clock(pipeline);
    if (!clock) {
        return GST_CLOCK_TIME_NONE;
    }
    const GstClockTime now = gst_clock_get_time(clock);
    gst_object_unref(clock);
    const GstClockTime base = gst_element_get_base_time(pipeline);
    return now > base ? now - base : 0;
}

// The channel's delay (lip-sync) and arrival jitter in the mix state. Needs shared.mutex.
struct ChannelTiming {
    GstClockTime delay = 0;  // lip-sync: added to every block's time
    GstClockTime jitter = 0; // added too, and allowed in arrivals (application::soundJitterMs)
};

ChannelTiming channelTiming(const GstAudioEngine::Shared& shared, const QUuid& inputId)
{
    for (const audio::ChannelMix& mix : shared.state.channels) {
        if (mix.id == inputId) {
            const GstClockTime jitter = static_cast<GstClockTime>(std::max(mix.jitterMs, 0)) * GST_MSECOND;
            return {static_cast<GstClockTime>(std::max(mix.delayMs, 0)) * GST_MSECOND,
                    mix.networkSound ? std::max(jitter, shared.timing->networkJitter) : jitter};
        }
    }
    return {};
}

void pushSample(const SharedPtr& shared, const QUuid& inputId, GstSample* sample)
{
    GstBuffer* input = gst_sample_get_buffer(sample);
    GstCaps* caps = gst_sample_get_caps(sample);
    if (!input || !caps) {
        return;
    }
    GstAudioInfo info;
    if (!gst_audio_info_from_caps(&info, caps) || info.bpf <= 0 || info.rate <= 0) {
        return;
    }
    const GstClockTime duration = gst_util_uint64_scale_int(
        gst_buffer_get_size(input) / static_cast<gsize>(info.bpf), GST_SECOND, info.rate);

    std::lock_guard pushLock(shared->pushMutex);
    GstElement* appSrc = nullptr;
    GstCaps* newCaps = nullptr;
    GstClockTime pts = GST_CLOCK_TIME_NONE;
    int breaks = 0;
    qint64 largestBreakMs = 0;
    qint64 reportSeconds = 0;
    std::optional<ChannelTiming> timingChange; // to log: the channel is played later or sooner
    {
        std::lock_guard lock(shared->mutex);
        auto it = shared->channels.find(inputId);
        if (it == shared->channels.end() || !shared->owner) {
            return;
        }
        const GstClockTime now = runningTime(shared->pipeline);
        if (!GST_CLOCK_TIME_IS_VALID(now)) {
            return; // not playing yet
        }
        Channel& channel = it.value();
        if (shared->timing->largeBlock > 0 && duration > shared->timing->largeBlock) {
            // Whole milliseconds, so the log and the channel's timing stay steady.
            const GstClockTime ms = (duration + GST_MSECOND - 1) / GST_MSECOND * GST_MSECOND;
            channel.blockAllowance = std::min(std::max(channel.blockAllowance, ms), kLargestBlockAllowance);
        }
        channel.sampleJitter = std::max(static_cast<GstClockTime>(soundJitterOf(sample)) * GST_MSECOND,
                                        channel.blockAllowance);
        ChannelTiming timing = channelTiming(*shared, inputId);
        timing.jitter = std::max(timing.jitter, channel.sampleJitter);
        if (timing.delay + timing.jitter != channel.playedLater) {
            channel.playedLater = timing.delay + timing.jitter;
            timingChange = timing;
        }
        channel.stalled = false;
        pts = now;
        if (GST_CLOCK_TIME_IS_VALID(channel.next)) {
            const GstClockTime diff = channel.next > now ? channel.next - now : now - channel.next;
            // A jittery input's blocks are played timing.jitter later, so a block that late
            // still reaches the mixers in time and continues the previous one.
            if (diff <= std::max(shared->timing->resyncThreshold, timing.jitter)) {
                pts = channel.next; // continuous: no clicks from arrival jitter
            } else {
                ++channel.breaks;
                channel.largestBreak = std::max(channel.largestBreak, diff);
            }
        }
        if (!GST_CLOCK_TIME_IS_VALID(channel.lastBreakReport)) {
            channel.lastBreakReport = now;
        } else if (now - channel.lastBreakReport >= kBreakReportInterval) {
            if (channel.breaks > 0) {
                breaks = channel.breaks;
                largestBreakMs = static_cast<qint64>(channel.largestBreak / GST_MSECOND);
                reportSeconds = static_cast<qint64>((now - channel.lastBreakReport) / GST_SECOND);
            }
            channel.breaks = 0;
            channel.largestBreak = 0;
            channel.lastBreakReport = now;
        }
        channel.next = pts + duration;
        // Delay (lip-sync) and jitter: the mixers play the block later; the branch queues hold it.
        pts += timing.delay + timing.jitter;
        appSrc = GST_ELEMENT(gst_object_ref(channel.appSrc));
        if (!channel.caps || !gst_caps_is_equal(channel.caps, caps)) {
            gst_caps_replace(&channel.caps, caps);
            newCaps = gst_caps_ref(caps);
        }
    }

    if (timingChange) {
        // What the input's sound really waits: a delay set by hand and the allowance for
        // uneven arrival. A change while it plays moves its sound once by the difference
        // (a gap or a cut), like a break.
        qCInfo(lcAudio).noquote() << "Audio of input" << inputId.toString(QUuid::WithoutBraces) << "is played"
                                  << (timingChange->delay + timingChange->jitter) / GST_MSECOND
                                  << "ms after it arrives (delay" << timingChange->delay / GST_MSECOND
                                  << "ms, jitter allowance" << timingChange->jitter / GST_MSECOND << "ms)";
    }
    if (breaks > 0) {
        // Blocks that came too early or too late to continue the previous one: the sound
        // jumps there. Many of them point at an input delivering its sound unevenly.
        qCInfo(lcAudio).noquote() << "Audio of input" << inputId.toString(QUuid::WithoutBraces) << "broke"
                                  << breaks << "time(s) in" << reportSeconds << "s; largest jump"
                                  << largestBreakMs << "ms";
    }
    if (newCaps) {
        gst_app_src_set_caps(GST_APP_SRC(appSrc), newCaps);
        gst_caps_unref(newCaps);
    }
    GstBuffer* buffer = gst_buffer_copy(input); // shares the memory
    GST_BUFFER_PTS(buffer) = pts;
    GST_BUFFER_DTS(buffer) = GST_CLOCK_TIME_NONE;
    GST_BUFFER_DURATION(buffer) = duration;
    GST_BUFFER_FLAG_UNSET(buffer, GST_BUFFER_FLAG_DISCONT);
    gst_app_src_push_buffer(GST_APP_SRC(appSrc), buffer);
    gst_object_unref(appSrc);
}

// Every block of the master's silence source (EngineTiming::silenceBlock): channels whose sound stopped
// coming get silence up to the present, so the mixers never wait for them. When their sound comes
// back it continues the silence (see pushSample).
GstPadProbeReturn onMixTick(GstPad*, GstPadProbeInfo*, gpointer data)
{
    const SharedPtr& shared = *static_cast<SharedPtr*>(data);
    struct Fill {
        GstElement* appSrc;
        GstBuffer* buffer;
    };
    std::vector<Fill> fills;
    std::vector<QUuid> newlyStalled;
    std::lock_guard pushLock(shared->pushMutex);
    {
        std::lock_guard lock(shared->mutex);
        if (!shared->owner) {
            return GST_PAD_PROBE_OK;
        }
        const GstClockTime now = runningTime(shared->pipeline);
        if (!GST_CLOCK_TIME_IS_VALID(now)) {
            return GST_PAD_PROBE_OK;
        }
        for (auto it = shared->channels.begin(); it != shared->channels.end(); ++it) {
            Channel& channel = it.value();
            // A jittery input stalls only when its sound is later than it may be: a fill
            // before that would put silence in front of a block that is late but in time.
            ChannelTiming timing = channelTiming(*shared, it.key());
            timing.jitter = std::max(timing.jitter, channel.sampleJitter);
            if (!GST_CLOCK_TIME_IS_VALID(channel.next) || !channel.caps || channel.next >= now ||
                (!channel.stalled && now - channel.next <= std::max(shared->timing->stallThreshold, timing.jitter))) {
                continue;
            }
            GstAudioInfo info;
            if (!gst_audio_info_from_caps(&info, channel.caps) || info.bpf <= 0 || info.rate <= 0) {
                continue;
            }
            const guint64 frames = gst_util_uint64_scale(now - channel.next, info.rate, GST_SECOND);
            if (frames == 0) {
                continue;
            }
            const GstClockTime duration = gst_util_uint64_scale_int(frames, GST_SECOND, info.rate);
            const gsize size = static_cast<gsize>(frames) * static_cast<gsize>(info.bpf);
            GstBuffer* buffer = gst_buffer_new_allocate(nullptr, size, nullptr);
            GstMapInfo map;
            if (!buffer || !gst_buffer_map(buffer, &map, GST_MAP_WRITE)) {
                if (buffer) {
                    gst_buffer_unref(buffer);
                }
                continue;
            }
            gst_audio_format_info_fill_silence(info.finfo, map.data, map.size);
            gst_buffer_unmap(buffer, &map);
            GST_BUFFER_PTS(buffer) = channel.next + timing.delay + timing.jitter;
            GST_BUFFER_DURATION(buffer) = duration;
            GST_BUFFER_FLAG_SET(buffer, GST_BUFFER_FLAG_GAP);
            if (!channel.stalled) {
                channel.stalled = true;
                newlyStalled.push_back(it.key());
            }
            channel.next += duration;
            fills.push_back({GST_ELEMENT(gst_object_ref(channel.appSrc)), buffer});
        }
    }
    for (const QUuid& id : newlyStalled) {
        qCInfo(lcAudio).noquote() << "Audio of input" << id.toString(QUuid::WithoutBraces)
                                  << "stopped coming; silence in its place until it comes back";
    }
    for (const Fill& fill : fills) {
        gst_app_src_push_buffer(GST_APP_SRC(fill.appSrc), fill.buffer);
        gst_object_unref(fill.appSrc);
    }
    return GST_PAD_PROBE_OK;
}

// Called by the master mixer before it mixes each output block: applies channel gains,
// routing, AFV (including running fades), solo and the bus faders.
void onSamplesSelected(GstAggregator*, GstSegment*, guint64, guint64, guint64, GstStructure*,
                       gpointer data)
{
    const SharedPtr& shared = *static_cast<SharedPtr*>(data);
    std::lock_guard lock(shared->mutex);
    const audio::MixState& state = shared->state;
    const auto now = audio::Clock::now();
    for (const audio::ChannelMix& mix : state.channels) {
        auto it = shared->channels.constFind(mix.id);
        if (it == shared->channels.constEnd()) {
            continue;
        }
        for (application::AudioBus bus : application::kAudioBuses) {
            if (GstPad* pad = it->busPads[static_cast<std::size_t>(application::busIndex(bus))]) {
                g_object_set(pad, "volume", clampVolume(audio::busFactor(state, mix, bus, now)),
                             nullptr);
            }
        }
        if (it->monitorPad) {
            g_object_set(it->monitorPad, "volume",
                         clampVolume(audio::monitorFactor(state, mix, now)), nullptr);
        }
        for (auto pad = it->minusPads.constBegin(); pad != it->minusPads.constEnd(); ++pad) {
            g_object_set(pad.value(), "volume", clampVolume(audio::mixMinusFactor(state, mix, pad.key(), now)),
                         nullptr);
        }
    }
    for (application::AudioBus bus : application::kAudioBuses) {
        if (GstElement* volume = shared->busVolumes[static_cast<std::size_t>(application::busIndex(bus))]) {
            g_object_set(volume, "volume", clampVolume(state.busGain(bus)), nullptr);
        }
    }
}

// User data of a bus appsink: publishes the bus mix to the hub under the bus id.
struct BusSink {
    SharedPtr shared;
    QUuid hubId;
    // The master's loudness meter; null for the other buses.
    std::shared_ptr<GstAudioEngine::MasterLoudness> loudness;
    // Master: how long after its inputs' sound arrived the mix leaves the mixer (the log).
    core::LagStats lag;
};

// Interleaved stereo F32 samples of a bus buffer into the loudness meter.
void measureLoudness(GstAudioEngine::MasterLoudness& loudness, GstSample* sample)
{
    GstBuffer* buffer = gst_sample_get_buffer(sample);
    GstMapInfo map;
    if (!buffer || !gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        return;
    }
    const std::size_t frames = map.size / (2 * sizeof(float));
    {
        std::lock_guard lock(loudness.mutex);
        if (loudness.meter) {
            loudness.meter->process(reinterpret_cast<const float*>(map.data), frames);
        }
    }
    gst_buffer_unmap(buffer, &map);
}

void deleteBusSink(gpointer data)
{
    delete static_cast<BusSink*>(data);
}

GstFlowReturn onBusSample(GstAppSink* sink, gpointer data)
{
    auto* busSink = static_cast<BusSink*>(data);
    const SharedPtr& shared = busSink->shared;
    GstSample* sample = gst_app_sink_pull_sample(sink);
    if (!sample) {
        return GST_FLOW_OK;
    }
    bool active = false;
    {
        std::lock_guard lock(shared->mutex);
        active = shared->owner != nullptr;
    }
    if (active) {
        if (busSink->loudness) {
            measureLoudness(*busSink->loudness, sample);
            // Blocks are stamped with their inputs' arrival (plus a channel's delay).
            if (const auto lag = sampleLag(GST_ELEMENT(sink), sample, true)) {
                if (const auto report = busSink->lag.add(lag->lagNs, lag->nowNs)) {
                    qCInfo(lcAudio).noquote() << "Timing of the audio mix: the master leaves the mixer"
                                              << report->averageMs << "ms after its inputs' sound arrived (min"
                                              << report->minMs << ", max" << report->maxMs << ")";
                }
            }
        }
        shared->audioHub->publish(busSink->hubId, sample);
    }
    gst_sample_unref(sample);
    return GST_FLOW_OK;
}

// Interleaved stereo F32 samples of a buffer, made writable in place of the probe's data.
template <typename Process>
void processInPlace(GstPadProbeInfo* info, Process&& process)
{
    GstBuffer* buffer = gst_buffer_make_writable(GST_PAD_PROBE_INFO_BUFFER(info));
    GST_PAD_PROBE_INFO_DATA(info) = buffer;
    GstMapInfo map;
    if (gst_buffer_map(buffer, &map, GST_MAP_READWRITE)) {
        process(reinterpret_cast<float*>(map.data), map.size / (2 * sizeof(float)));
        gst_buffer_unmap(buffer, &map);
    }
}

// Channel processing (gate, EQ, compressor, pan) on the channel's streaming thread. Holds
// the shared state weakly: the pipeline (which owns the probe) is owned by it.
struct ChannelProbe {
    std::weak_ptr<GstAudioEngine::Shared> shared;
    QUuid id;
    int sampleRate = 0;
    bool configured = false;
    application::ChannelAudio applied;
    audio::ChannelProcessor processor;
};

void deleteChannelProbe(gpointer data)
{
    delete static_cast<ChannelProbe*>(data);
}

GstPadProbeReturn onChannelBuffer(GstPad*, GstPadProbeInfo* info, gpointer data)
{
    auto* probe = static_cast<ChannelProbe*>(data);
    const SharedPtr shared = probe->shared.lock();
    if (!shared) {
        return GST_PAD_PROBE_OK;
    }
    application::ChannelAudio settings;
    bool found = false;
    {
        std::lock_guard lock(shared->mutex);
        for (const audio::ChannelMix& mix : shared->state.channels) {
            if (mix.id == probe->id) {
                settings = mix.processing;
                found = true;
                break;
            }
        }
    }
    if (!found) {
        return GST_PAD_PROBE_OK;
    }
    if (!probe->configured || settings != probe->applied) {
        probe->processor.configure(probe->sampleRate, settings);
        probe->applied = settings;
        probe->configured = true;
    }
    if (probe->processor.active()) {
        processInPlace(info, [probe](float* samples, std::size_t frames) {
            probe->processor.process(samples, frames);
        });
    }
    return GST_PAD_PROBE_OK;
}

// Limiter of a bus, after its fader.
struct LimiterProbe {
    std::weak_ptr<GstAudioEngine::Shared> shared;
    application::AudioBus bus = application::AudioBus::Master;
    bool wasOn = false;
    audio::Limiter limiter;
};

void deleteLimiterProbe(gpointer data)
{
    delete static_cast<LimiterProbe*>(data);
}

GstPadProbeReturn onBusBuffer(GstPad*, GstPadProbeInfo* info, gpointer data)
{
    auto* probe = static_cast<LimiterProbe*>(data);
    const SharedPtr shared = probe->shared.lock();
    if (!shared) {
        return GST_PAD_PROBE_OK;
    }
    bool on = false;
    {
        std::lock_guard lock(shared->mutex);
        on = shared->state.limiterOn(probe->bus);
    }
    if (on && !probe->wasOn) {
        probe->limiter.reset();
    }
    probe->wasOn = on;
    if (on) {
        processInPlace(info, [probe](float* samples, std::size_t frames) {
            probe->limiter.process(samples, frames);
        });
    }
    return GST_PAD_PROBE_OK;
}

void addBufferProbe(GstElement* element, GstPadProbeCallback callback, gpointer data,
                    GDestroyNotify destroy)
{
    GstPad* pad = gst_element_get_static_pad(element, "src");
    gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, callback, data, destroy);
    gst_object_unref(pad);
}

// Reads a GValueArray of doubles from a level message (level still uses GValueArray).
std::array<double, 2> readLevelValues(const GstStructure* structure, const char* field)
{
    std::array<double, 2> values{audio::Level::kSilence, audio::Level::kSilence};
    const GValue* value = gst_structure_get_value(structure, field);
    if (!value || !G_VALUE_HOLDS_BOXED(value)) {
        return values;
    }
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    const auto* array = static_cast<const GValueArray*>(g_value_get_boxed(value));
    if (!array || array->n_values == 0) {
        return values;
    }
    for (guint i = 0; i < 2; ++i) {
        // A mono measurement is shown on both sides.
        const GValue* item = &array->values[std::min(i, array->n_values - 1)];
        if (G_VALUE_HOLDS_DOUBLE(item)) {
            const double db = g_value_get_double(item);
            values[i] = std::isfinite(db) ? db : audio::Level::kSilence;
        }
    }
    G_GNUC_END_IGNORE_DEPRECATIONS
    return values;
}

void storeLevel(const SharedPtr& shared, GstMessage* message)
{
    const GstStructure* structure = gst_message_get_structure(message);
    if (!structure || !gst_structure_has_name(structure, "level")) {
        return;
    }
    MeasuredLevel measured;
    measured.level.peak = readLevelValues(structure, "peak");
    measured.level.rms = readLevelValues(structure, "rms");
    measured.at = SteadyClock::now();

    auto* source = GST_ELEMENT(GST_MESSAGE_SRC(message));
    std::lock_guard lock(shared->mutex);
    for (std::size_t bus = 0; bus < kBusCount; ++bus) {
        if (source == shared->busLevels[bus]) {
            shared->busLevelValues[bus] = measured;
            return;
        }
    }
    if (auto it = shared->levelElements.constFind(source);
               it != shared->levelElements.constEnd()) {
        shared->channelLevels.insert(it.value(), measured);
    }
}

GstBusSyncReply onBusMessage(GstBus*, GstMessage* message, gpointer data)
{
    const SharedPtr shared = *static_cast<SharedPtr*>(data);
    switch (GST_MESSAGE_TYPE(message)) {
    case GST_MESSAGE_ELEMENT:
        storeLevel(shared, message); // on the streaming thread: meters never wait for the UI
        return dropBusMessage(message);
    case GST_MESSAGE_STREAM_STATUS:
        applyAudioThreadPriority(message); // on the thread it describes
        return dropBusMessage(message);
    case GST_MESSAGE_ERROR:
    case GST_MESSAGE_APPLICATION:
        break;
    case GST_MESSAGE_STATE_CHANGED:
        if (GST_MESSAGE_SRC(message) != GST_OBJECT(shared->pipeline)) {
            return dropBusMessage(message);
        }
        break;
    case GST_MESSAGE_WARNING: {
        GError* error = nullptr;
        gst_message_parse_warning(message, &error, nullptr);
        qCWarning(lcAudio).noquote() << "GStreamer warning from audio engine"
                                     << GST_OBJECT_NAME(GST_MESSAGE_SRC(message)) << ":"
                                     << takeGErrorMessage(error);
        return dropBusMessage(message);
    }
    default:
        return dropBusMessage(message);
    }

    std::shared_ptr<GstMessage> held(gst_message_ref(message),
                                     [](GstMessage* m) { gst_message_unref(m); });
    std::lock_guard lock(shared->mutex);
    if (shared->owner) {
        QMetaObject::invokeMethod(
            shared->owner,
            [shared, held]() {
                GstAudioEngine* owner = nullptr;
                {
                    std::lock_guard innerLock(shared->mutex);
                    owner = shared->owner;
                }
                if (owner) {
                    owner->handleBusMessage(held.get());
                }
            },
            Qt::QueuedConnection);
    }
    return dropBusMessage(message);
}

core::Error buildFailure()
{
    return makeError(ErrorCode::Unknown, kModule,
                     QStringLiteral("Could not build the audio mixer pipeline."));
}

GstPad* linkToMixer(GstElement* src, GstElement* mixer)
{
    GstPad* sinkPad = gst_element_request_pad_simple(mixer, "sink_%u");
    if (!sinkPad) {
        return nullptr;
    }
    GstPad* srcPad = gst_element_get_static_pad(src, "src");
    const bool linked = gst_pad_link(srcPad, sinkPad) == GST_PAD_LINK_OK;
    gst_object_unref(srcPad);
    if (!linked) {
        gst_element_release_request_pad(mixer, sinkPad);
        gst_object_unref(sinkPad);
        return nullptr;
    }
    return sinkPad;
}

// Request pad on a tee linked to a new queue's sink; returns the queue (in bin) or null.
GstElement* branchFromTee(GstBin* bin, GstElement* tee, std::vector<GstElement*>& elements)
{
    GstElement* queue = gst_element_factory_make("queue", nullptr);
    if (!queue) {
        return nullptr;
    }
    elements.push_back(GST_ELEMENT(gst_object_ref(queue)));
    // Holds the channel delay; leaky: a slow monitor device never holds up the bus mixes.
    g_object_set(queue, "max-size-time", static_cast<guint64>(kBranchQueueTime),
                 "max-size-buffers", 0u, "max-size-bytes", 0u, nullptr);
    gst_util_set_object_arg(G_OBJECT(queue), "leaky", "downstream");
    gst_bin_add(bin, queue);
    return gst_element_link(tee, queue) ? queue : nullptr;
}

GstElement* makeMixer(const char* name, const EngineTiming& timing)
{
    GstElement* mixer = makeLiveAggregator("audiomixer");
    if (!mixer) {
        return nullptr;
    }
    gst_object_set_name(GST_OBJECT(mixer), name);
    g_object_set(mixer, "latency", static_cast<guint64>(timing.mixerLatency), nullptr);
    if (hasProperty(mixer, "output-buffer-duration")) {
        g_object_set(mixer, "output-buffer-duration", static_cast<guint64>(timing.outputBlock), nullptr);
    }
    if (hasProperty(mixer, "ignore-inactive-pads")) {
        g_object_set(mixer, "ignore-inactive-pads", TRUE, nullptr);
    }
    return mixer;
}

// Silent live source that keeps a mixer producing blocks when no channel delivers audio.
// A silent live source into the mixer, so it mixes at its pace also without inputs. Added to
// a running pipeline, its time stamps start at the pipeline's running time (`offset`); its
// elements are added to `elements` (owned references) when given.
bool addSilence(GstBin* bin, GstElement* mixer, int sampleRate, const char* name, GstClockTime block,
                std::vector<GstElement*>* elements = nullptr, GstClockTime offset = 0)
{
    auto made = makeElements({"audiotestsrc", "capsfilter"}, kModule);
    if (!made) {
        return false;
    }
    auto& e = made.value();
    gst_object_set_name(GST_OBJECT(e[0]), name);
    g_object_set(e[0], "is-live", TRUE, "samplesperbuffer",
                 static_cast<gint>(gst_util_uint64_scale_int(block, sampleRate, GST_SECOND)), "timestamp-offset", static_cast<gint64>(offset), nullptr);
    if (elements) {
        elements->push_back(GST_ELEMENT(gst_object_ref(e[0])));
        elements->push_back(GST_ELEMENT(gst_object_ref(e[1])));
    }
    gst_util_set_object_arg(G_OBJECT(e[0]), "wave", "silence");
    setCaps(e[1], mixCaps(sampleRate));
    gst_bin_add_many(bin, e[0], e[1], nullptr);
    if (!gst_element_link(e[0], e[1])) {
        return false;
    }
    GstPad* pad = linkToMixer(e[1], mixer);
    if (!pad) {
        return false;
    }
    gst_object_unref(pad);
    return true;
}

// A channel: appsrc ─ convert ─ resample ─ caps (processing probe) ─ level ─ tee, then a
// queue to every bus mixer, to the monitor mixer and to the mix-minus of every remote
// guest but itself. Its elements are added to the
// pipeline (in the NULL state); false if it could not be built or linked (the caller
// releases what was made, see discardChannel).
bool buildChannel(const SharedPtr& sharedPtr, GstBin* bin, const QUuid& id, Channel& channel)
{
    GstAudioEngine::Shared& shared = *sharedPtr;
    auto made = makeElements(
        {"appsrc", "audioconvert", "audioresample", "capsfilter", "level", "tee"}, kModule);
    if (!made) {
        return false;
    }
    auto& e = made.value();
    g_object_set(e[0], "is-live", TRUE, "format", GST_FORMAT_TIME, "do-timestamp", FALSE,
                 "block", FALSE, "min-latency", static_cast<gint64>(0), "max-latency",
                 static_cast<gint64>(-1), nullptr);
    if (hasProperty(e[0], "max-buffers")) {
        g_object_set(e[0], "max-buffers", static_cast<guint64>(16), nullptr);
    }
    if (hasProperty(e[0], "leaky-type")) {
        gst_util_set_object_arg(G_OBJECT(e[0]), "leaky-type", "downstream");
    }
    setCaps(e[3], mixCaps(shared.sampleRate));
    g_object_set(e[4], "interval", static_cast<guint64>(kLevelInterval), "post-messages", TRUE,
                 nullptr);
    for (GstElement* element : e) {
        channel.elements.push_back(GST_ELEMENT(gst_object_ref(element)));
        gst_bin_add(bin, element);
    }
    channel.appSrc = GST_ELEMENT(gst_object_ref(e[0]));
    channel.level = e[4];
    channel.tee = e[5];
    if (!gst_element_link_many(e[0], e[1], e[2], e[3], e[4], e[5], nullptr)) {
        return false;
    }
    auto* processing = new ChannelProbe;
    processing->shared = sharedPtr;
    processing->id = id;
    processing->sampleRate = shared.sampleRate;
    addBufferProbe(e[3], &onChannelBuffer, processing, &deleteChannelProbe);

    for (std::size_t bus = 0; bus < kBusCount; ++bus) {
        GstElement* queue = branchFromTee(bin, e[5], channel.elements);
        if (!queue || !(channel.busPads[bus] = linkToMixer(queue, shared.mixers[bus]))) {
            return false;
        }
    }
    if (shared.monitorMixer) {
        GstElement* queue = branchFromTee(bin, e[5], channel.elements);
        if (!queue || !(channel.monitorPad = linkToMixer(queue, shared.monitorMixer))) {
            return false;
        }
    }
    for (auto it = shared.minusMixers.constBegin(); it != shared.minusMixers.constEnd(); ++it) {
        if (it.key() == id) {
            continue; // a guest does not hear itself
        }
        GstElement* queue = branchFromTee(bin, e[5], channel.elements);
        GstPad* pad = queue ? linkToMixer(queue, it.value()) : nullptr;
        if (!pad) {
            return false;
        }
        channel.minusPads.insert(it.key(), pad);
    }
    // Silent until the next samples-selected callback applies the gains.
    for (GstPad* pad : channel.busPads) {
        g_object_set(pad, "volume", 0.0, nullptr);
    }
    for (GstPad* pad : std::as_const(channel.minusPads)) {
        g_object_set(pad, "volume", 0.0, nullptr);
    }
    if (channel.monitorPad) {
        g_object_set(channel.monitorPad, "volume", 0.0, nullptr);
    }
    return true;
}

// Takes a channel out of the running pipeline: its elements stop first (so no queue
// pushes into a released mixer pad), then the mixer pads are released. On the pipeline's
// executor thread.
void discardChannel(GstElement* pipeline, Channel& channel)
{
    for (GstElement* element : channel.elements) {
        gst_element_set_locked_state(element, TRUE);
        gst_element_set_state(element, GST_STATE_NULL);
    }
    std::vector<GstPad*> pads(channel.busPads.begin(), channel.busPads.end());
    pads.push_back(channel.monitorPad);
    for (GstPad* pad : std::as_const(channel.minusPads)) {
        pads.push_back(pad);
    }
    for (GstPad* pad : pads) {
        if (!pad) {
            continue;
        }
        if (GstPad* peer = gst_pad_get_peer(pad)) {
            gst_pad_unlink(peer, pad);
            gst_object_unref(peer);
        }
        if (GstElement* mixer = gst_pad_get_parent_element(pad)) {
            gst_element_release_request_pad(mixer, pad);
            gst_object_unref(mixer);
        }
    }
    for (GstElement* element : channel.elements) {
        if (GST_OBJECT_PARENT(element) == GST_OBJECT(pipeline)) {
            gst_bin_remove(GST_BIN(pipeline), element);
        }
    }
    channel.release();
}

// Makes the running pipeline's channels those of `wanted`: removes the others and adds
// the new ones without stopping the mix (sound of the other channels goes on). False if a
// channel could not be added. On the pipeline's executor thread.
bool updateChannels(const SharedPtr& shared, const std::vector<QUuid>& wanted)
{
    std::vector<QUuid> removed;
    std::vector<QUuid> added;
    {
        std::lock_guard lock(shared->mutex);
        if (!shared->owner) {
            return true; // torn down meanwhile
        }
        for (auto it = shared->channels.cbegin(); it != shared->channels.cend(); ++it) {
            if (std::find(wanted.begin(), wanted.end(), it.key()) == wanted.end()) {
                removed.push_back(it.key());
            }
        }
        for (const QUuid& id : wanted) {
            if (!shared->channels.contains(id)) {
                added.push_back(id);
            }
        }
    }
    for (const QUuid& id : removed) {
        Channel channel;
        {
            std::lock_guard pushLock(shared->pushMutex); // no push into it from now on
            std::lock_guard lock(shared->mutex);
            channel = shared->channels.take(id);
            shared->levelElements.remove(channel.level);
            shared->channelLevels.remove(id);
        }
        discardChannel(shared->pipeline, channel);
    }
    for (const QUuid& id : added) {
        Channel channel;
        if (!buildChannel(shared, GST_BIN(shared->pipeline), id, channel)) {
            discardChannel(shared->pipeline, channel);
            return false;
        }
        // Downstream first, so the source starts into running elements.
        for (auto it = channel.elements.rbegin(); it != channel.elements.rend(); ++it) {
            if (!gst_element_sync_state_with_parent(*it)) {
                discardChannel(shared->pipeline, channel);
                return false;
            }
        }
        std::lock_guard pushLock(shared->pushMutex);
        std::lock_guard lock(shared->mutex);
        shared->levelElements.insert(channel.level, id);
        shared->channels.insert(id, channel);
    }
    return true;
}

struct BuiltPipeline {
    GstElement* pipeline = nullptr;                  // floating reference
    GstElement* masterMixer = nullptr;               // borrowed
    std::array<GstElement*, kBusCount> busSinks{};   // borrowed appsinks
    std::vector<std::pair<QUuid, GstElement*>> minusSinks; // borrowed appsinks, per remote guest
};

const char* busElementName(application::AudioBus bus, const char* part)
{
    // Stable names (the master names predate the auxiliary buses).
    static const std::array<std::array<const char*, 4>, kBusCount> names{{
        {"master-mixer", "master-volume", "master-level", "master-silence"},
        {"bus_a-mixer", "bus_a-volume", "bus_a-level", "bus_a-silence"},
        {"bus_b-mixer", "bus_b-volume", "bus_b-level", "bus_b-silence"},
    }};
    const std::size_t index = std::string_view(part) == "mixer"    ? 0
                              : std::string_view(part) == "volume" ? 1
                              : std::string_view(part) == "level"  ? 2
                                                                   : 3;
    return names[static_cast<std::size_t>(application::busIndex(bus))][index];
}

// Brings an element added to the running pipeline to the state the pipeline is going to
// (its target: the pipeline may still wait for a sink to commit PLAYING, and then
// gst_element_sync_state_with_parent would leave a live source waiting in PAUSED).
bool startWithPipeline(GstElement* element, GstElement* pipeline)
{
    GST_OBJECT_LOCK(pipeline);
    const GstState target = GST_STATE_TARGET(pipeline);
    GST_OBJECT_UNLOCK(pipeline);
    if (target < GST_STATE_PAUSED) {
        return gst_element_sync_state_with_parent(element);
    }
    return gst_element_set_state(element, target) != GST_STATE_CHANGE_FAILURE;
}

constexpr auto kMasterTee = "master-tee";
constexpr auto kOutputFailed = "fusion-output-failed";
constexpr auto kOutputOpened = "fusion-output-opened";

// The latency (minimum) a latency query on `element` gives when its result is live, or
// GST_CLOCK_TIME_NONE. `pad`: query the pad's peer (upstream) instead of an element.
GstClockTime liveLatency(GstElement* element, GstPad* pad = nullptr)
{
    GstQuery* query = gst_query_new_latency();
    GstClockTime latency = GST_CLOCK_TIME_NONE;
    if (pad ? gst_pad_peer_query(pad, query) : gst_element_query(element, query)) {
        gboolean live = FALSE;
        GstClockTime min = 0;
        GstClockTime max = 0;
        gst_query_parse_latency(query, &live, &min, &max);
        if (live) {
            latency = min;
        }
    }
    gst_query_unref(query);
    return latency;
}

// A time property of an element (as basesink's "processing-deadline" and "render-delay"), or
// `fallback` when it has none.
GstClockTime timeProperty(GstElement* element, const char* name, GstClockTime fallback)
{
    if (!hasProperty(element, name)) {
        return fallback;
    }
    guint64 value = 0;
    g_object_get(element, name, &value, nullptr);
    return value;
}

// The latency for a sink that joins a running pipeline from the tee `tee`: the tee's sound
// plus the sink's own deadline, as a latency query on the linked sink would answer; the
// pipeline's latency only when the tee's cannot be known, or GST_CLOCK_TIME_NONE when nothing
// is live. Not the pipeline's otherwise: it includes the buffer of every device that already
// plays (an audio sink adds its ring buffer, 200 ms for osxaudiosink, to the latency it
// reports), and a second output then played that much later than the first, for as long as
// it ran (user's check 2027-01-01: master out and monitor on a Maono P2, the monitor's sound
// about 200 ms behind, given 255 ms). Each device's own buffer is its sink's matter.
GstClockTime latencyForNewBranch(GstElement* pipeline, GstElement* tee, GstElement* sink, GstClockTime deadline)
{
    GstPad* teeSink = gst_element_get_static_pad(tee, "sink");
    const GstClockTime upstream = teeSink ? liveLatency(tee, teeSink) : GST_CLOCK_TIME_NONE;
    if (teeSink) {
        gst_object_unref(teeSink);
    }
    if (!GST_CLOCK_TIME_IS_VALID(upstream)) {
        return liveLatency(pipeline);
    }
    // The deadline the sink was given (a bin such as autoaudiosink passes it to its child),
    // no render delay by default.
    return upstream + timeProperty(sink, "processing-deadline", deadline) +
           timeProperty(sink, "render-delay", 0);
}

#ifdef __APPLE__
// macOS: the pipeline's latency, worked out as latencyForNewBranch does for one sink: for every sink,
// the latency of the sound that comes to it plus its own deadline and render delay, the
// largest of them (sinks that play in time only). GStreamer's own calculation asks the sinks, and an audio sink adds its ring
// buffer to its answer (200 ms for osxaudiosink); every output then played that much later
// whenever the engine was built with its outputs in it (user's check 2027-01-02: after a
// change of the latency setting, a Maono P2 and the MacBook's speakers were given 235 ms, not
// 35). Returns FALSE (GStreamer's calculation) when no sink has live sound before it.
gboolean onDoLatency(GstBin* bin, gpointer data)
{
    const GstClockTime deadline = *static_cast<const GstClockTime*>(data);
    GstClockTime latency = GST_CLOCK_TIME_NONE;
    GstIterator* sinks = gst_bin_iterate_sinks(bin);
    GValue item = G_VALUE_INIT;
    bool done = false;
    while (!done) {
        switch (gst_iterator_next(sinks, &item)) {
        case GST_ITERATOR_OK: {
            auto* sink = GST_ELEMENT(g_value_get_object(&item));
            gboolean sync = TRUE; // the hub's sinks take each block at once: no latency of theirs
            if (hasProperty(sink, "sync")) {
                g_object_get(sink, "sync", &sync, nullptr);
            }
            if (GstPad* pad = sync ? gst_element_get_static_pad(sink, "sink") : nullptr) {
                const GstClockTime upstream = liveLatency(sink, pad);
                gst_object_unref(pad);
                if (GST_CLOCK_TIME_IS_VALID(upstream)) {
                    const GstClockTime own = upstream + timeProperty(sink, "processing-deadline", deadline) +
                                             timeProperty(sink, "render-delay", 0);
                    latency = GST_CLOCK_TIME_IS_VALID(latency) ? std::max(latency, own) : own;
                }
            }
            g_value_reset(&item);
            break;
        }
        case GST_ITERATOR_RESYNC:
            gst_iterator_resync(sinks);
            latency = GST_CLOCK_TIME_NONE;
            break;
        case GST_ITERATOR_ERROR:
        case GST_ITERATOR_DONE:
            done = true;
            break;
        }
    }
    g_value_unset(&item);
    gst_iterator_free(sinks);
    if (!GST_CLOCK_TIME_IS_VALID(latency)) {
        return FALSE;
    }
    qCInfo(lcAudio).noquote() << QStringLiteral("The outputs play the mix %1 ms after its sound")
                                     .arg(static_cast<double>(latency) / GST_MSECOND, 0, 'f', 1);
    return gst_element_send_event(GST_ELEMENT(bin), gst_event_new_latency(latency));
}
#endif

GstPadProbeReturn dropWhenBranchStopped(GstPad* /*pad*/, GstPadProbeInfo* /*info*/, gpointer data)
{
    return gst_pad_get_task_state(static_cast<GstPad*>(data)) == GST_TASK_STARTED ? GST_PAD_PROBE_OK
                                                                                   : GST_PAD_PROBE_DROP;
}
constexpr auto kMonitorTee = "monitor-tee";

std::string partName(const char* prefix, const char* part)
{
    return std::string(prefix) + part;
}

// An output device's branch from a tee: leaky queue ─ [volume] ─ convert ─ resample ─ sink,
// named prefix + part ("master-out-queue", …; the sink is named prefix + "sink" already). A
// negative volume: no volume element. In a running pipeline (`running`) the branch starts
// before the tee feeds it, so the mix never meets a stopped branch, and a device that does
// not open is reported (false) without holding up the mix. On the executor thread.
bool attachOutputBranch(GstBin* bin, const char* teeName, const char* prefix, GstElement* sink, double volume,
                        bool running, GstClockTime deadline = kOutputDeadline)
{
    GstElement* tee = gst_bin_get_by_name(bin, teeName);
    if (!tee) {
        gst_object_unref(gst_object_ref_sink(sink));
        return false;
    }
    auto made = volume >= 0.0 ? makeElements({"queue", "volume", "audioconvert", "audioresample"}, kModule)
                              : makeElements({"queue", "audioconvert", "audioresample"}, kModule);
    if (!made) {
        gst_object_unref(gst_object_ref_sink(sink));
        gst_object_unref(tee);
        return false;
    }
    // Asked before the branch is in the bin: its sink is not linked yet and would not answer.
    const GstClockTime latency = running ? latencyForNewBranch(GST_ELEMENT(bin), tee, sink, deadline) : GST_CLOCK_TIME_NONE;
    if (running) {
        const GstClockTime pipelineLatency = liveLatency(GST_ELEMENT(bin));
        const auto ms = [](GstClockTime t) {
            return GST_CLOCK_TIME_IS_VALID(t)
                       ? QString::number(static_cast<double>(t) / GST_MSECOND, 'f', 1) + QStringLiteral(" ms")
                       : QStringLiteral("none");
        };
        // The pipeline's includes the buffers of the devices that already play.
        qCInfo(lcAudio).noquote() << "Output" << QString::fromLatin1(prefix).chopped(1) << "joins the mix with"
                                  << ms(latency) << QStringLiteral("of latency (the pipeline's: %1)").arg(ms(pipelineLatency));
    }
    std::vector<GstElement*> chain = made.value();
    gst_object_set_name(GST_OBJECT(chain[0]), partName(prefix, "queue").c_str());
    g_object_set(chain[0], "leaky", 2 /* downstream */, "max-size-buffers", 0u, "max-size-bytes", 0u,
                 "max-size-time", static_cast<guint64>(kMasterOutQueueTime), nullptr);
    std::size_t next = 1;
    if (volume >= 0.0) {
        gst_object_set_name(GST_OBJECT(chain[next]), partName(prefix, "volume").c_str());
        g_object_set(chain[next], "volume", std::clamp(volume, 0.0, 1.0), nullptr);
        ++next;
    }
    if (running) {
        // Added to a playing pipeline: an asynchronous state change of the sink would take
        // the whole pipeline back to PAUSED (and give the mix a new base time).
        if (hasProperty(sink, "async")) {
            g_object_set(sink, "async", FALSE, nullptr);
        } else if (GST_IS_BIN(sink)) {
            g_object_set(sink, "async-handling", TRUE, nullptr);
        }
    }
    gst_object_set_name(GST_OBJECT(chain[next]), partName(prefix, "convert").c_str());
    gst_object_set_name(GST_OBJECT(chain[next + 1]), partName(prefix, "resample").c_str());
    chain.push_back(sink);
    for (GstElement* element : chain) {
        gst_bin_add(bin, element);
    }
    bool linked = true;
    for (std::size_t k = 0; k + 1 < chain.size() && linked; ++k) {
        linked = gst_element_link(chain[k], chain[k + 1]);
    }
    if (linked && running) {
        GstElement* pipeline = GST_ELEMENT(bin);
        for (auto it = chain.rbegin(); it != chain.rend() && linked; ++it) {
            linked = startWithPipeline(*it, pipeline);
        }
        // The pipeline gave its latency to its sinks when it started, not to one that joins
        // later: without it, the sink plays each block at its running time, with no room for
        // the time the mix takes. A device clock a little ahead then puts the sound behind
        // what the device already played, and an audio sink writes silence from then on,
        // without an error (user's log 2026-12-29: the monitor on the laptop's speakers
        // silent after another output device had been chosen, until Fusion was restarted).
        // Before the tee feeds the branch, so its first block already has it.
        if (linked && GST_CLOCK_TIME_IS_VALID(latency)) {
            gst_element_send_event(sink, gst_event_new_latency(latency));
        }
    }
    linked = linked && gst_element_link(tee, chain[0]);
    if (linked) {
        // A device that stops (its queue's task ends with an error) must not stop the mix
        // through the tee before the branch is taken out: its buffers are dropped then.
        GstPad* queueSink = gst_element_get_static_pad(chain[0], "sink");
        if (GstPad* teePad = gst_pad_get_peer(queueSink)) {
            gst_pad_add_probe(teePad, GstPadProbeType(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_BUFFER_LIST),
                              &dropWhenBranchStopped, gst_element_get_static_pad(chain[0], "src"), &gst_object_unref);
            gst_object_unref(teePad);
        }
        gst_object_unref(queueSink);
    }
    gst_object_unref(tee);
    return linked;
}

#ifdef _WIN32
// How long an ASIO sink plays silence before it stops (silenceAsioSink): the sound it holds
// (about the mix's latency) and both halves of the driver's double buffer, for buffers up to
// 2048 samples at 48 kHz, with a margin.
constexpr auto kAsioSilenceTime = std::chrono::milliseconds(150);

bool isAsioSink(GstElement* element)
{
    GstElementFactory* factory = element ? gst_element_get_factory(element) : nullptr;
    return factory && g_strcmp0(GST_OBJECT_NAME(factory), "asiosink") == 0;
}

GstPadProbeReturn dropBuffer(GstPad*, GstPadProbeInfo*, gpointer)
{
    return GST_PAD_PROBE_DROP;
}

// An ASIO driver keeps running while another element uses the same sound card (an ASIO input,
// or the other output), and an asiosink that stops leaves its last blocks in the driver's
// output buffers: nothing clears them, and the driver plays them again and again (user's
// Maono P2, 2026-12-31: a buzz in the headphones after the master output and the monitor were
// switched off, while an ASIO input of the P2 ran). A playing asiosink clears each part of its
// ring buffer once the driver has taken it: without new sound it gives the driver silence. The
// sink `sink` gets no more sound (its blocks are dropped at its pad, so nothing upstream
// waits); true when it is an ASIO sink, then the caller waits kAsioSilenceTime before it
// stops it. Not by pausing the sink: a paused sink holds the thread that brings it a block
// (preroll), and stopping the queue before it then waits for that thread for ever (the dev
// app hung so, 2026-12-31).
bool silenceAsioSink(GstElement* sink)
{
    if (!isAsioSink(sink)) {
        return false;
    }
    GstPad* pad = gst_element_get_static_pad(sink, "sink");
    if (!pad) {
        return false;
    }
    gst_pad_add_probe(pad, GstPadProbeType(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_BUFFER_LIST), &dropBuffer,
                      nullptr, nullptr);
    gst_object_unref(pad);
    return true;
}

void waitForAsioSilence()
{
    g_usleep(static_cast<gulong>(std::chrono::microseconds(kAsioSilenceTime).count()));
}
#endif

// Takes an output device's branch (attachOutputBranch) out of the pipeline: the tee lets go
// of it first, then it stops, sink first. Nothing when there is none. On the executor thread.
void detachOutputBranch(GstElement* pipeline, const char* teeName, const char* prefix)
{
    GstBin* bin = GST_BIN(pipeline);
#ifdef _WIN32
    if (GstElement* sink = gst_bin_get_by_name(bin, partName(prefix, "sink").c_str())) {
        if (silenceAsioSink(sink)) {
            waitForAsioSilence();
        }
        gst_object_unref(sink);
    }
#endif
    GstElement* queue = gst_bin_get_by_name(bin, partName(prefix, "queue").c_str());
    if (queue) {
        GstPad* queueSink = gst_element_get_static_pad(queue, "sink");
        GstPad* teePad = queueSink ? gst_pad_get_peer(queueSink) : nullptr;
        if (teePad) {
            gst_pad_unlink(teePad, queueSink);
            if (GstElement* tee = gst_bin_get_by_name(bin, teeName)) {
                gst_element_release_request_pad(tee, teePad);
                gst_object_unref(tee);
            }
            gst_object_unref(teePad);
        }
        if (queueSink) {
            gst_object_unref(queueSink);
        }
        gst_object_unref(queue);
    }
    // From the sink back to the queue: stopping the sink lets go of the branch's streaming
    // thread where the device held it (a sound card that stopped taking sound: its sink waits
    // for room that never comes). Stopping the queue first waited for that thread forever.
    for (const char* part : {"sink", "resample", "convert", "volume", "queue"}) {
        GstElement* element = gst_bin_get_by_name(bin, partName(prefix, part).c_str());
        if (!element) {
            continue;
        }
        gst_element_set_locked_state(element, TRUE);
        gst_element_set_state(element, GST_STATE_NULL);
        gst_bin_remove(bin, element);
        gst_object_unref(element);
    }
}

// The mix-minus of a remote guest: mixer (with silence) ─ caps ─ appsink → hub, no fader of
// its own (the master fader is in its pad volumes). Its elements go into the bin (in the
// NULL state) and into shared.minusElements; returns its appsink (borrowed), or null.
GstElement* addMixMinus(GstAudioEngine::Shared& shared, GstBin* bin, const QUuid& guest, int sampleRate,
                        GstClockTime offset)
{
    const std::string name = "minus-" + guest.toString(QUuid::WithoutBraces).toStdString();
    std::vector<GstElement*>& elements = shared.minusElements[guest];
    GstElement* mixer = makeMixer((name + "-mixer").c_str(), *shared.timing);
    if (!mixer) {
        return nullptr;
    }
    if (offset > 0) {
        // Joins a running mix: its output starts at its first sound, not at time zero.
        gst_util_set_object_arg(G_OBJECT(mixer), "start-time-selection", "first");
    }
    elements.push_back(GST_ELEMENT(gst_object_ref(mixer)));
    gst_bin_add(bin, mixer);
    auto tail = makeElements({"capsfilter", "appsink"}, kModule);
    if (!tail) {
        return nullptr;
    }
    auto& t = tail.value();
    setCaps(t[0], mixCaps(sampleRate));
    GstCaps* sinkCaps = mixCaps(sampleRate);
    g_object_set(t[1], "caps", sinkCaps, "max-buffers", 32u, "drop", TRUE, "sync", FALSE,
                 "enable-last-sample", FALSE, nullptr);
    gst_caps_unref(sinkCaps);
    for (GstElement* element : t) {
        elements.push_back(GST_ELEMENT(gst_object_ref(element)));
    }
    gst_bin_add_many(bin, t[0], t[1], nullptr);
    if (!gst_element_link_many(mixer, t[0], t[1], nullptr) ||
        !addSilence(bin, mixer, sampleRate, (name + "-silence").c_str(), shared.timing->silenceBlock, &elements, offset)) {
        return nullptr;
    }
    shared.minusMixers.insert(guest, mixer);
    return t[1];
}

Result<BuiltPipeline> buildPipeline(int sampleRate, const std::vector<QUuid>& channels,
                                    const std::vector<QUuid>& mixMinus, GstElement* monitorSink, double monitorGain,
                                    GstElement* masterOutSink, double masterOutVolume,
                                    const SharedPtr& sharedPtr)
{
    GstAudioEngine::Shared& shared = *sharedPtr;
    GstElement* pipeline = gst_pipeline_new("fusion-audio");
    GstBin* bin = GST_BIN(pipeline);
    // The system clock, not an output device's: the monitor and the master output can then
    // be switched on and off (or move to another device) while the mix runs; their sinks
    // follow this clock.
    GstClock* systemClock = gst_system_clock_obtain();
    gst_pipeline_use_clock(GST_PIPELINE(pipeline), systemClock);
    gst_object_unref(systemClock);
#ifdef __APPLE__
    // The outputs' latency without their devices' ring buffers (onDoLatency).
    g_signal_connect(pipeline, "do-latency", G_CALLBACK(onDoLatency),
                     const_cast<GstClockTime*>(&shared.timing->outputDeadline));
#endif
    const auto fail = [pipeline, &monitorSink, &masterOutSink](core::Error error) -> Result<BuiltPipeline> {
        for (GstElement* sink : {monitorSink, masterOutSink}) {
            if (sink) {
                gst_object_unref(gst_object_ref_sink(sink));
            }
        }
        gst_object_unref(gst_object_ref_sink(pipeline));
        return error;
    };

    // Bus mixers: mixer ─ caps ─ volume (fader; limiter probe) ─ level ─ appsink → hub.
    BuiltPipeline built;
    built.pipeline = pipeline;
    std::array<GstElement*, kBusCount> mixers{};
    for (application::AudioBus bus : application::kAudioBuses) {
        const auto index = static_cast<std::size_t>(application::busIndex(bus));
        GstElement* mixer = makeMixer(busElementName(bus, "mixer"), *shared.timing);
        if (!mixer) {
            return fail(missingElement("audiomixer", kModule));
        }
        gst_bin_add(bin, mixer);
        auto tail = makeElements({"capsfilter", "volume", "level", "appsink"}, kModule);
        if (!tail) {
            return fail(tail.error());
        }
        auto& t = tail.value();
        setCaps(t[0], mixCaps(sampleRate));
        gst_object_set_name(GST_OBJECT(t[1]), busElementName(bus, "volume"));
        gst_object_set_name(GST_OBJECT(t[2]), busElementName(bus, "level"));
        g_object_set(t[2], "interval", static_cast<guint64>(kLevelInterval), "post-messages",
                     TRUE, nullptr);
        GstCaps* sinkCaps = mixCaps(sampleRate);
        g_object_set(t[3], "caps", sinkCaps, "max-buffers", 32u, "drop", TRUE, "sync", FALSE,
                     "enable-last-sample", FALSE, nullptr);
        gst_caps_unref(sinkCaps);
        gst_bin_add_many(bin, t[0], t[1], t[2], t[3], nullptr);
        bool linked = false;
        if (bus == application::AudioBus::Master) {
            // level ─ tee ─ queue ─ appsink (the master to the hub); the master output's
            // device branch joins the tee when it is on.
            GstElement* tee = gst_element_factory_make("tee", kMasterTee);
            GstElement* feed = gst_element_factory_make("queue", "master-feed");
            if (tee && feed) {
                g_object_set(tee, "allow-not-linked", TRUE, nullptr);
                gst_bin_add_many(bin, tee, feed, nullptr);
                linked = gst_element_link_many(mixer, t[0], t[1], t[2], tee, feed, t[3], nullptr);
                if (linked && masterOutSink) {
                    linked = attachOutputBranch(bin, kMasterTee, kMasterOutPrefix, std::exchange(masterOutSink, nullptr),
                                                masterOutVolume, false);
                }
            }
        } else {
            linked = gst_element_link_many(mixer, t[0], t[1], t[2], t[3], nullptr);
        }
        if (!linked || !addSilence(bin, mixer, sampleRate, busElementName(bus, "silence"), shared.timing->silenceBlock)) {
            return fail(buildFailure());
        }
        if (bus == application::AudioBus::Master) {
            // Its blocks come at the mix's pace, also while no input delivers sound.
            GstElement* silence = gst_bin_get_by_name(bin, busElementName(bus, "silence"));
            if (!silence) {
                return fail(buildFailure());
            }
            addBufferProbe(silence, &onMixTick, new SharedPtr(sharedPtr), &deleteSharedNotify);
            gst_object_unref(silence);
        }
        auto* limiter = new LimiterProbe;
        limiter->shared = sharedPtr;
        limiter->bus = bus;
        limiter->limiter.configure(sampleRate);
        addBufferProbe(t[1], &onBusBuffer, limiter, &deleteLimiterProbe);
        shared.busVolumes[index] = GST_ELEMENT(gst_object_ref(t[1]));
        shared.busLevels[index] = t[2];
        built.busSinks[index] = t[3];
        mixers[index] = mixer;
    }
    built.masterMixer = mixers[0];
    g_object_set(built.masterMixer, "emit-signals", TRUE, nullptr);

    // The monitor's mix: mixer ─ volume ─ tee; its device branch joins the tee when it is on.
    GstElement* monitorMixer = makeMixer("monitor-mixer", *shared.timing);
    GstElement* monitorVolume = gst_element_factory_make("volume", "monitor-volume");
    GstElement* monitorTee = gst_element_factory_make("tee", kMonitorTee);
    if (!monitorMixer || !monitorVolume || !monitorTee) {
        for (GstElement* element : {monitorMixer, monitorVolume, monitorTee}) {
            if (element) {
                gst_object_unref(gst_object_ref_sink(element));
            }
        }
        return fail(missingElement(monitorMixer ? "tee" : "audiomixer", kModule));
    }
    g_object_set(monitorVolume, "volume", clampVolume(monitorGain), nullptr);
    g_object_set(monitorTee, "allow-not-linked", TRUE, nullptr);
    gst_bin_add_many(bin, monitorMixer, monitorVolume, monitorTee, nullptr);
    if (!gst_element_link_many(monitorMixer, monitorVolume, monitorTee, nullptr) ||
        !addSilence(bin, monitorMixer, sampleRate, "monitor-silence", shared.timing->silenceBlock)) {
        return fail(buildFailure());
    }
    if (monitorSink &&
        !attachOutputBranch(bin, kMonitorTee, kMonitorPrefix, std::exchange(monitorSink, nullptr), -1.0, false)) {
        return fail(buildFailure());
    }

    for (const QUuid& guest : mixMinus) {
        GstElement* sink = addMixMinus(shared, bin, guest, sampleRate, 0);
        if (!sink) {
            return fail(buildFailure());
        }
        built.minusSinks.emplace_back(guest, sink);
    }

    shared.sampleRate = sampleRate;
    shared.mixers = mixers;
    shared.monitorMixer = monitorMixer;
    for (const QUuid& id : channels) {
        Channel channel;
        const bool made = buildChannel(sharedPtr, bin, id, channel);
        if (made) {
            shared.levelElements.insert(channel.level, id);
        }
        shared.channels.insert(id, channel); // released by ~Shared
        if (!made) {
            return fail(buildFailure());
        }
    }

    return built;
}

// The mix-minus's appsink publishes to the audio hub under the guest's mix-minus id.
void connectMixMinusSink(const SharedPtr& shared, const QUuid& guest, GstElement* sink)
{
    GstAppSinkCallbacks callbacks{};
    callbacks.new_sample = &onBusSample;
    gst_app_sink_set_callbacks(GST_APP_SINK(sink), &callbacks,
                               new BusSink{shared, application::mixMinusHubId(guest), nullptr, {}}, &deleteBusSink);
}

// Takes a channel's branch to a mix-minus out of the running pipeline: the tee lets go of
// it first (so the channel's sound to the other mixers goes on), then its queue stops and
// the mixer's pad is released. Returns the queue (owned reference, out of the pipeline), or
// null. On the pipeline's executor thread.
GstElement* discardMixMinusBranch(GstElement* pipeline, GstElement* tee, GstPad* mixerPad)
{
    GstElement* queue = nullptr;
    if (GstPad* queueSrc = gst_pad_get_peer(mixerPad)) {
        queue = gst_pad_get_parent_element(queueSrc);
        gst_object_unref(queueSrc);
    }
    if (queue) {
        GstPad* queueSink = gst_element_get_static_pad(queue, "sink");
        if (GstPad* teePad = queueSink ? gst_pad_get_peer(queueSink) : nullptr) {
            gst_pad_unlink(teePad, queueSink);
            gst_element_release_request_pad(tee, teePad);
            gst_object_unref(teePad);
        }
        if (queueSink) {
            gst_object_unref(queueSink);
        }
        gst_element_set_locked_state(queue, TRUE);
        gst_element_set_state(queue, GST_STATE_NULL);
        if (GstPad* queueSrc = gst_element_get_static_pad(queue, "src")) {
            gst_pad_unlink(queueSrc, mixerPad);
            gst_object_unref(queueSrc);
        }
        if (GST_OBJECT_PARENT(queue) == GST_OBJECT(pipeline)) {
            gst_bin_remove(GST_BIN(pipeline), queue);
        }
    }
    if (GstElement* mixer = gst_pad_get_parent_element(mixerPad)) {
        gst_element_release_request_pad(mixer, mixerPad);
        gst_object_unref(mixer);
    }
    gst_object_unref(mixerPad);
    return queue;
}

// A channel's branch to a running mix-minus: tee ─ queue ─ mixer pad, silent until the
// next gains. The queue runs before the tee feeds it, so the channel never meets a stopped
// branch. On the executor thread.
struct MixMinusBranch {
    GstElement* queue = nullptr; // owned reference
    GstPad* pad = nullptr;       // owned reference
    bool linked = false;
};

MixMinusBranch addMixMinusBranch(GstBin* bin, GstElement* tee, GstElement* mixer)
{
    MixMinusBranch branch;
    branch.queue = gst_element_factory_make("queue", nullptr);
    if (!branch.queue) {
        return branch;
    }
    gst_object_ref(branch.queue);
    g_object_set(branch.queue, "max-size-time", static_cast<guint64>(kBranchQueueTime), "max-size-buffers", 0u,
                 "max-size-bytes", 0u, nullptr);
    gst_util_set_object_arg(G_OBJECT(branch.queue), "leaky", "downstream");
    gst_bin_add(bin, branch.queue);
    branch.pad = linkToMixer(branch.queue, mixer);
    if (!branch.pad) {
        return branch;
    }
    g_object_set(branch.pad, "volume", 0.0, nullptr);
    GstElement* pipeline = GST_ELEMENT(bin);
    branch.linked = startWithPipeline(branch.queue, pipeline) && gst_element_link(tee, branch.queue);
    return branch;
}

// Makes the running pipeline's mix-minus those of `wanted`, without stopping the mix: with
// `adding` false it removes the others, with true it adds the new ones (a remote guest
// added or removed; the sound of the show goes on). False if one could not be added. On the
// pipeline's executor thread (the only one that changes the pipeline's elements).
bool updateMixMinus(const SharedPtr& shared, const std::vector<QUuid>& wanted, bool adding)
{
    GstElement* pipeline = shared->pipeline;
    if (!adding) {
        std::vector<QUuid> removed;
        {
            std::lock_guard lock(shared->mutex);
            if (!shared->owner) {
                return true; // torn down meanwhile
            }
            for (auto it = shared->minusMixers.cbegin(); it != shared->minusMixers.cend(); ++it) {
                if (std::find(wanted.begin(), wanted.end(), it.key()) == wanted.end()) {
                    removed.push_back(it.key());
                }
            }
        }
        for (const QUuid& guest : removed) {
            struct Taken {
                QUuid channel;
                GstElement* tee;
                GstPad* pad;
            };
            std::vector<Taken> pads;
            std::vector<GstElement*> elements;
            {
                std::lock_guard pushLock(shared->pushMutex);
                std::lock_guard lock(shared->mutex);
                shared->minusMixers.remove(guest);
                elements = shared->minusElements.take(guest);
                for (auto it = shared->channels.begin(); it != shared->channels.end(); ++it) {
                    if (GstPad* pad = it->minusPads.take(guest)) {
                        pads.push_back({it.key(), it->tee, pad});
                    }
                }
            }
            for (const Taken& taken : pads) {
                GstElement* queue = discardMixMinusBranch(pipeline, taken.tee, taken.pad);
                if (!queue) {
                    continue;
                }
                {
                    std::lock_guard lock(shared->mutex);
                    auto channel = shared->channels.find(taken.channel);
                    if (channel != shared->channels.end()) {
                        auto& owned = channel->elements;
                        const auto it = std::find(owned.begin(), owned.end(), queue);
                        if (it != owned.end()) {
                            gst_object_unref(*it);
                            owned.erase(it);
                        }
                    }
                }
                gst_object_unref(queue);
            }
            for (GstElement* element : elements) {
                gst_element_set_locked_state(element, TRUE);
                gst_element_set_state(element, GST_STATE_NULL);
            }
            for (GstElement* element : elements) {
                if (GST_OBJECT_PARENT(element) == GST_OBJECT(pipeline)) {
                    gst_bin_remove(GST_BIN(pipeline), element);
                }
                gst_object_unref(element);
            }
            shared->audioHub->forget(application::mixMinusHubId(guest));
        }
        return true;
    }

    std::vector<QUuid> added;
    std::vector<std::pair<QUuid, GstElement*>> tees;
    int sampleRate = 0;
    {
        std::lock_guard lock(shared->mutex);
        if (!shared->owner) {
            return true;
        }
        sampleRate = shared->sampleRate;
        for (const QUuid& guest : wanted) {
            if (!shared->minusMixers.contains(guest)) {
                added.push_back(guest);
            }
        }
        for (auto it = shared->channels.cbegin(); it != shared->channels.cend(); ++it) {
            if (it->tee) {
                tees.emplace_back(it.key(), it->tee);
            }
        }
    }
    for (const QUuid& guest : added) {
        const GstClockTime now = runningTime(pipeline);
        GstElement* sink = nullptr;
        std::vector<GstElement*> elements;
        GstElement* mixer = nullptr;
        {
            std::lock_guard lock(shared->mutex);
            sink = addMixMinus(*shared, GST_BIN(pipeline), guest, sampleRate, GST_CLOCK_TIME_IS_VALID(now) ? now : 0);
            elements = shared->minusElements.value(guest);
            mixer = shared->minusMixers.value(guest);
        }
        if (!sink || elements.size() != 5) {
            return false; // the pipeline is built anew; ~Shared releases what was made
        }
        connectMixMinusSink(shared, guest, sink);
        // Downstream first: appsink, caps, mixer, then its silence.
        for (GstElement* element : {elements[2], elements[1], elements[0], elements[4], elements[3]}) {
            if (!startWithPipeline(element, pipeline)) {
                return false;
            }
        }
        for (const auto& [channelId, tee] : tees) {
            if (channelId == guest) {
                continue; // a guest does not hear itself
            }
            const MixMinusBranch branch = addMixMinusBranch(GST_BIN(pipeline), tee, mixer);
            {
                std::lock_guard pushLock(shared->pushMutex);
                std::lock_guard lock(shared->mutex);
                auto channel = shared->channels.find(channelId);
                if (channel != shared->channels.end()) {
                    if (branch.queue) {
                        channel->elements.push_back(branch.queue); // takes the reference
                    }
                    if (branch.pad) {
                        channel->minusPads.insert(guest, branch.pad); // takes the reference
                    }
                } else {
                    if (branch.queue) {
                        gst_object_unref(branch.queue);
                    }
                    if (branch.pad) {
                        gst_object_unref(branch.pad);
                    }
                }
            }
            if (!branch.linked) {
                return false;
            }
        }
    }
    return true;
}

std::vector<QUuid> channelIds(const audio::MixState& state)
{
    std::vector<QUuid> ids;
    ids.reserve(state.channels.size());
    for (const audio::ChannelMix& channel : state.channels) {
        ids.push_back(channel.id);
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

audio::Level currentLevel(const MeasuredLevel& measured, SteadyClock::time_point now,
                          double gain = 1.0)
{
    if (measured.at.time_since_epoch().count() == 0 || now - measured.at > kLevelStale ||
        gain <= 0.0) {
        return {};
    }
    const double offset = 20.0 * std::log10(gain);
    audio::Level level = measured.level;
    for (std::size_t i = 0; i < 2; ++i) {
        level.peak[i] += offset;
        level.rms[i] += offset;
    }
    return level;
}

// Whether the output sink `name` of the pipeline is an ASIO driver's (asiosink).
bool outputSinkIsAsio(GstElement* pipeline, const char* name)
{
    GstElement* sink = pipeline ? gst_bin_get_by_name(GST_BIN(pipeline), name) : nullptr;
    if (!sink) {
        return false;
    }
    GstElementFactory* factory = gst_element_get_factory(sink);
    const bool asio = factory && g_strcmp0(GST_OBJECT_NAME(factory), "asiosink") == 0;
    gst_object_unref(sink);
    return asio;
}

} // namespace

GstAudioEngine::GstAudioEngine(SampleHub& audioHub, DeviceMonitor* outputMonitor,
                               QString monitorSinkFactory, QObject* parent)
    : AudioEngine(parent), m_audioHub(audioHub), m_outputMonitor(outputMonitor),
      m_monitorSinkFactory(std::move(monitorSinkFactory))
{
    m_monitorRetry.setSingleShot(true);
    connect(&m_monitorRetry, &QTimer::timeout, this, &GstAudioEngine::retryMonitor);
    m_masterOutRetry.setSingleShot(true);
    connect(&m_masterOutRetry, &QTimer::timeout, this, &GstAudioEngine::retryMasterOutput);
    m_rateWatch.setInterval(1000);
    connect(&m_rateWatch, &QTimer::timeout, this, &GstAudioEngine::watchExclusiveRates);
    if (m_outputMonitor) {
        // A device plugged in or out: a failed output may work again (the new default).
        connect(m_outputMonitor, &DeviceMonitor::devicesChanged, this, [this]() {
            if (m_monitorFailed && m_monitor.enabled) {
                m_monitorRetries = 0;
                m_monitorRetry.start(500);
            }
            if (m_masterOutFailed && m_masterOut.enabled) {
                m_masterOutRetries = 0;
                m_masterOutRetry.start(500);
            }
            // A chosen device that is no longer listed (unplugged while open): its output was
            // opened again before the list showed the device gone, and Windows plays such a
            // stream on the default device. Wait for the device, to open it when it returns.
            // An ASIO driver is not moved by Windows: its output is opened again at once, on the
            // default device, so the driver of the unplugged sound card is let go (a Focusrite
            // driver held across an unplug and replug crashed Windows, 2027-01-02).
            if (m_monitor.enabled && !m_monitorFailed && !m_monitorWaiting && deviceMissing(m_monitor.deviceId)) {
                qCInfo(lcAudio) << "Monitor device no longer listed; opened again when it returns";
                m_monitorWaiting = true;
                if (outputSinkIsAsio(m_pipeline, "monitor-out-sink")) {
                    qCInfo(lcAudio) << "Monitor: its ASIO driver is let go until then";
                    refreshOutput(Output::Monitor);
                }
            }
            if (m_masterOut.enabled && !m_masterOutFailed && !m_masterOutWaiting &&
                deviceMissing(m_masterOut.deviceId)) {
                qCInfo(lcAudio) << "Master output device no longer listed; opened again when it returns";
                m_masterOutWaiting = true;
                if (outputSinkIsAsio(m_pipeline, "master-out-sink")) {
                    qCInfo(lcAudio) << "Master output: its ASIO driver is let go until then";
                    refreshOutput(Output::Master);
                }
            }
            // A chosen device listed now (at the start the list comes after the outputs
            // were opened on the default; or it was plugged in again): open it.
            const bool monitorListed = m_monitorWaiting && !deviceMissing(m_monitor.deviceId);
            const bool masterListed = m_masterOutWaiting && !deviceMissing(m_masterOut.deviceId);
            if ((monitorListed || masterListed) && m_sampleRate > 0) {
                qCInfo(lcAudio) << "A chosen output device is listed now; opening it";
                if (monitorListed) {
                    refreshOutput(Output::Monitor);
                }
                if (masterListed) {
                    refreshOutput(Output::Master);
                }
            }
        });
        // "Default output" follows the system's choice, also while running (a sound card
        // chosen in the system's sound settings).
        connect(m_outputMonitor, &DeviceMonitor::defaultDeviceChanged, this, [this]() {
            const bool monitorFollows = m_monitor.enabled && m_monitor.deviceId.isEmpty() && monitorActive();
            const bool masterFollows = m_masterOut.enabled && m_masterOut.deviceId.isEmpty() && masterOutputActive();
            if ((monitorFollows || masterFollows) && m_sampleRate > 0) {
                qCInfo(lcAudio) << "The system's default output changed; the outputs that follow it move there";
                if (monitorFollows) {
                    refreshOutput(Output::Monitor);
                }
                if (masterFollows) {
                    refreshOutput(Output::Master);
                }
            }
        });
    }
    m_consumerId = m_audioHub.addConsumer([this](const QUuid& inputId, GstSample* sample) {
        SharedPtr shared;
        {
            std::lock_guard lock(m_sharedMutex);
            shared = m_shared;
        }
        if (shared) {
            pushSample(shared, inputId, sample);
        }
    });
}

GstAudioEngine::~GstAudioEngine()
{
    m_audioHub.removeConsumer(m_consumerId);
    teardown(false);
    for (application::AudioBus bus : application::kAudioBuses) {
        m_audioHub.forget(application::audioBusHubId(bus));
    }
    for (const QUuid& guest : m_state.mixMinus) {
        m_audioHub.forget(application::mixMinusHubId(guest));
    }
    // m_executor's destructor finishes the pending teardown before joining.
}

QUuid GstAudioEngine::masterBusId()
{
    return application::audioBusHubId(application::AudioBus::Master);
}

void GstAudioEngine::start(int sampleRate)
{
    if (m_pipeline && m_sampleRate == sampleRate) {
        return;
    }
    m_sampleRate = sampleRate;
    rebuild();
}

void GstAudioEngine::stop()
{
    teardown(false);
    m_sampleRate = 0;
    setStatus(audio::AudioStatus::Stopped);
}

void GstAudioEngine::stopBlocking()
{
    teardown(true);
    m_sampleRate = 0;
    setStatus(audio::AudioStatus::Stopped);
}

void GstAudioEngine::setState(const audio::MixState& state)
{
    const std::vector<QUuid> channels = channelIds(state);
    const bool structural = channels != channelIds(m_state);
    // A remote guest added or removed: its mix-minus joins or leaves the running mix.
    const bool newMixMinus = state.mixMinus != m_state.mixMinus;
    m_state = state;
    SharedPtr shared;
    {
        std::lock_guard lock(m_sharedMutex);
        shared = m_shared;
    }
    if (!shared) {
        if ((structural || newMixMinus) && m_sampleRate > 0) {
            rebuild();
        }
        return;
    }
    {
        std::lock_guard lock(shared->mutex);
        shared->state = state;
    }
    if (structural || newMixMinus) {
        // An input with sound (or a remote guest's mix-minus) added or removed: it joins or
        // leaves the running mix, so the sound of the others (and of the outputs) does not stop.
        m_executor.post([shared, channels, mixMinus = state.mixMinus]() {
            if (!updateMixMinus(shared, mixMinus, false) || !updateChannels(shared, channels) ||
                !updateMixMinus(shared, mixMinus, true)) {
                qCWarning(lcAudio) << "Audio channel could not join the running mix; building it anew";
                gst_element_post_message(
                    shared->pipeline,
                    gst_message_new_application(GST_OBJECT(shared->pipeline),
                                                gst_structure_new_empty(kRebuildNeeded)));
            }
        });
    }
}

void GstAudioEngine::setMonitor(const audio::MonitorSettings& monitor)
{
    const audio::MonitorSettings previous = std::exchange(m_monitor, monitor);
    if (previous.enabled != monitor.enabled || previous.deviceId != monitor.deviceId ||
        previous.exclusive != monitor.exclusive) {
        m_monitorFailed = false;
        m_monitorShared = false;
        m_monitorRetries = 0;
        m_monitorRetry.stop();
        refreshOutput(Output::Monitor);
        clearOutputMessage();
        return;
    }
    if (previous.volume != monitor.volume && m_pipeline) {
        if (GstElement* volume = gst_bin_get_by_name(GST_BIN(m_pipeline), "monitor-volume")) {
            g_object_set(volume, "volume", clampVolume(monitor.volume), nullptr);
            gst_object_unref(volume);
        }
    }
}

void GstAudioEngine::setMasterOutput(const audio::OutputSettings& output)
{
    const audio::OutputSettings previous = std::exchange(m_masterOut, output);
    if (previous.enabled != output.enabled || previous.deviceId != output.deviceId ||
        previous.exclusive != output.exclusive) {
        m_masterOutFailed = false;
        m_masterOutShared = false;
        m_masterOutRetries = 0;
        m_masterOutRetry.stop();
        refreshOutput(Output::Master);
        clearOutputMessage();
        return;
    }
    if (previous.volume != output.volume && m_pipeline) {
        if (GstElement* volume = gst_bin_get_by_name(GST_BIN(m_pipeline), "master-out-volume")) {
            g_object_set(volume, "volume", std::clamp(output.volume, 0.0, 1.0), nullptr);
            gst_object_unref(volume);
        }
    }
}

void GstAudioEngine::setLatency(audio::Latency latency)
{
    if (latency == m_latency) {
        return;
    }
    m_latency = latency;
    const EngineTiming& timing = timingFor(latency);
    const auto ms = [](GstClockTime t) { return static_cast<double>(t) / GST_MSECOND; };
    qCInfo(lcAudio).nospace() << "Audio latency " << timing.name << ": mixer " << ms(timing.mixerLatency)
                              << " ms, blocks of " << ms(timing.outputBlock) << " ms, output deadline "
                              << ms(timing.outputDeadline) << " ms; sound from the network allowed "
                              << ms(std::max(timing.resyncThreshold, timing.networkJitter)) << " ms";
    if (m_pipeline) {
        rebuild(); // every mixer and output takes the new timing
    }
}

bool GstAudioEngine::masterOutputActive() const
{
    GstElement* volume = m_pipeline ? gst_bin_get_by_name(GST_BIN(m_pipeline), "master-out-volume") : nullptr;
    if (volume) {
        gst_object_unref(volume);
    }
    return volume != nullptr;
}

GstElement* GstAudioEngine::masterOutputSinkForTests() const
{
    return m_pipeline ? gst_bin_get_by_name(GST_BIN(m_pipeline), "master-out-sink") : nullptr;
}

bool GstAudioEngine::monitorActive() const
{
    if (!m_pipeline) {
        return false;
    }
    GstElement* sink = gst_bin_get_by_name(GST_BIN(m_pipeline), "monitor-out-sink");
    if (sink) {
        gst_object_unref(sink);
    }
    return sink != nullptr;
}

audio::AudioLevels GstAudioEngine::levels() const
{
    audio::AudioLevels result;
    SharedPtr shared;
    {
        std::lock_guard lock(m_sharedMutex);
        shared = m_shared;
    }
    if (!shared) {
        return result;
    }
    const auto now = SteadyClock::now();
    std::lock_guard lock(shared->mutex);
    for (const audio::ChannelMix& channel : shared->state.channels) {
        auto it = shared->channelLevels.constFind(channel.id);
        result.channels.insert(channel.id, it == shared->channelLevels.constEnd()
                                               ? audio::Level{}
                                               : currentLevel(it.value(), now, channel.gain));
    }
    result.master = currentLevel(shared->busLevelValues[0], now);
    result.busA = currentLevel(shared->busLevelValues[1], now);
    result.busB = currentLevel(shared->busLevelValues[2], now);
    return result;
}

audio::Loudness GstAudioEngine::masterLoudness() const
{
    std::lock_guard lock(m_loudness->mutex);
    return m_loudness->meter ? m_loudness->meter->loudness() : audio::Loudness{};
}

void GstAudioEngine::resetLoudness()
{
    std::lock_guard lock(m_loudness->mutex);
    if (m_loudness->meter) {
        m_loudness->meter->resetIntegrated();
    }
    qCInfo(lcAudio) << "Integrated loudness started again";
}

bool GstAudioEngine::deviceMissing(const QString& deviceId) const
{
    return !deviceId.isEmpty() && m_outputMonitor && !m_outputMonitor->find(deviceId, deviceId);
}

GstElement* GstAudioEngine::makeMonitorSink() const
{
    return makeOutputSink(m_monitor.deviceId, opensExclusively(Output::Monitor), "monitor-out-sink", "Monitor");
}

GstElement* GstAudioEngine::makeMasterOutSink() const
{
    return makeOutputSink(m_masterOut.deviceId, opensExclusively(Output::Master), "master-out-sink", "Master output");
}

bool GstAudioEngine::opensExclusively(Output output) const
{
    const bool monitor = output == Output::Monitor;
    const bool exclusive = monitor ? m_monitor.exclusive : m_masterOut.exclusive;
    const QString& deviceId = monitor ? m_monitor.deviceId : m_masterOut.deviceId;
    if (!exclusive || deviceId.isEmpty() || (monitor ? m_monitorShared : m_masterOutShared) ||
        m_exclusiveRefused.contains(deviceId) || !m_outputMonitor) {
        return false;
    }
    // Only a device Windows can give Fusion alone: the box stays ticked when another device
    // (an ASIO driver's outputs) is chosen, and that one is not exclusive.
    const auto device = m_outputMonitor->find(deviceId, deviceId);
    return device && device->exclusiveCapable;
}

double GstAudioEngine::rateDrift(qint64 deviceElapsed, qint64 clockElapsed)
{
    return clockElapsed > 0 ? static_cast<double>(deviceElapsed - clockElapsed) / static_cast<double>(clockElapsed)
                            : 0.0;
}

void GstAudioEngine::watchExclusiveRates()
{
    bool watching = false;
    for (const Output output : {Output::Monitor, Output::Master}) {
        const bool monitor = output == Output::Monitor;
        RateWindow& window = m_rateWindows[monitor ? 0 : 1];
        GstElement* sink = nullptr;
        if (m_pipeline && opensExclusively(output)) {
            watching = true;
            sink = gst_bin_get_by_name(GST_BIN(m_pipeline), monitor ? "monitor-out-sink" : "master-out-sink");
        }
        GstClock* deviceClock = nullptr;
        if (sink && GST_IS_AUDIO_BASE_SINK(sink) && GST_STATE(sink) == GST_STATE_PLAYING) {
            deviceClock = GST_AUDIO_BASE_SINK(sink)->provided_clock;
        }
        GstClock* systemClock = deviceClock ? gst_element_get_clock(m_pipeline) : nullptr;
        if (!systemClock) {
            window = {};
            if (sink) {
                gst_object_unref(sink);
            }
            continue;
        }
        const auto device = static_cast<qint64>(gst_clock_get_internal_time(deviceClock));
        const auto now = static_cast<qint64>(gst_clock_get_time(systemClock));
        gst_object_unref(systemClock);
        const auto id = reinterpret_cast<quintptr>(sink);
        gst_object_unref(sink);
        if (window.sink != id) {
            window = {id, -1, -1, false}; // a new device: measured from the next second (it starts)
            continue;
        }
        if (window.deviceStart < 0) {
            window.deviceStart = device;
            window.clockStart = now;
            continue;
        }
        const qint64 elapsed = now - window.clockStart;
        if (elapsed < qint64{kRateWindowMs} * 1000000) {
            continue;
        }
        const double drift = rateDrift(device - window.deviceStart, elapsed);
        window.deviceStart = device;
        window.clockStart = now;
        const QString& deviceId = monitor ? m_monitor.deviceId : m_masterOut.deviceId;
        if (std::abs(drift) <= kMaxExclusiveDrift) {
            if (!window.reported) {
                window.reported = true;
                qCInfo(lcAudio).noquote() << (monitor ? "Monitor" : "Master output") << "device" << deviceId
                                          << "keeps its rate in exclusive mode (off by"
                                          << QString::number(drift * 100.0, 'f', 3) << "%)";
            }
            continue;
        }
        (monitor ? m_monitorShared : m_masterOutShared) = true;
        window = {};
        const QString refused = deviceId; // reopenShared() builds the engine again
        if (!m_exclusiveRefused.contains(refused)) {
            m_exclusiveRefused.append(refused);
        }
        qCWarning(lcAudio).noquote() << (monitor ? "Monitor" : "Master output") << "device" << deviceId
                                     << "does not keep its rate in exclusive mode (off by"
                                     << QString::number(drift * 100.0, 'f', 2)
                                     << "%); it is opened shared (through Windows' mixer)";
        reopenShared(output);
        emit exclusiveRefused(refused);
        return; // the pipeline is new: the other output is measured from the next tick
    }
    if (!watching) {
        m_rateWatch.stop();
    }
}

void GstAudioEngine::reopenShared(Output output)
{
    // A device whose clock ran off in exclusive mode, opened shared again within the running
    // pipeline, stayed rough and quieter, then silent (a laptop's Realtek speakers,
    // 2027-01-01); in a new pipeline it played at once. So the engine is built again, which
    // opens every output again (about 0.3 s without sound). A device that kept its rate and
    // is unticked only has its own output opened again (setMonitor, setMasterOutput).
    qCInfo(lcAudio) << (output == Output::Monitor ? "Monitor" : "Master output")
                    << "device leaves exclusive mode: the audio engine is built again";
    m_rateWindows = {};
    rebuild();
    clearOutputMessage();
}

bool GstAudioEngine::fallBackToShared(Output output)
{
    if (!opensExclusively(output)) {
        return false;
    }
    const bool monitor = output == Output::Monitor;
    (monitor ? m_monitorShared : m_masterOutShared) = true;
    qCWarning(lcAudio).noquote() << (monitor ? "Monitor" : "Master output") << "device"
                                 << (monitor ? m_monitor.deviceId : m_masterOut.deviceId)
                                 << "could not be opened exclusively; it is opened shared (through Windows' mixer)";
    return true;
}

namespace {

// Gives an output sink the timing's deadline, and its device's shortest period where the sink
// has one ("low-latency": WASAPI; a device's sink got it from DeviceMonitor already). A bin
// (autoaudiosink, the default output) gives them to the sink it makes.
void setOutputLatency(GstElement* sink, const EngineTiming* timing)
{
    if (hasProperty(sink, "processing-deadline")) {
        g_object_set(sink, "processing-deadline", static_cast<guint64>(timing->outputDeadline), nullptr);
        if (hasProperty(sink, "low-latency")) {
            g_object_set(sink, "low-latency", TRUE, nullptr);
            if (hasProperty(sink, "buffer-time")) {
                g_object_set(sink, "buffer-time", kLowLatencyBufferUs, nullptr);
            }
        }
    } else if (GST_IS_BIN(sink)) {
        g_signal_connect(sink, "deep-element-added",
                         G_CALLBACK(+[](GstBin*, GstBin*, GstElement* child, gpointer data) {
                             if (GST_IS_BASE_SINK(child)) {
                                 setOutputLatency(child, static_cast<const EngineTiming*>(data));
                             }
                         }),
                         const_cast<EngineTiming*>(timing));
    }
}

} // namespace

GstElement* GstAudioEngine::makeOutputSink(const QString& deviceId, bool exclusive, const char* name,
                                           const char* what) const
{
    GstElement* sink = nullptr;
    if (!m_monitorSinkFactory.isEmpty()) {
        sink = gst_element_factory_make(m_monitorSinkFactory.toUtf8().constData(), nullptr);
    } else if (!deviceId.isEmpty() && m_outputMonitor) {
        if (const auto device = m_outputMonitor->find(deviceId, deviceId)) {
            sink = m_outputMonitor->createElement(*device);
        } else {
            qCWarning(lcAudio).noquote() << what << "device" << deviceId << "not found; using the default output";
        }
    }
    if (!sink) {
        sink = gst_element_factory_make("autoaudiosink", nullptr);
    }
    if (sink) {
        gst_object_set_name(GST_OBJECT(sink), name);
        if (hasProperty(sink, "sync")) {
            g_object_set(sink, "sync", TRUE, nullptr);
        }
        setOutputLatency(sink, &timingFor(m_latency));
        if (exclusive && hasProperty(sink, "exclusive")) {
            g_object_set(sink, "exclusive", TRUE, nullptr);
            qCInfo(lcAudio).noquote() << what << "device" << deviceId << "opened exclusively";
        }
    }
    return sink;
}

void GstAudioEngine::masterOutputFailed(const QString& message, bool rebuildPipeline)
{
    const bool sharedNext = fallBackToShared(Output::Master);
    m_masterOutFailed = true;
    if (rebuildPipeline) {
        rebuild();
        setStatus(audio::AudioStatus::Starting, message);
    } else {
        refreshOutput(Output::Master);
        setStatus(status() == audio::AudioStatus::Running ? audio::AudioStatus::Running : audio::AudioStatus::Starting,
                  message);
    }
    const int delay = sharedNext ? kSharedRetryMs
                                 : kOutputRetryMs[std::min<std::size_t>(m_masterOutRetries, std::size(kOutputRetryMs) - 1)];
    if (m_masterOut.enabled) {
        qCInfo(lcAudio) << "Master output tried again in" << delay / 1000.0 << "s";
        m_masterOutRetry.start(delay);
    }
}

void GstAudioEngine::retryMasterOutput()
{
    if (!m_masterOutFailed || !m_masterOut.enabled || m_sampleRate <= 0) {
        return;
    }
    ++m_masterOutRetries;
    qCInfo(lcAudio) << "Trying the master output again (" << m_masterOutRetries << ")";
    m_masterOutFailed = false;
    refreshOutput(Output::Master);
}

void GstAudioEngine::monitorFailed(const QString& message, bool rebuildPipeline)
{
    const bool sharedNext = fallBackToShared(Output::Monitor);
    m_monitorFailed = true;
    if (rebuildPipeline) {
        rebuild();
        setStatus(audio::AudioStatus::Starting, message);
    } else {
        refreshOutput(Output::Monitor);
        setStatus(status() == audio::AudioStatus::Running ? audio::AudioStatus::Running : audio::AudioStatus::Starting,
                  message);
    }
    // Sooner when an output device comes or goes.
    const int delay = sharedNext ? kSharedRetryMs
                                 : kOutputRetryMs[std::min<std::size_t>(m_monitorRetries, std::size(kOutputRetryMs) - 1)];
    if (m_monitor.enabled) {
        qCInfo(lcAudio) << "Monitor output tried again in" << delay / 1000.0 << "s";
        m_monitorRetry.start(delay);
    }
}

void GstAudioEngine::retryMonitor()
{
    if (!m_monitorFailed || !m_monitor.enabled || m_sampleRate <= 0) {
        return;
    }
    ++m_monitorRetries;
    qCInfo(lcAudio) << "Trying the monitor output again (" << m_monitorRetries << ")";
    m_monitorFailed = false;
    refreshOutput(Output::Monitor);
}

void GstAudioEngine::refreshOutput(Output output)
{
    if (!m_pipeline) {
        return; // opened when the pipeline is built
    }
    const bool monitor = output == Output::Monitor;
    const bool enabled = monitor ? m_monitor.enabled : m_masterOut.enabled;
    bool& failed = monitor ? m_monitorFailed : m_masterOutFailed;
    GstElement* sink = nullptr;
    if (enabled && !failed) {
        sink = monitor ? makeMonitorSink() : makeMasterOutSink();
        if (!sink) {
            qCWarning(lcAudio) << "No audio output element available for" << (monitor ? "monitoring" : "the master output");
            failed = true;
        }
    }
    (monitor ? m_monitorWaiting : m_masterOutWaiting) =
        enabled && !failed && deviceMissing(monitor ? m_monitor.deviceId : m_masterOut.deviceId);
    if (sink && opensExclusively(output) && !m_rateWatch.isActive()) {
        m_rateWatch.start();
    }
    GstElement* pipeline = GST_ELEMENT(gst_object_ref(m_pipeline));
    const char* tee = monitor ? kMonitorTee : kMasterTee;
    const char* prefix = monitor ? kMonitorPrefix : kMasterOutPrefix;
    const double volume = monitor ? -1.0 : m_masterOut.volume;
    const GstClockTime deadline = timingFor(m_latency).outputDeadline;
    m_executor.post([pipeline, tee, prefix, sink, volume, monitor, deadline]() {
        detachOutputBranch(pipeline, tee, prefix);
        if (sink) {
            const bool opened = attachOutputBranch(GST_BIN(pipeline), tee, prefix, sink, volume, true, deadline);
            if (!opened) {
                detachOutputBranch(pipeline, tee, prefix);
            }
            gst_element_post_message(pipeline, gst_message_new_application(
                                                   GST_OBJECT(pipeline),
                                                   gst_structure_new(opened ? kOutputOpened : kOutputFailed, "monitor",
                                                                     G_TYPE_BOOLEAN, monitor, nullptr)));
        }
        gst_object_unref(pipeline);
    });
}

void GstAudioEngine::clearOutputMessage()
{
    if (status() == audio::AudioStatus::Running && !m_monitorFailed && !m_masterOutFailed) {
        setStatus(audio::AudioStatus::Running);
    }
}

GstElement* GstAudioEngine::monitorSinkForTests() const
{
    return m_pipeline ? gst_bin_get_by_name(GST_BIN(m_pipeline), "monitor-out-sink") : nullptr;
}

void GstAudioEngine::rebuild()
{
    teardown(false);
    if (m_sampleRate <= 0) {
        return;
    }
    if (auto initialized = initializeGStreamer(); !initialized) {
        setStatus(audio::AudioStatus::Error, initialized.error().userMessage());
        return;
    }

    GstElement* monitorSink = nullptr;
    if (m_monitor.enabled && !m_monitorFailed) {
        monitorSink = makeMonitorSink();
        if (!monitorSink) {
            qCWarning(lcAudio) << "No audio output element available for monitoring";
            m_monitorFailed = true;
        }
    }
    m_monitorWaiting = m_monitor.enabled && !m_monitorFailed && deviceMissing(m_monitor.deviceId);
    m_masterOutWaiting = m_masterOut.enabled && !m_masterOutFailed && deviceMissing(m_masterOut.deviceId);
    if ((monitorSink && opensExclusively(Output::Monitor)) || (m_masterOut.enabled && !m_masterOutFailed &&
                                                               opensExclusively(Output::Master))) {
        m_rateWatch.start();
    }
    GstElement* masterOutSink = nullptr;
    if (m_masterOut.enabled && !m_masterOutFailed) {
        masterOutSink = makeMasterOutSink();
        if (!masterOutSink) {
            qCWarning(lcAudio) << "No audio output element available for the master output";
            m_masterOutFailed = true;
        }
    }

    {
        // A new sample rate needs new filters; the integrated value starts again then.
        std::lock_guard lock(m_loudness->mutex);
        if (!m_loudness->meter || m_loudness->meter->sampleRate() != m_sampleRate) {
            m_loudness->meter = std::make_unique<audio::LoudnessMeter>(m_sampleRate);
        }
    }
    auto shared = std::make_shared<Shared>();
    shared->timing = &timingFor(m_latency);
    shared->audioHub = &m_audioHub;
    shared->state = m_state;
    auto built = buildPipeline(m_sampleRate, channelIds(m_state), m_state.mixMinus, monitorSink, m_monitor.volume, masterOutSink,
                               m_masterOut.volume, shared);
    if (!built) {
        qCWarning(lcAudio).noquote() << built.error().description;
        setStatus(audio::AudioStatus::Error, built.error().userMessage());
        return;
    }
    m_pipeline = GST_ELEMENT(gst_object_ref_sink(built.value().pipeline));
    shared->pipeline = GST_ELEMENT(gst_object_ref(m_pipeline));
    shared->owner = this;

    g_signal_connect_data(built.value().masterMixer, "samples-selected",
                          G_CALLBACK(onSamplesSelected), new SharedPtr(shared), &deleteShared,
                          GConnectFlags(0));
    for (application::AudioBus bus : application::kAudioBuses) {
        GstAppSinkCallbacks callbacks{};
        callbacks.new_sample = &onBusSample;
        gst_app_sink_set_callbacks(
            GST_APP_SINK(built.value().busSinks[static_cast<std::size_t>(application::busIndex(bus))]),
            &callbacks,
            new BusSink{shared, application::audioBusHubId(bus),
                        bus == application::AudioBus::Master ? m_loudness : nullptr, {}},
            &deleteBusSink);
    }
    for (const auto& [guest, sink] : built.value().minusSinks) {
        connectMixMinusSink(shared, guest, sink);
    }
    GstBus* bus = gst_element_get_bus(m_pipeline);
    gst_bus_set_sync_handler(bus, &onBusMessage, new SharedPtr(shared), &deleteSharedNotify);
    gst_object_unref(bus);

    {
        std::lock_guard lock(m_sharedMutex);
        m_shared = shared;
    }
    setStatus(audio::AudioStatus::Starting);

    auto* pipeline = GST_ELEMENT(gst_object_ref(m_pipeline));
    m_executor.post([pipeline]() {
        if (gst_element_set_state(pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
            gst_element_post_message(
                pipeline, gst_message_new_application(GST_OBJECT(pipeline),
                                                      gst_structure_new_empty(kStateChangeFailed)));
        }
        gst_object_unref(pipeline);
    });
}

void GstAudioEngine::teardown(bool blocking)
{
    if (!m_pipeline) {
        return;
    }
    SharedPtr shared;
    {
        std::lock_guard lock(m_sharedMutex);
        shared = std::exchange(m_shared, nullptr);
    }
    if (shared) {
        std::lock_guard lock(shared->mutex);
        shared->owner = nullptr;
    }
    GstElement* pipeline = std::exchange(m_pipeline, nullptr);
    m_executor.post([pipeline]() {
#ifdef _WIN32
        // ASIO output devices play silence before they stop (silenceAsioSink).
        bool silenced = false;
        for (const char* prefix : {kMasterOutPrefix, kMonitorPrefix}) {
            if (GstElement* sink = gst_bin_get_by_name(GST_BIN(pipeline), partName(prefix, "sink").c_str())) {
                silenced = silenceAsioSink(sink) || silenced;
                gst_object_unref(sink);
            }
        }
        if (silenced) {
            waitForAsioSilence();
        }
#endif
        gst_element_set_state(pipeline, GST_STATE_NULL);
        gst_object_unref(pipeline);
    });
    if (blocking) {
        m_executor.waitIdle();
    }
}

void GstAudioEngine::handleBusMessage(GstMessage* message)
{
    switch (GST_MESSAGE_TYPE(message)) {
    case GST_MESSAGE_ERROR: {
        GError* error = nullptr;
        gchar* debug = nullptr;
        gst_message_parse_error(message, &error, &debug);
        const QString text = takeGErrorMessage(error);
        const QString source = QString::fromUtf8(GST_OBJECT_NAME(GST_MESSAGE_SRC(message)));
        qCWarning(lcAudio).noquote() << "Audio pipeline error from" << source << ":" << text << "|"
                                     << QString::fromUtf8(debug ? debug : "");
        g_free(debug);
        // An output device's errors never stop the mix, also not a second one of the same
        // failure: wasapi2sink reports a device that stops taking sound twice (a sound card's
        // software rearranging its devices, user's log 2026-12-29), and the second error
        // stopped the whole audio engine until a restart.
        if (source.startsWith(QLatin1String(kMasterOutPrefix))) {
            if (!m_masterOutFailed) {
                // Like the monitor: the master goes on to the stream and the recording.
                masterOutputFailed(tr("Master output unavailable: %1").arg(text));
            }
            return;
        }
        if (source.startsWith(QLatin1String(kMonitorPrefix))) {
            if (!m_monitorFailed) {
                // A broken monitor device must not silence the master mix: continue without it.
                monitorFailed(tr("Monitor output unavailable: %1").arg(text));
            }
            return;
        }
        teardown(false);
        setStatus(audio::AudioStatus::Error, text);
        return;
    }
    case GST_MESSAGE_STATE_CHANGED: {
        GstState newState = GST_STATE_NULL;
        gst_message_parse_state_changed(message, nullptr, &newState, nullptr);
        if (newState == GST_STATE_PLAYING && status() == audio::AudioStatus::Starting) {
            setStatus(audio::AudioStatus::Running, m_monitorFailed || m_masterOutFailed ? statusMessage() : QString());
        }
        if (newState == GST_STATE_PLAYING && !m_monitorFailed && m_monitorRetries > 0 && monitorActive()) {
            qCInfo(lcAudio) << "Monitor output back after" << m_monitorRetries << "tries";
            m_monitorRetries = 0;
            clearOutputMessage();
        }
        if (newState == GST_STATE_PLAYING && !m_masterOutFailed && m_masterOutRetries > 0 && masterOutputActive()) {
            qCInfo(lcAudio) << "Master output back after" << m_masterOutRetries << "tries";
            m_masterOutRetries = 0;
            clearOutputMessage();
        }
        return;
    }
    case GST_MESSAGE_APPLICATION: {
        const GstStructure* structure = gst_message_get_structure(message);
        if (structure && gst_structure_has_name(structure, kRebuildNeeded)) {
            if (m_sampleRate > 0) {
                rebuild();
            }
            return;
        }
        if (structure && gst_structure_has_name(structure, kOutputOpened)) {
            gboolean monitor = FALSE;
            gst_structure_get_boolean(structure, "monitor", &monitor);
            int& retries = monitor ? m_monitorRetries : m_masterOutRetries;
            if (retries > 0) {
                qCInfo(lcAudio) << (monitor ? "Monitor output" : "Master output") << "back after" << retries << "tries";
                retries = 0;
            }
            clearOutputMessage();
            return;
        }
        if (structure && gst_structure_has_name(structure, kOutputFailed)) {
            gboolean monitor = FALSE;
            gst_structure_get_boolean(structure, "monitor", &monitor);
            if (monitor && m_monitor.enabled && !m_monitorFailed) {
                monitorFailed(tr("Monitor output unavailable."));
            } else if (!monitor && m_masterOut.enabled && !m_masterOutFailed) {
                masterOutputFailed(tr("Master output unavailable."));
            }
            return;
        }
        if (structure && gst_structure_has_name(structure, kStateChangeFailed)) {
            if (m_monitor.enabled && !m_monitorFailed) {
                // Most likely the monitor device refused to open: retry without it.
                monitorFailed(tr("Monitor output unavailable."), true);
                return;
            }
            if (m_masterOut.enabled && !m_masterOutFailed) {
                masterOutputFailed(tr("Master output unavailable."), true);
                return;
            }
            teardown(false);
            setStatus(audio::AudioStatus::Error, tr("The audio mixer could not be started."));
        }
        return;
    }
    default:
        return;
    }
}

} // namespace fusion::media
