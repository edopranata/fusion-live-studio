#include "gstreamer/gst_input_source.h"

#include "application/text_input.h"
#include "audio/aac_rtp_timestamps.h"
#include "audio/drift_compensator.h"
#include "core/lag_stats.h"
#include "core/logging.h"
#include "core/secret_store.h"
#include "core/serial_executor.h"
#include "gstreamer/audio_thread_priority.h"
#include "gstreamer/bgra_to_nv12.h"
#include "gstreamer/device_in_use.h"
#include "gstreamer/gst_frame_converter.h"
#include "gstreamer/gst_ndi.h"
#include "gstreamer/gst_program_output.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/gst_utils.h"
#include "gstreamer/sample_hub.h"
#include "gstreamer/sound_picture.h"
#include "gstreamer/webrtc_guest.h"
#include "guest/guest_link.h"
#include "guest/guest_offer.h"
#include "output/timestamp_mapper.h"

#include <QByteArray>
#include <QFileInfo>
#include <QHash>
#include <QJsonObject>
#include <QMetaObject>
#include <QRandomGenerator>
#include <QUuid>

#include <gst/app/gstappsink.h>
#include <gst/app/gstappsrc.h>
#include <gst/audio/audio.h>
#include <gst/gst.h>
#include <gst/video/gstvideodecoder.h>
#include <gst/video/video.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace fusion::media {

using application::InputType;
using core::ErrorCode;
using core::makeError;
using core::Result;
namespace keys = application::input_settings;

struct GstInputSource::Bridge {
    std::mutex mutex;
    GstInputSource* owner = nullptr; // cleared on teardown; guarded by mutex
    GstElement* pipeline = nullptr;  // identity only (not owned); set before use
    SampleHub* sampleHub = nullptr;  // outlives the pipeline (owned by the factory)
    SampleHub* audioHub = nullptr;   // outlives the pipeline (owned by the factory)
    QUuid inputId;
    QVideoFrame pendingFrame;        // newest frame not yet delivered
    bool frameQueued = false;
    std::atomic<bool> muteAudio{false}; // replay in slow motion: audio is not published
    std::atomic<bool> frozen{false};    // InputSource::setFrozen: no sound is published
    // Browser inputs: the arrival jitter the page's sound needs beyond the mix state's (ms,
    // PageRenderer::soundJitterChanged); carried by every block to the audio hub.
    std::atomic<int> soundJitterMs{0};
    std::atomic<quint64> videoSamples{0}; // frames from the pipeline (cameras: rate check)
    // Sound-only inputs: when their sound first came (monotonic µs, 0: not yet), and whether
    // the owner was told that it kept coming (handleSteadySound).
    std::atomic<gint64> firstSoundUs{0};
    std::atomic<bool> steadySoundReported{false};
    // Live sources (cameras, IP cameras, NDI, audio devices): how long after their capture
    // pictures and sound reach the application, in the log every 10 s.
    bool timed = false;
    // The priority of the pipeline's streaming threads (inputs with sound; Windows).
    InputThreadPriority threadPriority = InputThreadPriority::Normal;
    QString name; // for the log
    core::LagStats pictureLag;
    core::LagStats soundLag;

    // A camera opened once for several inputs (Windows gives a camera to one opener only):
    // the input that opened it is the leader; the others follow it and get each of its
    // pictures, and its sound when they take the same sound, under their own ids.
    QString sharedCamera;            // leader: the camera's key in cameraShare()
    struct Follower {
        std::shared_ptr<Bridge> bridge;
        bool sound = false;
    };
    std::mutex followersMutex;
    std::vector<Follower> followers; // leader: guarded by followersMutex

    // Playlist: address of the file that follows the playing one ("about-to-finish" gives
    // it to playbin; empty at the end), and whether playbin took it (the next stream start
    // is then the next file). Guarded by mutex.
    QByteArray nextUri;
    bool advanced = false;
};

namespace {

using BridgePtr = std::shared_ptr<GstInputSource::Bridge>;

constexpr auto kModule = "media.input";
constexpr auto kStateChangeFailed = "fusion-state-change-failed";

void deleteBridge(gpointer data)
{
    delete static_cast<BridgePtr*>(data);
}

void deleteBridgeClosure(gpointer data, GClosure*)
{
    delete static_cast<BridgePtr*>(data);
}

// Playlist: playbin has read the playing file to its end; given the next address now, it
// plays that file right after this one, without a gap. Streaming thread.
void onAboutToFinish(GstElement* playbin, gpointer data)
{
    const BridgePtr& bridge = *static_cast<BridgePtr*>(data);
    std::lock_guard lock(bridge->mutex);
    if (!bridge->owner || bridge->nextUri.isEmpty()) {
        return; // the end of the list: playbin ends the stream
    }
    g_object_set(playbin, "uri", bridge->nextUri.constData(), nullptr);
    bridge->advanced = true;
}

// Playlist: the next file's sound reaches the audio sink, which takes it at its time to be
// heard (synced to the clock), so the track number changes with the sound. (The bus's
// stream-start comes earlier: playbin reads short files ahead.) Streaming thread.
GstPadProbeReturn onPlaylistSinkEvent(GstPad*, GstPadProbeInfo* info, gpointer data)
{
    GstEvent* event = GST_PAD_PROBE_INFO_EVENT(info);
    if (!event || GST_EVENT_TYPE(event) != GST_EVENT_STREAM_START) {
        return GST_PAD_PROBE_OK;
    }
    const BridgePtr bridge = *static_cast<BridgePtr*>(data);
    std::lock_guard lock(bridge->mutex);
    if (bridge->owner && std::exchange(bridge->advanced, false)) {
        QMetaObject::invokeMethod(
            bridge->owner,
            [bridge]() {
                GstInputSource* owner = nullptr;
                {
                    std::lock_guard innerLock(bridge->mutex);
                    owner = bridge->owner;
                }
                if (owner) {
                    owner->onTrackStarted();
                }
            },
            Qt::QueuedConnection);
    }
    return GST_PAD_PROBE_OK;
}

QByteArray fileUri(const QString& path)
{
    GError* error = nullptr;
    gchar* uri = gst_filename_to_uri(path.toUtf8().constData(), &error);
    if (!uri) {
        g_clear_error(&error);
        return {};
    }
    QByteArray result(uri);
    g_free(uri);
    return result;
}

constexpr auto kPictureDelayName = "picture-delay";
constexpr auto kSoundPictureName = "fusion-sound-picture";

// The delay of a picture-delay queue; changed while running, the picture holds still for
// the added time (or catches up), without opening the source again.
void setPictureDelay(GstElement* queue, int ms)
{
    const guint64 delay = static_cast<guint64>(ms) * GST_MSECOND;
    g_object_set(queue, "max-size-buffers", 0u, "max-size-bytes", 0u, "max-size-time", delay + GST_SECOND,
                 "min-threshold-time", delay, nullptr);
}

// Holds a live source's pictures back by ms before its appsink: a queue that lets them
// through only once it holds that long (the source keeps its rate, each picture comes ms
// later). Added also at 0 ms, so the delay can change while the source runs. Returns false
// if the appsink is not linked.
bool insertPictureDelay(GstElement* pipeline, GstElement* appSink, int ms)
{
    GstPad* sinkPad = gst_element_get_static_pad(appSink, "sink");
    GstPad* upstream = sinkPad ? gst_pad_get_peer(sinkPad) : nullptr;
    if (!upstream) {
        if (sinkPad) {
            gst_object_unref(sinkPad);
        }
        return false;
    }
    GstElement* queue = gst_element_factory_make("queue", kPictureDelayName);
    setPictureDelay(queue, ms);
    gst_bin_add(GST_BIN(pipeline), queue);
    gst_pad_unlink(upstream, sinkPad);
    GstPad* queueSink = gst_element_get_static_pad(queue, "sink");
    GstPad* queueSrc = gst_element_get_static_pad(queue, "src");
    const bool linked = gst_pad_link(upstream, queueSink) == GST_PAD_LINK_OK &&
                        gst_pad_link(queueSrc, sinkPad) == GST_PAD_LINK_OK;
    gst_object_unref(queueSink);
    gst_object_unref(queueSrc);
    gst_object_unref(upstream);
    gst_object_unref(sinkPad);
    return linked;
}

// Cameras opened by an input, by camera key (UI thread only).
QHash<QString, std::weak_ptr<GstInputSource::Bridge>>& cameraShare()
{
    static QHash<QString, std::weak_ptr<GstInputSource::Bridge>> leaders;
    return leaders;
}

std::vector<GstInputSource::Bridge::Follower> followersOf(GstInputSource::Bridge& bridge)
{
    std::lock_guard lock(bridge.followersMutex);
    return bridge.followers;
}

void configureTail(GstElement* filter, GstElement* sink, bool sync)
{
    GstCaps* caps = appSinkCaps();
    g_object_set(filter, "caps", caps, nullptr);
    gst_caps_unref(caps);
    g_object_set(sink, "max-buffers", 2u, "drop", TRUE, "sync", sync ? TRUE : FALSE,
                 "enable-last-sample", FALSE, nullptr);
}

GstCaps* videoCaps(const char* mediaType, int width, int height, const application::FrameRate& rate)
{
    GstCaps* caps = gst_caps_new_simple(mediaType, "width", G_TYPE_INT, width, "height", G_TYPE_INT, height, nullptr);
    if (rate.numerator > 0 && rate.denominator > 0) {
        gst_caps_set_simple(caps, "framerate", GST_TYPE_FRACTION, rate.numerator, rate.denominator,
                            nullptr);
    }
    return caps;
}

GstCaps* rawCaps(int width, int height, const application::FrameRate& rate)
{
    return videoCaps("video/x-raw", width, height, rate);
}

constexpr auto kJpegMediaType = "image/jpeg";

// A capture mode in which the camera sends JPEG pictures (MJPEG), decoded here.
bool isJpegMode(GstCaps* caps)
{
    return gst_caps_get_size(caps) > 0 &&
           gst_structure_has_name(gst_caps_get_structure(caps, 0), kJpegMediaType);
}

// Audio leaves every input as interleaved 32-bit float stereo at the source's own rate; the
// audio engine resamples to the project rate.
GstCaps* audioSinkCaps()
{
    return gst_caps_new_simple("audio/x-raw", "format", G_TYPE_STRING, GST_AUDIO_NE(F32), "layout",
                               G_TYPE_STRING, "interleaved", "channels", G_TYPE_INT, 2, nullptr);
}

// audioconvert ! audioresample ! capsfilter (F32 stereo) ! appsink, added to bin. Returns
// the first element (to link the source to) and the appsink, or nulls on failure.
struct AudioTail {
    GstElement* first = nullptr;
    GstElement* sink = nullptr;
};

AudioTail addAudioTail(GstBin* bin, bool sync)
{
    auto made = makeElements({"audioconvert", "audioresample", "capsfilter", "appsink"}, kModule);
    if (!made) {
        return {};
    }
    auto& e = made.value();
    GstCaps* caps = audioSinkCaps();
    g_object_set(e[2], "caps", caps, nullptr);
    gst_caps_unref(caps);
    // Bounded: if the consumer ever stalls, old audio is dropped instead of piling up.
    g_object_set(e[3], "max-buffers", 32u, "drop", TRUE, "sync", sync ? TRUE : FALSE,
                 "enable-last-sample", FALSE, nullptr);
    gst_bin_add_many(bin, e[0], e[1], e[2], e[3], nullptr);
    if (!gst_element_link_many(e[0], e[1], e[2], e[3], nullptr)) {
        return {};
    }
    return {e[0], e[3]};
}

// An audio device can be listed in several channel counts: macOS offers a mono microphone
// (the MacBook's, a USB camera's) as stereo too, and then fills one side only. Asked for the
// count it lists first, its own, the sound is mono and the tail spreads it over both sides.
// The capsfilter to link the source to (added to bin) is null when the device lists no fixed
// count first (then the tail takes what comes).
struct OwnChannels {
    GstElement* filter = nullptr;
    int channels = 0;
    // More than two channels with no speaker positions (channel-mask 0 or none): a USB sound
    // card's inputs, as macOS lists a Maono P2 (four). audioconvert cannot mix such channels
    // down to stereo by itself: without a matrix the pipeline fails (not-negotiated).
    bool unpositioned = false;
};

OwnChannels addOwnChannels(GstBin* bin, GstCaps* deviceCaps)
{
    OwnChannels own;
    if (!deviceCaps || gst_caps_get_size(deviceCaps) == 0) {
        return own;
    }
    const GstStructure* first = gst_caps_get_structure(deviceCaps, 0);
    if (!gst_structure_get_int(first, "channels", &own.channels) || own.channels <= 0) {
        own.channels = 0;
        return own;
    }
    guint64 mask = 0;
    const bool hasMask = gst_structure_get(first, "channel-mask", GST_TYPE_BITMASK, &mask, nullptr);
    own.unpositioned = own.channels > 2 && (!hasMask || mask == 0);
    own.filter = gst_element_factory_make("capsfilter", nullptr);
    if (!own.filter) {
        return {};
    }
    GstCaps* caps = gst_caps_new_simple("audio/x-raw", "channels", G_TYPE_INT, own.channels, nullptr);
    if (own.unpositioned && hasMask) {
        gst_caps_set_simple(caps, "channel-mask", GST_TYPE_BITMASK, mask, nullptr);
    }
    g_object_set(own.filter, "caps", caps, nullptr);
    gst_caps_unref(caps);
    gst_bin_add(bin, own.filter);
    return own;
}

// A sound card's unpositioned channels: its first two become left and right, the others are
// left out, as a sound card's software shows inputs 1 and 2 first. converter is the tail's
// audioconvert, which then mixes by this matrix (channels in, two out).
void takeFirstTwoChannels(GstElement* converter, int channels)
{
    GValue matrix = G_VALUE_INIT;
    gst_value_array_init(&matrix, 2);
    for (int out = 0; out < 2; ++out) {
        GValue row = G_VALUE_INIT;
        gst_value_array_init(&row, static_cast<guint>(channels));
        for (int in = 0; in < channels; ++in) {
            GValue gain = G_VALUE_INIT;
            g_value_init(&gain, G_TYPE_FLOAT);
            g_value_set_float(&gain, in == out ? 1.0F : 0.0F);
            gst_value_array_append_and_take_value(&row, &gain);
        }
        gst_value_array_append_and_take_value(&matrix, &row);
    }
    g_object_set_property(G_OBJECT(converter), "mix-matrix", &matrix);
    g_value_unset(&matrix);
}

// Element name and object data of a camera source that opens its camera by place in a list
// (avfvideosrc device-index, GStreamer 1.28 on macOS); the data is the camera's id.
constexpr const char* kCameraSourceName = "camera-source";
constexpr const char* kCameraIdData = "fusion-camera-id";

// Just before a camera pipeline starts, on the thread that starts it: the camera's place is
// looked up now, so that a camera plugged in or out since the pipeline was built does not
// make it open another camera. A camera that is not there gets a place that does not exist:
// the source fails ("Invalid video capture device index") and the input waits for it.
void pointCameraAtItsDevice(GstElement* pipeline)
{
    if (!GST_IS_BIN(pipeline)) {
        return;
    }
    GstElement* camera = gst_bin_get_by_name(GST_BIN(pipeline), kCameraSourceName);
    if (!camera) {
        return;
    }
    const auto* id = static_cast<const char*>(g_object_get_data(G_OBJECT(camera), kCameraIdData));
    if (id && GST_STATE(camera) == GST_STATE_NULL &&
        g_object_class_find_property(G_OBJECT_GET_CLASS(camera), "device-index")) {
        const int index = cameraIndex(QString::fromUtf8(id));
        gint before = -1;
        g_object_get(camera, "device-index", &before, nullptr);
        if (index != before) {
            qCInfo(lcMedia) << "Camera" << id << "is now at place" << index << "(was" << before << ")";
        }
        g_object_set(camera, "device-index", index >= 0 ? index : G_MAXINT, nullptr);
    }
    gst_object_unref(camera);
}

// Capture caps the camera supports, best first: the project format, then 1080p and 720p, each
// at the project rate and lower common rates, so that a camera offering portrait or odd
// modes first still delivers a landscape broadcast format. A camera that does not deliver
// a mode it lists (an HDMI capture stick on USB 2.0 lists 1080p60 but sends next to
// nothing) is moved to the next choice (see checkCameraPicture). Caller owns the caps.
// Capture modes a camera listed but did not deliver, by camera id and size: the highest
// frame rate still worth asking for at that size. Kept for as long as the application runs
// (UI thread only): later starts of any input of that camera skip the modes above it.
QHash<QString, QHash<QString, double>>& slowCameraModes()
{
    static QHash<QString, QHash<QString, double>> modes;
    return modes;
}

// Frame rate of a capture mode, 0 if open.
double modeFps(GstCaps* caps)
{
    const GstStructure* structure = gst_caps_get_size(caps) > 0 ? gst_caps_get_structure(caps, 0) : nullptr;
    gint num = 0;
    gint den = 0;
    if (structure && gst_structure_get_fraction(structure, "framerate", &num, &den) && den > 0) {
        return static_cast<double>(num) / den;
    }
    return 0.0;
}

// "1920x1080" (or "1920x1080 MJPEG"): the size of a capture mode, and its picture format when
// the camera sends JPEG pictures.
QString modeSize(GstCaps* caps)
{
    const GstStructure* structure = gst_caps_get_size(caps) > 0 ? gst_caps_get_structure(caps, 0) : nullptr;
    gint width = 0;
    gint height = 0;
    if (!structure || !gst_structure_get_int(structure, "width", &width) ||
        !gst_structure_get_int(structure, "height", &height)) {
        return {};
    }
    QString size = QStringLiteral("%1x%2").arg(width).arg(height);
    if (isJpegMode(caps)) {
        size += QStringLiteral(" MJPEG");
    }
    return size;
}

std::vector<GstCaps*> cameraCapsChoices(GstCaps* deviceCaps, const application::VideoFormat& format)
{
    std::vector<std::pair<int, int>> sizes = {{format.width, format.height}};
    for (const auto& size : {std::pair{1920, 1080}, std::pair{1280, 720}}) {
        if (std::find(sizes.begin(), sizes.end(), size) == sizes.end()) {
            sizes.push_back(size);
        }
    }
    std::vector<application::FrameRate> rates = {format.frameRate};
    for (const int fps : {60, 50, 30, 25, 24}) {
        if (fps <= format.frameRate.toDouble() + 0.01 && std::abs(fps - format.frameRate.toDouble()) > 0.01) {
            rates.push_back({fps, 1});
        }
    }
    // A mode the camera also offers as MJPEG is asked for that way first: uncompressed
    // 1080p takes 1-2 Gbit/s of USB, so two such cameras on one USB controller starve one
    // another (a Cam Link stopped when a USB camera was added, Windows 2026-12-17); JPEG
    // pictures take a tenth of that. Uncompressed stays the next choice. Cameras that only
    // send uncompressed pictures (HDMI capture) and macOS (AVFoundation lists no MJPEG)
    // keep their modes.
    static const bool canDecodeJpeg = [] {
        GstElementFactory* decoder = gst_element_factory_find("jpegdec");
        if (decoder) {
            gst_object_unref(decoder);
        }
        return decoder != nullptr;
    }();
    const auto offered = [&](GstCaps* candidate) {
        return !deviceCaps ? !isJpegMode(candidate) : gst_caps_can_intersect(candidate, deviceCaps);
    };
    std::vector<GstCaps*> choices;
    const auto offer = [&](GstCaps* candidate) {
        if (offered(candidate)) {
            choices.push_back(candidate);
            return true;
        }
        gst_caps_unref(candidate);
        return false;
    };
    for (const auto& [width, height] : sizes) {
        bool sized = false;
        for (const application::FrameRate& rate : rates) {
            if (canDecodeJpeg && deviceCaps) {
                sized = offer(videoCaps(kJpegMediaType, width, height, rate)) || sized;
            }
            sized = offer(rawCaps(width, height, rate)) || sized;
        }
        // Any frame rate of this size (29.97 and the like).
        if (!sized && deviceCaps) {
            if (canDecodeJpeg) {
                offer(videoCaps(kJpegMediaType, width, height, {0, 0}));
            }
            offer(rawCaps(width, height, {0, 0}));
        }
    }
    if (choices.empty()) {
        choices.push_back(gst_caps_new_empty_simple("video/x-raw"));
    }
    return choices;
}

GstFlowReturn handleVideoSample(const BridgePtr& bridge, GstSample* sample);

// Timing of a live source's pictures or sound (see Bridge::timed). Pictures are counted from
// their start, sound from its end (the last sample of a block was captured then).
void reportTiming(const BridgePtr& bridge, GstAppSink* sink, GstSample* sample, bool sound)
{
    if (!bridge->timed || !sample) {
        return;
    }
    const auto lag = sampleLag(GST_ELEMENT(sink), sample, sound);
    if (!lag) {
        return;
    }
    core::LagStats& stats = sound ? bridge->soundLag : bridge->pictureLag;
    if (const auto report = stats.add(lag->lagNs, lag->nowNs)) {
        qCInfo(lcMedia).noquote() << "Timing of input" << bridge->name << ":" << (sound ? "sound" : "pictures")
                                  << "reach the application" << report->averageMs << "ms after capture (min"
                                  << report->minMs << ", max" << report->maxMs << "," << report->count
                                  << (sound ? "blocks)" : "pictures)");
    }
}

GstFlowReturn onNewSample(GstAppSink* sink, gpointer data)
{
    const BridgePtr bridge = *static_cast<BridgePtr*>(data);
    GstSample* sample = gst_app_sink_pull_sample(sink);
    reportTiming(bridge, sink, sample, false);
    return handleVideoSample(bridge, sample);
}

// A paused clip shows its preroll frame (first frame, or the frame after a seek).
GstFlowReturn onNewPreroll(GstAppSink* sink, gpointer data)
{
    const BridgePtr bridge = *static_cast<BridgePtr*>(data);
    return handleVideoSample(bridge, gst_app_sink_pull_preroll(sink));
}

GstFlowReturn handleVideoSample(const BridgePtr& bridge, GstSample* sample)
{
    if (!sample) {
        return GST_FLOW_OK;
    }
    if (!bridge->sharedCamera.isEmpty()) {
        for (const auto& follower : followersOf(*bridge)) {
            handleVideoSample(follower.bridge, gst_sample_ref(sample));
        }
    }
    bool active = false;
    {
        std::lock_guard lock(bridge->mutex);
        active = bridge->owner != nullptr;
    }
    bridge->videoSamples.fetch_add(1, std::memory_order_relaxed);
    if (active && bridge->sampleHub) {
        bridge->sampleHub->publish(bridge->inputId, sample);
    }
    // Converted here, on the streaming thread, so the UI thread only hands frames on.
    std::optional<QVideoFrame> frame = videoFrameFromSample(sample);
    gst_sample_unref(sample);
    if (!frame) {
        return GST_FLOW_OK;
    }

    std::lock_guard lock(bridge->mutex);
    if (!bridge->owner) {
        return GST_FLOW_OK;
    }
    bridge->pendingFrame = std::move(*frame);
    if (!bridge->frameQueued) {
        bridge->frameQueued = true;
        QMetaObject::invokeMethod(
            bridge->owner,
            [bridge]() {
                QVideoFrame next;
                GstInputSource* owner = nullptr;
                {
                    std::lock_guard innerLock(bridge->mutex);
                    next = std::exchange(bridge->pendingFrame, QVideoFrame());
                    bridge->frameQueued = false;
                    owner = bridge->owner;
                }
                if (owner && next.isValid()) {
                    owner->handleFrame(next);
                }
            },
            Qt::QueuedConnection);
    }
    return GST_FLOW_OK;
}

// IP cameras: a probe before the audio appsink resamples each block so the camera's sound
// follows the computer's clock (DriftCompensator), and gives it even timestamps, so the sink
// hands it on at an even pace even where the camera stamps unevenly. Interleaved F32 stereo
// (audioSinkCaps); other buffers pass unchanged.
// The log notes, every 10 s, gaps in the camera's sound and the packets the network lost or
// delivered too late (RTP jitter buffer of the sound), and once a minute the camera's clock.
struct DriftProbe {
    audio::DriftCompensator compensator;
    int rate = 0;
    QString label = QStringLiteral("IP camera"); // what the source is, for the log
    QString name;
    std::int64_t lastReportNs = -1;
    std::int64_t lastClockReportNs = -1;
    int reportedGaps = 0;
    std::int64_t reportedAheadNs = 0;
    std::int64_t reportedBackNs = 0;
    bool codecReported = false;
    int reportedRestarts = 0;
    guint64 reportedLost = 0;
    guint64 reportedLate = 0;
    guint64 reportedPictureLost = 0;
    guint64 reportedPictureLate = 0;
    // Sound the network lost (gap events after the jitter buffer reported lost packets):
    // filled with silence in front of the next block, so the time stays right.
    std::int64_t pendingGapNs = 0;
    int gapEvents = 0;          // for the log
    std::int64_t gapEventNs = 0;
    int reportedGapEvents = 0;
    std::int64_t reportedGapEventNs = 0;
    std::mutex mutex; // guards jitterBuffers (added on the receiver's thread)
    std::vector<std::unique_ptr<GWeakRef, void (*)(GWeakRef*)>> jitterBuffers;
};
using DriftProbePtr = std::shared_ptr<DriftProbe>;

constexpr std::int64_t kSoundReportNs = 10'000'000'000;
constexpr std::int64_t kClockReportNs = 60'000'000'000;
// A sound-only input works again once its sound has kept coming this long (handleSteadySound).
constexpr gint64 kSteadySoundUs = 2 * G_USEC_PER_SEC;

void deleteDriftProbe(gpointer data)
{
    delete static_cast<DriftProbePtr*>(data);
}

// Lost and late packets of the camera so far, of its sound (the jitter buffer whose stream
// is audio) and of its picture (the other jitter buffers).
struct PacketTrouble {
    guint64 lost = 0;
    guint64 late = 0;
    guint64 pictureLost = 0;
    guint64 pictureLate = 0;
};

// The caps of a jitter buffer's stream that name its media ("audio", "video"), or null if not
// known yet; owned. rtspsrc gives the jitter buffer such caps; webrtcbin (bundled streams)
// only the SSRC, and the payload demuxer after it has the caps of its payload type.
GstCaps* jitterBufferCaps(GstElement* buffer)
{
    const auto withMedia = [](GstPad* pad) -> GstCaps* {
        GstCaps* caps = pad ? gst_pad_get_current_caps(pad) : nullptr;
        if (caps && (gst_caps_is_empty(caps) || !gst_structure_get_string(gst_caps_get_structure(caps, 0), "media"))) {
            gst_caps_unref(caps);
            caps = nullptr;
        }
        return caps;
    };
    GstPad* sinkPad = gst_element_get_static_pad(buffer, "sink");
    GstCaps* caps = withMedia(sinkPad);
    if (sinkPad) {
        gst_object_unref(sinkPad);
    }
    if (caps) {
        return caps;
    }
    GstPad* srcPad = gst_element_get_static_pad(buffer, "src");
    GstPad* peer = srcPad ? gst_pad_get_peer(srcPad) : nullptr;
    GstElement* demuxer = peer ? gst_pad_get_parent_element(peer) : nullptr;
    if (demuxer) {
        GstIterator* pads = gst_element_iterate_src_pads(demuxer);
        GValue item = G_VALUE_INIT;
        while (!caps && gst_iterator_next(pads, &item) == GST_ITERATOR_OK) {
            caps = withMedia(GST_PAD(g_value_get_object(&item)));
            g_value_reset(&item);
        }
        g_value_unset(&item);
        gst_iterator_free(pads);
        gst_object_unref(demuxer);
    }
    if (peer) {
        gst_object_unref(peer);
    }
    if (srcPad) {
        gst_object_unref(srcPad);
    }
    return caps;
}

PacketTrouble cameraPacketTrouble(DriftProbe& probe)
{
    PacketTrouble trouble;
    std::lock_guard lock(probe.mutex);
    for (const auto& ref : probe.jitterBuffers) {
        auto* buffer = static_cast<GstElement*>(g_weak_ref_get(ref.get()));
        if (!buffer) {
            continue;
        }
        GstCaps* caps = jitterBufferCaps(buffer);
        const GstStructure* structure = caps ? gst_caps_get_structure(caps, 0) : nullptr;
        const gchar* media = structure ? gst_structure_get_string(structure, "media") : nullptr;
        const bool audio = media && std::strcmp(media, "audio") == 0;
        if (audio && !probe.codecReported) {
            gint clockRate = 0;
            gst_structure_get_int(structure, "clock-rate", &clockRate);
            const gchar* encoding = gst_structure_get_string(structure, "encoding-name");
            qCInfo(lcMedia).noquote() << probe.label << probe.name << "sends its sound as"
                                      << (encoding ? encoding : "?") << "at" << clockRate << "Hz";
            probe.codecReported = true;
        }
        if (caps) {
            gst_caps_unref(caps);
        }
        GstStructure* stats = nullptr;
        g_object_get(buffer, "stats", &stats, nullptr);
        if (stats) {
            guint64 value = 0;
            if (gst_structure_get_uint64(stats, "num-lost", &value)) {
                (audio ? trouble.lost : trouble.pictureLost) += value;
            }
            if (gst_structure_get_uint64(stats, "num-late", &value)) {
                (audio ? trouble.late : trouble.pictureLate) += value;
            }
            gst_structure_free(stats);
        }
        gst_object_unref(buffer);
    }
    return trouble;
}

void reportCameraSound(DriftProbe& probe)
{
    const std::int64_t now = probe.compensator.outputPtsNs();
    if (probe.lastReportNs < 0) {
        probe.lastReportNs = now;
        probe.lastClockReportNs = now;
        return;
    }
    if (now - probe.lastReportNs >= kSoundReportNs) {
        const PacketTrouble trouble = cameraPacketTrouble(probe);
        const guint64 lost = trouble.lost;
        const guint64 late = trouble.late;
        const guint64 pictureLost = trouble.pictureLost - probe.reportedPictureLost;
        const guint64 pictureLate = trouble.pictureLate - probe.reportedPictureLate;
        if (pictureLost > 0 || pictureLate > 0) {
            qCInfo(lcMedia).noquote() << probe.label << probe.name << "picture in the last"
                                      << (now - probe.lastReportNs) / 1'000'000'000 << "s: network:"
                                      << pictureLost << "packet(s) lost," << pictureLate << "too late";
        }
        probe.reportedPictureLost = trouble.pictureLost;
        probe.reportedPictureLate = trouble.pictureLate;
        const int gaps = probe.compensator.gaps() - probe.reportedGaps;
        const int restarts = probe.compensator.restarts() - probe.reportedRestarts;
        const std::int64_t aheadMs = (probe.compensator.gapAheadNs() - probe.reportedAheadNs) / 1'000'000;
        const std::int64_t backMs = (probe.compensator.gapBackNs() - probe.reportedBackNs) / 1'000'000;
        const int gapEvents = probe.gapEvents - probe.reportedGapEvents;
        const std::int64_t gapEventMs = (probe.gapEventNs - probe.reportedGapEventNs) / 1'000'000;
        probe.reportedGapEvents = probe.gapEvents;
        probe.reportedGapEventNs = probe.gapEventNs;
        if (gaps > 0 || restarts > 0 || gapEvents > 0 || lost > probe.reportedLost || late > probe.reportedLate) {
            qCInfo(lcMedia).noquote() << probe.label << probe.name << "sound in the last"
                                      << (now - probe.lastReportNs) / 1'000'000'000 << "s:" << gaps
                                      << "gap(s) (" << aheadMs << "ms ahead," << backMs << "ms back),"
                                      << restarts << "restart(s)," << gapEvents << "gap event(s) ("
                                      << gapEventMs << "ms filled); network:"
                                      << lost - probe.reportedLost << "packet(s) lost,"
                                      << late - probe.reportedLate << "too late";
        }
        probe.reportedGaps = probe.compensator.gaps();
        probe.reportedAheadNs = probe.compensator.gapAheadNs();
        probe.reportedBackNs = probe.compensator.gapBackNs();
        probe.reportedRestarts = probe.compensator.restarts();
        probe.reportedLost = lost;
        probe.reportedLate = late;
        probe.lastReportNs = now;
    }
    if (now - probe.lastClockReportNs >= kClockReportNs && probe.compensator.clockMeasured()) {
        // The clock as measured, without what is being caught up (jitter, a jitter buffer's
        // timestamps after a hold).
        qCInfo(lcMedia).noquote() << probe.label << probe.name << "sound clock:"
                                  << QString::number((1.0 / probe.compensator.clockRatio() - 1.0) * 100.0, 'f', 3)
                                  << "% against the computer's, at" << probe.rate << "Hz";
        probe.lastClockReportNs = now;
    }
}

// AAC from an IP camera: the RTP timestamps are made to follow the frames before the
// depayloader sees them (audio::AacRtpTimestamps), set up from its caps on the first packet.
struct AacTimestampProbe {
    QString name;
    std::optional<audio::AacRtpTimestamps> fixer;
    bool reported = false;
};

int intField(const GstStructure* structure, const char* field, int fallback)
{
    gint value = 0;
    if (gst_structure_get_int(structure, field, &value)) {
        return value;
    }
    if (const gchar* text = gst_structure_get_string(structure, field)) {
        bool ok = false;
        const int parsed = QString::fromLatin1(text).toInt(&ok);
        return ok ? parsed : fallback;
    }
    return fallback;
}

GstPadProbeReturn onAacRtpPacket(GstPad* pad, GstPadProbeInfo* info, gpointer data)
{
    auto* probe = static_cast<AacTimestampProbe*>(data);
    if (!probe->fixer) {
        GstCaps* caps = gst_pad_get_current_caps(pad);
        if (!caps) {
            return GST_PAD_PROBE_OK;
        }
        const GstStructure* s = gst_caps_get_structure(caps, 0);
        audio::AacRtpLayout layout;
        const gchar* config = gst_structure_get_string(s, "config");
        layout.frameLength = intField(s, "constantduration",
                                      audio::aacFrameLength(config ? QString::fromLatin1(config) : QString()));
        layout.sizeLength = intField(s, "sizelength", 0);
        layout.indexLength = intField(s, "indexlength", 0);
        layout.indexDeltaLength = intField(s, "indexdeltalength", 0);
        gst_caps_unref(caps);
        probe->fixer.emplace(layout);
    }
    GstBuffer* buffer = GST_PAD_PROBE_INFO_BUFFER(info);
    if (!buffer) {
        return GST_PAD_PROBE_OK;
    }
    GstMapInfo map;
    if (!gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        return GST_PAD_PROBE_OK;
    }
    // RTP header (RFC 3550): 12 bytes, CSRCs, an optional extension; padding at the end.
    std::optional<std::uint32_t> fixed;
    const std::uint8_t* d = map.data;
    if (map.size >= 12 && (d[0] >> 6) == 2) {
        std::size_t header = 12 + 4 * static_cast<std::size_t>(d[0] & 0x0f);
        if ((d[0] & 0x10) != 0 && map.size >= header + 4) {
            header += 4 + 4 * static_cast<std::size_t>((d[header + 2] << 8) | d[header + 3]);
        }
        const std::size_t padding = (d[0] & 0x20) != 0 ? d[map.size - 1] : 0;
        if (map.size >= header + padding) {
            const auto sequence = static_cast<std::uint16_t>((d[2] << 8) | d[3]);
            const std::uint32_t timestamp = (std::uint32_t{d[4]} << 24) | (std::uint32_t{d[5]} << 16) |
                                            (std::uint32_t{d[6]} << 8) | std::uint32_t{d[7]};
            fixed = probe->fixer->fix(sequence, timestamp, d + header, map.size - header - padding);
        }
    }
    gst_buffer_unmap(buffer, &map);
    if (!fixed) {
        return GST_PAD_PROBE_OK;
    }
    buffer = gst_buffer_make_writable(buffer);
    GstMapInfo write;
    if (gst_buffer_map(buffer, &write, GST_MAP_WRITE)) {
        write.data[4] = static_cast<guint8>(*fixed >> 24);
        write.data[5] = static_cast<guint8>(*fixed >> 16);
        write.data[6] = static_cast<guint8>(*fixed >> 8);
        write.data[7] = static_cast<guint8>(*fixed);
        gst_buffer_unmap(buffer, &write);
    }
    GST_PAD_PROBE_INFO_DATA(info) = buffer;
    if (!probe->reported) {
        probe->reported = true;
        qCInfo(lcMedia).noquote() << "IP camera" << probe->name
                                  << "stamps its AAC sound unevenly; the timestamps follow its frames";
    }
    return GST_PAD_PROBE_OK;
}

// After lost or late packets (UDP; rtspsrc drops what comes after its latency) a frame
// lacks data its decoder needs. Some decoders show such frames: Windows' Direct3D and NVIDIA
// decoders as green areas until the next keyframe. The depayloader waits for a keyframe
// after a loss and asks the camera for one at once (RTCP), and decoders drop frames marked
// corrupted: the picture holds for a moment instead. Remote guests (WebRTC over Wi-Fi, VP8,
// VP9 or H.264) get the same: their depayloaders have the same two properties.
bool waitsForKeyframes(const char* factoryName)
{
    for (const char* name : {"rtph264depay", "rtph265depay", "rtpvp8depay", "rtpvp8depay2", "rtpvp9depay",
                             "rtpvp9depay2"}) {
        if (std::strcmp(factoryName, name) == 0) {
            return true;
        }
    }
    return false;
}

void keepBrokenFramesAway(GstElement* element, const char* factoryName, const QString& source)
{
    GObjectClass* klass = G_OBJECT_GET_CLASS(element);
    if (waitsForKeyframes(factoryName)) {
        if (g_object_class_find_property(klass, "wait-for-keyframe")) {
            g_object_set(element, "wait-for-keyframe", TRUE, nullptr);
        }
        if (g_object_class_find_property(klass, "request-keyframe")) {
            g_object_set(element, "request-keyframe", TRUE, nullptr);
        }
    } else if (GST_IS_VIDEO_DECODER(element)) {
        const bool discards = g_object_class_find_property(klass, "discard-corrupted-frames") != nullptr;
        if (discards) {
            g_object_set(element, "discard-corrupted-frames", TRUE, nullptr);
        }
        qCInfo(lcMedia).noquote() << source << "decodes its picture with" << factoryName
                                  << (discards ? "(damaged frames dropped)" : "");
    }
}

void onDecoderElement(GstBin*, GstBin*, GstElement* element, gpointer data)
{
    GstElementFactory* factory = gst_element_get_factory(element);
    if (!factory) {
        return;
    }
    keepBrokenFramesAway(element, GST_OBJECT_NAME(factory),
                         QStringLiteral("IP camera ") + *static_cast<const QString*>(data));
    if (std::strcmp(GST_OBJECT_NAME(factory), "rtpmp4gdepay") != 0) {
        return;
    }
    if (GstPad* sinkPad = gst_element_get_static_pad(element, "sink")) {
        auto* probe = new AacTimestampProbe{*static_cast<const QString*>(data), std::nullopt, false};
        gst_pad_add_probe(sinkPad, GST_PAD_PROBE_TYPE_BUFFER, &onAacRtpPacket, probe,
                          [](gpointer d) { delete static_cast<AacTimestampProbe*>(d); });
        gst_object_unref(sinkPad);
    }
}

// rtspsrc made its RTP manager: the jitter buffers it makes are kept for the statistics.
void onNewJitterBuffer(GstElement*, GstElement* buffer, guint, guint, gpointer data)
{
    const DriftProbePtr& probe = *static_cast<DriftProbePtr*>(data);
    auto* ref = new GWeakRef;
    g_weak_ref_init(ref, buffer);
    std::lock_guard lock(probe->mutex);
    probe->jitterBuffers.emplace_back(ref, [](GWeakRef* r) {
        g_weak_ref_clear(r);
        delete r;
    });
}

void onNewRtpManager(GstElement*, GstElement* manager, gpointer data)
{
    // Lost packets become gap events (see DriftProbe::pendingGapNs).
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(manager), "do-lost")) {
        g_object_set(manager, "do-lost", TRUE, nullptr);
    }
    if (g_signal_lookup("new-jitterbuffer", G_OBJECT_TYPE(manager)) != 0) {
        g_signal_connect_data(manager, "new-jitterbuffer", G_CALLBACK(onNewJitterBuffer),
                              new DriftProbePtr(*static_cast<DriftProbePtr*>(data)),
                              [](gpointer d, GClosure*) { deleteDriftProbe(d); },
                              static_cast<GConnectFlags>(0));
    }
}

