#include "gstreamer/gst_output_sink.h"

#include "core/logging.h"
#include "gstreamer/gst_audio_engine.h"
#include "gstreamer/gst_ndi.h"
#include "gstreamer/gst_program_output.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/gst_utils.h"
#include "output/timestamp_mapper.h"

#include <gst/app/gstappsrc.h>
#include <gst/audio/audio.h>
#include <gst/gst.h>

#include <QMetaObject>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <vector>

namespace fusion::media {

using application::VideoEncoderChoice;
using core::ErrorCode;
using core::makeError;
using core::Result;
using output::Container;
using output::SinkState;

namespace {

constexpr auto kModule = "media.output";
constexpr auto kStateChangeFailed = "fusion-state-change-failed";
// Program frames waiting in the video appsrc before new ones are dropped (about 1 s).
constexpr guint64 kMaxQueuedVideoFrames = 60;
constexpr guint64 kAudioMixerLatencyNs = 60 * GST_MSECOND;
constexpr guint64 kMuxerLatencyNs = 100 * GST_MSECOND;

// Hardware H.264 encoders, in order of preference. Only installed ones are used; plugins
// register most of them only when a usable device exists.
constexpr const char* kHardwareEncoders[] = {
    "vtenc_h264_hw", // macOS VideoToolbox
    "nvh264enc",     // NVIDIA NVENC
    "qsvh264enc",    // Intel Quick Sync
    "amfh264enc",    // AMD AMF
    "vah264enc",     // VA-API (Linux)
    "vaapih264enc",  // VA-API, older plugin
    "mfh264enc",     // Windows Media Foundation
};
constexpr auto kSoftwareEncoder = "x264enc";
constexpr const char* kAacEncoders[] = {"avenc_aac", "fdkaacenc", "voaacenc"};

bool hasFactory(const char* name)
{
    GstElementFactory* factory = gst_element_factory_find(name);
    if (!factory) {
        return false;
    }
    gst_object_unref(factory);
    return true;
}

// Sets a property from its string form if the element has it (types differ between
// encoders: guint, gint, enums).
void setIfPresent(GstElement* element, const char* name, const QString& value)
{
    if (hasProperty(element, name)) {
        gst_util_set_object_arg(G_OBJECT(element), name, value.toUtf8().constData());
    }
}

void configureVideoEncoder(GstElement* encoder, const QString& factory,
                           const output::OutputConfig& config)
{
    for (const auto& [name, value] : videoEncoderSettings(factory, config)) {
        setIfPresent(encoder, name.toUtf8().constData(), value);
    }
}

Result<QString> selectAacEncoder()
{
    for (const char* name : kAacEncoders) {
        if (hasFactory(name)) {
            return QString::fromLatin1(name);
        }
    }
    return missingElement("avenc_aac", kModule);
}

const char* muxerFor(Container container)
{
    switch (container) {
    case Container::Flv:
        return "flvmux";
    case Container::MpegTs:
        return "mpegtsmux";
    case Container::Matroska:
        return "matroskamux";
    case Container::Mp4:
        return "mp4mux";
    case Container::SegmentedTs:
        return "mpegtsmux";
    case Container::Ndi:
        return "ndisinkcombiner";
    }
    return "matroskamux";
}

const char* sinkFor(Container container)
{
    switch (container) {
    case Container::Flv:
        return "rtmp2sink";
    case Container::MpegTs:
        return "srtsink";
    case Container::Matroska:
    case Container::Mp4:
    case Container::SegmentedTs:
        return "filesink";
    case Container::Ndi:
        return "ndisink";
    }
    return "filesink";
}

// Running time of the pipeline now, or -1 before it has a clock.
gint64 runningTime(GstElement* pipeline)
{
    GstClock* clock = gst_element_get_clock(pipeline);
    if (!clock) {
        return -1;
    }
    const GstClockTime now = gst_clock_get_time(clock);
    gst_object_unref(clock);
    const GstClockTime base = gst_element_get_base_time(pipeline);
    return now >= base ? static_cast<gint64>(now - base) : -1;
}

} // namespace

std::vector<std::pair<QString, QString>> videoEncoderSettings(const QString& factory,
                                                              const output::OutputConfig& config)
{
    const double fps = std::max(1.0, config.video.frameRate.toDouble());
    const int keyframeFrames = std::max(1, static_cast<int>(std::lround(fps * config.keyframeIntervalSec)));
    const QString kbps = QString::number(config.videoBitrateKbps);
    const QString gop = QString::number(keyframeFrames);
    // Streaming services expect a steady bitrate; with an average one a still picture is
    // sent at a tenth of it (YouTube warns). Files keep the average: smaller for still parts.
    const bool streaming =
        config.container == output::Container::Flv || config.container == output::Container::MpegTs;

    if (factory == QLatin1String(kSoftwareEncoder)) {
        return {{QStringLiteral("bitrate"), kbps},
                {QStringLiteral("tune"), QStringLiteral("zerolatency")},
                {QStringLiteral("speed-preset"), QStringLiteral("veryfast")},
                {QStringLiteral("key-int-max"), gop}};
    }
    if (factory.startsWith(QLatin1String("vtenc"))) {
        std::vector<std::pair<QString, QString>> settings{
            {QStringLiteral("bitrate"), kbps},
            {QStringLiteral("realtime"), QStringLiteral("true")},
            {QStringLiteral("allow-frame-reordering"), QStringLiteral("false")},
            {QStringLiteral("max-keyframe-interval"), gop},
            {QStringLiteral("max-keyframe-interval-duration"),
             QString::number(static_cast<qulonglong>(config.keyframeIntervalSec) * GST_SECOND)}};
        if (streaming) {
            settings.emplace_back(QStringLiteral("rate-control"), QStringLiteral("cbr"));
        }
        return settings;
    }
    // Other hardware encoders share these property names (where present).
    return {{QStringLiteral("bitrate"), kbps},          {QStringLiteral("gop-size"), gop},
            {QStringLiteral("key-int-max"), gop},       {QStringLiteral("rc-mode"), QStringLiteral("cbr")},
            {QStringLiteral("b-frames"), QStringLiteral("0")}, {QStringLiteral("bframes"), QStringLiteral("0")}};
}

struct GstOutputSink::Shared {
    std::mutex mutex;
    GstOutputSink* owner = nullptr; // cleared on teardown; guarded by mutex
    GstElement* pipeline = nullptr; // owned reference
    GstElement* videoSrc = nullptr; // owned reference
    GstElement* audioSrc = nullptr; // owned reference
    GstElement* silence = nullptr;  // owned reference
    std::atomic<bool> accepting{false};
    std::atomic<bool> firstBytesSeen{false};
    std::atomic<std::uint64_t> bytes{0};
    std::atomic<std::uint64_t> frames{0};
    std::atomic<std::uint64_t> dropped{0};
    guint64 frameDurationNs = 0;
    QString name; // of the output, for the log
    QUuid videoSourceId; // samples taken from the video hub
    QUuid audioSourceId; // from the audio hub; null: silence only
    // Running time at which stop() ends the mixed audio (-1 while running).
    std::atomic<gint64> audioEndNs{-1};
    std::atomic<bool> audioEnded{false};

