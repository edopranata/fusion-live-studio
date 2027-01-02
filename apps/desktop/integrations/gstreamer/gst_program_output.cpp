#include "gstreamer/gst_program_output.h"

#include "core/lag_stats.h"
#include "core/logging.h"
#include "gstreamer/gst_frame_converter.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/gst_utils.h"
#include "gstreamer/picture_placer.h"
#include "gstreamer/sample_hub.h"
#include "switcher/transition_look.h"

#include <QMetaObject>

#include <gst/app/gstappsink.h>
#include <gst/app/gstappsrc.h>
#include <gst/gst.h>
#include <gst/video/gstvideoaggregator.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace fusion::media {

using core::ErrorCode;
using core::makeError;
using core::Result;

namespace {

constexpr auto kModule = "media.program";
constexpr auto kStateChangeFailed = "fusion-state-change-failed";
constexpr std::size_t kSlotCount = 2;

// What a slot's compositor pad shows: its opacity, place, size (0: the whole frame) and
// place in the stack (the background is 0, slot i is i + 1; a transition's upper picture,
// mostly the new one, goes above the other).
struct PadLook {
    double alpha = 0.0;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    guint zorder = 0;

    bool operator==(const PadLook&) const = default;
};

} // namespace

struct GstProgramOutput::Shared {
    // How long after the inputs' pictures arrived Program's pictures are made (the log).
    core::LagStats lag;
    struct Slot {
        QUuid input;                  // null: unused
        std::uint64_t generation = 0; // bumped on every assignment; stamped into buffer offsets
        GstElement* appSrc = nullptr; // owned reference
        GstPad* pad = nullptr;        // compositor sink pad; owned reference
        GstCaps* caps = nullptr;      // caps last set on appSrc; owned reference
        application::PicturePlacement placement; // of the input
        std::optional<PadLook> applied;          // last set on pad (onSamplesSelected)
    };

    std::mutex mutex;
    GstProgramOutput* owner = nullptr; // cleared on teardown; guarded by mutex
    SampleHub* hub = nullptr;          // program frames are published here (encoders)
    GstElement* pipeline = nullptr;    // identity only (not owned)
    std::array<Slot, kSlotCount> routes;
    switcher::ProgramState state;
    // Input shown until the new program input's first buffer reaches the compositor.
    QUuid fallback;
    QVideoFrame pendingFrame;
    bool frameQueued = false;

    // Serializes caps changes and pushes, so caps always precede the buffers they describe.
    std::mutex pushMutex;
    application::VideoFormat format;
    std::array<PicturePlacer, kSlotCount> placers; // used under pushMutex
    std::atomic<std::uint64_t> frames{0};

    Shared() = default;
    Shared(const Shared&) = delete;
    Shared& operator=(const Shared&) = delete;
    ~Shared()
    {
        for (Slot& slot : routes) {
            if (slot.appSrc) {
                gst_object_unref(slot.appSrc);
            }
            if (slot.pad) {
                gst_object_unref(slot.pad);
            }
            if (slot.caps) {
                gst_caps_unref(slot.caps);
            }
        }
    }