void watchRtspSource(GstElement*, GstElement* source, gpointer data)
{
    if (g_signal_lookup("new-manager", G_OBJECT_TYPE(source)) != 0) {
        g_signal_connect_data(source, "new-manager", G_CALLBACK(onNewRtpManager),
                              new DriftProbePtr(*static_cast<DriftProbePtr*>(data)),
                              [](gpointer d, GClosure*) { deleteDriftProbe(d); },
                              static_cast<GConnectFlags>(0));
    }
}

GstPadProbeReturn onCameraSound(GstPad* pad, GstPadProbeInfo* info, gpointer data)
{
    DriftProbe* probe = static_cast<DriftProbePtr*>(data)->get();
    if ((GST_PAD_PROBE_INFO_TYPE(info) & GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM) != 0) {
        GstEvent* event = GST_PAD_PROBE_INFO_EVENT(info);
        if (event && GST_EVENT_TYPE(event) == GST_EVENT_GAP) {
            GstClockTime start = GST_CLOCK_TIME_NONE;
            GstClockTime duration = GST_CLOCK_TIME_NONE;
            gst_event_parse_gap(event, &start, &duration);
            if (GST_CLOCK_TIME_IS_VALID(duration) && duration < 1 * GST_SECOND) {
                probe->pendingGapNs += static_cast<std::int64_t>(duration);
                ++probe->gapEvents;
                probe->gapEventNs += static_cast<std::int64_t>(duration);
            }
        }
        return GST_PAD_PROBE_OK;
    }
    GstBuffer* input = GST_PAD_PROBE_INFO_BUFFER(info);
    if (!input || !GST_BUFFER_PTS_IS_VALID(input)) {
        return GST_PAD_PROBE_OK;
    }
    probe->rate = 0;
    if (GstCaps* caps = gst_pad_get_current_caps(pad)) {
        GstAudioInfo audioInfo;
        if (gst_audio_info_from_caps(&audioInfo, caps) && audioInfo.channels == 2 &&
            GST_AUDIO_INFO_FORMAT(&audioInfo) == GST_AUDIO_FORMAT_F32) {
            probe->rate = audioInfo.rate;
        }
        gst_caps_unref(caps);
    }
    if (probe->rate <= 0) {
        return GST_PAD_PROBE_OK;
    }
    GstMapInfo map;
    if (!gst_buffer_map(input, &map, GST_MAP_READ)) {
        return GST_PAD_PROBE_OK;
    }
    const auto* samples = reinterpret_cast<const float*>(map.data);
    std::size_t frames = map.size / (2 * sizeof(float));
    auto pts = static_cast<std::int64_t>(GST_BUFFER_PTS(input));
    std::vector<float> withGap;
    if (probe->pendingGapNs > 0) {
        // Silence for what was lost, ending where this block starts.
        const auto gapFrames = static_cast<std::size_t>(probe->pendingGapNs * probe->rate / 1'000'000'000);
        withGap.assign(2 * gapFrames, 0.0F);
        withGap.insert(withGap.end(), samples, samples + 2 * frames);
        pts -= static_cast<std::int64_t>(gapFrames) * 1'000'000'000 / probe->rate;
        samples = withGap.data();
        frames += gapFrames;
        probe->pendingGapNs = 0;
    }
    const std::vector<float> out = probe->compensator.process(samples, frames, probe->rate, pts);
    gst_buffer_unmap(input, &map);
    if (out.empty()) {
        return GST_PAD_PROBE_DROP;
    }
    GstBuffer* buffer = gst_buffer_new_allocate(nullptr, out.size() * sizeof(float), nullptr);
    gst_buffer_fill(buffer, 0, out.data(), out.size() * sizeof(float));
    GST_BUFFER_PTS(buffer) = static_cast<GstClockTime>(std::max<std::int64_t>(0, probe->compensator.outputPtsNs()));
    GST_BUFFER_DURATION(buffer) = gst_util_uint64_scale_int(out.size() / 2, GST_SECOND, probe->rate);
    gst_buffer_unref(input);
    GST_PAD_PROBE_INFO_DATA(info) = buffer;
    reportCameraSound(*probe);
    return GST_PAD_PROBE_OK;
}

// Sound devices of this computer (a camera's or USB microphone, an audio interface): their
// sample clock is the device's own. The audio engine follows the computer's clock, so a
// device 0.01 % slow (a USB camera's microphone, 2026-12-28) fell behind the mix by 1 ms
// every 10 s: the master's sound came later and later (up to 50 ms) and the device's sound
// jumped by 30 ms every five minutes. The compensator resamples each block to the time it
// arrived on the computer's clock (the pipeline's own clock may be the device's: its
// timestamps would show no drift). Jitter of the arrival is worked off slowly; once a minute
// the log gives the device's clock.
GstPadProbeReturn onLocalSound(GstPad* pad, GstPadProbeInfo* info, gpointer data)
{
    DriftProbe* probe = static_cast<DriftProbePtr*>(data)->get();
    GstBuffer* input = GST_PAD_PROBE_INFO_BUFFER(info);
    if (!input) {
        return GST_PAD_PROBE_OK;
    }
    probe->rate = 0;
    if (GstCaps* caps = gst_pad_get_current_caps(pad)) {
        GstAudioInfo audioInfo;
        if (gst_audio_info_from_caps(&audioInfo, caps) && audioInfo.channels == 2 &&
            GST_AUDIO_INFO_FORMAT(&audioInfo) == GST_AUDIO_FORMAT_F32) {
            probe->rate = audioInfo.rate;
        }
        gst_caps_unref(caps);
    }
    if (probe->rate <= 0) {
        return GST_PAD_PROBE_OK;
    }
    GstMapInfo map;
    if (!gst_buffer_map(input, &map, GST_MAP_READ)) {
        return GST_PAD_PROBE_OK;
    }
    const auto* samples = reinterpret_cast<const float*>(map.data);
    const std::size_t frames = map.size / (2 * sizeof(float));
    // The block ends now: it starts its length earlier.
    const std::int64_t arrivedNs = g_get_monotonic_time() * 1000;
    const std::int64_t ptsNs = arrivedNs - static_cast<std::int64_t>(frames) * 1'000'000'000 / probe->rate;
    const std::vector<float> out = probe->compensator.process(samples, frames, probe->rate, ptsNs);
    gst_buffer_unmap(input, &map);
    if (out.empty()) {
        return GST_PAD_PROBE_DROP;
    }
    GstBuffer* buffer = gst_buffer_new_allocate(nullptr, out.size() * sizeof(float), nullptr);
    gst_buffer_fill(buffer, 0, out.data(), out.size() * sizeof(float));
    gst_buffer_copy_into(buffer, input, GST_BUFFER_COPY_TIMESTAMPS, 0, 0);
    GST_BUFFER_DURATION(buffer) = gst_util_uint64_scale_int(out.size() / 2, GST_SECOND, probe->rate);
    gst_buffer_unref(input);
    GST_PAD_PROBE_INFO_DATA(info) = buffer;
    const std::int64_t now = probe->compensator.outputPtsNs();
    if (probe->lastClockReportNs < 0) {
        probe->lastClockReportNs = now;
    } else if (now - probe->lastClockReportNs >= kClockReportNs && probe->compensator.clockMeasured()) {
        qCInfo(lcMedia).noquote() << probe->label << probe->name << "sound clock:"
                                  << QString::number((1.0 / probe->compensator.clockRatio() - 1.0) * 100.0, 'f', 3)
                                  << "% against the computer's, at" << probe->rate << "Hz";
        probe->lastClockReportNs = now;
    }
    return GST_PAD_PROBE_OK;
}

// Puts onLocalSound before a local sound device's audio appsink.
void followComputerClock(GstElement* audioSink, const QString& label, const QString& name)
{
    auto drift = std::make_shared<DriftProbe>();
    drift->label = label;
    drift->name = name;
    GstPad* pad = gst_element_get_static_pad(audioSink, "sink");
    gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, &onLocalSound, new DriftProbePtr(drift), &deleteDriftProbe);
    gst_object_unref(pad);
}

// Tells the owner once that the sound of this pipeline has kept coming for
// kSteadySoundUs (handleSteadySound). On the streaming thread.
void reportSteadySound(const BridgePtr& bridge)
{
    if (bridge->steadySoundReported.load()) {
        return;
    }
    const gint64 now = g_get_monotonic_time();
    gint64 first = 0;
    if (bridge->firstSoundUs.compare_exchange_strong(first, now) || now - first < kSteadySoundUs ||
        bridge->steadySoundReported.exchange(true)) {
        return;
    }
    std::lock_guard lock(bridge->mutex);
    if (bridge->owner) {
        QMetaObject::invokeMethod(
            bridge->owner,
            [bridge]() {
                GstInputSource* owner = nullptr;
                {
                    std::lock_guard innerLock(bridge->mutex);
                    owner = bridge->owner;
                }
                if (owner) {
                    owner->handleSteadySound();
                }
            },
            Qt::QueuedConnection);
    }
}