    // Serializes caps changes and pushes per stream.
    std::mutex videoMutex;
    output::TimestampMapper videoMap;
    GstCaps* videoCaps = nullptr;
    std::mutex audioMutex;
    output::TimestampMapper audioMap;
    GstCaps* audioCaps = nullptr;

    // End of stream reached the sink (file or connection finished).
    std::mutex eosMutex;
    std::condition_variable eosCondition;
    bool eos = false;

    Shared() = default;
    Shared(const Shared&) = delete;
    Shared& operator=(const Shared&) = delete;
    ~Shared()
    {
        for (GstElement* element : {videoSrc, audioSrc, silence, pipeline}) {
            if (element) {
                gst_object_unref(element);
            }
        }
        for (GstCaps* caps : {videoCaps, audioCaps}) {
            if (caps) {
                gst_caps_unref(caps);
            }
        }
    }
};

namespace {

using SharedPtr = std::shared_ptr<GstOutputSink::Shared>;
// The pipeline's bus handler and pad probes hold the shared state weakly: Shared holds the
// pipeline, so a strong reference from the pipeline back to it would keep both alive for
// ever (every stopped output leaked its pipeline; on Windows an SRT socket left open
// crashed the process on exit).
using WeakSharedPtr = std::weak_ptr<GstOutputSink::Shared>;

void deleteWeakSharedNotify(gpointer data)
{
    delete static_cast<WeakSharedPtr*>(data);
}

SharedPtr lockShared(gpointer data)
{
    return static_cast<WeakSharedPtr*>(data)->lock();
}

// Pushes a producer sample into an appsrc with a mapped timestamp. Runs on the producer's
// streaming thread.
void pushSample(const SharedPtr& shared, GstSample* sample, bool video)
{
    if (!shared->accepting.load()) {
        return;
    }
    GstBuffer* input = gst_sample_get_buffer(sample);
    GstCaps* caps = gst_sample_get_caps(sample);
    if (!input || !caps || !GST_BUFFER_PTS_IS_VALID(input)) {
        return;
    }
    const gint64 now = runningTime(shared->pipeline);
    if (now < 0) {
        return;
    }
    GstElement* appSrc = video ? shared->videoSrc : shared->audioSrc;
    std::lock_guard lock(video ? shared->videoMutex : shared->audioMutex);
    GstCaps*& currentCaps = video ? shared->videoCaps : shared->audioCaps;

    if (video && gst_app_src_get_current_level_buffers(GST_APP_SRC(appSrc)) >= kMaxQueuedVideoFrames) {
        shared->dropped.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    gint64 duration = GST_BUFFER_DURATION_IS_VALID(input) ? static_cast<gint64>(GST_BUFFER_DURATION(input)) : 0;
    if (duration <= 0) {
        if (video) {
            duration = static_cast<gint64>(shared->frameDurationNs);
        } else {
            GstAudioInfo info;
            if (gst_audio_info_from_caps(&info, caps) && info.bpf > 0 && info.rate > 0) {
                const guint64 frames = gst_buffer_get_size(input) / static_cast<guint64>(info.bpf);
                duration = static_cast<gint64>(gst_util_uint64_scale(frames, GST_SECOND, static_cast<guint64>(info.rate)));
            }
        }
    }
    output::TimestampMapper& mapper = video ? shared->videoMap : shared->audioMap;
    const int reanchors = mapper.reanchorCount();
    const int moves = reanchors + mapper.resyncCount();
    const gint64 before = mapper.offset();
    const auto mapped = mapper.map(static_cast<gint64>(GST_BUFFER_PTS(input)), now, duration);
    // Logged: the first moves of the timing. A restarted source (the audio engine rebuilt
    // for another output device) begins its timestamps again: the change of the offset is
    // then the time since its last start, not a move of the output, which goes on from the
    // buffer's arrival.
    if (mapper.reanchorCount() + mapper.resyncCount() != moves && moves < 50) {
        const char* stream = video ? "video" : "audio";
        if (mapper.reanchorCount() != reanchors) {
            qCInfo(lcOutput).noquote() << "Output" << shared->name << stream
                                       << "source started again; timing goes on from its arrival";
        } else {
            qCInfo(lcOutput).noquote() << "Output" << shared->name << stream << "timing moved by"
                                       << (mapper.offset() - before) / 1000000 << "ms";
        }
    }
    if (!mapped) {
        return;
    }

    if (!currentCaps || !gst_caps_is_equal(currentCaps, caps)) {
        gst_caps_replace(&currentCaps, caps);
        gst_app_src_set_caps(GST_APP_SRC(appSrc), caps);
    }
    GstBuffer* buffer = gst_buffer_copy(input); // shares the memory
    GST_BUFFER_PTS(buffer) = static_cast<GstClockTime>(*mapped);
    GST_BUFFER_DTS(buffer) = GST_CLOCK_TIME_NONE;
    GST_BUFFER_DURATION(buffer) = duration > 0 ? static_cast<GstClockTime>(duration) : GST_CLOCK_TIME_NONE;
    if (gst_app_src_push_buffer(GST_APP_SRC(appSrc), buffer) == GST_FLOW_OK && video) {
        shared->frames.fetch_add(1, std::memory_order_relaxed);
    }
}

// Counts the bytes that reach the sink; the first ones mean the output is running.
GstPadProbeReturn countBytes(GstPad*, GstPadProbeInfo* info, gpointer data)
{
    const SharedPtr shared = lockShared(data);
    if (!shared) {
        return GST_PAD_PROBE_OK;
    }
    std::uint64_t size = 0;
    if (GST_PAD_PROBE_INFO_TYPE(info) & GST_PAD_PROBE_TYPE_BUFFER) {
        size = gst_buffer_get_size(GST_PAD_PROBE_INFO_BUFFER(info));
    } else if (GST_PAD_PROBE_INFO_TYPE(info) & GST_PAD_PROBE_TYPE_BUFFER_LIST) {
        size = gst_buffer_list_calculate_size(GST_PAD_PROBE_INFO_BUFFER_LIST(info));
    }
    shared->bytes.fetch_add(size, std::memory_order_relaxed);
    if (size > 0 && !shared->firstBytesSeen.exchange(true)) {
        std::lock_guard lock(shared->mutex);
        if (shared->owner) {
            QMetaObject::invokeMethod(
                shared->owner,
                [shared]() {
                    GstOutputSink* owner = nullptr;
                    {
                        std::lock_guard innerLock(shared->mutex);
                        owner = shared->owner;
                    }
                    if (owner) {
                        owner->handleFirstBytes();
                    }
                },
                Qt::QueuedConnection);
        }
    }
    return GST_PAD_PROBE_OK;
}

// GStreamer 1.24's audiomixer with force-live does not forward end-of-stream once all its
// inputs have ended: it keeps producing silence as fast as it can, so the file never
// finishes. After stop(), this probe on the mixer output ends the audio itself at the stop
// time. Newer versions forward the mixer's own end-of-stream first, which also works.
GstPadProbeReturn endMixedAudio(GstPad* pad, GstPadProbeInfo* info, gpointer data)
{
    const SharedPtr shared = lockShared(data);
    if (!shared) {
        return GST_PAD_PROBE_OK;
    }
    const gint64 end = shared->audioEndNs.load();
    if (end < 0) {
        return GST_PAD_PROBE_OK;
    }
    if (shared->audioEnded.load()) {
        return GST_PAD_PROBE_DROP;
    }
    GstBuffer* buffer = GST_PAD_PROBE_INFO_BUFFER(info);
    if (buffer && GST_BUFFER_PTS_IS_VALID(buffer)) {
        guint64 runningTime = GST_BUFFER_PTS(buffer);
        if (GstEvent* event = gst_pad_get_sticky_event(pad, GST_EVENT_SEGMENT, 0)) {
            const GstSegment* segment = nullptr;
            gst_event_parse_segment(event, &segment);
            const guint64 mapped = gst_segment_to_running_time(segment, GST_FORMAT_TIME, runningTime);
            if (GST_CLOCK_TIME_IS_VALID(mapped)) {
                runningTime = mapped;
            }
            gst_event_unref(event);
        }
        if (static_cast<gint64>(runningTime) < end) {
            return GST_PAD_PROBE_OK;
        }
    }
    shared->audioEnded.store(true);
    if (GstPad* peer = gst_pad_get_peer(pad)) {
        gst_pad_send_event(peer, gst_event_new_eos());
        gst_object_unref(peer);
    }
    return GST_PAD_PROBE_DROP;
}

GstBusSyncReply onBusMessage(GstBus*, GstMessage* message, gpointer data)
{
    const SharedPtr shared = lockShared(data);
    if (!shared) {
        return dropBusMessage(message);
    }
    switch (GST_MESSAGE_TYPE(message)) {
    case GST_MESSAGE_EOS: {
        std::lock_guard lock(shared->eosMutex);
        shared->eos = true;
        shared->eosCondition.notify_all();
        break;
    }
    case GST_MESSAGE_ERROR:
    case GST_MESSAGE_APPLICATION:
        break;
    case GST_MESSAGE_ELEMENT:
        if (!gst_message_has_name(message, "splitmuxsink-fragment-opened")) {
            return dropBusMessage(message);
        }
        break;
    case GST_MESSAGE_WARNING: {
        GError* error = nullptr;
        gst_message_parse_warning(message, &error, nullptr);
        // The message may contain the target URL; the log handler redacts stream keys.
        qCWarning(lcOutput).noquote() << "GStreamer warning from output"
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
                GstOutputSink* owner = nullptr;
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
                     QStringLiteral("Could not build the output pipeline."));
}

// Links the elements in order; returns false if a link fails.
bool linkChain(const std::vector<GstElement*>& chain)
{
    for (std::size_t i = 1; i < chain.size(); ++i) {
        if (!gst_element_link(chain[i - 1], chain[i])) {
            return false;
        }
    }
    return true;
}

struct Built {
    GstElement* pipeline = nullptr; // floating
    GstElement* videoSrc = nullptr;
    GstElement* audioSrc = nullptr;
    GstElement* silence = nullptr;
    GstElement* sink = nullptr;
    GstElement* mixer = nullptr;
};

Result<Built> buildPipeline(const output::OutputConfig& config, const QString& videoEncoder,
                            const QString& audioEncoder)
{
    GstElement* pipeline = gst_pipeline_new("fusion-output");
    const auto fail = [pipeline](core::Error error) -> Result<Built> {
        gst_object_unref(gst_object_ref_sink(pipeline));
        return error;
    };
    const auto make = [](const char* factory) { return gst_element_factory_make(factory, nullptr); };

    // Video branch.
    auto video = makeElements({"appsrc", "queue", "videoconvert", "videoscale", "capsfilter",
                               "h264parse", "queue"},
                              kModule);
    if (!video) {
        return fail(video.error());
    }
    GstElement* encoder = make(videoEncoder.toLatin1().constData());
    if (!encoder) {
        for (GstElement* element : video.value()) {
            gst_object_unref(gst_object_ref_sink(element));
        }
        return fail(missingElement(videoEncoder.toLatin1().constData(), kModule));
    }
    auto& v = video.value();
    v.insert(v.begin() + 5, encoder); // appsrc queue convert scale caps ENCODER parse queue

    // Audio branch.
    GstElement* mixer = makeLiveAggregator("audiomixer");
    auto audio = makeElements({"appsrc", "audioconvert", "audioresample", "capsfilter",
                               "audiotestsrc", "capsfilter", "audioconvert", "queue"},
                              kModule);
    GstElement* aac = make(audioEncoder.toLatin1().constData());
    GstElement* aacParse = make("aacparse");
    GstElement* muxer = make(muxerFor(config.container));
    GstElement* sink = make(sinkFor(config.container));
    if (!mixer || !audio || !aac || !aacParse || !muxer || !sink) {
        for (GstElement* element : v) {
            gst_object_unref(gst_object_ref_sink(element));
        }
        if (audio) {
            for (GstElement* element : audio.value()) {
                gst_object_unref(gst_object_ref_sink(element));
            }
        }
        for (GstElement* element : {mixer, aac, aacParse, muxer, sink}) {
            if (element) {
                gst_object_unref(gst_object_ref_sink(element));
            }
        }
        if (!mixer) {
            return fail(missingElement("audiomixer", kModule));
        }
        if (!audio) {
            return fail(audio.error());
        }
        if (!aac) {
            return fail(missingElement(audioEncoder.toLatin1().constData(), kModule));
        }
        if (!aacParse) {
            return fail(missingElement("aacparse", kModule));
        }
        if (!muxer) {
            return fail(missingElement(muxerFor(config.container), kModule));
        }
        return fail(missingElement(sinkFor(config.container), kModule));
    }
    auto& a = audio.value();

    // --- Video settings.
    for (GstElement* src : {v[0], a[0]}) {
        // An explicit min-latency makes appsrc answer latency queries with an unbounded
        // maximum (see configureLiveAppSrc); the default (max 0) breaks live aggregation.
        g_object_set(src, "is-live", TRUE, "format", GST_FORMAT_TIME, "do-timestamp", FALSE,
                     "block", FALSE, "max-bytes", static_cast<guint64>(0), "min-latency",
                     static_cast<gint64>(0), "max-latency", static_cast<gint64>(-1), nullptr);
    }
    g_object_set(v[1], "max-size-buffers", 0u, "max-size-bytes", 0u, "max-size-time",
                 static_cast<guint64>(2 * GST_SECOND), nullptr);
    configureConverter(v[2]);
    g_object_set(v[3], "add-borders", TRUE, nullptr);
    setCaps(v[4], formatCaps(config.video, false));
    configureVideoEncoder(encoder, videoEncoder, config);
    // SPS/PPS before every keyframe, so viewers can join an SRT/RTMP stream at any time.
    g_object_set(v[6], "config-interval", -1, nullptr);
    g_object_set(v[7], "max-size-buffers", 0u, "max-size-bytes", 0u, "max-size-time",
                 static_cast<guint64>(2 * GST_SECOND), nullptr);

    // --- Audio settings: the appsrc and the silent source feed a live mixer.
    GstCaps* mixCaps = gst_caps_new_simple("audio/x-raw", "format", G_TYPE_STRING, GST_AUDIO_NE(F32),
                                           "layout", G_TYPE_STRING, "interleaved", "rate",
                                           G_TYPE_INT, config.audioSampleRate, "channels",
                                           G_TYPE_INT, 2, nullptr);
    setCaps(a[3], gst_caps_copy(mixCaps));
    g_object_set(a[4], "is-live", TRUE, "samplesperbuffer", config.audioSampleRate / 100, nullptr);
    gst_util_set_object_arg(G_OBJECT(a[4]), "wave", "silence");
    setCaps(a[5], mixCaps);
    g_object_set(mixer, "latency", static_cast<guint64>(kAudioMixerLatencyNs), nullptr);
    setIfPresent(aac, "bitrate", QString::number(config.audioBitrateKbps * 1000));

    // --- Muxer and sink.
    if (hasProperty(muxer, "latency")) {
        g_object_set(muxer, "latency", static_cast<guint64>(kMuxerLatencyNs), nullptr);
    }
    const QByteArray target = config.target.toUtf8();
    switch (config.container) {
    case Container::Flv:
        g_object_set(muxer, "streamable", TRUE, nullptr);
        g_object_set(sink, "location", target.constData(), nullptr);
        break;
    case Container::MpegTs:
        setIfPresent(muxer, "alignment", QStringLiteral("7"));
        g_object_set(sink, "uri", target.constData(), nullptr);
        setIfPresent(sink, "wait-for-connection", QStringLiteral("false"));
        break;
    case Container::Matroska:
    case Container::Mp4:
        g_object_set(sink, "location", target.constData(), nullptr);
        break;
    case Container::SegmentedTs:
    case Container::Ndi: // built by buildNdiPipeline
        break; // the splitmuxsink below writes the files
    }
    setIfPresent(sink, "sync", QStringLiteral("false"));
    setIfPresent(sink, "async", QStringLiteral("false"));

    // Add everything first, so a failed link leaves nothing outside the pipeline.
    for (GstElement* element : v) {
        gst_bin_add(GST_BIN(pipeline), element);
    }
    for (GstElement* element : a) {
        gst_bin_add(GST_BIN(pipeline), element);
    }
    if (config.container == Container::SegmentedTs) {
        // splitmuxsink owns the muxer and the file sink and starts a new file at a keyframe
        // every segmentSeconds, keeping maxSegments files. The muxer is not reset between
        // files, so consecutive segments are parts of one MPEG-TS stream.
        GstElement* split = make("splitmuxsink");
        if (!split) {
            for (GstElement* element : {mixer, aac, aacParse, muxer, sink}) {
                gst_object_unref(gst_object_ref_sink(element));
            }
            return fail(makeError(ErrorCode::NotFound, kModule,
                             QStringLiteral("The GStreamer element 'splitmuxsink' is not installed."),
                             QStringLiteral("Install the GStreamer \"good\" plugins.")));
        }
        g_object_set(split, "muxer", muxer, "sink", sink, "location", target.constData(),
                     "max-size-time", static_cast<guint64>(config.segmentSeconds) * GST_SECOND,
                     "max-files", static_cast<guint>(config.maxSegments), "send-keyframe-requests",
                     TRUE, nullptr);
        setIfPresent(split, "reset-muxer", QStringLiteral("false"));
        gst_bin_add_many(GST_BIN(pipeline), mixer, aac, aacParse, split, nullptr);
        const auto linkRequest = [split](GstElement* from, const char* templateName) {
            GstPad* sinkPad = gst_element_request_pad_simple(split, templateName);
            GstPad* srcPad = gst_element_get_static_pad(from, "src");
            const bool linked = sinkPad && srcPad && gst_pad_link(srcPad, sinkPad) == GST_PAD_LINK_OK;
            for (GstPad* pad : {sinkPad, srcPad}) {
                if (pad) {
                    gst_object_unref(pad);
                }
            }
            return linked;
        };
        if (!linkChain(v) || !linkChain({a[0], a[1], a[2], a[3], mixer}) ||
            !linkChain({a[4], a[5], mixer}) || !linkChain({mixer, a[6], aac, aacParse, a[7]}) ||
            !linkRequest(v.back(), "video") || !linkRequest(a[7], "audio_%u")) {
            return fail(buildFailure());
        }
        return Built{pipeline, v[0], a[0], a[4], sink, mixer};
    }

    gst_bin_add_many(GST_BIN(pipeline), mixer, aac, aacParse, muxer, sink, nullptr);
    if (!linkChain(v) || !linkChain({a[0], a[1], a[2], a[3], mixer}) || !linkChain({a[4], a[5], mixer}) ||
        !linkChain({mixer, a[6], aac, aacParse, a[7], muxer}) || !gst_element_link(v.back(), muxer) ||
        !gst_element_link(muxer, sink)) {
        return fail(buildFailure());
    }
    return Built{pipeline, v[0], a[0], a[4], sink, mixer};
}

// NDI: no encoder. Program video goes to ndisinkcombiner in the composite format (NDI
// accepts NV12, so nothing is converted), the mixed audio as interleaved F32.
//   appsrc ─ queue ─ videoconvert ─ videoscale ─ caps ──────────────┐
//   appsrc ─ convert ─ resample ─ caps ─┐                           ├ ndisinkcombiner ─ ndisink
//   audiotestsrc (silence) ─ caps ──────┴ audiomixer ─ convert ─ caps ─ queue ┘
Result<Built> buildNdiPipeline(const output::OutputConfig& config)
{
    GstElement* pipeline = gst_pipeline_new("fusion-ndi-output");
    const auto fail = [pipeline](core::Error error) -> Result<Built> {
        gst_object_unref(gst_object_ref_sink(pipeline));
        return error;
    };
    GstElement* mixer = makeLiveAggregator("audiomixer");
    if (!mixer) {
        return fail(missingElement("audiomixer", kModule));
    }
    gst_bin_add(GST_BIN(pipeline), mixer);
    auto video = makeElements({"appsrc", "queue", "videoconvert", "videoscale", "capsfilter"}, kModule);
    if (!video) {
        return fail(video.error());
    }
    for (GstElement* element : video.value()) {
        gst_bin_add(GST_BIN(pipeline), element);
    }
    auto audio = makeElements({"appsrc", "audioconvert", "audioresample", "capsfilter", "audiotestsrc",
                               "capsfilter", "audioconvert", "capsfilter", "queue"},
                              kModule);
    if (!audio) {
        return fail(audio.error());
    }
    for (GstElement* element : audio.value()) {
        gst_bin_add(GST_BIN(pipeline), element);
    }
    auto tail = makeElements({"ndisinkcombiner", "ndisink"}, kModule);
    if (!tail) {
        return fail(tail.error());
    }
    GstElement* combiner = tail.value()[0];
    GstElement* sink = tail.value()[1];
    gst_bin_add_many(GST_BIN(pipeline), combiner, sink, nullptr);
    auto& v = video.value();
    auto& a = audio.value();

    for (GstElement* src : {v[0], a[0]}) {
        g_object_set(src, "is-live", TRUE, "format", GST_FORMAT_TIME, "do-timestamp", FALSE,
                     "block", FALSE, "max-bytes", static_cast<guint64>(0), "min-latency",
                     static_cast<gint64>(0), "max-latency", static_cast<gint64>(-1), nullptr);
    }
    g_object_set(v[1], "max-size-buffers", 0u, "max-size-bytes", 0u, "max-size-time",
                 static_cast<guint64>(GST_SECOND), nullptr);
    configureConverter(v[2]);
    g_object_set(v[3], "add-borders", TRUE, nullptr);
    setCaps(v[4], formatCaps(config.video, true, kCompositeFormat));

    GstCaps* mixCaps = gst_caps_new_simple("audio/x-raw", "format", G_TYPE_STRING, "F32LE", "layout",
                                           G_TYPE_STRING, "interleaved", "rate", G_TYPE_INT,
                                           config.audioSampleRate, "channels", G_TYPE_INT, 2, nullptr);
    setCaps(a[3], gst_caps_copy(mixCaps));
    g_object_set(a[4], "is-live", TRUE, "samplesperbuffer", config.audioSampleRate / 100, nullptr);
    gst_util_set_object_arg(G_OBJECT(a[4]), "wave", "silence");
    setCaps(a[5], gst_caps_copy(mixCaps));
    setCaps(a[7], mixCaps);
    g_object_set(mixer, "latency", static_cast<guint64>(kAudioMixerLatencyNs), nullptr);
    g_object_set(a[8], "max-size-buffers", 0u, "max-size-bytes", 0u, "max-size-time",
                 static_cast<guint64>(GST_SECOND), nullptr);

    const QByteArray name = config.target.toUtf8();
    g_object_set(sink, "ndi-name", name.constData(), "sync", FALSE, "async", FALSE, nullptr);

    GstPad* audioPad = gst_element_request_pad_simple(combiner, "audio");
    GstPad* audioOut = gst_element_get_static_pad(a[8], "src");
    const bool audioLinked = audioPad && audioOut && gst_pad_link(audioOut, audioPad) == GST_PAD_LINK_OK;
    for (GstPad* pad : {audioPad, audioOut}) {
        if (pad) {
            gst_object_unref(pad);
        }
    }
    if (!audioLinked || !linkChain(v) || !gst_element_link_pads(v.back(), "src", combiner, "video") ||
        !linkChain({a[0], a[1], a[2], a[3], mixer}) || !linkChain({a[4], a[5], mixer}) ||
        !linkChain({mixer, a[6], a[7], a[8]}) || !gst_element_link(combiner, sink)) {
        return fail(buildFailure());
    }
    return Built{pipeline, v[0], a[0], a[4], sink, mixer};
}

} // namespace

Result<QString> GstOutputSink::selectVideoEncoder(VideoEncoderChoice choice)
{
    if (choice != VideoEncoderChoice::Software) {
        for (const char* name : kHardwareEncoders) {
            if (hasFactory(name)) {
                return QString::fromLatin1(name);
            }
        }
        if (choice == VideoEncoderChoice::Hardware) {
            return makeError(ErrorCode::NotFound, kModule,
                             QStringLiteral("No hardware H.264 encoder is available on this system."),
                             QStringLiteral("Choose the software encoder (x264) in Output Settings."));
        }
    }
    if (hasFactory(kSoftwareEncoder)) {
        return QString::fromLatin1(kSoftwareEncoder);
    }
    return makeError(ErrorCode::NotFound, kModule,
                     QStringLiteral("The x264 encoder (x264enc) is not installed."),
                     QStringLiteral("Install the GStreamer \"ugly\" plugins, or choose a hardware encoder."));
}

GstOutputSink::GstOutputSink(SampleHub& videoHub, SampleHub& audioHub, QObject* parent)
    : OutputSink(parent), m_videoHub(videoHub), m_audioHub(audioHub)
{
    const auto consumer = [this](bool video) {
        return [this, video](const QUuid& id, GstSample* sample) {
            SharedPtr shared;
            {
                std::lock_guard lock(m_sharedMutex);
                shared = m_shared;
            }
            if (shared && !id.isNull() && id == (video ? shared->videoSourceId : shared->audioSourceId)) {
                pushSample(shared, sample, video);
            }
        };
    };
    m_videoConsumer = m_videoHub.addConsumer(consumer(true));
    m_audioConsumer = m_audioHub.addConsumer(consumer(false));

    m_stopTimeout.setSingleShot(true);
    connect(&m_stopTimeout, &QTimer::timeout, this, [this]() {
        qCWarning(lcOutput).noquote() << "Output" << m_config.name
                                      << "did not finish in time; closing it";
        finishStopped();
    });
}

GstOutputSink::~GstOutputSink()
{
    m_videoHub.removeConsumer(m_videoConsumer);
    m_audioHub.removeConsumer(m_audioConsumer);
    teardown();
    // m_executor's destructor finishes the pending teardown before joining.
}

void GstOutputSink::start(const output::OutputConfig& config)
{
    teardown();
    {
        std::lock_guard lock(m_sharedMutex);
        m_finalStats = {};
    }
    m_config = config;
    setState(SinkState::Starting);

    if (auto initialized = initializeGStreamer(); !initialized) {
        failWith(initialized.error().userMessage());
        return;
    }
    Result<Built> built = buildFailure();
    if (config.container == Container::Ndi) {
        if (auto available = ndiAvailability(); !available) {
            failWith(available.error().userMessage());
            return;
        }
        m_encoder = QStringLiteral("ndi");
        built = buildNdiPipeline(config);
        if (!built) {
            failWith(built.error().userMessage());
            return;
        }
        qCInfo(lcOutput).noquote() << "Output" << config.name << "to" << config.displayTarget
                                   << "uncompressed" << config.video.width << "x" << config.video.height;
    } else {
        auto encoder = selectVideoEncoder(config.encoder);
        if (!encoder) {
            failWith(encoder.error().userMessage());
            return;
        }
        auto aac = selectAacEncoder();
        if (!aac) {
            failWith(aac.error().userMessage());
            return;
        }
        m_encoder = encoder.value();
        built = buildPipeline(config, m_encoder, aac.value());
        if (!built) {
            failWith(built.error().userMessage());
            return;
        }
        qCInfo(lcOutput).noquote() << "Output" << config.name << "to" << config.displayTarget << "with"
                                   << m_encoder << config.videoBitrateKbps << "kbps," << aac.value()
                                   << config.audioBitrateKbps << "kbps";
    }

    auto shared = std::make_shared<Shared>();
    m_pipeline = GST_ELEMENT(gst_object_ref_sink(built.value().pipeline));
    shared->owner = this;
    shared->pipeline = GST_ELEMENT(gst_object_ref(m_pipeline));
    shared->videoSrc = GST_ELEMENT(gst_object_ref(built.value().videoSrc));
    shared->audioSrc = GST_ELEMENT(gst_object_ref(built.value().audioSrc));
    shared->silence = GST_ELEMENT(gst_object_ref(built.value().silence));
    shared->frameDurationNs = frameDuration(config.video);
    shared->name = config.name;
    shared->videoSourceId = config.videoSourceId.isNull() ? GstProgramOutput::programId() : config.videoSourceId;
    shared->audioSourceId = config.audioSourceId.value_or(GstAudioEngine::masterBusId());

    GstPad* sinkPad = gst_element_get_static_pad(built.value().sink, "sink");
    gst_pad_add_probe(sinkPad,
                      static_cast<GstPadProbeType>(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_BUFFER_LIST),
                      &countBytes, new WeakSharedPtr(shared), &deleteWeakSharedNotify);
    gst_object_unref(sinkPad);
    GstPad* mixerPad = gst_element_get_static_pad(built.value().mixer, "src");
    gst_pad_add_probe(mixerPad, GST_PAD_PROBE_TYPE_BUFFER, &endMixedAudio, new WeakSharedPtr(shared),
                      &deleteWeakSharedNotify);
    gst_object_unref(mixerPad);

    GstBus* bus = gst_element_get_bus(m_pipeline);
    gst_bus_set_sync_handler(bus, &onBusMessage, new WeakSharedPtr(shared), &deleteWeakSharedNotify);
    gst_object_unref(bus);

    {
        std::lock_guard lock(m_sharedMutex);
        m_shared = shared;
    }
    m_executor.post([shared]() {
        if (gst_element_set_state(shared->pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
            gst_element_post_message(
                shared->pipeline,
                gst_message_new_application(GST_OBJECT(shared->pipeline),
                                            gst_structure_new_empty(kStateChangeFailed)));
            return;
        }
        shared->accepting.store(true);
    });
}

void GstOutputSink::stop()
{
    SharedPtr shared;
    {
        std::lock_guard lock(m_sharedMutex);
        shared = m_shared;
    }
    if (!shared || state() == SinkState::Stopped || state() == SinkState::Failed) {
        teardown();
        setState(SinkState::Stopped);
        return;
    }
    if (state() == SinkState::Stopping) {
        return;
    }
    setState(SinkState::Stopping);
    qCInfo(lcOutput).noquote() << "Finishing output" << m_config.name;
    shared->accepting.store(false);
    m_executor.post([shared]() {
        // Hold the push locks so no buffer follows the end-of-stream. Each source gets it
        // without waiting: not through the pipeline, which also hands it to the live audio
        // mixer and waits for that mixer's streaming thread. Under overload that thread
        // waits for room before the encoder, which never comes while the muxer waits for
        // video whose end-of-stream was not sent yet: the output never finished (shutdown
        // hang of the replay buffer). The mixer's own end is the endMixedAudio probe.
        std::lock_guard videoLock(shared->videoMutex);
        std::lock_guard audioLock(shared->audioMutex);
        shared->audioEndNs.store(std::max<gint64>(runningTime(shared->pipeline), 0));
        gst_app_src_end_of_stream(GST_APP_SRC(shared->videoSrc));
        gst_app_src_end_of_stream(GST_APP_SRC(shared->audioSrc));
        if (shared->silence) {
            // A base source only marks a pending end-of-stream and returns.
            gst_element_send_event(shared->silence, gst_event_new_eos());
        }
    });
    // Streams have nothing to finish but the connection; files may need a moment to write
    // their index.
    m_stopTimeout.start(m_config.container == Container::Flv || m_config.container == Container::MpegTs ||
                                m_config.container == Container::Ndi
                            ? 3000
                            : 10000);
}

void GstOutputSink::stopBlocking(int timeoutMs)
{
    SharedPtr shared;
    {
        std::lock_guard lock(m_sharedMutex);
        shared = m_shared;
    }
    if (!shared) {
        return;
    }
    if (state() == SinkState::Starting || state() == SinkState::Running) {
        stop();
    }
    m_executor.waitIdle(); // end-of-stream has been sent
    {
        std::unique_lock lock(shared->eosMutex);
        if (!shared->eosCondition.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                                           [&shared]() { return shared->eos; })) {
            qCWarning(lcOutput).noquote() << "Output" << m_config.name
                                          << "did not finish within" << timeoutMs << "ms";
        }
    }
    m_stopTimeout.stop();
    teardown();
    m_executor.waitIdle();
    setState(SinkState::Stopped);
}

output::SinkStats GstOutputSink::stats() const
{
    std::lock_guard lock(m_sharedMutex);
    output::SinkStats stats = m_finalStats; // kept after the pipeline is gone
    stats.videoEncoder = m_encoder;
    if (m_shared) {
        stats.bytesWritten = m_shared->bytes.load();
        stats.videoFrames = m_shared->frames.load();
        stats.droppedFrames = m_shared->dropped.load();
    }
    return stats;
}

void GstOutputSink::handleFirstBytes()
{
    if (state() == SinkState::Starting) {
        qCInfo(lcOutput).noquote() << "Output" << m_config.name << "is running";
        setState(SinkState::Running);
    }
}

void GstOutputSink::handleBusMessage(GstMessage* message)
{
    switch (GST_MESSAGE_TYPE(message)) {
    case GST_MESSAGE_EOS:
        if (state() == SinkState::Stopping) {
            qCInfo(lcOutput).noquote() << "Output" << m_config.name << "finished";
            finishStopped();
        }
        break;
    case GST_MESSAGE_ERROR: {
        GError* error = nullptr;
        gchar* debug = nullptr;
        gst_message_parse_error(message, &error, &debug);
        QString text = takeGErrorMessage(error);
        QString details = QString::fromUtf8(debug ? debug : "");
        g_free(debug);
        // Error texts can contain the target URL, and with it the stream key.
        if (!m_config.target.isEmpty()) {
            text.replace(m_config.target, m_config.displayTarget);
            details.replace(m_config.target, m_config.displayTarget);
        }
        text = core::logging::redactSecrets(text);
        qCWarning(lcOutput).noquote() << "Output" << m_config.name << "error from"
                                      << GST_OBJECT_NAME(GST_MESSAGE_SRC(message)) << ":" << text
                                      << "|" << details;
        if (state() == SinkState::Stopping) {
            finishStopped();
        } else {
            failWith(text);
        }
        break;
    }
    case GST_MESSAGE_APPLICATION:
        if (gst_message_has_name(message, kStateChangeFailed)) {
            failWith(tr("The output pipeline could not start."));
        }
        break;
    case GST_MESSAGE_ELEMENT: {
        const GstStructure* structure = gst_message_get_structure(message);
        const gchar* location = gst_structure_get_string(structure, "location");
        GstClockTime start = GST_CLOCK_TIME_NONE;
        if (location && gst_structure_get_clock_time(structure, "running-time", &start) &&
            GST_CLOCK_TIME_IS_VALID(start)) {
            emit segmentOpened(QString::fromUtf8(location), static_cast<qint64>(start));
        }
        break;
    }
    default:
        break;
    }
}

qint64 GstOutputSink::runningTimeNs() const
{
    std::lock_guard lock(m_sharedMutex);
    return m_shared ? runningTime(m_shared->pipeline) : -1;
}

void GstOutputSink::finishStopped()
{
    m_stopTimeout.stop();
    teardown();
    setState(SinkState::Stopped);
}

void GstOutputSink::failWith(const QString& message)
{
    m_stopTimeout.stop();
    teardown();
    setState(SinkState::Failed, message);
}

void GstOutputSink::teardown()
{
    SharedPtr shared;
    {
        std::lock_guard lock(m_sharedMutex);
        shared = std::exchange(m_shared, nullptr);
        if (shared) {
            m_finalStats.bytesWritten = shared->bytes.load();
            m_finalStats.videoFrames = shared->frames.load();
            m_finalStats.droppedFrames = shared->dropped.load();
        }
    }
    if (shared) {
        shared->accepting.store(false);
        std::lock_guard lock(shared->mutex);
        shared->owner = nullptr;
    }
    if (!m_pipeline) {
        return;
    }
    GstElement* pipeline = std::exchange(m_pipeline, nullptr);
    m_executor.post([pipeline, shared]() {
        gst_element_set_state(pipeline, GST_STATE_NULL);
        gst_object_unref(pipeline);
    });
}

} // namespace fusion::media