    [[nodiscard]] int slotOf(const QUuid& input) const
    {
        if (input.isNull()) {
            return -1;
        }
        for (std::size_t i = 0; i < routes.size(); ++i) {
            if (routes[i].input == input) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }
};

namespace {

using SharedPtr = std::shared_ptr<GstProgramOutput::Shared>;
using Slot = GstProgramOutput::Shared::Slot;

void deleteShared(gpointer data, GClosure* = nullptr)
{
    delete static_cast<SharedPtr*>(data);
}

void deleteSharedNotify(gpointer data)
{
    deleteShared(data);
}

// Pushes an input sample into the slot the input is routed to, if any.
void pushSample(const SharedPtr& shared, const QUuid& inputId, GstSample* sample)
{
    if (!gst_sample_get_buffer(sample)) {
        return;
    }
    std::lock_guard pushLock(shared->pushMutex);

    // A cropped, stretched or moved picture is drawn onto a canvas of the program's size
    // first; the rest of the way it is an input like any other.
    std::size_t placerIndex = 0;
    application::PicturePlacement placement;
    {
        std::lock_guard lock(shared->mutex);
        const int index = shared->slotOf(inputId);
        if (index < 0 || !shared->owner) {
            return;
        }
        placerIndex = static_cast<std::size_t>(index);
        placement = shared->routes[placerIndex].placement;
    }
    std::unique_ptr<GstSample, decltype(&gst_sample_unref)> placed(
        placement.isDefault() ? nullptr : shared->placers[placerIndex].place(sample, placement, shared->format),
        &gst_sample_unref);
    if (placed) {
        sample = placed.get();
    }
    GstBuffer* input = gst_sample_get_buffer(sample);

    GstElement* appSrc = nullptr;
    GstCaps* newCaps = nullptr;
    std::uint64_t generation = 0;
    {
        std::lock_guard lock(shared->mutex);
        const int index = shared->slotOf(inputId);
        if (index < 0 || !shared->owner) {
            return;
        }
        Slot& slot = shared->routes[static_cast<std::size_t>(index)];
        appSrc = GST_ELEMENT(gst_object_ref(slot.appSrc));
        generation = slot.generation;
        GstCaps* caps = gst_sample_get_caps(sample);
        if (caps && (!slot.caps || !gst_caps_is_equal(slot.caps, caps))) {
            gst_caps_replace(&slot.caps, caps);
            newCaps = gst_caps_ref(caps);
        }
    }

    if (newCaps) {
        gst_app_src_set_caps(GST_APP_SRC(appSrc), newCaps);
        gst_caps_unref(newCaps);
    }
    // Shares the memory; only the metadata is new. appsrc stamps the arrival time, and a
    // buffer without duration stays on the compositor pad until the next one arrives.
    GstBuffer* buffer = gst_buffer_copy(input);
    GST_BUFFER_PTS(buffer) = GST_CLOCK_TIME_NONE;
    GST_BUFFER_DTS(buffer) = GST_CLOCK_TIME_NONE;
    GST_BUFFER_DURATION(buffer) = GST_CLOCK_TIME_NONE;
    GST_BUFFER_OFFSET(buffer) = generation;
    GST_BUFFER_OFFSET_END(buffer) = GST_BUFFER_OFFSET_NONE;
    gst_app_src_push_buffer(GST_APP_SRC(appSrc), buffer);
    gst_object_unref(appSrc);
}

// Called by the compositor before it blends each output frame: decides which slot is
// visible and with which alpha. Slot 1 is above slot 0.
void onSamplesSelected(GstAggregator*, GstSegment*, guint64, guint64, guint64, GstStructure*,
                       gpointer data)
{
    const SharedPtr& shared = *static_cast<SharedPtr*>(data);
    std::lock_guard lock(shared->mutex);

    std::array<bool, kSlotCount> ready{};
    for (std::size_t i = 0; i < kSlotCount; ++i) {
        const Slot& slot = shared->routes[i];
        GstBuffer* current =
            slot.pad ? gst_video_aggregator_pad_get_current_buffer(GST_VIDEO_AGGREGATOR_PAD(slot.pad))
                     : nullptr;
        ready[i] = !slot.input.isNull() && current && GST_BUFFER_OFFSET(current) == slot.generation;
    }

    // Every slot hidden, in its own place in the stack; the pictures shown are set below.
    std::array<PadLook, kSlotCount> looks{};
    for (std::size_t i = 0; i < kSlotCount; ++i) {
        looks[i].zorder = static_cast<guint>(i + 1);
    }
    const int frameWidth = shared->format.width;
    const int frameHeight = shared->format.height;
    const auto show = [&](int slot, const switcher::PictureLook& look, bool onTop) {
        PadLook& pad = looks[static_cast<std::size_t>(slot)];
        pad.alpha = look.alpha;
        pad.x = static_cast<int>(std::lround(look.x * frameWidth));
        pad.y = static_cast<int>(std::lround(look.y * frameHeight));
        if (look.scale != 1.0) {
            pad.width = std::max(2, static_cast<int>(std::lround(look.scale * frameWidth)));
            pad.height = std::max(2, static_cast<int>(std::lround(look.scale * frameHeight)));
        }
        if (onTop) {
            pad.zorder = static_cast<guint>(kSlotCount + 1);
        }
    };

    const switcher::ProgramState& state = shared->state;
    if (state.transition) {
        const switcher::ActiveTransition& transition = *state.transition;
        const int from = shared->slotOf(transition.from);
        const int to = shared->slotOf(transition.to);
        const double progress = switcher::transitionProgress(transition, switcher::Clock::now());
        const switcher::TransitionLook look = switcher::transitionLook(transition.type, progress);
        const bool fromReady = from >= 0 && ready[static_cast<std::size_t>(from)];
        const bool toReady = to >= 0 && ready[static_cast<std::size_t>(to)];
        if (fromReady && toReady) {
            show(from, look.from, look.fromOnTop);
            show(to, look.to, !look.fromOnTop);
        } else if (toReady) {
            show(to, look.to, true); // from black
        } else if (fromReady) {
            show(from, switcher::PictureLook{}, false); // until the new picture arrives
        }
    } else {
        const int program = shared->slotOf(state.program);
        if (program >= 0 && ready[static_cast<std::size_t>(program)]) {
            show(program, switcher::PictureLook{}, false);
            if (const int fallback = shared->slotOf(shared->fallback); fallback >= 0) {
                shared->routes[static_cast<std::size_t>(fallback)].input = QUuid();
            }
            shared->fallback = QUuid();
        } else if (const int fallback = shared->slotOf(shared->fallback);
                   fallback >= 0 && ready[static_cast<std::size_t>(fallback)]) {
            show(fallback, switcher::PictureLook{}, false);
        }
    }

    // Only what changed: a new zorder makes the compositor sort its pads again.
    for (std::size_t i = 0; i < kSlotCount; ++i) {
        Slot& slot = shared->routes[i];
        if (!slot.pad) {
            continue;
        }
        const PadLook& want = looks[i];
        const std::optional<PadLook> had = slot.applied;
        if (!had || had->alpha != want.alpha) {
            g_object_set(slot.pad, "alpha", want.alpha, nullptr);
        }
        if (!had || had->x != want.x || had->y != want.y) {
            g_object_set(slot.pad, "xpos", want.x, "ypos", want.y, nullptr);
        }
        if (!had || had->width != want.width || had->height != want.height) {
            g_object_set(slot.pad, "width", want.width, "height", want.height, nullptr);
        }
        if (!had || had->zorder != want.zorder) {
            g_object_set(slot.pad, "zorder", want.zorder, nullptr);
        }
        slot.applied = want;
    }
}

// Every finished frame passes here on its way to the appsink: the layers go on top, so the
// monitor, stream, recording, replay and NDI all show them.
GstPadProbeReturn onFinishedFrame(GstPad* pad, GstPadProbeInfo* info, gpointer data)
{
    ProgramLayers& layers = **static_cast<std::shared_ptr<ProgramLayers>*>(data);
    if (!layers.active()) {
        return GST_PAD_PROBE_OK;
    }
    if (GstCaps* caps = gst_pad_get_current_caps(pad)) {
        GstBuffer* buffer = gst_buffer_make_writable(GST_PAD_PROBE_INFO_BUFFER(info));
        GST_PAD_PROBE_INFO_DATA(info) = buffer;
        layers.draw(buffer, caps);
        gst_caps_unref(caps);
    }
    return GST_PAD_PROBE_OK;
}

GstFlowReturn onNewSample(GstAppSink* sink, gpointer data)
{
    const SharedPtr shared = *static_cast<SharedPtr*>(data);
    GstSample* sample = gst_app_sink_pull_sample(sink);
    if (!sample) {
        return GST_FLOW_OK;
    }
    shared->frames.fetch_add(1, std::memory_order_relaxed);
    if (const auto lag = sampleLag(GST_ELEMENT(sink), sample, false)) {
        if (const auto report = shared->lag.add(lag->lagNs, lag->nowNs)) {
            qCInfo(lcMedia).noquote() << "Timing of Program: pictures are made" << report->averageMs
                                      << "ms after their inputs' pictures arrived (min" << report->minMs << ", max"
                                      << report->maxMs << ")";
        }
    }
    // The encoders (stream, recording) take the program from the hub; the monitor copy is
    // made here, on the streaming thread, so the UI thread only hands frames on.
    bool active = false;
    {
        std::lock_guard lock(shared->mutex);
        active = shared->owner != nullptr;
    }
    if (active) {
        shared->hub->publish(GstProgramOutput::programId(), sample);
    }
    std::optional<QVideoFrame> frame = videoFrameFromSample(sample);
    gst_sample_unref(sample);
    if (!frame) {
        return GST_FLOW_OK;
    }

    std::lock_guard lock(shared->mutex);
    if (!shared->owner) {
        return GST_FLOW_OK;
    }
    shared->pendingFrame = std::move(*frame);
    if (!shared->frameQueued) {
        shared->frameQueued = true;
        QMetaObject::invokeMethod(
            shared->owner,
            [shared]() {
                QVideoFrame next;
                GstProgramOutput* owner = nullptr;
                {
                    std::lock_guard innerLock(shared->mutex);
                    next = std::exchange(shared->pendingFrame, QVideoFrame());
                    shared->frameQueued = false;
                    owner = shared->owner;
                }
                if (owner && next.isValid()) {
                    owner->handleFrame(next);
                }
            },
            Qt::QueuedConnection);
    }
    return GST_FLOW_OK;
}

GstBusSyncReply onBusMessage(GstBus*, GstMessage* message, gpointer data)
{
    const SharedPtr shared = *static_cast<SharedPtr*>(data);
    switch (GST_MESSAGE_TYPE(message)) {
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
        qCWarning(lcMedia).noquote() << "GStreamer warning from program output"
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
                GstProgramOutput* owner = nullptr;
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
                     QStringLiteral("Could not build the program output pipeline."));
}

struct BuiltPipeline {
    GstElement* pipeline = nullptr;   // floating reference
    GstElement* compositor = nullptr; // borrowed
    GstElement* appSink = nullptr;    // borrowed
};

// Builds the pipeline and fills the shared routes.
Result<BuiltPipeline> buildPipeline(const application::VideoFormat& format,
                                  GstProgramOutput::Shared& shared)
{
    GstElement* mixer = makeCompositor();
    if (!mixer) {
        return missingElement("compositor", kModule);
    }
    auto made = makeElements({"videotestsrc", "capsfilter", "capsfilter", "videoconvert",
                              "capsfilter", "appsink"},
                             kModule);
    if (!made) {
        gst_object_unref(gst_object_ref_sink(mixer));
        return made.error();
    }
    auto& e = made.value();
    e.insert(e.begin() + 2, mixer); // same layout as before: e[2] is the compositor
    GstElement* background = e[0];
    GstElement* compositor = e[2];
    GstElement* appSink = e[6];

    GstElement* pipeline = gst_pipeline_new("fusion-program");
    gst_bin_add_many(GST_BIN(pipeline), e[0], e[1], e[2], e[3], e[4], e[5], e[6], nullptr);
    const auto fail = [pipeline](core::Error error) -> Result<BuiltPipeline> {
        gst_object_unref(gst_object_ref_sink(pipeline));
        return error;
    };

    g_object_set(background, "is-live", TRUE, nullptr);
    gst_util_set_object_arg(G_OBJECT(background), "pattern", "black");
    setCaps(e[1], clockSourceCaps(format, kCompositeFormat));

    gst_util_set_object_arg(G_OBJECT(compositor), "background", "black");
    // One frame of latency absorbs scheduling jitter of the input branches.
    g_object_set(compositor, "emit-signals", TRUE, "latency",
                 static_cast<guint64>(frameDuration(format)), nullptr);
    if (hasProperty(compositor, "ignore-inactive-pads")) {
        g_object_set(compositor, "ignore-inactive-pads", TRUE, nullptr);
    }

    setCaps(e[3], formatCaps(format, true, kCompositeFormat));
    configureConverter(e[4]);
    setCaps(e[5], appSinkCaps());
    g_object_set(appSink, "max-buffers", 2u, "drop", TRUE, "sync", FALSE, "enable-last-sample",
                 FALSE, nullptr);

    GstPad* backgroundPad = nullptr;
    if (!gst_element_link(e[0], e[1]) ||
        !(backgroundPad = linkToCompositor(e[1], compositor, 0, 1.0)) ||
        !gst_element_link_many(compositor, e[3], e[4], e[5], appSink, nullptr)) {
        if (backgroundPad) {
            gst_object_unref(backgroundPad);
        }
        return fail(buildFailure());
    }
    gst_object_unref(backgroundPad);

    for (std::size_t i = 0; i < kSlotCount; ++i) {
        auto branch = makeElements({"appsrc", "videoconvert", "videoscale", "capsfilter"}, kModule);
        if (!branch) {
            return fail(branch.error());
        }
        auto& b = branch.value();
        configureLiveAppSrc(b[0]);
        configureConverter(b[1]);
        // Letterbox/pillarbox inputs whose aspect ratio differs from the program format.
        g_object_set(b[2], "add-borders", TRUE, nullptr);
        setCaps(b[3], formatCaps(format, false));

        gst_bin_add_many(GST_BIN(pipeline), b[0], b[1], b[2], b[3], nullptr);
        GstPad* pad = nullptr;
        if (!gst_element_link_many(b[0], b[1], b[2], b[3], nullptr) ||
            !(pad = linkToCompositor(b[3], compositor, static_cast<guint>(i + 1), 0.0))) {
            return fail(buildFailure());
        }
        shared.routes[i].appSrc = GST_ELEMENT(gst_object_ref(b[0]));
        shared.routes[i].pad = pad;
    }

    return BuiltPipeline{pipeline, compositor, appSink};
}

} // namespace

GstProgramOutput::GstProgramOutput(SampleHub& sampleHub, QObject* parent)
    : ProgramOutput(parent), m_sampleHub(sampleHub)
{
    m_consumerId = m_sampleHub.addConsumer([this](const QUuid& inputId, GstSample* sample) {
        SharedPtr shared;
        {
            std::lock_guard lock(m_sharedMutex);
            // Frozen on air: Program and its layers keep the input's last picture.
            if (std::find(m_held.begin(), m_held.end(), inputId) != m_held.end()) {
                return;
            }
            shared = m_shared;
        }
        m_layers->push(inputId, sample);
        if (shared) {
            pushSample(shared, inputId, sample);
        }
    });
}

GstProgramOutput::~GstProgramOutput()
{
    // After this, no input thread calls into this object any more.
    m_sampleHub.removeConsumer(m_consumerId);
    teardown(false);
    m_sampleHub.forget(programId());
    // m_executor's destructor finishes the pending teardown before joining.
}

QUuid GstProgramOutput::programId()
{
    static const QUuid id = QUuid::createUuidV5(QUuid(), QStringLiteral("fusion.program"));
    return id;
}

void GstProgramOutput::start(const application::VideoFormat& format)
{
    if (m_pipeline && m_format == format) {
        return;
    }
    teardown(false);
    m_format = format;
    setTargetFrameRate(format.frameRate.toDouble());

    if (auto initialized = initializeGStreamer(); !initialized) {
        setStatus(switcher::OutputStatus::Error, initialized.error().userMessage());
        return;
    }
    auto shared = std::make_shared<Shared>();
    shared->format = format;
    auto built = buildPipeline(format, *shared);
    if (!built) {
        setStatus(switcher::OutputStatus::Error, built.error().userMessage());
        return;
    }
    m_pipeline = GST_ELEMENT(gst_object_ref_sink(built.value().pipeline));
    shared->owner = this;
    shared->hub = &m_sampleHub;
    shared->pipeline = m_pipeline;

    g_signal_connect_data(built.value().compositor, "samples-selected",
                          G_CALLBACK(onSamplesSelected), new SharedPtr(shared), &deleteShared,
                          GConnectFlags(0));
    GstAppSinkCallbacks callbacks{};
    callbacks.new_sample = &onNewSample;
    gst_app_sink_set_callbacks(GST_APP_SINK(built.value().appSink), &callbacks,
                               new SharedPtr(shared), &deleteSharedNotify);

    GstPad* sinkPad = gst_element_get_static_pad(built.value().appSink, "sink");
    gst_pad_add_probe(sinkPad, GST_PAD_PROBE_TYPE_BUFFER, &onFinishedFrame,
                      new std::shared_ptr<ProgramLayers>(m_layers),
                      [](gpointer data) { delete static_cast<std::shared_ptr<ProgramLayers>*>(data); });
    gst_object_unref(sinkPad);

    GstBus* bus = gst_element_get_bus(m_pipeline);
    gst_bus_set_sync_handler(bus, &onBusMessage, new SharedPtr(shared), &deleteSharedNotify);
    gst_object_unref(bus);

    {
        std::lock_guard lock(m_sharedMutex);
        m_shared = shared;
    }
    setStatus(switcher::OutputStatus::Starting);
    setState(m_state); // route the current program to the new routes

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

void GstProgramOutput::stop()
{
    teardown(false);
    m_format.reset();
    setStatus(switcher::OutputStatus::Stopped);
}

void GstProgramOutput::stopBlocking()
{
    teardown(true);
    m_format.reset();
    setStatus(switcher::OutputStatus::Stopped);
}

void GstProgramOutput::setState(const switcher::ProgramState& state)
{
    SharedPtr shared;
    {
        std::lock_guard lock(m_sharedMutex);
        shared = m_shared;
        m_held = state.held;
    }
    for (const QUuid& id : m_layers->set(state.layers)) {
        if (GstSample* sample = m_sampleHub.lastSample(id)) {
            m_layers->push(id, sample); // shown at once, not with the input's next frame
            gst_sample_unref(sample);
        }
    }
    const switcher::ProgramState previous = std::exchange(m_state, state);
    if (!shared) {
        return;
    }

    std::vector<QUuid> fresh;
    {
        std::lock_guard lock(shared->mutex);
        if (state.transition) {
            shared->fallback = QUuid();
        } else {
            // Keep showing what was on air until the new program input's first frame is in.
            const QUuid wasOnAir = previous.transition ? previous.transition->from : previous.program;
            if (wasOnAir != state.program) {
                shared->fallback = wasOnAir;
            }
        }

        std::vector<QUuid> needed;
        const auto need = [&needed](const QUuid& id) {
            if (!id.isNull() && std::find(needed.begin(), needed.end(), id) == needed.end()) {
                needed.push_back(id);
            }
        };
        if (state.transition) {
            need(state.transition->from);
            need(state.transition->to);
        } else {
            need(state.program);
            need(shared->fallback);
        }

        for (Slot& slot : shared->routes) {
            if (std::find(needed.begin(), needed.end(), slot.input) == needed.end()) {
                slot.input = QUuid();
            }
        }
        for (const QUuid& id : needed) {
            if (shared->slotOf(id) >= 0) {
                continue;
            }
            for (Slot& slot : shared->routes) {
                if (slot.input.isNull()) {
                    slot.input = id;
                    ++slot.generation;
                    slot.placement = {};
                    fresh.push_back(id);
                    break;
                }
            }
        }
        for (Slot& slot : shared->routes) {
            // What is only still shown until the next input's first frame keeps its place.
            const bool described = slot.input == state.program ||
                                   (state.transition && (slot.input == state.transition->from ||
                                                         slot.input == state.transition->to));
            if (slot.input.isNull() || !described) {
                continue;
            }
            const auto it = std::find_if(state.placed.begin(), state.placed.end(),
                                         [&](const switcher::PlacedInput& p) { return p.input == slot.input; });
            const application::PicturePlacement next =
                it == state.placed.end() ? application::PicturePlacement{} : it->placement;
            if (!(next == slot.placement)) {
                slot.placement = next;
                if (std::find(fresh.begin(), fresh.end(), slot.input) == fresh.end()) {
                    fresh.push_back(slot.input); // redrawn at once, also if it stands still
                }
            }
        }
        shared->state = state;
    }

    // Show newly routed inputs immediately instead of waiting for their next frame.
    for (const QUuid& id : fresh) {
        if (GstSample* sample = m_sampleHub.lastSample(id)) {
            pushSample(shared, id, sample);
            gst_sample_unref(sample);
        }
    }
}

void GstProgramOutput::recover()
{
    if (!m_format) {
        return;
    }
    const application::VideoFormat format = *m_format;
    teardown(false);
    start(format);
}

std::uint64_t GstProgramOutput::renderedFrameCount() const
{
    std::lock_guard lock(m_sharedMutex);
    return m_shared ? m_shared->frames.load(std::memory_order_relaxed) : 0;
}

void GstProgramOutput::teardown(bool blocking)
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
        shared->pendingFrame = QVideoFrame();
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

void GstProgramOutput::handleFrame(const QVideoFrame& frame)
{
    if (status() == switcher::OutputStatus::Starting) {
        setStatus(switcher::OutputStatus::Running);
    }
    deliverFrame(frame);
}

void GstProgramOutput::handleBusMessage(GstMessage* message)
{
    switch (GST_MESSAGE_TYPE(message)) {
    case GST_MESSAGE_ERROR: {
        GError* error = nullptr;
        gchar* debug = nullptr;
        gst_message_parse_error(message, &error, &debug);
        const QString text = takeGErrorMessage(error);
        qCWarning(lcMedia).noquote() << "Program output pipeline error:" << text << "|"
                                     << QString::fromUtf8(debug ? debug : "");
        g_free(debug);
        teardown(false);
        setStatus(switcher::OutputStatus::Error, text);
        return;
    }
    case GST_MESSAGE_STATE_CHANGED: {
        GstState newState = GST_STATE_NULL;
        gst_message_parse_state_changed(message, nullptr, &newState, nullptr);
        if (newState == GST_STATE_PLAYING && status() == switcher::OutputStatus::Starting) {
            setStatus(switcher::OutputStatus::Running);
        }
        return;
    }
    case GST_MESSAGE_APPLICATION: {
        const GstStructure* structure = gst_message_get_structure(message);
        if (structure && gst_structure_has_name(structure, kStateChangeFailed)) {
            teardown(false);
            setStatus(switcher::OutputStatus::Error, tr("The program output could not be started."));
        }
        return;
    }
    default:
        return;
    }
}

} // namespace fusion::media