// Audio samples go straight to the audio hub on the streaming thread (no UI involvement).
GstFlowReturn onNewAudioSample(GstAppSink* sink, gpointer data)
{
    const BridgePtr bridge = *static_cast<BridgePtr*>(data);
    GstSample* sample = gst_app_sink_pull_sample(sink);
    if (!sample) {
        return GST_FLOW_OK;
    }
    reportTiming(bridge, sink, sample, true);
    reportSteadySound(bridge);
    bool active = false;
    {
        std::lock_guard lock(bridge->mutex);
        active = bridge->owner != nullptr;
    }
    if (active && bridge->audioHub && !bridge->muteAudio.load() && !bridge->frozen.load()) {
        if (const int jitterMs = bridge->soundJitterMs.load(); jitterMs > 0) {
            GstSample* tagged = withSoundJitter(sample, jitterMs);
            bridge->audioHub->publish(bridge->inputId, tagged);
            gst_sample_unref(tagged);
        } else {
            bridge->audioHub->publish(bridge->inputId, sample);
        }
    }
    if (!bridge->sharedCamera.isEmpty() && bridge->audioHub) {
        for (const auto& follower : followersOf(*bridge)) {
            bool alive = false;
            {
                std::lock_guard lock(follower.bridge->mutex);
                alive = follower.bridge->owner != nullptr;
            }
            if (alive && follower.sound && !follower.bridge->frozen.load()) {
                bridge->audioHub->publish(follower.bridge->inputId, sample);
            }
        }
    }
    gst_sample_unref(sample);
    return GST_FLOW_OK;
}

GstBusSyncReply onBusMessage(GstBus*, GstMessage* message, gpointer data)
{
    const BridgePtr bridge = *static_cast<BridgePtr*>(data);
    switch (GST_MESSAGE_TYPE(message)) {
    case GST_MESSAGE_STREAM_STATUS:
        applyInputThreadPriority(message, bridge->threadPriority); // on the thread it describes
        return dropBusMessage(message);
    case GST_MESSAGE_ERROR:
    case GST_MESSAGE_EOS:
    case GST_MESSAGE_APPLICATION:
    case GST_MESSAGE_ASYNC_DONE:
    case GST_MESSAGE_DURATION_CHANGED:
        break;
    case GST_MESSAGE_STATE_CHANGED:
        if (GST_MESSAGE_SRC(message) != GST_OBJECT(bridge->pipeline)) {
            return dropBusMessage(message);
        }
        break;
    case GST_MESSAGE_WARNING: {
        GError* error = nullptr;
        gst_message_parse_warning(message, &error, nullptr);
        qCWarning(lcMedia).noquote() << "GStreamer warning from"
                                     << GST_OBJECT_NAME(GST_MESSAGE_SRC(message)) << ":"
                                     << takeGErrorMessage(error);
        return dropBusMessage(message);
    }
    default:
        return dropBusMessage(message);
    }

    std::shared_ptr<GstMessage> held(gst_message_ref(message),
                                     [](GstMessage* m) { gst_message_unref(m); });
    std::lock_guard lock(bridge->mutex);
    if (bridge->owner) {
        QMetaObject::invokeMethod(
            bridge->owner,
            [bridge, held]() {
                GstInputSource* owner = nullptr;
                {
                    std::lock_guard innerLock(bridge->mutex);
                    owner = bridge->owner;
                }
                if (owner) {
                    owner->handleBusMessage(held.get());
                }
            },
            Qt::QueuedConnection);
    }
    return dropBusMessage(message);
}

void linkDecodedVideo(GstElement*, GstPad* pad, gpointer target)
{
    GstCaps* caps = gst_pad_get_current_caps(pad);
    if (!caps) {
        caps = gst_pad_query_caps(pad, nullptr);
    }
    const GstStructure* structure = caps ? gst_caps_get_structure(caps, 0) : nullptr;
    const bool isVideo = structure && g_str_has_prefix(gst_structure_get_name(structure), "video/");
    if (caps) {
        gst_caps_unref(caps);
    }
    if (!isVideo) {
        return;
    }
    GstPad* sinkPad = gst_element_get_static_pad(GST_ELEMENT(target), "sink");
    if (!gst_pad_is_linked(sinkPad)) {
        gst_pad_link(pad, sinkPad);
    }
    gst_object_unref(sinkPad);
}

// First elements of the video and audio branches, for sources with dynamic pads.
// A remote guest's first picture: when its picture packets began, when the first picture
// reached the video branch, and the keyframes asked for meanwhile. Streaming threads only.
// Also what the guest's picture is like (the log): its size as decoded, and, over each report
// interval, the pictures per second and the bit rate of its packets.
struct GuestPictureWatch {
    std::atomic<bool> pictured{false};
    std::atomic<gint64> firstPacket{-1}; // monotonic µs
    std::atomic<gint64> lastRequest{-1};
    std::atomic<int> requests{0};
    std::atomic<guint64> packetBytes{0}; // picture packets since the last report
    QString name;                        // of the input, for the log
    // Only on the thread of the decoded pictures:
    int width = 0;
    int height = 0;
    int pictures = 0;        // since the last report
    gint64 intervalStart = -1; // monotonic µs
    gint64 nextReport = -1;
};

struct StreamBranches {
    GstElement* video = nullptr; // borrowed (owned by the pipeline)
    GstElement* audio = nullptr;
    std::shared_ptr<GuestPictureWatch> guestPicture; // remote guests only
};

// ndisrcdemux adds its "video" and "audio" pads when the stream arrives.
void linkNdiPad(GstElement*, GstPad* pad, gpointer data)
{
    const auto* branches = static_cast<StreamBranches*>(data);
    gchar* name = gst_pad_get_name(pad);
    GstElement* target = g_str_has_prefix(name, "video") ? branches->video
                         : g_str_has_prefix(name, "audio") ? branches->audio
                                                           : nullptr;
    g_free(name);
    if (!target) {
        return;
    }
    GstPad* sinkPad = gst_element_get_static_pad(target, "sink");
    if (!gst_pad_is_linked(sinkPad)) {
        gst_pad_link(pad, sinkPad);
    }
    gst_object_unref(sinkPad);
}

// uridecodebin adds one pad per decoded stream; video goes to the video branch, audio to
// the audio branch (the first of each kind).
void linkDecodedStream(GstElement*, GstPad* pad, gpointer data)
{
    const auto* branches = static_cast<StreamBranches*>(data);
    GstCaps* caps = gst_pad_get_current_caps(pad);
    if (!caps) {
        caps = gst_pad_query_caps(pad, nullptr);
    }
    const GstStructure* structure = caps ? gst_caps_get_structure(caps, 0) : nullptr;
    const char* media = structure ? gst_structure_get_name(structure) : "";
    GstElement* target = g_str_has_prefix(media, "video/")   ? branches->video
                         : g_str_has_prefix(media, "audio/") ? branches->audio
                                                             : nullptr;
    if (caps) {
        gst_caps_unref(caps);
    }
    if (!target) {
        return;
    }
    GstPad* sinkPad = gst_element_get_static_pad(target, "sink");
    if (!gst_pad_is_linked(sinkPad)) {
        gst_pad_link(pad, sinkPad);
    }
    gst_object_unref(sinkPad);
}

// The depayloader and decoder decodebin chose for a guest's stream: no damaged pictures
// after lost packets (see keepBrokenFramesAway).
void onGuestDecoderElement(GstBin*, GstBin*, GstElement* element, gpointer)
{
    if (GstElementFactory* factory = gst_element_get_factory(element)) {
        keepBrokenFramesAway(element, GST_OBJECT_NAME(factory), QStringLiteral("Remote guest"));
    }
}

// Until a guest's first picture has come, a keyframe is asked for every second once its
// picture packets have come for a second (RTCP PLI through webrtcbin's session). The
// depayloader asks by itself after a loss and, on GStreamer 1.28, when the first packets are
// no keyframe; a phone that left and joined again still showed no picture for 76 s, so the
// host asks as well, and the log says how long the first picture took.
constexpr gint64 kGuestKeyframeInterval = G_USEC_PER_SEC;

GstPadProbeReturn askForGuestKeyframe(GstPad* pad, GstPadProbeInfo*, gpointer data)
{
    auto& watch = **static_cast<std::shared_ptr<GuestPictureWatch>*>(data);
    if (watch.pictured.load()) {
        return GST_PAD_PROBE_REMOVE;
    }
    const gint64 now = g_get_monotonic_time();
    gint64 first = -1;
    watch.firstPacket.compare_exchange_strong(first, now);
    const gint64 since = first < 0 ? 0 : now - first;
    const gint64 last = watch.lastRequest.load();
    if (since < kGuestKeyframeInterval || (last >= 0 && now - last < kGuestKeyframeInterval)) {
        return GST_PAD_PROBE_OK;
    }
    watch.lastRequest = now;
    const int request = ++watch.requests;
    qCInfo(lcGuest).noquote() << "No picture of the guest yet," << since / 1000
                              << "ms after its first picture packets; asking for a keyframe (" << request << ")";
    gst_pad_send_event(pad, gst_video_event_new_upstream_force_key_unit(GST_CLOCK_TIME_NONE, TRUE, request));
    return GST_PAD_PROBE_OK;
}

// The guest's picture in the log: its size whenever it changes (the host's quality choice,
// or the phone lowering it), and pictures per second and bit rate 10 s after the first
// picture, then every 30 s.
constexpr gint64 kGuestPictureFirstReport = 10 * G_USEC_PER_SEC;
constexpr gint64 kGuestPictureReportInterval = 30 * G_USEC_PER_SEC;

GstPadProbeReturn countGuestPictureBytes(GstPad*, GstPadProbeInfo* info, gpointer data)
{
    auto& watch = **static_cast<std::shared_ptr<GuestPictureWatch>*>(data);
    guint64 bytes = 0;
    if (GstBuffer* buffer = GST_PAD_PROBE_INFO_BUFFER(info); buffer && (info->type & GST_PAD_PROBE_TYPE_BUFFER)) {
        bytes = gst_buffer_get_size(buffer);
    } else if (GstBufferList* list = GST_PAD_PROBE_INFO_BUFFER_LIST(info);
               list && (info->type & GST_PAD_PROBE_TYPE_BUFFER_LIST)) {
        bytes = gst_buffer_list_calculate_size(list);
    }
    watch.packetBytes += bytes;
    return GST_PAD_PROBE_OK;
}

GstPadProbeReturn onGuestPicture(GstPad* pad, GstPadProbeInfo*, gpointer data)
{
    auto& watch = **static_cast<std::shared_ptr<GuestPictureWatch>*>(data);
    const gint64 now = g_get_monotonic_time();
    if (!watch.pictured.exchange(true)) {
        const gint64 first = watch.firstPacket.load();
        qCInfo(lcGuest).noquote() << "First picture of the guest"
                                  << (first < 0 ? QString() : QStringLiteral("%1 ms after its first picture packets")
                                                                  .arg((now - first) / 1000))
                                  << "(" << watch.requests.load() << "keyframe requests of the host )";
        watch.intervalStart = now;
        watch.nextReport = now + kGuestPictureFirstReport;
        watch.packetBytes = 0;
    }
    ++watch.pictures;
    if (GstCaps* caps = gst_pad_get_current_caps(pad)) {
        GstVideoInfo video;
        if (gst_video_info_from_caps(&video, caps) &&
            (GST_VIDEO_INFO_WIDTH(&video) != watch.width || GST_VIDEO_INFO_HEIGHT(&video) != watch.height)) {
            watch.width = GST_VIDEO_INFO_WIDTH(&video);
            watch.height = GST_VIDEO_INFO_HEIGHT(&video);
            qCInfo(lcMedia).noquote() << "Remote guest" << watch.name << "picture is now"
                                      << QStringLiteral("%1x%2").arg(watch.width).arg(watch.height);
        }
        gst_caps_unref(caps);
    }
    if (now >= watch.nextReport) {
        const double seconds = static_cast<double>(now - watch.intervalStart) / G_USEC_PER_SEC;
        const guint64 bytes = watch.packetBytes.exchange(0);
        qCInfo(lcMedia).noquote() << "Remote guest" << watch.name << "picture in the last"
                                  << qRound(seconds) << "s:"
                                  << QStringLiteral("%1x%2,").arg(watch.width).arg(watch.height)
                                  << QString::number(watch.pictures / seconds, 'f', 1) << "pictures/s,"
                                  << qRound64(static_cast<double>(bytes) * 8.0 / 1000.0 / seconds) << "kbit/s";
        watch.pictures = 0;
        watch.intervalStart = now;
        watch.nextReport = now + kGuestPictureReportInterval;
    }
    return GST_PAD_PROBE_OK;
}

void deleteGuestPictureWatch(gpointer data)
{
    delete static_cast<std::shared_ptr<GuestPictureWatch>*>(data);
}

bool isVideoRtp(GstPad* pad)
{
    GstCaps* caps = gst_pad_get_current_caps(pad);
    if (!caps) {
        caps = gst_pad_query_caps(pad, nullptr);
    }
    const GstStructure* structure = caps && !gst_caps_is_empty(caps) ? gst_caps_get_structure(caps, 0) : nullptr;
    const char* media = structure ? gst_structure_get_string(structure, "media") : nullptr;
    const bool video = media && std::strcmp(media, "video") == 0;
    if (caps) {
        gst_caps_unref(caps);
    }
    return video;
}

// webrtcbin adds a pad per stream of the guest (RTP); a decodebin decodes it, and its
// picture or sound goes to the branch of its kind.
void decodeGuestStream(GstElement* webrtc, GstPad* pad, gpointer data)
{
    if (GST_PAD_DIRECTION(pad) != GST_PAD_SRC) {
        return;
    }
    const auto* streams = static_cast<StreamBranches*>(data);
    if (streams->guestPicture && isVideoRtp(pad)) {
        gst_pad_add_probe(pad, static_cast<GstPadProbeType>(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_BUFFER_LIST),
                          &askForGuestKeyframe, new std::shared_ptr<GuestPictureWatch>(streams->guestPicture),
                          &deleteGuestPictureWatch);
        gst_pad_add_probe(pad, static_cast<GstPadProbeType>(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_BUFFER_LIST),
                          &countGuestPictureBytes, new std::shared_ptr<GuestPictureWatch>(streams->guestPicture),
                          &deleteGuestPictureWatch);
    }
    GstObject* parent = gst_element_get_parent(webrtc);
    if (!parent) {
        return;
    }
    GstElement* decoder = gst_element_factory_make("decodebin", nullptr);
    if (!decoder) {
        gst_object_unref(parent);
        return;
    }
    g_signal_connect_data(decoder, "pad-added", G_CALLBACK(linkDecodedStream),
                          new StreamBranches(*static_cast<StreamBranches*>(data)),
                          [](gpointer branches, GClosure*) { delete static_cast<StreamBranches*>(branches); },
                          static_cast<GConnectFlags>(0));
    g_signal_connect(decoder, "deep-element-added", G_CALLBACK(onGuestDecoderElement), nullptr);
    gst_bin_add(GST_BIN(parent), decoder);
    gst_element_sync_state_with_parent(decoder);
    GstPad* sinkPad = gst_element_get_static_pad(decoder, "sink");
    if (gst_pad_link(pad, sinkPad) != GST_PAD_LINK_OK) {
        qCWarning(lcGuest) << "A stream of the guest could not be decoded";
    }
    gst_object_unref(sinkPad);
    gst_object_unref(parent);
}

// RTSP options and credentials for the source uridecodebin creates. The strings are owned
// by the signal connection and freed with it.
struct RtspCredentials {
    QByteArray user;
    QByteArray password;
};

constexpr guint kRtspLatencyMs = 200;
constexpr guint64 kRtspTcpTimeoutUs = 5'000'000;
// What an IP camera's queues hold: the receive latency and some room.
constexpr guint64 kRtspQueueTime = 600 * GST_MSECOND;

void setUpRtspSource(GstElement*, GstElement* source, gpointer data)
{
    const auto* credentials = static_cast<RtspCredentials*>(data);
    GObjectClass* klass = G_OBJECT_GET_CLASS(source);
    if (g_object_class_find_property(klass, "latency")) {
        g_object_set(source, "latency", kRtspLatencyMs, nullptr);
    }
    if (g_object_class_find_property(klass, "drop-on-latency")) {
        g_object_set(source, "drop-on-latency", TRUE, nullptr);
    }
    if (g_object_class_find_property(klass, "tcp-timeout")) {
        g_object_set(source, "tcp-timeout", kRtspTcpTimeoutUs, nullptr);
    }
    if (!credentials->user.isEmpty() && g_object_class_find_property(klass, "user-id")) {
        g_object_set(source, "user-id", credentials->user.constData(), "user-pw",
                     credentials->password.constData(), nullptr);
    }
}

constexpr int kWindowRepeatMs = 500;
constexpr int kNdiRetryMs = 3000;
// A remote guest whose connection dropped is waited for this long before the call ends.
constexpr int kGuestLostMs = 10000;
// ICE gathering of a guest's call on this side (host candidates only: fast).
constexpr int kGuestGatherMs = 3000;
// A lost IP camera or NDI source: this many quick tries (kNdiRetryMs apart), then a try
// every kSlowRetryMs until it is back, so a camera that comes back during the show
// returns by itself without the laptop trying it all the time.
constexpr int kQuickNetworkRetries = 3;
constexpr int kSlowRetryMs = 30000;
// An audio device that could not be opened after its quick tries: tried again this often.
constexpr int kDeviceSlowRetryMs = 10000;
// An offline NDI source that discovery does not list: a receiver is still built every
// this many slow tries (5 minutes), in case discovery misses a source a receiver reaches.
constexpr int kNdiUnlistedTries = 10;
// A camera whose picture stops for this long is started again; the first picture of a
// start may take longer (a capture device locking onto its signal), more after each
// restart in a row without a picture.
constexpr qint64 kCameraStallMs = 4000;
constexpr qint64 kCameraFirstFrameMs = 10000;
constexpr int kCameraMaxBackoff = 6;
// Over this window a camera must send at least a quarter of its mode's frame rate (and at
// least kCameraMinFps), else its next mode is tried.
constexpr qint64 kCameraRateWindowMs = 5000;
constexpr double kCameraMinFps = 5.0;
// A camera or audio device that fails to open is tried again this many times in a row.
constexpr int kDeviceErrorRetries = 5;
constexpr guint kNdiTimeoutMs = 5000;
// How late an NDI source's frames may arrive after their timestamps and still be handed on
// evenly. Over Wi-Fi, sound from another computer came up to ~115 ms late.
constexpr GstClockTime kNdiJitterTime = 150 * GST_MSECOND;
// What an NDI source's queues hold: that time and some room.
constexpr guint64 kNdiQueueTime = 600 * GST_MSECOND;

core::Error linkFailure(const QString& inputName)
{
    return makeError(ErrorCode::Unknown, kModule,
                     QStringLiteral("Could not build the media pipeline for '%1'.").arg(inputName));
}

} // namespace

// Puts the pictures of a captured window into the pipeline. A window that does not change
// sends none, so the last one is repeated: for scenes and recordings that start later, and
// for the tiles, which skip pictures.
struct GstInputSource::WindowFeed {
    explicit WindowFeed(GstElement* source) : src(GST_ELEMENT(gst_object_ref(source))) {}
    ~WindowFeed()
    {
        gst_clear_buffer(&last);
        gst_object_unref(src);
    }
    Q_DISABLE_COPY_MOVE(WindowFeed)

    void push(const WindowCapturer::Picture& picture)
    {
        GstVideoInfo info;
        gst_video_info_set_format(&info, GST_VIDEO_FORMAT_NV12, static_cast<guint>(picture.width),
                                  static_cast<guint>(picture.height));
        gst_video_colorimetry_from_string(&info.colorimetry, "bt709");
        GstBuffer* buffer = gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&info), nullptr);
        GstMapInfo map;
        if (!buffer || !gst_buffer_map(buffer, &map, GST_MAP_WRITE)) {
            gst_clear_buffer(&buffer);
            return;
        }
        const auto copy = [&](int plane, const std::uint8_t* from, std::size_t stride, int rows) {
            std::uint8_t* to = map.data + GST_VIDEO_INFO_PLANE_OFFSET(&info, plane);
            const auto target = static_cast<std::size_t>(GST_VIDEO_INFO_PLANE_STRIDE(&info, plane));
            for (int row = 0; row < rows; ++row, to += target, from += stride) {
                std::memcpy(to, from, static_cast<std::size_t>(picture.width));
            }
        };
        copy(0, picture.luma, picture.lumaStride, picture.height);
        copy(1, picture.chroma, picture.chromaStride, picture.height / 2);
        gst_buffer_unmap(buffer, &map);

        std::lock_guard lock(mutex);
        if (size != QSize(picture.width, picture.height)) {
            size = {picture.width, picture.height};
            GstCaps* caps = gst_video_info_to_caps(&info);
            gst_app_src_set_caps(GST_APP_SRC(src), caps);
            gst_caps_unref(caps);
        }
        gst_clear_buffer(&last);
        last = buffer;
        fresh = true;
        send();
    }

    void repeat()
    {
        std::lock_guard lock(mutex);
        if (last && !fresh) {
            send();
        }
        fresh = false;
    }

private:
    // The pipeline stamps the buffer, so it gets one of its own (sharing the memory).
    void send() { gst_app_src_push_buffer(GST_APP_SRC(src), gst_buffer_copy(last)); }

    GstElement* src;
    std::mutex mutex;
    GstBuffer* last = nullptr;
    QSize size;
    bool fresh = false; // a picture came since the last repeat()
};

GstInputSource::GstInputSource(application::InputDefinition definition,
                               application::VideoFormat format, DeviceMonitor* deviceMonitor,
                               core::SerialExecutor& executor, SampleHub* sampleHub,
                               SampleHub* audioHub, QObject* parent)
    : InputSource(definition.id, parent), m_definition(std::move(definition)), m_format(format),
      m_deviceMonitor(deviceMonitor), m_executor(executor), m_sampleHub(sampleHub),
      m_audioHub(audioHub)
{
    m_positionTimer.setInterval(200);
    connect(&m_positionTimer, &QTimer::timeout, this, &GstInputSource::updatePosition);
    m_windowRepeatTimer.setInterval(kWindowRepeatMs);
    connect(&m_windowRepeatTimer, &QTimer::timeout, this, [this]() {
        if (m_windowFeed) {
            m_windowFeed->repeat();
        }
    });
    m_stallTimer.setInterval(1000);
    connect(&m_stallTimer, &QTimer::timeout, this, &GstInputSource::checkCameraPicture);
    m_retryTimer.setSingleShot(true);
    m_retryTimer.setInterval(kNdiRetryMs);
    connect(&m_retryTimer, &QTimer::timeout, this, [this]() {
        if (!m_wantRunning || m_pipeline) {
            return;
        }
        if (waitsForNdiSource()) {
            // Not on the network: no receiver is built for it (it would only time out and
            // fail); onNdiSourceAdded() connects as soon as discovery lists it again.
            if (m_networkRetries <= kQuickNetworkRetries) {
                // Counts as a quick try; after the last one the input is offline.
                retryNetworkSource(tr("not on the network"));
                return;
            }
            ++m_ndiUnlistedTries;
            m_retryTimer.start(kSlowRetryMs);
            return;
        }
        m_ndiUnlistedTries = 0;
        start();
    });
    m_guestLostTimer.setSingleShot(true);
    m_guestLostTimer.setInterval(kGuestLostMs);
    connect(&m_guestLostTimer, &QTimer::timeout, this, [this]() { endGuestCall(tr("the connection was lost")); });
    if (usesDevice() && m_deviceMonitor) {
        connect(m_deviceMonitor, &DeviceMonitor::deviceAdded, this, &GstInputSource::onDeviceAdded);
        connect(m_deviceMonitor, &DeviceMonitor::deviceRemoved, this,
                &GstInputSource::onDeviceRemoved);
    }
}

GstInputSource::~GstInputSource()
{
    m_wantRunning = false;
    if (m_definition.type == InputType::RemoteGuest) {
        endGuestCall(tr("the input was removed"));
        unregisterGuest();
    }
    teardown(false);
}

void GstInputSource::start()
{
    m_wantRunning = true;
    if (m_pipeline || m_following) {
        return;
    }
    if (m_definition.type == InputType::IpCamera && m_secrets && !m_passwordReady) {
        // Read the password first (it may have changed since the last start).
        if (m_readingPassword) {
            return;
        }
        m_readingPassword = true;
        setStatus(inputs::InputStatus::Starting);
        QPointer<GstInputSource> self(this);
        m_secrets->readSecret(application::inputPasswordAccount(inputId()),
                              [self](Result<QString> password) {
                                  if (!self) {
                                      return;
                                  }
                                  self->m_readingPassword = false;
                                  if (password) {
                                      self->m_password = password.value();
                                  } else {
                                      qCWarning(lcMedia).noquote()
                                          << "Cannot read the password of IP camera"
                                          << self->m_definition.name << ":"
                                          << password.error().description;
                                      self->m_password.clear();
                                  }
                                  self->m_passwordReady = true;
                                  if (self->m_wantRunning && !self->m_pipeline) {
                                      self->start();
                                  }
                              });
        return;
    }
    if (m_definition.type == InputType::Replay && !m_replay) {
        setPlayback({});
        setStatus(inputs::InputStatus::Stopped, tr("No replay yet. Mark a replay to load it."));
        return;
    }
    if (auto initialized = initializeGStreamer(); !initialized) {
        setStatus(inputs::InputStatus::Error, initialized.error().userMessage());
        return;
    }
    if (application::isTextFromNewerVersion(m_definition)) {
        setStatus(inputs::InputStatus::Error,
                  tr("This text input was made with a newer version of Fusion Live Studio. Update the application to show it."));
        return;
    }
    if (m_definition.type == InputType::RemoteGuest && m_guestOffer.isEmpty()) {
        waitForGuest(); // the guest's offer starts the pipeline
        return;
    }
    if (followSharedCamera()) {
        return;
    }

    if (m_definition.type == InputType::Playlist) {
        const application::PlaylistCursor fresh(application::playlistTracks(m_definition),
                                                application::playlistShuffles(m_definition),
                                                application::loops(m_definition), QRandomGenerator::global()->generate());
        const auto first = playable(fresh, [](application::PlaylistCursor& c) { return c.step(1); });
        if (!first) {
            setStatus(inputs::InputStatus::Error, tr("None of the sound files of the playlist was found."));
            return;
        }
        m_playlist = *first;
        m_playlistNext.reset();
    }

    auto built = buildPipeline();
    if (!built) {
        const core::Error& error = built.error();
        const bool waitingForDevice = usesDevice() && error.code == ErrorCode::NotFound;
        setStatus(waitingForDevice || m_deviceBusy ? inputs::InputStatus::Disconnected
                                                   : inputs::InputStatus::Error,
                  error.userMessage());
        if (m_deviceBusy) {
            m_retryTimer.start(kNdiRetryMs); // starts once the other application lets the camera go
        }
        return;
    }

    // Builders return a floating pipeline; take ownership of it here.
    m_pipeline = GST_ELEMENT(gst_object_ref_sink(built.value().pipeline));
    if (application::canDelayPicture(m_definition) && built.value().appSink) {
        const int delay = application::pictureHoldMs(m_definition);
        if (insertPictureDelay(m_pipeline, built.value().appSink, delay)) {
            if (delay > 0) {
                qCInfo(lcMedia) << "Input" << m_definition.name << "picture delayed by" << delay << "ms, of which"
                                << application::soundLateMs(m_definition) << "ms for its late sound";
            }
        } else {
            qCWarning(lcMedia) << "Input" << m_definition.name << ": the picture delay could not be added";
        }
    }
    m_bridge = std::make_shared<Bridge>();
    m_bridge->owner = this;
    m_bridge->pipeline = m_pipeline;
    m_bridge->sampleHub = m_sampleHub;
    m_bridge->audioHub = m_audioHub;
    m_bridge->soundJitterMs.store(m_soundJitterMs);
    m_bridge->inputId = inputId();
    m_bridge->name = m_definition.name;
    m_bridge->timed = m_definition.type == InputType::Camera || m_definition.type == InputType::IpCamera ||
                      m_definition.type == InputType::Ndi || m_definition.type == InputType::AudioDevice;
    m_bridge->muteAudio = m_replay && m_replay->rate != 1.0;
    m_bridge->frozen = frozen();
    if (m_definition.type == InputType::Camera) {
        // Other inputs of this camera follow this one from now on.
        m_bridge->sharedCamera = cameraKey();
        cameraShare().insert(m_bridge->sharedCamera, m_bridge);
    }

    if (GstElement* videoSink = built.value().appSink) {
        GstAppSinkCallbacks callbacks{};
        callbacks.new_sample = &onNewSample;
        if (playsFile()) {
            callbacks.new_preroll = &onNewPreroll;
        }
        gst_app_sink_set_callbacks(GST_APP_SINK(videoSink), &callbacks, new BridgePtr(m_bridge),
                                   &deleteBridge);
    }
    if (GstElement* audioSink = built.value().audioSink) {
        GstAppSinkCallbacks callbacks{};
        callbacks.new_sample = &onNewAudioSample;
        gst_app_sink_set_callbacks(GST_APP_SINK(audioSink), &callbacks, new BridgePtr(m_bridge),
                                   &deleteBridge);
    }
    if (m_definition.type == InputType::Playlist) {
        g_signal_connect_data(m_pipeline, "about-to-finish", G_CALLBACK(&onAboutToFinish), new BridgePtr(m_bridge),
                              &deleteBridgeClosure, static_cast<GConnectFlags>(0));
        if (GstElement* audioSink = built.value().audioSink) {
            GstPad* pad = gst_element_get_static_pad(audioSink, "sink");
            gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM, &onPlaylistSinkEvent, new BridgePtr(m_bridge),
                              &deleteBridge);
            gst_object_unref(pad);
        }
    }
    // Sound must not wait for other applications: sound alone as the mixer, sound with
    // pictures one class lower.
    m_bridge->threadPriority = !built.value().audioSink ? InputThreadPriority::Normal
        : m_definition.type == InputType::AudioDevice    ? InputThreadPriority::Audio
                                                         : InputThreadPriority::Media;
    GstBus* bus = gst_element_get_bus(m_pipeline);
    gst_bus_set_sync_handler(bus, &onBusMessage, new BridgePtr(m_bridge), &deleteBridge);
    gst_object_unref(bus);

    if (GstElement* pageSrc = built.value().pageSrc) {
        m_pageSrc = GST_ELEMENT(gst_object_ref(pageSrc));
    }
    if (GstElement* soundSrc = built.value().soundSrc) {
        m_soundSrc = GST_ELEMENT(gst_object_ref(soundSrc));
    }
    followBusSound(built.value().busSoundSrc);
    followGuestReturn(built.value());
    if (GstElement* webrtc = built.value().webrtc) {
        m_webrtc = GST_ELEMENT(gst_object_ref(webrtc));
    }

    setPlayback({});
    m_seekBeforePlay = false;
    if (m_definition.type == InputType::Playlist) {
        showTrack(true);
        preparePlaylistNext();
    }
    setStatus(inputs::InputStatus::Starting); // observers may play() from here
    // A clip waits on its first frame until it is played (PlaybackDirector or the operator).
    const GstState target = playsFile() ? GST_STATE_PAUSED : GST_STATE_PLAYING;
    auto* pipeline = GST_ELEMENT(gst_object_ref(m_pipeline));
    // A replay clip starts at its IN point, with its speed and OUT point.
    std::function<void(GstElement*)> initialSeek;
    if (m_replay) {
        initialSeek = seekTask(0);
    }
    m_executor.post([pipeline, target, initialSeek]() {
        pointCameraAtItsDevice(pipeline);
        if (gst_element_set_state(pipeline, target) == GST_STATE_CHANGE_FAILURE) {
            gst_element_post_message(
                pipeline, gst_message_new_application(GST_OBJECT(pipeline),
                                                      gst_structure_new_empty(kStateChangeFailed)));
        } else if (initialSeek &&
                   gst_element_get_state(pipeline, nullptr, nullptr, 5 * GST_SECOND) != GST_STATE_CHANGE_FAILURE) {
            initialSeek(pipeline);
        }
        gst_object_unref(pipeline);
    });
    if (m_definition.type == InputType::Camera) {
        m_framesSeen = false;
        m_modeProven = false;
        m_sinceFrame.start();
        m_rateWindow.invalidate();
        m_stallTimer.start();
    }
    if (m_pageSrc && m_definition.type == InputType::Window) {
        startWindowCapture();
    } else if (m_pageSrc) {
        startPageRenderer();
    }
    if (m_webrtc) {
        answerGuest(); // after the pipeline was started: the same executor, in order
    }
}

void GstInputSource::startWindowCapture()
{
    WindowCaptureRequest request;
    request.app = m_definition.settings.value(QLatin1String(keys::kWindowApp)).toString();
    request.title = m_definition.settings.value(QLatin1String(keys::kWindowTitle)).toString();
    request.maxSize = {m_format.width, m_format.height};
    request.fps = std::clamp(static_cast<int>(m_format.frameRate.toDouble() + 0.5), 1, 30);
    request.sound = m_soundSrc != nullptr;
    request.cursor = m_definition.settings.value(QLatin1String(keys::kWindowCursor)).toBool(false);
    m_windowCapturer = m_windowSystem->create(request);
    connect(m_windowCapturer.get(), &WindowCapturer::failed, this, [this](const QString& message) {
        teardown(false);
        setStatus(inputs::InputStatus::Disconnected, message);
        if (m_wantRunning) {
            m_retryTimer.start(kNdiRetryMs);
        }
    });
    // Both handlers run on the capture thread; stop() returns only when none is running, so
    // the sources are there.
    m_windowFeed = std::make_shared<WindowFeed>(m_pageSrc);
    const auto pictures = [feed = m_windowFeed](const WindowCapturer::Picture& picture) { feed->push(picture); };
    WindowCapturer::SoundHandler sound;
    if (m_soundSrc) {
        sound = [src = m_soundSrc](const float* samples, int frames) {
            GstBuffer* buffer = gst_buffer_new_memdup(samples, static_cast<gsize>(frames) * 2 * sizeof(float));
            gst_app_src_push_buffer(GST_APP_SRC(src), buffer);
        };
    }
    m_windowCapturer->start(pictures, std::move(sound));
    m_windowRepeatTimer.start();
}

void GstInputSource::startPageRenderer()
{
    const QSize size = application::browserPageSize(m_definition, m_format);
    m_pageRenderer = m_pageRenderers(m_definition, size, application::browserFps(m_definition));
    if (!m_pageRenderer) {
        setStatus(inputs::InputStatus::Error, tr("The page could not be prepared."));
        return;
    }
    m_pageSize = m_definition.type == InputType::Document ? QSize() : size;
    m_pageOpaque = !application::hasAlpha(m_definition);
    // Straight from the renderer's thread into the appsrc: the UI thread has no part in it.
    connect(m_pageRenderer.get(), &PageRenderer::frameReady, this, &GstInputSource::pushPageFrame,
            Qt::DirectConnection);
    if (m_soundSrc) {
        connect(m_pageRenderer.get(), &PageRenderer::soundReady, this, [src = m_soundSrc](const QByteArray& samples) {
            gst_app_src_push_buffer(GST_APP_SRC(src), gst_buffer_new_memdup(samples.constData(),
                                                                            static_cast<gsize>(samples.size())));
        }, Qt::DirectConnection);
        connect(m_pageRenderer.get(), &PageRenderer::soundJitterChanged, this, [this](int jitterMs) {
            m_soundJitterMs = jitterMs;
            if (m_bridge) {
                m_bridge->soundJitterMs.store(jitterMs);
            }
        });
    }
    connect(m_pageRenderer.get(), &PageRenderer::failed, this, [this](const QString& message) {
        setStatus(inputs::InputStatus::Disconnected, message);
    });
    connect(m_pageRenderer.get(), &PageRenderer::problem, this,
            [this](const QString& message) { setStatus(status(), message); });
    connect(m_pageRenderer.get(), &PageRenderer::contentBoxChanged, this, &GstInputSource::setContentBox);
    connect(m_pageRenderer.get(), &PageRenderer::rollChanged, this, &GstInputSource::onRollChanged);
    connect(m_pageRenderer.get(), &PageRenderer::pageCountChanged, this, [this](int count) {
        inputs::PlaybackState next = playback();
        next.pageCount = count;
        setPlayback(next);
    });
    connect(m_pageRenderer.get(), &PageRenderer::pageChanged, this, [this](int page) {
        inputs::PlaybackState next = playback();
        next.page = page;
        setPlayback(next);
    });
    connect(m_pageRenderer.get(), &PageRenderer::loaded, this, [this]() {
        if (status() == inputs::InputStatus::Disconnected) {
            setStatus(inputs::InputStatus::Starting); // Running with the next frame
        }
    });
    m_pageRenderer->start();
    // Credits or a slideshow played before there was a renderer (on air while starting).
    if (transportInRenderer()) {
        if (playback().positionMs > 0) {
            m_pageRenderer->textSeek(playback().positionMs);
        }
        if (playback().playing) {
            m_pageRenderer->textCommand(TextCommand::Start);
        }
    }
}

void GstInputSource::pushPageFrame(const QImage& frame)
{
    if (!m_pageSrc || frame.isNull() || frame.format() != QImage::Format_ARGB32) {
        return;
    }
    // An opaque page at its size becomes NV12 here, the format of the compositors; the
    // pipeline then passes it on as it is.
    if (m_pageOpaque && (m_pageSize.isEmpty() || frame.size() == m_pageSize)) {
        pushOpaquePage(frame);
        return;
    }
    if (frame.size() != m_pageFrameSize) {
        // The page is rendered at the screen's pixel density; videoscale brings it to size.
        m_pageFrameSize = frame.size();
        GstCaps* caps = gst_caps_new_simple(
            "video/x-raw", "format", G_TYPE_STRING, "BGRA", "width", G_TYPE_INT, frame.width(),
            "height", G_TYPE_INT, frame.height(), "framerate", GST_TYPE_FRACTION, 0, 1,
            "pixel-aspect-ratio", GST_TYPE_FRACTION, 1, 1, nullptr);
        gst_app_src_set_caps(GST_APP_SRC(m_pageSrc), caps);
        gst_caps_unref(caps);
    }
    // The buffer keeps a shallow copy of the image (shared data) until GStreamer is done.
    auto* image = new QImage(frame);
    GstBuffer* buffer = gst_buffer_new_wrapped_full(
        GST_MEMORY_FLAG_READONLY, const_cast<uchar*>(image->constBits()),
        static_cast<gsize>(image->sizeInBytes()), 0, static_cast<gsize>(image->sizeInBytes()), image,
        [](gpointer data) { delete static_cast<QImage*>(data); });
    gst_app_src_push_buffer(GST_APP_SRC(m_pageSrc), buffer); // takes the buffer
}

void GstInputSource::pushOpaquePage(const QImage& frame)
{
    GstVideoInfo info;
    gst_video_info_set_format(&info, GST_VIDEO_FORMAT_NV12, static_cast<guint>(frame.width()),
                              static_cast<guint>(frame.height()));
    if (frame.size() != m_pageFrameSize) {
        m_pageFrameSize = frame.size();
        GstCaps* caps = gst_video_info_to_caps(&info);
        gst_app_src_set_caps(GST_APP_SRC(m_pageSrc), caps);
        gst_caps_unref(caps);
    }
    GstBuffer* buffer = gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&info), nullptr);
    GstMapInfo map;
    if (!buffer || !gst_buffer_map(buffer, &map, GST_MAP_WRITE)) {
        gst_clear_buffer(&buffer);
        return;
    }
    bgraToNv12(frame.constBits(), static_cast<std::size_t>(frame.bytesPerLine()), frame.width(), frame.height(),
               map.data + GST_VIDEO_INFO_PLANE_OFFSET(&info, 0), static_cast<std::size_t>(GST_VIDEO_INFO_PLANE_STRIDE(&info, 0)),
               map.data + GST_VIDEO_INFO_PLANE_OFFSET(&info, 1), static_cast<std::size_t>(GST_VIDEO_INFO_PLANE_STRIDE(&info, 1)));
    gst_buffer_unmap(buffer, &map);
    gst_app_src_push_buffer(GST_APP_SRC(m_pageSrc), buffer); // takes the buffer
}

void GstInputSource::interact(QEvent& event)
{
    if (m_pageRenderer) {
        m_pageRenderer->interact(event);
    }
}

void GstInputSource::pageCommand(PageCommand command)
{
    if (m_definition.type == InputType::Playlist) {
        if (!m_pipeline) {
            return;
        }
        const int delta = command == PageCommand::Back ? -1 : 1;
        std::optional<application::PlaylistCursor> target;
        if (command == PageCommand::Home) {
            application::PlaylistCursor first = m_playlist;
            first.goTo(0);
            target = playable(first, [](application::PlaylistCursor& c) { return c.step(1); });
        } else {
            application::PlaylistCursor moved = m_playlist;
            if (moved.step(delta)) {
                target = playable(moved, [delta](application::PlaylistCursor& c) { return c.step(delta); });
            }
        }
        if (target && !(*target == m_playlist)) {
            selectTrack(*target, playback().playing);
        }
        return;
    }
    if (m_pageRenderer) {
        m_pageRenderer->pageCommand(command);
    }
}

void GstInputSource::textCommand(TextCommand command)
{
    if (m_pageRenderer) {
        m_pageRenderer->textCommand(command);
    }
}

void GstInputSource::applyFrozen(bool frozen)
{
    if (m_bridge) {
        m_bridge->frozen = frozen;
    }
}

void GstInputSource::reload()
{
    if (m_pageRenderer) {
        m_pageRenderer->reload();
    }
}

void GstInputSource::stop()
{
    m_wantRunning = false;
    m_errorRetries = 0;
    m_networkRetries = 0; // Reconnect (stop, start) begins with quick tries again
    m_captureChoice = 0; // a new start (Reconnect) tries the best mode left again
    teardown(false);
    if (m_definition.type == InputType::RemoteGuest) {
        endGuestCall(tr("the input was switched off"));
        unregisterGuest();
    }
    setStatus(inputs::InputStatus::Stopped);
}

void GstInputSource::stopBlocking()
{
    m_wantRunning = false;
    if (m_definition.type == InputType::RemoteGuest) {
        endGuestCall(tr("the input was switched off"));
        unregisterGuest();
    }
    teardown(true);
    setStatus(inputs::InputStatus::Stopped);
}

bool GstInputSource::hasPlayback() const
{
    return application::hasPlayback(m_definition);
}

bool GstInputSource::playsFile() const
{
    return application::playsFile(m_definition);
}

bool GstInputSource::transportInRenderer() const
{
    return application::isCredits(m_definition) || m_definition.type == InputType::Slideshow;
}

void GstInputSource::onRollChanged(qint64 positionMs, qint64 durationMs, bool ended)
{
    inputs::PlaybackState next = playback();
    next.positionMs = positionMs;
    next.durationMs = durationMs;
    next.ended = ended;
    if (ended) {
        next.playing = false; // the page stops at the end by itself
    }
    setPlayback(next);
}

void GstInputSource::postState(int state)
{
    if (!m_pipeline) {
        return;
    }
    auto* pipeline = GST_ELEMENT(gst_object_ref(m_pipeline));
    const bool seekFirst = std::exchange(m_seekBeforePlay, false);
    const auto seekToStart = seekTask(0);
    m_executor.post([pipeline, state, seekFirst, seekToStart]() {
        if (seekFirst) {
            seekToStart(pipeline);
        }
        if (gst_element_set_state(pipeline, static_cast<GstState>(state)) ==
            GST_STATE_CHANGE_FAILURE) {
            gst_element_post_message(
                pipeline, gst_message_new_application(GST_OBJECT(pipeline),
                                                      gst_structure_new_empty(kStateChangeFailed)));
        }
        gst_object_unref(pipeline);
    });
}

void GstInputSource::play()
{
    if (transportInRenderer()) {
        if (playback().playing) {
            return;
        }
        inputs::PlaybackState next = playback();
        if (next.ended && m_pageRenderer) { // from the beginning again, like a clip
            m_pageRenderer->textSeek(0);
            next.positionMs = 0;
            next.ended = false;
        }
        next.playing = true;
        if (m_pageRenderer) { // else when the renderer is made (startPageRenderer)
            m_pageRenderer->textCommand(TextCommand::Start);
        }
        setPlayback(next);
        return;
    }
    if (!playsFile() || !m_pipeline || playback().playing) {
        return;
    }
    if (m_definition.type == InputType::Playlist && playback().ended) {
        // From the first file again, like a clip from its beginning.
        application::PlaylistCursor first = m_playlist;
        first.goTo(0);
        if (const auto target = playable(first, [](application::PlaylistCursor& c) { return c.step(1); })) {
            selectTrack(*target, true);
        }
        return;
    }
    inputs::PlaybackState next = playback();
    if (next.ended) {
        m_seekBeforePlay = true;
        next.positionMs = 0;
    }
    next.playing = true;
    next.ended = false;
    postState(GST_STATE_PLAYING);
    setPlayback(next);
    m_positionTimer.start();
}

void GstInputSource::pause()
{
    if (transportInRenderer()) {
        if (!playback().playing) {
            return;
        }
        if (m_pageRenderer) {
            m_pageRenderer->textCommand(TextCommand::Pause);
        }
        inputs::PlaybackState next = playback();
        next.playing = false;
        setPlayback(next);
        return;
    }
    if (!playsFile() || !m_pipeline || !playback().playing) {
        return;
    }
    postState(GST_STATE_PAUSED);
    m_positionTimer.stop();
    inputs::PlaybackState next = playback();
    next.playing = false;
    setPlayback(next);
    updatePosition();
}

void GstInputSource::seek(qint64 positionMs)
{
    if (transportInRenderer()) {
        inputs::PlaybackState next = playback();
        next.positionMs = std::clamp<qint64>(positionMs, 0, std::max<qint64>(0, next.durationMs));
        next.ended = false;
        if (m_pageRenderer) {
            m_pageRenderer->textSeek(next.positionMs);
        }
        setPlayback(next);
        return;
    }
    if (!playsFile() || !m_pipeline) {
        return;
    }
    inputs::PlaybackState next = playback();
    const qint64 target = std::clamp<qint64>(positionMs, 0, next.durationMs > 0 ? next.durationMs : positionMs);
    m_seekBeforePlay = false;
    auto* pipeline = GST_ELEMENT(gst_object_ref(m_pipeline));
    m_executor.post([pipeline, task = seekTask(target)]() {
        task(pipeline);
        gst_object_unref(pipeline);
    });
    next.positionMs = target;
    next.ended = false;
    setPlayback(next);
}

bool GstInputSource::updateDefinition(const application::InputDefinition& definition)
{
    if (definition.type != m_definition.type) {
        return false;
    }
    // A playlist takes changed files and options while it plays: the file playing goes on
    // when it is still in the list, else the first file is played.
    if (definition.type == InputType::Playlist && m_pipeline) {
        const QStringList tracks = application::playlistTracks(definition);
        if (tracks.isEmpty()) {
            return false;
        }
        m_definition = definition;
        applySoundPicture();
        application::PlaylistCursor changed = m_playlist;
        if (changed.update(tracks, application::playlistShuffles(definition), application::loops(definition))) {
            m_playlist = changed;
            showTrack(false);
            preparePlaylistNext();
        } else if (const auto first = playable(changed, [](application::PlaylistCursor& c) { return c.step(1); })) {
            selectTrack(*first, playback().playing);
        } else {
            return false;
        }
        return true;
    }
    // A slideshow takes changed pictures and options in its running renderer: the picture
    // shown stays, Program does not flicker.
    if (definition.type == InputType::Slideshow && m_pageRenderer) {
        m_definition = definition;
        m_pageRenderer->updateInput(definition);
        return true;
    }
    // Options that do not change what the pipeline produces apply live (a clip's loop and
    // auto-play, ISO recording, replay lengths, a remote guest's camera quality: its next
    // join); any other setting (the file, the device)
    // needs a new pipeline.
    // The picture delay changes live in its queue (held down, the delay buttons step every
    // 0.2 s: opening the camera again each time broke its sound for seconds).
    // So does the hold for sound that arrives late (the same queue).
    const int delay = application::pictureHoldMs(definition);
    const bool delayChanged = delay != application::pictureHoldMs(m_definition);
    std::unique_ptr<GstElement, decltype(&gst_object_unref)> delayQueue(
        delayChanged && m_pipeline ? gst_bin_get_by_name(GST_BIN(m_pipeline), kPictureDelayName) : nullptr,
        gst_object_unref);
    // An input that follows another one's camera shows that one's pictures, held back by its
    // queue: the same delay is set on every input of the camera (PictureEditorModel), so the
    // follower has nothing to change.
    const bool delayLive = !delayChanged || delayQueue || m_following;
    const auto withoutOptions = [delayLive](QJsonObject settings) {
        for (const char* key : {keys::kLoop, keys::kAutoPlay, keys::kAutoPause, keys::kIsoRecord,
                                keys::kBufferSeconds, keys::kReplaySeconds, keys::kLayerPosition, keys::kPicture,
                                keys::kPage, keys::kMini, keys::kSoundPicture, keys::kGuestQuality}) {
            settings.remove(QLatin1String(key));
        }
        if (delayLive) {
            settings.remove(QLatin1String(keys::kPictureDelay));
            settings.remove(QLatin1String(keys::kSoundLate));
        }
        return settings;
    };
    if (withoutOptions(definition.settings) == withoutOptions(m_definition.settings)) {
        const bool pageChanged = application::documentPage(definition) != application::documentPage(m_definition);
        if (delayQueue) {
            setPictureDelay(delayQueue.get(), delay);
            qCInfo(lcMedia) << "Input" << definition.name << "picture delay now" << delay << "ms, of which"
                            << application::soundLateMs(definition) << "ms for its late sound";
        }
        m_definition = definition;
        applySoundPicture();
        if (pageChanged && m_pageRenderer) {
            m_pageRenderer->updateInput(definition);
        }
        return true;
    }
    // A text changes in its running page (no flicker on Program); only its frame rate
    // needs a new renderer.
    if (definition.type == InputType::Text && m_pageRenderer &&
        application::browserFps(definition) == application::browserFps(m_definition)) {
        m_definition = definition;
        m_pageRenderer->updateInput(definition);
        return true;
    }
    return false;
}

void GstInputSource::onTrackStarted()
{
    if (m_definition.type != InputType::Playlist || !m_playlistNext) {
        return;
    }
    m_playlist = *m_playlistNext;
    qCInfo(lcMedia) << "Playlist" << m_definition.name << "plays file" << m_playlist.position() + 1 << "of"
                    << m_playlist.count();
    showTrack(true);
    preparePlaylistNext();
    updatePosition();
}

template <typename Move>
std::optional<application::PlaylistCursor> GstInputSource::playable(application::PlaylistCursor cursor,
                                                                    Move move) const
{
    for (int tried = 0; tried < cursor.count(); ++tried) {
        if (QFileInfo(cursor.current()).isFile()) {
            return cursor;
        }
        qCWarning(lcMedia) << "Playlist" << m_definition.name << ": file" << cursor.position() + 1
                           << "was not found; skipped";
        if (!move(cursor)) {
            break;
        }
    }
    return std::nullopt;
}

void GstInputSource::preparePlaylistNext()
{
    application::PlaylistCursor next = m_playlist;
    m_playlistNext.reset();
    if (next.advance()) {
        m_playlistNext = playable(next, [](application::PlaylistCursor& c) { return c.advance(); });
    }
    if (m_bridge) {
        std::lock_guard lock(m_bridge->mutex);
        m_bridge->nextUri = m_playlistNext ? fileUri(m_playlistNext->current()) : QByteArray();
    }
}

void GstInputSource::selectTrack(const application::PlaylistCursor& cursor, bool play)
{
    if (!m_pipeline || !m_bridge) {
        return;
    }
    m_playlist = cursor;
    m_seekBeforePlay = false;
    {
        // Nothing follows the old file any more: a change it asks for now is not taken.
        std::lock_guard lock(m_bridge->mutex);
        m_bridge->nextUri.clear();
        m_bridge->advanced = false;
    }
    application::PlaylistCursor following = m_playlist;
    m_playlistNext.reset();
    if (following.advance()) {
        m_playlistNext = playable(following, [](application::PlaylistCursor& c) { return c.advance(); });
    }
    const QByteArray uri = fileUri(m_playlist.current());
    const QByteArray nextUri = m_playlistNext ? fileUri(m_playlistNext->current()) : QByteArray();
    auto* pipeline = GST_ELEMENT(gst_object_ref(m_pipeline));
    const GstState target = play ? GST_STATE_PLAYING : GST_STATE_PAUSED;
    m_executor.post([pipeline, uri, nextUri, target, bridge = m_bridge]() {
        gst_element_set_state(pipeline, GST_STATE_READY);
        g_object_set(pipeline, "uri", uri.constData(), nullptr);
        {
            std::lock_guard lock(bridge->mutex);
            bridge->nextUri = nextUri;
            bridge->advanced = false;
        }
        if (gst_element_set_state(pipeline, target) == GST_STATE_CHANGE_FAILURE) {
            gst_element_post_message(
                pipeline, gst_message_new_application(GST_OBJECT(pipeline),
                                                      gst_structure_new_empty(kStateChangeFailed)));
        }
        gst_object_unref(pipeline);
    });
    qCInfo(lcMedia) << "Playlist" << m_definition.name << "goes to file" << m_playlist.position() + 1 << "of"
                    << m_playlist.count();
    inputs::PlaybackState next = playback();
    next.playing = play;
    setPlayback(next);
    showTrack(true);
    if (play) {
        m_positionTimer.start();
    } else {
        m_positionTimer.stop();
    }
}

void GstInputSource::showTrack(bool newFile)
{
    inputs::PlaybackState next = playback();
    next.page = m_playlist.count() > 0 ? m_playlist.position() + 1 : 0;
    next.pageCount = m_playlist.count();
    next.title = application::trackTitle(m_playlist.current());
    if (newFile) {
        next.positionMs = 0;
        next.durationMs = 0;
        next.ended = false;
    }
    setPlayback(next);
}

void GstInputSource::updatePosition()
{
    if (!m_pipeline || !playsFile()) {
        return;
    }
    inputs::PlaybackState next = playback();
    gint64 value = 0;
    // Queries do not change the pipeline state; they answer without blocking.
    const qint64 offsetMs = m_replay ? m_replay->startMs : 0;
    if (gst_element_query_duration(m_pipeline, GST_FORMAT_TIME, &value) && value > 0) {
        next.durationMs = value / GST_MSECOND;
        if (m_replay) {
            const qint64 end = m_replay->endMs > 0 ? std::min(m_replay->endMs, next.durationMs) : next.durationMs;
            next.durationMs = std::max<qint64>(0, end - offsetMs);
        }
    }
    if (!next.ended && gst_element_query_position(m_pipeline, GST_FORMAT_TIME, &value) && value >= 0) {
        next.positionMs = std::max<qint64>(0, value / GST_MSECOND - offsetMs);
        if (next.durationMs > 0) {
            next.positionMs = std::min(next.positionMs, next.durationMs);
        }
    }
    setPlayback(next);
}

void GstInputSource::teardown(bool blocking)
{
    stopBusSound();
    stopGuestReturn();
    if (m_pageRenderer) {
        m_pageRenderer->stop();
        disconnect(m_pageRenderer.get(), nullptr, this, nullptr);
        m_pageRenderer.release()->deleteLater(); // may be inside one of its signals
    }
    m_windowRepeatTimer.stop();
    if (m_windowCapturer) {
        m_windowCapturer->stop();
        disconnect(m_windowCapturer.get(), nullptr, this, nullptr);
        m_windowCapturer.release()->deleteLater(); // may be inside its signal
    }
    m_windowFeed.reset();
    if (m_soundSrc) {
        gst_object_unref(m_soundSrc);
        m_soundSrc = nullptr;
    }
    if (m_pageSrc) {
        gst_object_unref(m_pageSrc);
        m_pageSrc = nullptr;
    }
    m_pageFrameSize = {};
    m_positionTimer.stop();
    m_retryTimer.stop();
    m_stallTimer.stop();
    m_passwordReady = false; // read again on the next start
    m_password.clear();
    m_guestLostTimer.stop();
    m_guestConnected = false;
    if (m_webrtc) {
        gst_object_unref(m_webrtc);
        m_webrtc = nullptr;
    }
    if (m_following) {
        unfollowSharedCamera();
        return;
    }
    if (!m_pipeline) {
        return;
    }
    if (m_bridge && !m_bridge->sharedCamera.isEmpty()) {
        releaseSharedCamera();
    }
    {
        std::lock_guard lock(m_bridge->mutex);
        m_bridge->owner = nullptr;
        m_bridge->pendingFrame = QVideoFrame();
    }
    m_bridge.reset();
    if (m_sampleHub) {
        m_sampleHub->forget(inputId());
    }
    if (m_audioHub) {
        m_audioHub->forget(inputId());
    }

    GstElement* pipeline = std::exchange(m_pipeline, nullptr);
    m_executor.post([pipeline]() {
        gst_element_set_state(pipeline, GST_STATE_NULL);
        gst_object_unref(pipeline);
    });
    if (blocking) {
        m_executor.waitIdle();
    }
}

QString GstInputSource::pageProblem() const
{
    return m_pageRenderer ? statusMessage() : QString();
}

void GstInputSource::markCaptureModeSlow(double maxFps)
{
    if (m_device && !m_captureSize.isEmpty()) {
        QHash<QString, double>& sizes = slowCameraModes()[m_device->id];
        const double limit = std::max(0.0, maxFps);
        const auto known = sizes.constFind(m_captureSize);
        sizes.insert(m_captureSize, known == sizes.constEnd() ? limit : std::min(*known, limit));
        qCInfo(lcMedia) << "Camera" << m_device->displayName << "at" << m_captureSize << "is asked for at most"
                        << sizes.value(m_captureSize) << "frames per second from now on";
    }
    m_captureChoice = 0; // the best of the modes that are left
}

void GstInputSource::checkCameraPicture()
{
    if (!m_pipeline || !m_wantRunning) {
        m_stallTimer.stop();
        return;
    }
    // Frames from the pipeline over the last window: a camera that sends far fewer than the
    // mode asks for (a mode it lists but cannot deliver) is moved to the next mode.
    // Counted from the first picture: a camera may take a few seconds to start.
    const quint64 samples = m_bridge ? m_bridge->videoSamples.load(std::memory_order_relaxed) : 0;
    if (!m_framesSeen) {
        m_rateWindow.invalidate();
    } else if (!m_rateWindow.isValid()) {
        m_rateWindow.start();
        m_rateWindowSamples = samples;
    } else if (m_rateWindow.elapsed() >= kCameraRateWindowMs) {
        const double fps = (samples - m_rateWindowSamples) * 1000.0 / m_rateWindow.elapsed();
        m_rateWindow.restart();
        m_rateWindowSamples = samples;
        const double wanted = m_captureFps > 0 ? m_captureFps : 30.0;
        const bool slow = fps < std::max(kCameraMinFps, wanted / 4);
        if (!slow) {
            m_modeProven = true;
            m_slowWarned = false;
        } else if (m_modeProven && !std::exchange(m_slowWarned, true)) {
            // The mode worked: the signal or the USB connection slowed down, not the mode.
            qCWarning(lcMedia) << "Camera input" << m_definition.name << "sends" << fps << "of" << wanted
                               << "frames per second at" << m_captureSize << "after it ran well; keeping the mode";
        }
        if (slow && !m_modeProven && !m_lastCaptureChoice) {
            qCWarning(lcMedia) << "Camera input" << m_definition.name << "sends" << fps << "of" << wanted
                               << "frames per second at" << m_captureSize << "; trying another mode";
            // Rates of this size well above what came are not worth asking for either.
            markCaptureModeSlow(std::min(2 * fps, wanted - 0.5));
            teardown(false);
            setStatus(inputs::InputStatus::Disconnected, tr("The camera is too slow in this mode; trying another."));
            start();
            return;
        }
    }
    // The first mode may take a while (a capture device locking onto its signal); the
    // others are tried quicker. Waits grow only once every mode was tried.
    const qint64 firstFrameMs = m_captureChoice == 0 ? kCameraFirstFrameMs : kCameraStallMs;
    const qint64 limit =
        m_framesSeen ? kCameraStallMs : firstFrameMs * std::min(m_stallRestarts + 1, kCameraMaxBackoff);
    if (m_sinceFrame.elapsed() < limit) {
        return;
    }
    if (!m_framesSeen && m_lastCaptureChoice) {
        ++m_stallRestarts;
    }
    // No picture in this mode: the next mode, else from the best one again. A camera that
    // gave a picture at this size and stopped (an HDMI signal lost) keeps it.
    if (m_modeProven) {
        // keeps the mode that worked
    } else if (m_framesSeen || m_lastCaptureChoice) {
        m_captureChoice = 0;
    } else {
        markCaptureModeSlow(m_captureFps - 0.5);
    }
    qCWarning(lcMedia) << "Camera input" << m_definition.name
                       << (m_framesSeen ? "sent no picture for" : "gave no picture in") << limit
                       << "ms; starting it again, mode" << m_captureChoice + 1;
    teardown(false);
    setStatus(inputs::InputStatus::Disconnected, tr("No picture from the camera; starting it again."));
    start();
}

QString GstInputSource::cameraKey() const
{
    const QString id = m_definition.settings.value(QLatin1String(keys::kDeviceId)).toString();
    return id.isEmpty() ? QStringLiteral("name:") + m_definition.settings.value(QLatin1String(keys::kDeviceName)).toString()
                        : QStringLiteral("id:") + id;
}

bool GstInputSource::followSharedCamera()
{
    if (m_definition.type != InputType::Camera) {
        return false;
    }
    const BridgePtr leader = cameraShare().value(cameraKey()).lock();
    if (!leader || leader == m_bridge) {
        return false;
    }
    QString leaderName;
    QString leaderSound;
    {
        std::lock_guard lock(leader->mutex);
        if (!leader->owner) {
            return false;
        }
        leaderName = leader->owner->m_definition.name;
        leaderSound = leader->owner->m_definition.settings.value(QLatin1String(keys::kAudioDeviceId)).toString();
    }
    const QString sound = m_definition.settings.value(QLatin1String(keys::kAudioDeviceId)).toString();
    m_bridge = std::make_shared<Bridge>();
    m_bridge->owner = this;
    m_bridge->sampleHub = m_sampleHub;
    m_bridge->audioHub = m_audioHub;
    m_bridge->soundJitterMs.store(m_soundJitterMs);
    m_bridge->inputId = inputId();
    m_bridge->frozen = frozen();
    const bool withSound = !sound.isEmpty() && sound == leaderSound;
    {
        std::lock_guard lock(leader->followersMutex);
        leader->followers.push_back({m_bridge, withSound});
    }
    m_following = leader;
    m_framesSeen = false;
    qCInfo(lcMedia).noquote() << "Camera input" << m_definition.name << "shares the camera of input" << leaderName
                              << (withSound ? "with its sound"
                                            : sound.isEmpty() ? "(no sound)"
                                                              : "without sound (another sound than that input's)");
    setStatus(inputs::InputStatus::Starting); // Running with the first picture
    return true;
}

void GstInputSource::unfollowSharedCamera()
{
    const BridgePtr leader = std::exchange(m_following, nullptr);
    {
        std::lock_guard lock(leader->followersMutex);
        std::erase_if(leader->followers, [this](const Bridge::Follower& f) { return f.bridge == m_bridge; });
    }
    {
        std::lock_guard lock(m_bridge->mutex);
        m_bridge->owner = nullptr;
        m_bridge->pendingFrame = QVideoFrame();
    }
    m_bridge.reset();
    if (m_sampleHub) {
        m_sampleHub->forget(inputId());
    }
    if (m_audioHub) {
        m_audioHub->forget(inputId());
    }
}

void GstInputSource::releaseSharedCamera()
{
    auto& share = cameraShare();
    if (share.value(m_bridge->sharedCamera).lock() == m_bridge) {
        share.remove(m_bridge->sharedCamera);
    }
    std::vector<Bridge::Follower> followers;
    {
        std::lock_guard lock(m_bridge->followersMutex);
        followers.swap(m_bridge->followers);
    }
    // Each follower starts again: the first opens the camera, the others follow it.
    for (const auto& follower : followers) {
        GstInputSource* owner = nullptr;
        {
            std::lock_guard lock(follower.bridge->mutex);
            owner = follower.bridge->owner;
        }
        if (owner) {
            QMetaObject::invokeMethod(owner, [owner]() { owner->restartAfterSharedCamera(); }, Qt::QueuedConnection);
        }
    }
}

void GstInputSource::restartAfterSharedCamera()
{
    if (!m_following) {
        return;
    }
    teardown(false);
    if (m_wantRunning) {
        setStatus(inputs::InputStatus::Starting);
        start();
    }
}

void GstInputSource::handleSteadySound()
{
    // An input without pictures (an audio device) works again once its sound keeps coming:
    // its tries after an error start from the first again. Before, only a picture did that,
    // so a sound card that dropped out five times in a session (another program taking its
    // driver, its software rearranging its devices) was given up for good (user's log
    // 2026-12-29: "tries again ... 4 of 5" after minutes of sound).
    if (m_definition.type == InputType::AudioDevice) {
        m_errorRetries = 0;
    }
}

void GstInputSource::handleFrame(const QVideoFrame& frame)
{
    m_sinceFrame.restart();
    if (!m_framesSeen && m_definition.type == InputType::Camera) {
        qCInfo(lcMedia) << "Camera input" << m_definition.name << "first picture" << frame.size();
    }
    m_framesSeen = true;
    m_stallRestarts = 0;
    m_errorRetries = 0;
    m_networkRetries = 0;
    if (status() == inputs::InputStatus::Starting) {
        setStatus(inputs::InputStatus::Running,
                  m_definition.type == InputType::RemoteGuest ? tr("The guest is connected.") : pageProblem());
    }
    deliverFrame(frame);
}

void GstInputSource::handleBusMessage(GstMessage* message)
{
    switch (GST_MESSAGE_TYPE(message)) {
    case GST_MESSAGE_ERROR: {
        GError* error = nullptr;
        gchar* debug = nullptr;
        gst_message_parse_error(message, &error, &debug);
        const QString text = takeGErrorMessage(error);
        qCWarning(lcMedia).noquote() << "Pipeline error in input" << m_definition.name << ":" << text
                                     << "|" << QString::fromUtf8(debug ? debug : "");
        g_free(debug);
        teardown(false);

        if (m_definition.type == InputType::RemoteGuest) {
            endGuestCall(text);
            return;
        }
        if (retriesWhenUnavailable()) {
            // The source left the network or was never found: wait and try again.
            retryNetworkSource(text);
            return;
        }
        if (usesDevice()) {
            const bool camera = m_definition.type == InputType::Camera;
            const bool present =
                m_deviceMonitor &&
                m_deviceMonitor->find(m_definition.settings.value(QLatin1String(keys::kDeviceId)).toString(),
                                      m_definition.settings.value(QLatin1String(keys::kDeviceName)).toString());
            if (!present) {
                setStatus(inputs::InputStatus::Disconnected,
                          camera ? tr("Camera disconnected.") : tr("Audio device disconnected."));
                return;
            }
            // A device that dropped off and came back between two checks (an HDMI capture
            // device resetting on USB) is not reported as plugged in again: tried again a few
            // times, until a picture comes (or, without pictures, until the sound keeps
            // coming: handleSteadySound).
            if (m_wantRunning && m_errorRetries < kDeviceErrorRetries) {
                ++m_errorRetries;
                qCInfo(lcMedia) << "Input" << m_definition.name << "tries again in" << kNdiRetryMs << "ms ("
                                << m_errorRetries << "of" << kDeviceErrorRetries << ")";
                setStatus(inputs::InputStatus::Disconnected,
                          camera ? tr("The camera could not be opened; trying again.")
                                 : tr("The audio device could not be opened; trying again."));
                m_retryTimer.start(kNdiRetryMs);
                return;
            }
            if (m_wantRunning && !camera) {
                // A sound card that stays taken (another program's driver holding it, e.g. an
                // ASIO driver that opens the computer's devices exclusively; user's log
                // 2026-12-29) is tried every kDeviceSlowRetryMs from now on: it comes back
                // by itself once it is free, without a Reconnect during the show.
                if (m_errorRetries == kDeviceErrorRetries) {
                    ++m_errorRetries;
                    qCInfo(lcMedia) << "Input" << m_definition.name << "tries again every"
                                    << kDeviceSlowRetryMs / 1000 << "s until the device can be opened";
                }
                setStatus(inputs::InputStatus::Disconnected,
                          tr("%1\n\nThe audio device is not available; it is tried again every %2 s. Check "
                             "that no other application uses it exclusively and that microphone access "
                             "is allowed (macOS: System Settings › Privacy & Security › Microphone).")
                              .arg(text)
                              .arg(kDeviceSlowRetryMs / 1000));
                m_retryTimer.start(kDeviceSlowRetryMs);
                return;
            }
            setStatus(inputs::InputStatus::Error,
                      camera ? tr("%1\n\nCheck that the camera is not used by another application and "
                                  "that camera access is allowed (macOS: System Settings › Privacy & "
                                  "Security › Camera).")
                                   .arg(text)
                             : tr("%1\n\nCheck that microphone access is allowed (macOS: System "
                                  "Settings › Privacy & Security › Microphone).")
                                   .arg(text));
            return;
        }
        setStatus(inputs::InputStatus::Error, text);
        return;
    }
    case GST_MESSAGE_EOS: {
        const bool loop = application::loops(m_definition);
        if (loop && m_pipeline) {
            auto* pipeline = GST_ELEMENT(gst_object_ref(m_pipeline));
            m_executor.post([pipeline]() {
                gst_element_seek_simple(pipeline, GST_FORMAT_TIME,
                                        static_cast<GstSeekFlags>(GST_SEEK_FLAG_FLUSH |
                                                                  GST_SEEK_FLAG_KEY_UNIT),
                                        0);
                gst_object_unref(pipeline);
            });
            return;
        }
        if (playsFile() && m_pipeline) {
            // The clip holds its last frame; play() starts it again from the beginning.
            postState(GST_STATE_PAUSED);
            m_seekBeforePlay = true;
            m_positionTimer.stop();
            inputs::PlaybackState next = playback();
            next.playing = false;
            next.ended = true;
            next.positionMs = next.durationMs;
            setPlayback(next);
            return;
        }
        if (retriesWhenUnavailable() && m_wantRunning) {
            // A live network source has no end: an IP camera that closes its stream (after
            // a network drop or a restart of the camera) or an NDI source that stops is
            // connected again, like after an error. Until 0.1.0 it stopped for good
            // ("Playback finished"), and the camera stayed off the show.
            qCInfo(lcMedia).noquote() << "Input" << m_definition.name
                                      << "ended its stream; connecting again";
            teardown(false);
            retryNetworkSource(tr("the stream ended"));
            return;
        }
        if (m_definition.type == InputType::RemoteGuest) {
            endGuestCall(tr("the guest's streams ended"));
            return;
        }
        m_wantRunning = false;
        teardown(false);
        setStatus(inputs::InputStatus::Stopped, tr("Playback finished."));
        return;
    }
    case GST_MESSAGE_ASYNC_DONE:
    case GST_MESSAGE_DURATION_CHANGED:
        updatePosition();
        return;
    case GST_MESSAGE_STATE_CHANGED: {
        GstState newState = GST_STATE_NULL;
        gst_message_parse_state_changed(message, nullptr, &newState, nullptr);
        const bool ready = newState == GST_STATE_PLAYING ||
                           (newState == GST_STATE_PAUSED && playsFile());
        // A remote guest runs with its first picture (handleFrame), not when its pipeline does.
        if (ready && status() == inputs::InputStatus::Starting && m_definition.type != InputType::RemoteGuest) {
            setStatus(inputs::InputStatus::Running, pageProblem());
        }
        return;
    }
    case GST_MESSAGE_APPLICATION: {
        const GstStructure* structure = gst_message_get_structure(message);
        if (structure && gst_structure_has_name(structure, kGuestConnectionMessage)) {
            int state = 0;
            gst_structure_get_int(structure, "state", &state);
            onGuestConnection(state);
            return;
        }
        if (structure && gst_structure_has_name(structure, kStateChangeFailed) &&
            status() != inputs::InputStatus::Error) {
            teardown(false);
            if (m_definition.type == InputType::RemoteGuest) {
                endGuestCall(tr("its pipeline could not be started"));
                return;
            }
            setStatus(inputs::InputStatus::Error, tr("The input could not be started."));
        }
        return;
    }
    default:
        return;
    }
}

bool GstInputSource::retriesWhenUnavailable() const
{
    return m_definition.type == InputType::Ndi || m_definition.type == InputType::IpCamera;
}

void GstInputSource::retryNetworkSource(const QString& reason)
{
    ++m_networkRetries;
    const bool quick = m_networkRetries <= kQuickNetworkRetries;
    const bool ndi = m_definition.type == InputType::Ndi;
    if (ndi && m_networkRetries == 1) {
        watchNdiDiscovery();
    }
    const QString ndiName = m_definition.settings.value(QLatin1String(keys::kNdiName)).toString();
    if (quick) {
        setStatus(inputs::InputStatus::Disconnected,
                  ndi ? tr("NDI source '%1' is not available; trying again (%2 of %3).")
                            .arg(ndiName)
                            .arg(m_networkRetries)
                            .arg(kQuickNetworkRetries)
                      : tr("IP camera not reachable (%1); trying again (%2 of %3). Check the "
                           "address, the user name and the password.")
                            .arg(reason)
                            .arg(m_networkRetries)
                            .arg(kQuickNetworkRetries));
    } else {
        if (m_networkRetries == kQuickNetworkRetries + 1) {
            qCWarning(lcMedia).noquote() << "Input" << m_definition.name << "is offline after"
                                         << kQuickNetworkRetries << "tries; trying again every"
                                         << kSlowRetryMs / 1000 << "s";
        }
        setStatus(inputs::InputStatus::Disconnected,
                  ndi ? tr("NDI source '%1' is offline; trying again every %2 s. Reconnect tries now.")
                            .arg(ndiName)
                            .arg(kSlowRetryMs / 1000)
                      : tr("IP camera offline (%1); trying again every %2 s. Reconnect tries now.")
                            .arg(reason)
                            .arg(kSlowRetryMs / 1000));
    }
    if (m_wantRunning) {
        m_retryTimer.start(quick ? kNdiRetryMs : kSlowRetryMs);
    }
}

bool GstInputSource::usesDevice() const
{
    return m_definition.type == InputType::Camera || m_definition.type == InputType::AudioDevice;
}

bool GstInputSource::matchesDevice(const MediaDevice& device) const
{
    const QString id = m_definition.settings.value(QLatin1String(keys::kDeviceId)).toString();
    const QString name = m_definition.settings.value(QLatin1String(keys::kDeviceName)).toString();
    if (!id.isEmpty()) {
        return device.id == id;
    }
    return device.displayName == name;
}

void GstInputSource::onDeviceAdded(const MediaDevice& device)
{
    // Also after an error: a device that drops off and comes back (an HDMI capture without
    // a steady signal) can fail to open in between.
    const bool waiting =
        status() == inputs::InputStatus::Disconnected || status() == inputs::InputStatus::Error;
    if (m_wantRunning && !m_pipeline && waiting && matchesDevice(device)) {
        qCInfo(lcMedia) << "Device for input" << m_definition.name << "is back; restarting";
        start();
    }
}

void GstInputSource::setNdiMonitor(DeviceMonitor* monitor)
{
    if (m_ndiMonitor) {
        disconnect(m_ndiMonitor, nullptr, this, nullptr);
    }
    m_ndiMonitor = m_definition.type == InputType::Ndi ? monitor : nullptr;
    if (m_ndiMonitor) {
        connect(m_ndiMonitor, &DeviceMonitor::deviceAdded, this, &GstInputSource::onNdiSourceAdded);
    }
}

void GstInputSource::watchNdiDiscovery()
{
    if (!m_ndiMonitor || m_ndiMonitor->isStarted()) {
        return;
    }
    // Discovery browses the local network, like the receiver itself does.
    if (auto started = m_ndiMonitor->start(); !started) {
        qCInfo(lcMedia).noquote() << "Input" << m_definition.name
                                  << ": NDI discovery is not available, so the source is tried every"
                                  << kSlowRetryMs / 1000 << "s:" << started.error().description;
    }
}

bool GstInputSource::waitsForNdiSource() const
{
    if (m_definition.type != InputType::Ndi || m_networkRetries == 0 || !m_ndiMonitor ||
        !m_ndiMonitor->isStarted()) {
        return false;
    }
    // Discovery can miss a source a receiver still reaches (another subnet, a discovery
    // server): every kNdiUnlistedTries-th try is made anyway.
    if (m_ndiUnlistedTries + 1 >= kNdiUnlistedTries) {
        return false;
    }
    const QString name = m_definition.settings.value(QLatin1String(keys::kNdiName)).toString();
    return !m_ndiMonitor->find(QString(), name).has_value();
}

void GstInputSource::onNdiSourceAdded(const MediaDevice& device)
{
    const QString name = m_definition.settings.value(QLatin1String(keys::kNdiName)).toString();
    if (!m_wantRunning || m_pipeline || m_networkRetries == 0 || device.displayName != name) {
        return;
    }
    qCInfo(lcMedia).noquote() << "Input" << m_definition.name << ": NDI source" << name
                              << "is on the network again; connecting";
    m_retryTimer.stop();
    m_ndiUnlistedTries = 0;
    start();
}

void GstInputSource::setAudioMonitor(DeviceMonitor* monitor)
{
    if (m_audioMonitor) {
        disconnect(m_audioMonitor, nullptr, this, nullptr);
    }
    m_audioMonitor = monitor;
    if (m_audioMonitor && m_definition.type == InputType::Camera) {
        connect(m_audioMonitor, &DeviceMonitor::deviceAdded, this, &GstInputSource::onAudioDeviceAdded);
        connect(m_audioMonitor, &DeviceMonitor::deviceRemoved, this, &GstInputSource::onAudioDeviceRemoved);
    }
}

void GstInputSource::onAudioDeviceRemoved(const MediaDevice& device)
{
    if (m_soundWaiting || !m_wantRunning || !m_pipeline || !application::hasAudio(m_definition)) {
        return;
    }
    const QString id = m_definition.settings.value(QLatin1String(keys::kAudioDeviceId)).toString();
    const QString name = m_definition.settings.value(QLatin1String(keys::kAudioDeviceName)).toString();
    if (id.isEmpty() && name.isEmpty()) {
        return; // the camera's own sound
    }
    if (!id.isEmpty() ? device.id != id : device.displayName != name) {
        return;
    }
    // Opened again without it, so the sound device's driver is let go: an ASIO driver held
    // while its sound card was unplugged and plugged in again crashed Windows in Focusrite's
    // kernel driver (2027-01-02). The sound joins again when the device is listed
    // (onAudioDeviceAdded).
    qCInfo(lcMedia) << "Sound of camera" << m_definition.name << "is no longer listed; opening the camera without it";
    teardown(false);
    start();
}

void GstInputSource::onAudioDeviceAdded(const MediaDevice& device)
{
    if (!m_soundWaiting || !m_wantRunning || !m_pipeline || !application::hasAudio(m_definition)) {
        return;
    }
    const QString id = m_definition.settings.value(QLatin1String(keys::kAudioDeviceId)).toString();
    const QString name = m_definition.settings.value(QLatin1String(keys::kAudioDeviceName)).toString();
    if (!id.isEmpty() ? device.id != id : device.displayName != name) {
        return;
    }
    // Opened again as a whole: the sound joins the camera's pipeline, which keeps picture and
    // sound on one clock. The picture stops for the moment the camera takes to open.
    qCInfo(lcMedia) << "Sound of camera" << m_definition.name << "is listed now; opening the camera again with it";
    teardown(false);
    start();
}

void GstInputSource::onDeviceRemoved(const MediaDevice& device)
{
    if (!matchesDevice(device) || !m_wantRunning) {
        return;
    }
    teardown(false);
    setStatus(inputs::InputStatus::Disconnected, m_definition.type == InputType::Camera
                                                     ? tr("Camera disconnected.")
                                                     : tr("Audio device disconnected."));
}

Result<GstInputSource::Pipeline> GstInputSource::buildPipeline()
{
    switch (m_definition.type) {
    case InputType::TestPattern:
        return buildTestPattern();
    case InputType::Camera:
        return buildCamera();
    case InputType::VideoFile:
        return buildVideoFile(m_definition.settings.value(QLatin1String(keys::kFilePath)).toString());
    case InputType::Replay:
        return buildVideoFile(m_replay ? m_replay->path : QString());
    case InputType::Playlist:
        return buildVideoFile(m_playlist.current());
    case InputType::Image:
        return buildImage();
    case InputType::AudioDevice:
        return buildAudioDevice();
    case InputType::Ndi:
        return buildNdi();
    case InputType::IpCamera:
        return buildIpCamera();
    case InputType::Browser:
    case InputType::Text:
    case InputType::Document:
    case InputType::Slideshow:
        return buildBrowser();
    case InputType::Window:
        return buildWindow();
    case InputType::Visualizer:
        return buildVisualizer();
    case InputType::RemoteGuest:
        return buildRemoteGuest();
    }
    return linkFailure(m_definition.name);
}

Result<GstInputSource::Pipeline> GstInputSource::buildTestPattern()
{
    auto made = makeElements({"videotestsrc", "capsfilter", "videoconvert", "capsfilter", "appsink"}, kModule);
    if (!made) {
        return made.error();
    }
    auto& e = made.value();
    GstElement* source = e[0];
    GstElement* formatFilter = e[1];

    g_object_set(source, "is-live", TRUE, nullptr);
    const QString pattern = m_definition.settings.value(QLatin1String(keys::kPattern)).toString();
    if (!pattern.isEmpty()) {
        gst_util_set_object_arg(G_OBJECT(source), "pattern", pattern.toUtf8().constData());
    }
    GstCaps* caps = rawCaps(m_format.width, m_format.height, m_format.frameRate);
    // Generated directly in the composite format: no conversion per frame.
    gst_caps_set_simple(caps, "format", G_TYPE_STRING, kCompositeFormat, nullptr);
    g_object_set(formatFilter, "caps", caps, nullptr);
    gst_caps_unref(caps);
    configureConverter(e[2]);
    configureTail(e[3], e[4], false);

    GstElement* pipeline = gst_pipeline_new(nullptr);
    gst_bin_add_many(GST_BIN(pipeline), e[0], e[1], e[2], e[3], e[4], nullptr);
    if (!gst_element_link_many(e[0], e[1], e[2], e[3], e[4], nullptr)) {
        gst_object_unref(gst_object_ref_sink(pipeline));
        return linkFailure(m_definition.name);
    }

    GstElement* audioSink = nullptr;
    if (application::hasAudio(m_definition)) {
        // 1 kHz line-up tone at −18 dBFS, in 10 ms buffers for a responsive meter.
        GstElement* tone = gst_element_factory_make("audiotestsrc", nullptr);
        if (!tone) {
            gst_object_unref(gst_object_ref_sink(pipeline));
            return missingElement("audiotestsrc", kModule);
        }
        g_object_set(tone, "is-live", TRUE, "freq", 1000.0, "volume", 0.125, "samplesperbuffer",
                     480, nullptr);
        gst_bin_add(GST_BIN(pipeline), tone);
        const AudioTail tail = addAudioTail(GST_BIN(pipeline), false);
        if (!tail.sink || !gst_element_link(tone, tail.first)) {
            gst_object_unref(gst_object_ref_sink(pipeline));
            return linkFailure(m_definition.name);
        }
        audioSink = tail.sink;
    }
    return Pipeline{pipeline, e[4], audioSink};
}

Result<GstInputSource::Pipeline> GstInputSource::buildCamera()
{
    m_deviceBusy = false;
    const QString id = m_definition.settings.value(QLatin1String(keys::kDeviceId)).toString();
    const QString name = m_definition.settings.value(QLatin1String(keys::kDeviceName)).toString();
    const std::optional<MediaDevice> device =
        m_deviceMonitor ? m_deviceMonitor->find(id, name) : std::nullopt;
    if (!device) {
        return makeError(ErrorCode::NotFound, kModule,
                         tr("Camera '%1' is not connected.").arg(name.isEmpty() ? id : name),
                         tr("Connect the camera; the input starts automatically when it is detected."),
                         core::ErrorSeverity::Warning);
    }
    m_device = device;

    // A capture device open in another application gives this one no picture (or a broken
    // one): it waits instead, and starts once the other application has closed it.
    m_deviceBusy = cameraInUseElsewhere(device->id);
    if (m_deviceBusy) {
        qCInfo(lcMedia) << "Camera" << device->displayName << "is in use by another application";
        return makeError(ErrorCode::AlreadyExists, kModule,
                         tr("Camera '%1' is in use by another application.").arg(device->displayName),
                         tr("Close it in the other application (Camera Hub, OBS, Zoom, Teams…); the "
                            "input starts by itself."),
                         core::ErrorSeverity::Warning);
    }

    GstElement* source = m_deviceMonitor->createElement(*device);
    if (!source) {
        return makeError(ErrorCode::NotFound, kModule,
                         tr("Camera '%1' could not be opened.").arg(device->displayName));
    }
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(source), "device-index") &&
        cameraIndex(device->id) >= 0) {
        gst_object_set_name(GST_OBJECT(source), kCameraSourceName);
        g_object_set_data_full(G_OBJECT(source), kCameraIdData, g_strdup(device->id.toUtf8().constData()),
                               g_free);
    }
    GstCaps* deviceCaps = m_deviceMonitor->capabilities(*device);
    std::vector<GstCaps*> choices = cameraCapsChoices(deviceCaps, m_format);
    // Sizes this camera did not deliver before are left out (unless nothing else is left).
    const QHash<QString, double> slow = slowCameraModes().value(device->id);
    if (!slow.isEmpty()) {
        std::vector<GstCaps*> usable;
        for (GstCaps* choice : choices) {
            const auto limit = slow.constFind(modeSize(choice));
            const double fps = modeFps(choice);
            if (limit == slow.constEnd() || (fps > 0 ? fps <= *limit : *limit > 0)) {
                usable.push_back(gst_caps_ref(choice));
            }
        }
        if (!usable.empty()) {
            for (GstCaps* choice : choices) {
                gst_caps_unref(choice);
            }
            choices = std::move(usable);
        } else {
            for (GstCaps* choice : usable) {
                gst_caps_unref(choice);
            }
        }
    }
    m_captureChoice = std::min<int>(m_captureChoice, static_cast<int>(choices.size()) - 1);
    m_lastCaptureChoice = m_captureChoice + 1 >= static_cast<int>(choices.size());
    GstCaps* captureCaps = gst_caps_ref(choices[static_cast<std::size_t>(m_captureChoice)]);
    m_captureSize = modeSize(captureCaps);
    m_captureFps = modeFps(captureCaps);
    for (GstCaps* choice : choices) {
        gst_caps_unref(choice);
    }
    if (deviceCaps) {
        gst_caps_unref(deviceCaps);
    }
    gchar* capsText = gst_caps_to_string(captureCaps);
    qCInfo(lcMedia) << "Camera" << device->displayName << "capture caps:" << capsText;
    g_free(capsText);
    const bool jpeg = isJpegMode(captureCaps);
    auto made = jpeg ? makeElements({"capsfilter", "jpegdec", "videoconvert", "capsfilter", "appsink"}, kModule)
                     : makeElements({"capsfilter", "videoconvert", "capsfilter", "appsink"}, kModule);
    if (!made) {
        gst_caps_unref(captureCaps);
        gst_object_unref(gst_object_ref_sink(source));
        return made.error();
    }
    std::vector<GstElement*> e = made.value();
    g_object_set(e[0], "caps", captureCaps, nullptr);
    gst_caps_unref(captureCaps);
    m_decodesJpeg = jpeg;
    const std::size_t convert = jpeg ? 2 : 1;
    configureConverter(e[convert]);
    configureTail(e[convert + 1], e[convert + 2], false);

    GstElement* pipeline = gst_pipeline_new(nullptr);
    gst_bin_add(GST_BIN(pipeline), source);
    GstElement* previous = source;
    bool linked = true;
    for (GstElement* element : e) {
        gst_bin_add(GST_BIN(pipeline), element);
        linked = linked && gst_element_link(previous, element);
        previous = element;
    }
    if (!linked) {
        gst_object_unref(gst_object_ref_sink(pipeline));
        return linkFailure(m_definition.name);
    }
    return Pipeline{pipeline, e.back(), addCameraSound(GST_BIN(pipeline))};
}

GstElement* GstInputSource::addCameraSound(GstBin* bin)
{
    m_soundWaiting = false;
    if (!application::hasAudio(m_definition)) {
        return nullptr;
    }
    const QString id = m_definition.settings.value(QLatin1String(keys::kAudioDeviceId)).toString();
    const QString name = m_definition.settings.value(QLatin1String(keys::kAudioDeviceName)).toString();
    const std::optional<MediaDevice> device =
        m_audioMonitor ? m_audioMonitor->find(id, name) : std::nullopt;
    // The picture goes on without its sound: the fader stays silent. The camera is opened
    // again when the sound device is listed (onAudioDeviceAdded).
    m_soundWaiting = !device;
    if (!device) {
        qCWarning(lcMedia) << "Camera" << m_definition.name << "has no sound: audio input"
                           << (name.isEmpty() ? id : name) << "is not connected";
        return nullptr;
    }
    GstElement* source = m_audioMonitor->createElement(*device);
    if (!source) {
        qCWarning(lcMedia) << "Camera" << m_definition.name << "has no sound: audio input"
                           << device->displayName << "could not be opened";
        return nullptr;
    }
    gst_bin_add(bin, source);
    GstCaps* deviceCaps = m_audioMonitor->capabilities(*device);
    const OwnChannels own = addOwnChannels(bin, deviceCaps);
    if (deviceCaps) {
        gst_caps_unref(deviceCaps);
    }
    const AudioTail tail = addAudioTail(bin, false);
    if (tail.first && own.unpositioned) {
        takeFirstTwoChannels(tail.first, own.channels);
    }
    const bool linked = tail.sink && (own.filter ? gst_element_link_many(source, own.filter, tail.first, nullptr)
                                                 : gst_element_link(source, tail.first));
    if (!linked) {
        gst_bin_remove(bin, source);
        qCWarning(lcMedia) << "Camera" << m_definition.name << "has no sound: the audio input"
                           << device->displayName << "could not be linked";
        return nullptr;
    }
    qCInfo(lcMedia) << "Camera" << m_definition.name << "takes its sound from" << device->displayName;
    followComputerClock(tail.sink, QStringLiteral("Camera"), m_definition.name);
    return tail.sink;
}

namespace {

struct SoundPictureShape {
    QSize size;
    application::FrameRate rate;
};

// The program's shape at most 720 lines high, at most 30 frames a second.
SoundPictureShape soundPictureShape(const application::VideoFormat& format)
{
    const int height = std::clamp(format.height, 2, 720) / 2 * 2;
    const int width = std::max(2, format.width * height / std::max(format.height, 1) / 2 * 2);
    application::FrameRate rate = format.frameRate;
    if (rate.numerator <= 0 || rate.denominator <= 0 || rate.numerator > 30 * rate.denominator) {
        rate = {30, 1};
    }
    return {{width, height}, rate};
}

// Keeps a sound picture at its frame rate: GstAudioVisualizer makes a frame for every buffer
// of sound (an MP3's 24 ms: 41.7 a second); later frames go through, earlier ones are
// dropped. Starts again at every segment: in a playlist, playbin hands the next file's sound
// to its vis branch with a segment that starts again at 0 without a flush, and videorate
// (drop-only), which kept the last file's times, dropped every frame of the new file until
// its position passed the length of the last one.
struct FramePace {
    GstClockTime duration = 0;
    GstClockTime next = GST_CLOCK_TIME_NONE;
};

GstPadProbeReturn keepFramePace(GstPad*, GstPadProbeInfo* info, gpointer data)
{
    auto* pace = static_cast<FramePace*>(data);
    if (GST_PAD_PROBE_INFO_TYPE(info) & GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM) {
        switch (GST_EVENT_TYPE(GST_PAD_PROBE_INFO_EVENT(info))) {
        case GST_EVENT_SEGMENT:
        case GST_EVENT_STREAM_START:
        case GST_EVENT_FLUSH_STOP:
            pace->next = GST_CLOCK_TIME_NONE;
            break;
        default:
            break;
        }
        return GST_PAD_PROBE_OK;
    }
    GstBuffer* buffer = GST_PAD_PROBE_INFO_BUFFER(info);
    const GstClockTime pts = buffer ? GST_BUFFER_PTS(buffer) : GST_CLOCK_TIME_NONE;
    if (!GST_CLOCK_TIME_IS_VALID(pts) || pace->duration == 0) {
        return GST_PAD_PROBE_OK;
    }
    // Like videorate: a frame past the middle between two frame times takes the later one
    // (the sound's buffers rarely meet them exactly, and their times jitter on a busy
    // machine). Earlier: dropped; far earlier (times went back): again.
    const GstClockTime tolerance = pace->duration / 2;
    if (GST_CLOCK_TIME_IS_VALID(pace->next) && pts + tolerance < pace->next) {
        if (pts + GST_SECOND >= pace->next) {
            return GST_PAD_PROBE_DROP;
        }
        pace->next = GST_CLOCK_TIME_NONE;
    }
    // In step: the next frame one frame later; behind (a gap in the sound): from this one.
    pace->next = GST_CLOCK_TIME_IS_VALID(pace->next) && pts < pace->next + pace->duration ? pace->next + pace->duration
                                                                                          : pts + pace->duration;
    return GST_PAD_PROBE_OK;
}

// Hands the sound of a mixer bus from the audio hub to a visualizer's appsrc (on the audio
// engine's thread).
struct BusSoundFeed {
    BusSoundFeed(GstElement* source, const QUuid& id) : src(GST_ELEMENT(gst_object_ref(source))), bus(id) {}
    ~BusSoundFeed()
    {
        if (caps) {
            gst_caps_unref(caps);
        }
        gst_object_unref(src);
    }
    BusSoundFeed(const BusSoundFeed&) = delete;
    BusSoundFeed& operator=(const BusSoundFeed&) = delete;

    void push(GstSample* sample)
    {
        GstBuffer* buffer = gst_sample_get_buffer(sample);
        GstCaps* sampleCaps = gst_sample_get_caps(sample);
        if (!buffer || !sampleCaps) {
            return;
        }
        {
            std::lock_guard lock(mutex);
            if (!caps || !gst_caps_is_equal(caps, sampleCaps)) {
                gst_caps_replace(&caps, sampleCaps);
                gst_app_src_set_caps(GST_APP_SRC(src), sampleCaps);
            }
        }
        // Timestamped again on arrival (do-timestamp): the bus's own times belong to the engine.
        GstBuffer* copy = gst_buffer_copy(buffer); // shares the memory
        GST_BUFFER_PTS(copy) = GST_CLOCK_TIME_NONE;
        GST_BUFFER_DTS(copy) = GST_CLOCK_TIME_NONE;
        gst_app_src_push_buffer(GST_APP_SRC(src), copy);
    }

    GstElement* src;
    const QUuid bus;
    std::mutex mutex;
    GstCaps* caps = nullptr;
};

} // namespace

// The picture of a mixer bus's sound (Master by default): appsrc (the bus from the audio
// hub) ! audioconvert ! sound picture bin ! videoconvert ! capsfilter ! appsink. No sound of
// its own: it would come back into the mix.
Result<GstInputSource::Pipeline> GstInputSource::buildVisualizer()
{
    auto made = makeElements({"appsrc", "audioconvert", "videoconvert", "capsfilter", "appsink"}, kModule);
    if (!made) {
        return made.error();
    }
    auto& e = made.value();
    GstElement* picture = makeSoundPictureBin(FrameRateKeeper::Videorate);
    if (!picture) {
        for (GstElement* element : e) {
            gst_object_unref(gst_object_ref_sink(element));
        }
        return makeError(ErrorCode::NotFound, kModule, tr("The audio visualizer could not be made."),
                         tr("Check the GStreamer installation (videorate, audioconvert)."));
    }
    // Live: about a second of sound may wait, older sound is dropped rather than queued.
    g_object_set(e[0], "is-live", TRUE, "do-timestamp", TRUE, "block", FALSE, "max-bytes",
                 static_cast<guint64>(48000 * 2 * sizeof(float)), nullptr);
    gst_util_set_object_arg(G_OBJECT(e[0]), "format", "time");
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(e[0]), "leaky-type")) {
        gst_util_set_object_arg(G_OBJECT(e[0]), "leaky-type", "downstream");
    }
    configureConverter(e[2]);
    configureTail(e[3], e[4], false);
    const SoundPictureShape shape = soundPictureShape(m_format);
    GstCaps* caps = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING,
                                        application::hasAlpha(m_definition) ? "BGRA" : kCompositeFormat, "width",
                                        G_TYPE_INT, shape.size.width(), "height", G_TYPE_INT, shape.size.height(),
                                        "pixel-aspect-ratio", GST_TYPE_FRACTION, 1, 1, nullptr);
    g_object_set(e[3], "caps", caps, nullptr);
    gst_caps_unref(caps);

    GstElement* pipeline = gst_pipeline_new(nullptr);
    gst_bin_add_many(GST_BIN(pipeline), e[0], e[1], picture, e[2], e[3], e[4], nullptr);
    if (!gst_element_link_many(e[0], e[1], picture, e[2], e[3], e[4], nullptr)) {
        gst_object_unref(gst_object_ref_sink(pipeline));
        return linkFailure(m_definition.name);
    }
    Pipeline built{pipeline, e[4]};
    built.busSoundSrc = e[0];
    return built;
}

void GstInputSource::followBusSound(GstElement* busSoundSrc)
{
    stopBusSound();
    if (!m_audioHub || !busSoundSrc) {
        return;
    }
    auto feed = std::make_shared<BusSoundFeed>(busSoundSrc,
                                               application::audioBusHubId(application::visualizerBus(m_definition)));
    m_busSoundConsumer = m_audioHub->addConsumer([feed](const QUuid& id, GstSample* sample) {
        if (id == feed->bus) {
            feed->push(sample);
        }
    });
}

void GstInputSource::stopBusSound()
{
    if (m_busSoundConsumer != 0 && m_audioHub) {
        m_audioHub->removeConsumer(m_busSoundConsumer); // no push runs after this
    }
    m_busSoundConsumer = 0;
}

// fusionsoundpicture ! capsfilter (the frame size and rate) [! videorate] in a bin, for
// playbin's vis-plugin and the visualizer input; null when the element cannot be made. The
// frame rate is kept by videorate (drop-only) or by a probe (FramePace): see FrameRateKeeper.
GstElement* GstInputSource::makeSoundPictureBin(FrameRateKeeper keeper) const
{
    GstElement* picture = makeSoundPicture(application::soundPicture(m_definition));
    GstElement* filter = picture ? gst_element_factory_make("capsfilter", nullptr) : nullptr;
    GstElement* rateKeeper =
        filter && keeper == FrameRateKeeper::Videorate ? gst_element_factory_make("videorate", nullptr) : nullptr;
    if (!filter || (keeper == FrameRateKeeper::Videorate && !rateKeeper)) {
        for (GstElement* element : {picture, filter}) {
            if (element) {
                gst_object_unref(gst_object_ref_sink(element));
            }
        }
        return nullptr;
    }
    gst_element_set_name(picture, kSoundPictureName);
    const SoundPictureShape shape = soundPictureShape(m_format);
    GstCaps* caps = rawCaps(shape.size.width(), shape.size.height(), shape.rate);
    // A transparent visualizer keeps its alpha for scenes and layers.
    gst_caps_set_simple(caps, "format", G_TYPE_STRING, application::hasAlpha(m_definition) ? "BGRA" : "BGRx",
                        nullptr);
    g_object_set(filter, "caps", caps, nullptr);
    gst_caps_unref(caps);
    GstElement* bin = gst_bin_new("fusion-sound-picture-bin");
    gst_bin_add_many(GST_BIN(bin), picture, filter, nullptr);
    bool linked = gst_element_link(picture, filter);
    GstElement* last = filter;
    if (rateKeeper) {
        g_object_set(rateKeeper, "drop-only", TRUE, nullptr);
        gst_bin_add(GST_BIN(bin), rateKeeper);
        linked = linked && gst_element_link(filter, rateKeeper);
        last = rateKeeper;
    }
    if (!linked) {
        gst_object_unref(gst_object_ref_sink(bin));
        return nullptr;
    }
    GstPad* sink = gst_element_get_static_pad(picture, "sink");
    gst_element_add_pad(bin, gst_ghost_pad_new("sink", sink));
    gst_object_unref(sink);
    GstPad* src = gst_element_get_static_pad(last, "src");
    if (keeper == FrameRateKeeper::Pace) {
        auto* pace = new FramePace;
        pace->duration = gst_util_uint64_scale_int(GST_SECOND, shape.rate.denominator, shape.rate.numerator);
        gst_pad_add_probe(src,
                          static_cast<GstPadProbeType>(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM),
                          &keepFramePace, pace, [](gpointer data) { delete static_cast<FramePace*>(data); });
    }
    gst_element_add_pad(bin, gst_ghost_pad_new("src", src));
    gst_object_unref(src);
    return bin;
}

void GstInputSource::applySoundPicture()
{
    if (!m_pipeline || !application::showsSoundPicture(m_definition)) {
        return;
    }
    GstElement* picture = gst_bin_get_by_name(GST_BIN(m_pipeline), kSoundPictureName);
    if (!picture) {
        return;
    }
    setSoundPictureStyle(picture, application::soundPicture(m_definition));
    gst_object_unref(picture);
}

Result<GstInputSource::Pipeline> GstInputSource::buildVideoFile(const QString& path)
{
    if (!QFileInfo(path).isFile()) {
        return makeError(ErrorCode::NotFound, kModule, tr("Video file '%1' was not found.").arg(path),
                         tr("Check that the file exists, or choose another file."));
    }
    auto made = makeElements({"playbin", "videoconvert", "capsfilter", "appsink"}, kModule);
    if (!made) {
        return made.error();
    }
    auto& e = made.value();
    GstElement* playbin = e[0];

    GError* error = nullptr;
    gchar* uri = gst_filename_to_uri(path.toUtf8().constData(), &error);
    if (!uri) {
        for (GstElement* element : e) {
            gst_object_unref(gst_object_ref_sink(element));
        }
        return makeError(ErrorCode::InvalidArgument, kModule,
                         tr("Invalid file path '%1': %2").arg(path, takeGErrorMessage(error)));
    }
    g_object_set(playbin, "uri", uri, nullptr);
    g_free(uri);
    // A file without video (music for a backsound: MP3, WAV, AAC…) gets a picture from
    // its sound: playbin feeds a visualisation to the video sink only when the file has no
    // video stream, so the clip shows on Preview, tiles and compositors like any clip.
    // The picture is the input's SoundPicture (spectrum bars by default), drawn in the
    // program's shape (at most 720 lines, 30 frames a second); wavescope or goom only when
    // it cannot be made.
    GstElement* visualizer = makeSoundPictureBin(FrameRateKeeper::Pace);
    if (!visualizer) {
        visualizer = gst_element_factory_make("wavescope", nullptr);
        if (visualizer) {
            gst_util_set_object_arg(G_OBJECT(visualizer), "style", "color-lines");
        } else {
            visualizer = gst_element_factory_make("goom", nullptr);
        }
    }
    if (visualizer) {
        g_object_set(playbin, "vis-plugin", visualizer, nullptr);
        gst_util_set_object_arg(G_OBJECT(playbin), "flags", "video+audio+vis");
    } else {
        qCWarning(lcMedia) << "No audio visualizer (wavescope, goom): sound-only files show no picture";
        gst_util_set_object_arg(G_OBJECT(playbin), "flags", "video+audio");
    }

    configureConverter(e[1]);
    configureTail(e[2], e[3], true);
    GstElement* videoBin = gst_bin_new("fusion-video-sink");
    gst_bin_add_many(GST_BIN(videoBin), e[1], e[2], e[3], nullptr);
    if (!gst_element_link_many(e[1], e[2], e[3], nullptr)) {
        gst_object_unref(gst_object_ref_sink(videoBin));
        gst_object_unref(gst_object_ref_sink(playbin));
        return linkFailure(m_definition.name);
    }
    GstPad* convertSink = gst_element_get_static_pad(e[1], "sink");
    gst_element_add_pad(videoBin, gst_ghost_pad_new("sink", convertSink));
    gst_object_unref(convertSink);

    // The audio appsink syncs to the clock like the video sink, so playback keeps both in
    // step; a file without sound simply never feeds it.
    GstElement* audioBin = gst_bin_new("fusion-audio-sink");
    const AudioTail tail = addAudioTail(GST_BIN(audioBin), true);
    if (!tail.sink) {
        gst_object_unref(gst_object_ref_sink(audioBin));
        gst_object_unref(gst_object_ref_sink(videoBin));
        gst_object_unref(gst_object_ref_sink(playbin));
        return linkFailure(m_definition.name);
    }
    GstPad* audioSinkPad = gst_element_get_static_pad(tail.first, "sink");
    gst_element_add_pad(audioBin, gst_ghost_pad_new("sink", audioSinkPad));
    gst_object_unref(audioSinkPad);

    g_object_set(playbin, "video-sink", videoBin, "audio-sink", audioBin, nullptr);
    return Pipeline{playbin, e[3], tail.sink};
}

Result<GstInputSource::Pipeline> GstInputSource::buildBrowser()
{
    if (!m_pageRenderers && m_definition.type == InputType::Slideshow) {
        return makeError(ErrorCode::NotFound, kModule, tr("Slideshows cannot be shown here."));
    }
    if (!m_pageRenderers && m_definition.type == InputType::Document) {
        return makeError(ErrorCode::NotFound, kModule,
                         tr("This build cannot show documents (Qt PDF is missing)."),
                         tr("Use a build of Fusion Live Studio with Qt PDF."));
    }
    if (!m_pageRenderers) {
        return makeError(ErrorCode::NotFound, kModule,
                         tr("This build cannot show web pages and text (Qt WebEngine is missing)."),
                         tr("Use a build of Fusion Live Studio with Qt WebEngine."));
    }
    auto made = makeElements({"appsrc", "videoconvert", "videoscale", "capsfilter", "appsink"}, kModule);
    if (!made) {
        return made.error();
    }
    auto& e = made.value();
    // Live source: frames are timestamped when pushed; old frames are dropped rather than
    // queued if the pipeline falls behind (at most two frames waiting).
    const QSize size = application::browserPageSize(m_definition, m_format);
    g_object_set(e[0], "is-live", TRUE, "do-timestamp", TRUE, "block", FALSE, "max-bytes",
                 static_cast<guint64>(size.width()) * size.height() * 4 * 2, nullptr);
    gst_util_set_object_arg(G_OBJECT(e[0]), "format", "time");
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(e[0]), "leaky-type")) {
        gst_util_set_object_arg(G_OBJECT(e[0]), "leaky-type", "downstream");
    }
    configureConverter(e[1]);
    configureTail(e[3], e[4], false);
    // A transparent page keeps its alpha (BGRA) for scenes; an opaque one is converted
    // here once to the compositors' format, like cameras.
    GstCaps* caps = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING,
                                        application::hasAlpha(m_definition) ? "BGRA" : kCompositeFormat,
                                        nullptr);
    gst_caps_set_simple(caps, "pixel-aspect-ratio", GST_TYPE_FRACTION, 1, 1, nullptr);
    if (m_definition.type != InputType::Document) { // a document's frames have the shape of the page
        gst_caps_set_simple(caps, "width", G_TYPE_INT, size.width(), "height", G_TYPE_INT, size.height(), nullptr);
    }
    g_object_set(e[3], "caps", caps, nullptr);
    gst_caps_unref(caps);

    GstElement* pipeline = gst_pipeline_new(nullptr);
    gst_bin_add_many(GST_BIN(pipeline), e[0], e[1], e[2], e[3], e[4], nullptr);
    if (!gst_element_link_many(e[0], e[1], e[2], e[3], e[4], nullptr)) {
        gst_object_unref(gst_object_ref_sink(pipeline));
        return linkFailure(m_definition.name);
    }
    Pipeline built{pipeline, e[4]};
    built.pageSrc = e[0];
    if (m_definition.type == InputType::Browser && application::hasAudio(m_definition) && !addSoundSource(built)) {
        gst_object_unref(gst_object_ref_sink(pipeline));
        return linkFailure(m_definition.name);
    }
    return built;
}

Result<GstInputSource::Pipeline> GstInputSource::buildWindow()
{
    if (!m_windowSystem) {
        return makeError(ErrorCode::NotFound, kModule, tr("Windows of other applications cannot be captured on this system yet."),
                         tr("Use macOS 13 or later."));
    }
    auto made = makeElements({"appsrc", "videoconvert", "capsfilter", "appsink"}, kModule);
    if (!made) {
        return made.error();
    }
    auto& e = made.value();
    configureLiveAppSrc(e[0]);
    configureConverter(e[1]);
    configureTail(e[2], e[3], false);
    GstElement* pipeline = gst_pipeline_new(nullptr);
    gst_bin_add_many(GST_BIN(pipeline), e[0], e[1], e[2], e[3], nullptr);
    const auto fail = [&]() {
        gst_object_unref(gst_object_ref_sink(pipeline));
        return linkFailure(m_definition.name);
    };
    if (!gst_element_link_many(e[0], e[1], e[2], e[3], nullptr)) {
        return fail();
    }
    Pipeline built{pipeline, e[3]};
    built.pageSrc = e[0];
    if (application::hasAudio(m_definition) && !addSoundSource(built)) {
        return fail();
    }
    return built;
}

// Sound pushed by the application (a captured window, a web page): F32 stereo at 48 kHz,
// timestamped on arrival.
bool GstInputSource::addSoundSource(Pipeline& built)
{
    GstElement* sound = gst_element_factory_make("appsrc", nullptr);
    if (!sound) {
        return false;
    }
    GstCaps* caps = gst_caps_from_string("audio/x-raw,format=F32LE,rate=48000,channels=2,layout=interleaved");
    g_object_set(sound, "caps", caps, "is-live", TRUE, "do-timestamp", TRUE, "max-bytes",
                 static_cast<guint64>(48000 * 2 * sizeof(float) / 2), nullptr);
    gst_caps_unref(caps);
    gst_util_set_object_arg(G_OBJECT(sound), "format", "time");
    if (hasProperty(sound, "leaky-type")) {
        gst_util_set_object_arg(G_OBJECT(sound), "leaky-type", "downstream");
    }
    gst_bin_add(GST_BIN(built.pipeline), sound);
    const AudioTail tail = addAudioTail(GST_BIN(built.pipeline), false);
    if (!tail.sink || !gst_element_link(sound, tail.first)) {
        return false;
    }
    built.audioSink = tail.sink;
    built.soundSrc = sound;
    // Picture and sound do not wait for each other: the sound may be silent, and the
    // picture may stand still.
    g_object_set(built.appSink, "async", FALSE, nullptr);
    g_object_set(tail.sink, "async", FALSE, nullptr);
    return true;
}

Result<GstInputSource::Pipeline> GstInputSource::buildImage()
{
    const QString path = m_definition.settings.value(QLatin1String(keys::kFilePath)).toString();
    if (!QFileInfo(path).isFile()) {
        return makeError(ErrorCode::NotFound, kModule, tr("Image file '%1' was not found.").arg(path),
                         tr("Check that the file exists, or choose another file."));
    }
    auto made = makeElements(
        {"filesrc", "decodebin", "imagefreeze", "capsfilter", "videoconvert", "capsfilter", "appsink"}, kModule);
    if (!made) {
        return made.error();
    }
    auto& e = made.value();
    g_object_set(e[0], "location", path.toUtf8().constData(), nullptr);
    g_object_set(e[2], "is-live", TRUE, nullptr);
    // The picture never changes and compositors and monitors keep showing the last frame:
    // a few frames a second are enough to stay alive, instead of copying a photo 60 times.
    constexpr int kStillImageFps = 2;
    GstCaps* rateCaps = gst_caps_new_simple("video/x-raw", "framerate", GST_TYPE_FRACTION,
                                            kStillImageFps, 1, nullptr);
    g_object_set(e[3], "caps", rateCaps, nullptr);
    gst_caps_unref(rateCaps);
    configureConverter(e[4]);
    configureTail(e[5], e[6], false);

    GstElement* pipeline = gst_pipeline_new(nullptr);
    gst_bin_add_many(GST_BIN(pipeline), e[0], e[1], e[2], e[3], e[4], e[5], e[6], nullptr);
    if (!gst_element_link(e[0], e[1]) ||
        !gst_element_link_many(e[2], e[3], e[4], e[5], e[6], nullptr)) {
        gst_object_unref(gst_object_ref_sink(pipeline));
        return linkFailure(m_definition.name);
    }
    g_signal_connect(e[1], "pad-added", G_CALLBACK(linkDecodedVideo), e[2]);
    return Pipeline{pipeline, e[6]};
}

Result<GstInputSource::Pipeline> GstInputSource::buildAudioDevice()
{
    const QString id = m_definition.settings.value(QLatin1String(keys::kDeviceId)).toString();
    const QString name = m_definition.settings.value(QLatin1String(keys::kDeviceName)).toString();
    const std::optional<MediaDevice> device =
        m_deviceMonitor ? m_deviceMonitor->find(id, name) : std::nullopt;
    if (!device) {
        return makeError(ErrorCode::NotFound, kModule,
                         tr("Audio device '%1' is not connected.").arg(name.isEmpty() ? id : name),
                         tr("Connect the device; the input starts automatically when it is detected."),
                         core::ErrorSeverity::Warning);
    }
    m_device = device;
    GstElement* source = m_deviceMonitor->createElement(*device);
    if (!source) {
        return makeError(ErrorCode::NotFound, kModule,
                         tr("Audio device '%1' could not be opened.").arg(device->displayName));
    }
    GstElement* pipeline = gst_pipeline_new(nullptr);
    gst_bin_add(GST_BIN(pipeline), source);
    GstCaps* deviceCaps = m_deviceMonitor->capabilities(*device);
    const OwnChannels own = addOwnChannels(GST_BIN(pipeline), deviceCaps);
    if (deviceCaps) {
        gst_caps_unref(deviceCaps);
    }
    const AudioTail tail = addAudioTail(GST_BIN(pipeline), false);
    if (tail.first && own.unpositioned) {
        takeFirstTwoChannels(tail.first, own.channels);
        qCInfo(lcMedia) << "Audio input" << m_definition.name << "takes channels 1 and 2 of" << own.channels;
    }
    const bool linked = tail.sink && (own.filter ? gst_element_link_many(source, own.filter, tail.first, nullptr)
                                                 : gst_element_link(source, tail.first));
    if (!linked) {
        gst_object_unref(gst_object_ref_sink(pipeline));
        return linkFailure(m_definition.name);
    }
    qCInfo(lcMedia) << "Audio input" << m_definition.name << "uses" << device->displayName;
    followComputerClock(tail.sink, QStringLiteral("Audio input"), m_definition.name);
    return Pipeline{pipeline, nullptr, tail.sink};
}

Result<GstInputSource::Pipeline> GstInputSource::buildNdi()
{
    if (auto available = ndiAvailability(); !available) {
        return available.error();
    }
    const QString sourceName = m_definition.settings.value(QLatin1String(keys::kNdiName)).toString();
    auto made = makeElements({"ndisrc", "ndisrcdemux", "queue", "videoconvert", "capsfilter", "appsink", "queue"},
                             kModule);
    if (!made) {
        return made.error();
    }
    auto& e = made.value();
    g_object_set(e[0], "ndi-name", sourceName.toUtf8().constData(), "receiver-ndi-name",
                 "Fusion Live Studio", "connect-timeout", kNdiTimeoutMs, "timeout", kNdiTimeoutMs, nullptr);
    // Pictures and sound leave at their time (sync), kNdiJitterTime after it, not when the
    // network delivered them: over Wi-Fi an NDI source's frames come in bursts, and sound
    // handed on in bursts breaks up in the mixer. The queues hold that time; leaky and
    // bounded, so a late consumer drops old data instead of delaying the source.
    for (GstElement* queue : {e[2], e[6]}) {
        g_object_set(queue, "max-size-buffers", 0u, "max-size-bytes", 0u, "max-size-time", kNdiQueueTime,
                     nullptr);
        gst_util_set_object_arg(G_OBJECT(queue), "leaky", "downstream");
    }
    configureConverter(e[3]);
    configureTail(e[4], e[5], true);

    GstElement* pipeline = gst_pipeline_new(nullptr);
    gst_bin_add_many(GST_BIN(pipeline), e[0], e[1], e[2], e[3], e[4], e[5], e[6], nullptr);
    const AudioTail tail = addAudioTail(GST_BIN(pipeline), true);
    if (!tail.sink || !gst_element_link(e[0], e[1]) || !gst_element_link_many(e[2], e[3], e[4], e[5], nullptr) ||
        !gst_element_link(e[6], tail.first)) {
        gst_object_unref(gst_object_ref_sink(pipeline));
        return linkFailure(m_definition.name);
    }
    // The same offset for both: picture and sound stay together.
    for (GstElement* sink : {e[5], tail.sink}) {
        g_object_set(sink, "ts-offset", static_cast<gint64>(kNdiJitterTime), nullptr);
    }
    g_signal_connect_data(e[1], "pad-added", G_CALLBACK(linkNdiPad), new StreamBranches{e[2], e[6], nullptr},
                          [](gpointer data, GClosure*) { delete static_cast<StreamBranches*>(data); },
                          static_cast<GConnectFlags>(0));
    qCInfo(lcMedia) << "NDI input" << m_definition.name << "receives" << sourceName;
    return Pipeline{pipeline, e[5], tail.sink};
}

Result<GstInputSource::Pipeline> GstInputSource::buildIpCamera()
{
    const QString url = m_definition.settings.value(QLatin1String(keys::kUrl)).toString().trimmed();
    auto made = makeElements({"uridecodebin", "queue", "videoconvert", "capsfilter", "appsink", "queue"},
                             kModule);
    if (!made) {
        return made.error();
    }
    auto& e = made.value();
    g_object_set(e[0], "uri", url.toUtf8().constData(), nullptr);
    // Pictures and sound leave at their time (sync), the receive latency after the camera
    // took them, not when the network delivered them: packets come in bursts, and sound
    // handed on in bursts breaks up in the mixer (clicks). The queues hold that latency;
    // leaky and bounded, so a late consumer drops old data instead of delaying the camera.
    for (GstElement* queue : {e[1], e[5]}) {
        g_object_set(queue, "max-size-buffers", 0u, "max-size-bytes", 0u, "max-size-time",
                     kRtspQueueTime, nullptr);
        gst_util_set_object_arg(G_OBJECT(queue), "leaky", "downstream");
    }
    configureConverter(e[2]);
    configureTail(e[3], e[4], true);

    GstElement* pipeline = gst_pipeline_new(nullptr);
    gst_bin_add_many(GST_BIN(pipeline), e[0], e[1], e[2], e[3], e[4], e[5], nullptr);
    const AudioTail tail = addAudioTail(GST_BIN(pipeline), true);
    if (!tail.sink || !gst_element_link_many(e[1], e[2], e[3], e[4], nullptr) ||
        !gst_element_link(e[5], tail.first)) {
        gst_object_unref(gst_object_ref_sink(pipeline));
        return linkFailure(m_definition.name);
    }
    // The camera's sound follows the computer's clock, at an even pace (onCameraSound).
    auto drift = std::make_shared<DriftProbe>();
    drift->name = m_definition.name;
    GstPad* soundPad = gst_element_get_static_pad(tail.sink, "sink");
    gst_pad_add_probe(soundPad,
                      static_cast<GstPadProbeType>(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM),
                      &onCameraSound, new DriftProbePtr(drift),
                      &deleteDriftProbe);
    gst_object_unref(soundPad);
    g_signal_connect_data(e[0], "deep-element-added", G_CALLBACK(onDecoderElement),
                          new QString(m_definition.name),
                          [](gpointer data, GClosure*) { delete static_cast<QString*>(data); },
                          static_cast<GConnectFlags>(0));
    g_signal_connect_data(e[0], "source-setup", G_CALLBACK(watchRtspSource), new DriftProbePtr(drift),
                          [](gpointer data, GClosure*) { deleteDriftProbe(data); },
                          static_cast<GConnectFlags>(0));
    auto* credentials = new RtspCredentials{
        m_definition.settings.value(QLatin1String(keys::kUsername)).toString().toUtf8(),
        m_password.toUtf8()};
    g_signal_connect_data(e[0], "source-setup", G_CALLBACK(setUpRtspSource), credentials,
                          [](gpointer data, GClosure*) { delete static_cast<RtspCredentials*>(data); },
                          static_cast<GConnectFlags>(0));
    g_signal_connect_data(e[0], "pad-added", G_CALLBACK(linkDecodedStream), new StreamBranches{e[1], e[5], nullptr},
                          [](gpointer data, GClosure*) { delete static_cast<StreamBranches*>(data); },
                          static_cast<GConnectFlags>(0));
    // The URL never carries credentials (validateInputDefinition), so it can be logged.
    qCInfo(lcMedia) << "IP camera input" << m_definition.name << "plays" << url;
    return Pipeline{pipeline, e[4], tail.sink};
}

std::function<void(GstElement*)> GstInputSource::seekTask(qint64 positionMs) const
{
    if (!m_replay) {
        return [positionMs](GstElement* pipeline) {
            gst_element_seek_simple(pipeline, GST_FORMAT_TIME,
                                    static_cast<GstSeekFlags>(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE),
                                    static_cast<gint64>(positionMs) * GST_MSECOND);
        };
    }
    const qint64 start = m_replay->startMs + positionMs;
    const qint64 end = m_replay->endMs;
    const double rate = m_replay->rate > 0.0 ? m_replay->rate : 1.0;
    return [start, end, rate](GstElement* pipeline) {
        gst_element_seek(pipeline, rate, GST_FORMAT_TIME,
                         static_cast<GstSeekFlags>(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE),
                         GST_SEEK_TYPE_SET, static_cast<gint64>(start) * GST_MSECOND,
                         end > 0 ? GST_SEEK_TYPE_SET : GST_SEEK_TYPE_NONE,
                         end > 0 ? static_cast<gint64>(end) * GST_MSECOND : GST_CLOCK_TIME_NONE);
    };
}

void GstInputSource::loadReplay(const inputs::ReplayClip& clip)
{
    if (m_definition.type != InputType::Replay) {
        return;
    }
    m_replay = clip;
    qCInfo(lcMedia).noquote() << "Replay" << m_definition.name << "loads" << QFileInfo(clip.path).fileName()
                              << clip.startMs << "–" << clip.endMs << "ms at" << clip.rate;
    if (m_wantRunning) {
        teardown(false);
        start();
    }
}

void GstInputSource::setPlaybackRate(double rate)
{
    if (!m_replay || rate <= 0.0 || m_replay->rate == rate) {
        return;
    }
    m_replay->rate = rate;
    if (!m_pipeline) {
        return;
    }
    m_bridge->muteAudio = rate != 1.0;
    // Continue from the current position at the new speed.
    const qint64 end = m_replay->endMs;
    auto* pipeline = GST_ELEMENT(gst_object_ref(m_pipeline));
    m_executor.post([pipeline, rate, end]() {
        gint64 position = 0;
        if (gst_element_query_position(pipeline, GST_FORMAT_TIME, &position) && position >= 0) {
            gst_element_seek(pipeline, rate, GST_FORMAT_TIME,
                             static_cast<GstSeekFlags>(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE),
                             GST_SEEK_TYPE_SET, position, end > 0 ? GST_SEEK_TYPE_SET : GST_SEEK_TYPE_NONE,
                             end > 0 ? static_cast<gint64>(end) * GST_MSECOND : GST_CLOCK_TIME_NONE);
        }
        gst_object_unref(pipeline);
    });
}

Result<GstInputSource::Pipeline> GstInputSource::buildRemoteGuest()
{
    if (auto available = webrtcAvailability(); !available) {
        return available.error();
    }
    GstElement* webrtc = makeGuestWebRtc(m_guestServer && m_guestServer->loopbackOnly());
    if (!webrtc) {
        return linkFailure(m_definition.name);
    }
    auto made = makeElements({"queue", "videoconvert", "capsfilter", "appsink", "queue"}, kModule);
    if (!made) {
        gst_object_unref(gst_object_ref_sink(webrtc));
        return made.error();
    }
    auto& e = made.value();
    // As an IP camera: pictures and sound leave at their time, after webrtcbin's jitter
    // buffers; leaky queues drop old data for a late consumer.
    for (GstElement* queue : {e[0], e[4]}) {
        g_object_set(queue, "max-size-buffers", 0u, "max-size-bytes", 0u, "max-size-time", kRtspQueueTime,
                     nullptr);
        gst_util_set_object_arg(G_OBJECT(queue), "leaky", "downstream");
    }
    configureConverter(e[1]);
    configureTail(e[2], e[3], true);

    GstElement* pipeline = gst_pipeline_new(nullptr);
    gst_bin_add_many(GST_BIN(pipeline), webrtc, e[0], e[1], e[2], e[3], e[4], nullptr);
    const AudioTail tail = addAudioTail(GST_BIN(pipeline), true);
    if (!tail.sink || !gst_element_link_many(e[0], e[1], e[2], e[3], nullptr) || !gst_element_link(e[4], tail.first)) {
        gst_object_unref(gst_object_ref_sink(pipeline));
        return linkFailure(m_definition.name);
    }
    auto pictureWatch = std::make_shared<GuestPictureWatch>();
    pictureWatch->name = m_definition.name;
    if (GstPad* pictures = gst_element_get_static_pad(e[0], "sink")) {
        gst_pad_add_probe(pictures, GST_PAD_PROBE_TYPE_BUFFER, &onGuestPicture,
                          new std::shared_ptr<GuestPictureWatch>(pictureWatch), &deleteGuestPictureWatch);
        gst_object_unref(pictures);
    }
    g_signal_connect_data(webrtc, "pad-added", G_CALLBACK(decodeGuestStream),
                          new StreamBranches{e[0], e[4], pictureWatch},
                          [](gpointer data, GClosure*) { delete static_cast<StreamBranches*>(data); },
                          static_cast<GConnectFlags>(0));
    // The guest's sound follows the computer's clock, as an IP camera's: a phone's sample
    // clock runs a little fast or slow, and without this the sound jumped back into step
    // every few seconds ("broke … largest jump 31 ms").
    auto drift = std::make_shared<DriftProbe>();
    drift->label = QStringLiteral("Remote guest");
    drift->name = m_definition.name;
    if (GstPad* soundPad = gst_element_get_static_pad(tail.sink, "sink")) {
        gst_pad_add_probe(soundPad,
                          static_cast<GstPadProbeType>(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM),
                          &onCameraSound, new DriftProbePtr(drift), &deleteDriftProbe);
        gst_object_unref(soundPad);
    }
    // Its packets lost or too late, in the log every 10 s with its sound (as an IP camera's):
    // webrtcbin's RTP manager makes the jitter buffers. Lost sound becomes gap events, filled
    // with silence so the sound keeps its time.
    if (GstElement* rtpBin = gst_bin_get_by_name(GST_BIN(webrtc), "rtpbin")) {
        DriftProbePtr forManager = drift;
        onNewRtpManager(nullptr, rtpBin, &forManager);
        gst_object_unref(rtpBin);
    } else {
        qCWarning(lcMedia) << "Remote guest: no RTP manager in webrtcbin; its packet statistics are not logged";
    }
    // Picture and sound do not wait for each other: a guest whose microphone sends nothing
    // (seen with a phone) still brings its picture, and the other way round.
    g_object_set(e[3], "async", FALSE, nullptr);
    g_object_set(tail.sink, "async", FALSE, nullptr);
    Pipeline built;
    built.pipeline = pipeline;
    built.appSink = e[3];
    built.audioSink = tail.sink;
    built.webrtc = webrtc;
    if (!addGuestReturn(GST_BIN(pipeline), webrtc, built)) {
        gst_object_unref(gst_object_ref_sink(pipeline));
        return linkFailure(m_definition.name);
    }
    return built;
}

namespace {

// The return feed: Program at most this wide and this often, and its bit rates. Small, so
// it leaves room for the guest's own picture on a home or mobile connection.
constexpr int kReturnWidth = 640;
constexpr int kReturnFrameRate = 30;
constexpr int kReturnVideoBitrate = 800'000;
constexpr int kReturnAudioBitrate = 64'000;

// An appsrc for samples from a hub: live, timestamped by its ReturnFeed, old samples dropped.
void configureReturnSource(GstElement* src, guint64 maxBytes)
{
    g_object_set(src, "is-live", TRUE, "do-timestamp", FALSE, "block", FALSE, "max-bytes", maxBytes, nullptr);
    gst_util_set_object_arg(G_OBJECT(src), "format", "time");
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(src), "leaky-type")) {
        gst_util_set_object_arg(G_OBJECT(src), "leaky-type", "downstream");
    }
}

// Feeds a remote guest's return branch (Program or its mix-minus) from a hub. The samples
// keep their own spacing, mapped into this pipeline's running time (as the encoders do):
// they arrive unevenly (several sound blocks at once), and stamped on arrival such blocks
// got almost one time, so the payloader sent Opus packets
// with one RTP timestamp twice and the guest's browser dropped them (broken sound).
struct ReturnFeed {
    ReturnFeed(GstElement* source, const QUuid& id) : src(GST_ELEMENT(gst_object_ref(source))), hubId(id) {}
    ~ReturnFeed()
    {
        if (caps) {
            gst_caps_unref(caps);
        }
        gst_object_unref(src);
    }
    ReturnFeed(const ReturnFeed&) = delete;
    ReturnFeed& operator=(const ReturnFeed&) = delete;

    void push(GstSample* sample)
    {
        GstBuffer* buffer = gst_sample_get_buffer(sample);
        GstCaps* sampleCaps = gst_sample_get_caps(sample);
        if (!buffer || !sampleCaps || !GST_BUFFER_PTS_IS_VALID(buffer)) {
            return;
        }
        GstClock* clock = gst_element_get_clock(src);
        if (!clock) {
            return; // not playing yet
        }
        const GstClockTime now = gst_clock_get_time(clock);
        gst_object_unref(clock);
        const GstClockTime base = gst_element_get_base_time(src);
        if (now < base) {
            return;
        }
        std::lock_guard lock(mutex);
        if (!caps || !gst_caps_is_equal(caps, sampleCaps)) {
            gst_caps_replace(&caps, sampleCaps);
            gst_app_src_set_caps(GST_APP_SRC(src), sampleCaps);
        }
        gint64 duration = GST_BUFFER_DURATION_IS_VALID(buffer) ? static_cast<gint64>(GST_BUFFER_DURATION(buffer)) : 0;
        if (duration <= 0) {
            GstAudioInfo audio;
            GstVideoInfo video;
            if (gst_audio_info_from_caps(&audio, caps) && audio.bpf > 0 && audio.rate > 0) {
                const guint64 frames = gst_buffer_get_size(buffer) / static_cast<guint64>(audio.bpf);
                duration = static_cast<gint64>(gst_util_uint64_scale(frames, GST_SECOND, static_cast<guint64>(audio.rate)));
            } else if (gst_video_info_from_caps(&video, caps) && video.fps_n > 0) {
                duration = static_cast<gint64>(gst_util_uint64_scale(GST_SECOND, static_cast<guint64>(video.fps_d),
                                                                     static_cast<guint64>(video.fps_n)));
            }
        }
        const auto mapped = mapper.map(static_cast<gint64>(GST_BUFFER_PTS(buffer)), static_cast<gint64>(now - base),
                                       duration);
        if (!mapped) {
            return;
        }
        GstBuffer* copy = gst_buffer_copy(buffer); // shares the memory
        GST_BUFFER_PTS(copy) = static_cast<GstClockTime>(*mapped);
        GST_BUFFER_DTS(copy) = GST_CLOCK_TIME_NONE;
        GST_BUFFER_DURATION(copy) = duration > 0 ? static_cast<GstClockTime>(duration) : GST_CLOCK_TIME_NONE;
        gst_app_src_push_buffer(GST_APP_SRC(src), copy);
    }

    GstElement* src;
    const QUuid hubId;
    std::mutex mutex;
    GstCaps* caps = nullptr;
    output::TimestampMapper mapper;
};

// The caps of a return stream, with its payloader's SSRC: webrtcbin writes it into the
// answer. Without it, a guest that asks for lost packets again (NACK, with retransmission:
// every browser) got "a=ssrc-group:FID 0 <rtx>" and Chrome waited for SSRC 0 and dropped
// the picture.
GstCaps* rtpCaps(const char* media, const char* encoding, int payload, int clockRate, GstElement* payloader)
{
    guint ssrc = 0;
    while (ssrc == 0) {
        ssrc = QRandomGenerator::global()->generate();
    }
    g_object_set(payloader, "ssrc", ssrc, nullptr);
    return gst_caps_new_simple("application/x-rtp", "media", G_TYPE_STRING, media, "encoding-name", G_TYPE_STRING,
                               encoding, "payload", G_TYPE_INT, payload, "clock-rate", G_TYPE_INT, clockRate, "ssrc",
                               G_TYPE_UINT, ssrc, nullptr);
}

} // namespace

// Program back to the guest: appsrc ! queue ! videoscale ! videorate ! videoconvert ! caps
// (640 wide) ! vp8enc ! rtpvp8pay ! caps ! webrtcbin; its mix-minus: appsrc ! queue !
// audioconvert ! audioresample ! opusenc ! rtpopuspay ! caps ! webrtcbin. Each on the
// payload type of the guest's offer, so the answer sends it (sendrecv); a guest whose
// offer does not take it (the page of an older version) gets nothing back.
bool GstInputSource::addGuestReturn(GstBin* bin, GstElement* webrtc, Pipeline& built)
{
    const guest::GuestOfferMedia offer = guest::readGuestOffer(m_guestOffer);
    if (offer.sendsVideoBack()) {
        auto made = makeElements({"appsrc", "queue", "videoscale", "videorate", "videoconvert", "capsfilter", "vp8enc",
                                  "rtpvp8pay", "capsfilter"},
                                 kModule);
        if (!made) {
            qCWarning(lcGuest).noquote() << made.error().description;
            return false;
        }
        auto& e = made.value();
        configureReturnSource(e[0], 2 * 1920 * 1080 * 3 / 2);
        g_object_set(e[1], "max-size-buffers", 2u, "max-size-bytes", 0u, "max-size-time", static_cast<guint64>(0),
                     nullptr);
        gst_util_set_object_arg(G_OBJECT(e[1]), "leaky", "downstream");
        g_object_set(e[3], "drop-only", TRUE, "max-rate", kReturnFrameRate, nullptr);
        configureConverter(e[4]);
        GstCaps* caps = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "I420", "width", G_TYPE_INT,
                                            kReturnWidth, "pixel-aspect-ratio", GST_TYPE_FRACTION, 1, 1, nullptr);
        g_object_set(e[5], "caps", caps, nullptr);
        gst_caps_unref(caps);
        g_object_set(e[6], "deadline", static_cast<gint64>(1), "cpu-used", 8, "target-bitrate", kReturnVideoBitrate,
                     "keyframe-max-dist", 2 * kReturnFrameRate, nullptr);
        gst_util_set_object_arg(G_OBJECT(e[6]), "end-usage", "cbr");
        caps = rtpCaps("video", "VP8", offer.videoPayload, 90000, e[7]);
        g_object_set(e[8], "caps", caps, nullptr);
        gst_caps_unref(caps);
        for (GstElement* element : e) {
            gst_bin_add(bin, element);
        }
        if (!gst_element_link_many(e[0], e[1], e[2], e[3], e[4], e[5], e[6], e[7], e[8], webrtc, nullptr)) {
            return false;
        }
        built.returnVideoSrc = e[0];
    }
    if (offer.sendsAudioBack()) {
        auto made = makeElements({"appsrc", "queue", "audioconvert", "audioresample", "opusenc", "rtpopuspay",
                                  "capsfilter"},
                                 kModule);
        if (!made) {
            qCWarning(lcGuest).noquote() << made.error().description;
            return false;
        }
        auto& e = made.value();
        configureReturnSource(e[0], static_cast<guint64>(48000 * 2 * sizeof(float)) / 2);
        g_object_set(e[1], "max-size-buffers", 0u, "max-size-bytes", 0u, "max-size-time",
                     static_cast<guint64>(200 * GST_MSECOND), nullptr);
        gst_util_set_object_arg(G_OBJECT(e[1]), "leaky", "downstream");
        // Timestamps counted from the samples (no jitter of the input's into the RTP times).
        g_object_set(e[4], "bitrate", kReturnAudioBitrate, "perfect-timestamp", TRUE, nullptr);
        GstCaps* caps = rtpCaps("audio", "OPUS", offer.audioPayload, 48000, e[5]);
        g_object_set(e[6], "caps", caps, nullptr);
        gst_caps_unref(caps);
        for (GstElement* element : e) {
            gst_bin_add(bin, element);
        }
        if (!gst_element_link_many(e[0], e[1], e[2], e[3], e[4], e[5], e[6], webrtc, nullptr)) {
            return false;
        }
        built.returnAudioSrc = e[0];
    }
    return true;
}

void GstInputSource::followGuestReturn(const Pipeline& built)
{
    stopGuestReturn();
    if (built.returnVideoSrc && m_sampleHub) {
        auto feed = std::make_shared<ReturnFeed>(built.returnVideoSrc, GstProgramOutput::programId());
        m_returnVideoConsumer = m_sampleHub->addConsumer([feed](const QUuid& id, GstSample* sample) {
            if (id == feed->hubId) {
                feed->push(sample);
            }
        });
    }
    if (built.returnAudioSrc && m_audioHub) {
        auto feed = std::make_shared<ReturnFeed>(built.returnAudioSrc, application::mixMinusHubId(inputId()));
        m_returnAudioConsumer = m_audioHub->addConsumer([feed](const QUuid& id, GstSample* sample) {
            if (id == feed->hubId) {
                feed->push(sample);
            }
        });
    }
}

void GstInputSource::stopGuestReturn()
{
    if (m_returnVideoConsumer != 0 && m_sampleHub) {
        m_sampleHub->removeConsumer(m_returnVideoConsumer); // no push runs after this
    }
    if (m_returnAudioConsumer != 0 && m_audioHub) {
        m_audioHub->removeConsumer(m_returnAudioConsumer);
    }
    m_returnVideoConsumer = 0;
    m_returnAudioConsumer = 0;
}

void GstInputSource::waitForGuest()
{
    if (auto available = webrtcAvailability(); !available) {
        setStatus(inputs::InputStatus::Error, available.error().userMessage());
        return;
    }
    if (!m_guestServer) {
        setStatus(inputs::InputStatus::Error, tr("Remote guests cannot join here: there is no guest server."));
        return;
    }
    const QString token = m_definition.settings.value(QLatin1String(keys::kGuestToken)).toString();
    if (m_guestToken != token) {
        unregisterGuest();
        if (auto added = m_guestServer->addGuest(token, this); !added) {
            qCWarning(lcGuest).noquote() << "Remote guest input" << m_definition.name << ":"
                                         << added.error().description;
            setStatus(inputs::InputStatus::Error, added.error().userMessage());
            return;
        }
        m_guestToken = token;
        qCInfo(lcGuest).noquote() << "Remote guest input" << m_definition.name << "waits for its guest ("
                                  << guest::guestTokenForLog(token) << ")";
    }
    setStatus(inputs::InputStatus::Disconnected,
              tr("Waiting for the guest. Send them the guest link (input menu › Guest Link)."));
}

void GstInputSource::unregisterGuest()
{
    if (m_guestServer && !m_guestToken.isEmpty()) {
        m_guestServer->removeGuest(m_guestToken, this);
    }
    m_guestToken.clear();
}

void GstInputSource::offerFromGuest(const QString& sdp, const QString& guestName, AnswerCallback done)
{
    if (!m_wantRunning) {
        done(makeError(ErrorCode::NotFound, kModule, tr("The host has switched this guest input off.")));
        return;
    }
    if (!m_guestSession.isEmpty()) {
        endGuestCall(tr("the guest joined again"));
    }
    m_guestOffer = sdp.toUtf8();
    m_guestName = guestName.trimmed();
    m_guestSession = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_guestAnswer = std::move(done);
    // The guest's name is not logged: it is what a person typed.
    qCInfo(lcGuest).noquote() << "A guest joins remote guest input" << m_definition.name;
    start();
    if (!m_pipeline) {
        // Could not be built: the input shows why (Error); the guest's page is told too.
        if (auto answer = std::exchange(m_guestAnswer, {})) {
            answer(makeError(ErrorCode::InvalidData, kModule, statusMessage()));
        }
        m_guestSession.clear();
        m_guestOffer.clear();
        m_guestName.clear();
    }
}

void GstInputSource::answerGuest()
{
    auto* webrtc = GST_ELEMENT(gst_object_ref(m_webrtc));
    const BridgePtr bridge = m_bridge;
    const QByteArray offer = m_guestOffer;
    const QString session = m_guestSession;
    m_executor.post([bridge, webrtc, offer, session]() {
        auto answer = answerGuestOffer(webrtc, offer, kGuestGatherMs);
        gst_object_unref(webrtc);
        std::lock_guard lock(bridge->mutex);
        if (!bridge->owner) {
            return; // the call ended meanwhile
        }
        QMetaObject::invokeMethod(
            bridge->owner,
            [bridge, session, answer = std::move(answer)]() {
                GstInputSource* owner = nullptr;
                {
                    std::lock_guard innerLock(bridge->mutex);
                    owner = bridge->owner;
                }
                if (!owner || owner->m_guestSession != session) {
                    return;
                }
                AnswerCallback done = std::exchange(owner->m_guestAnswer, {});
                if (!answer) {
                    qCWarning(lcGuest).noquote() << "Remote guest input" << owner->m_definition.name << ":"
                                                 << answer.error().description;
                    if (done) {
                        done(answer.error());
                    }
                    owner->endGuestCall(answer.error().description);
                    return;
                }
                owner->checkGuestAnswer(answer.value());
                if (done) {
                    const application::GuestVideo video = application::guestVideo(owner->m_definition);
                    done(Answer{answer.value(), session, video.height, video.maxBitrate});
                }
            },
            Qt::QueuedConnection);
    });
}

void GstInputSource::checkGuestAnswer(const QString& answerSdp) const
{
    // A return stream the offer takes but the answer does not send (GStreamer did not put
    // its branch on the offer's section): the guest gets no Program or no mix-minus.
    const guest::GuestOfferMedia offer = guest::readGuestOffer(m_guestOffer);
    const guest::GuestAnswerMedia answer = guest::readGuestAnswer(answerSdp.toUtf8());
    if (offer.sendsVideoBack() && !answer.sendsVideo) {
        qCWarning(lcGuest).noquote() << "Remote guest input" << m_definition.name
                                     << ": the answer does not send Program back to the guest";
    }
    if (offer.sendsAudioBack() && !answer.sendsAudio) {
        qCWarning(lcGuest).noquote() << "Remote guest input" << m_definition.name
                                     << ": the answer does not send the mix-minus back to the guest";
    }
}

void GstInputSource::onGuestConnection(int state)
{
    switch (static_cast<GuestConnection>(state)) {
    case GuestConnection::Connected:
        m_guestLostTimer.stop();
        if (!m_guestConnected) {
            qCInfo(lcGuest).noquote() << "The guest of" << m_definition.name << "is connected";
        }
        m_guestConnected = true;
        return;
    case GuestConnection::Disconnected:
        // ICE may find its way again (a phone between networks): the call waits a while.
        if (m_guestConnected && !m_guestLostTimer.isActive()) {
            qCInfo(lcGuest).noquote() << "The guest of" << m_definition.name << "lost the connection; waiting"
                                      << kGuestLostMs / 1000 << "s";
            m_guestLostTimer.start();
        }
        return;
    case GuestConnection::Failed:
        endGuestCall(m_guestConnected ? tr("the connection was lost")
                                      : tr("no connection could be made (are the guest and this computer on the same network?)"));
        return;
    case GuestConnection::New:
    case GuestConnection::Connecting:
    case GuestConnection::Closed:
        return;
    }
}

void GstInputSource::endGuestCall(const QString& reason)
{
    const bool hadCall = !m_guestSession.isEmpty();
    if (hadCall) {
        qCInfo(lcGuest).noquote() << "The guest call of" << m_definition.name << "ended:" << reason;
    }
    if (auto answer = std::exchange(m_guestAnswer, {})) {
        answer(makeError(ErrorCode::NotFound, kModule, tr("The call ended: %1.").arg(reason)));
    }
    m_guestSession.clear();
    m_guestOffer.clear();
    m_guestName.clear();
    teardown(false);
    if (m_wantRunning) {
        waitForGuest();
    }
}

void GstInputSource::disconnectGuest()
{
    if (m_definition.type == InputType::RemoteGuest && !m_guestSession.isEmpty()) {
        endGuestCall(tr("disconnected by the host"));
    }
}

bool GstInputSource::guestSessionLive(const QString& session) const
{
    return !session.isEmpty() && session == m_guestSession;
}

bool GstInputSource::guestCallActive() const
{
    return !m_guestSession.isEmpty();
}

void GstInputSource::guestLeft(const QString& session)
{
    if (guestSessionLive(session)) {
        endGuestCall(tr("the guest left"));
    }
}

QString GstInputSource::guestName() const
{
    return m_guestName;
}

} // namespace fusion::media
