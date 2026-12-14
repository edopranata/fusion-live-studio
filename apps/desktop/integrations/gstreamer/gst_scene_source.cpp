#include "gstreamer/gst_scene_source.h"

#include "core/logging.h"
#include "gstreamer/gst_frame_converter.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/gst_utils.h"
#include "gstreamer/overlay_picture.h"

#include <QMetaObject>

#include <gst/app/gstappsink.h>
#include <gst/app/gstappsrc.h>
#include <gst/gst.h>
#include <gst/video/video-overlay-composition.h>
#include <gst/video/video.h>

#include <algorithm>
#include <atomic>
#include <memory>
#include <cmath>
#include <utility>
#include <vector>

namespace fusion::media {

using application::KeyColor;
using application::SceneDefinition;
using application::SceneItem;
using core::ErrorCode;
using core::makeError;
using core::Result;

namespace {

constexpr auto kModule = "media.scene";
constexpr auto kStateChangeFailed = "fusion-state-change-failed";

} // namespace

struct GstSceneSource::Shared {
    struct Layer {
        SceneItem item;
        GstElement* appSrc = nullptr; // owned references
        GstElement* crop = nullptr;
        GstPad* pad = nullptr;   // compositor sink pad
        GstCaps* caps = nullptr; // caps last set on appSrc
        int sourceWidth = 0;
        int sourceHeight = 0;
    };

    // A layer drawn onto the finished frames (from the first one whose source has alpha up).
    struct Drawn {
        // Guarded by mutex.
        SceneItem item;
        GstSample* newest = nullptr; // owned; not yet drawn
        bool moved = true;           // another place: render again
        // Chroma key: input frames go through appSrc → alpha (keyer) → appsink; newest is
        // the keyed frame. Owned references, or null.
        GstElement* appSrc = nullptr;
        GstElement* keyer = nullptr;
        GstCaps* caps = nullptr; // caps last set on appSrc
        // Only used on the scene's streaming thread (drawLayers).
        GstSample* shown = nullptr;                    // owned
        GstVideoOverlayRectangle* rectangle = nullptr; // owned; null: nothing to see
        std::unique_ptr<OverlayPicture> picture = std::make_unique<OverlayPicture>();
    };

    std::mutex mutex;
    GstSceneSource* owner = nullptr; // cleared on teardown; guarded by mutex
    GstElement* pipeline = nullptr;  // identity only (not owned)
    QUuid sceneId;
    SampleHub* sampleHub = nullptr; // outlives the pipeline
    application::VideoFormat format;
    std::vector<Layer> layers; // compositor branches, bottom to top
    std::vector<Drawn> drawn;  // above them, bottom to top
    QVideoFrame pendingFrame;
    bool frameQueued = false;
    std::atomic<bool> publishing{true};
    GstCaps* canvasCaps = nullptr; // owned; only used by drawLayers
    // Serializes caps changes and pushes, so caps always precede the buffers they describe.
    std::mutex pushMutex;

    Shared() = default;
    Shared(const Shared&) = delete;
    Shared& operator=(const Shared&) = delete;
    ~Shared()
    {
        for (Layer& layer : layers) {
            for (GstElement* element : {layer.appSrc, layer.crop}) {
                if (element) {
                    gst_object_unref(element);
                }
            }
            if (layer.pad) {
                gst_object_unref(layer.pad);
            }
            if (layer.caps) {
                gst_caps_unref(layer.caps);
            }
        }
        gst_clear_caps(&canvasCaps);
        for (Drawn& layer : drawn) {
            for (GstElement* element : {layer.appSrc, layer.keyer}) {
                if (element) {
                    gst_object_unref(element);
                }
            }
            if (layer.caps) {
                gst_caps_unref(layer.caps);
            }
            gst_clear_sample(&layer.newest);
            gst_clear_sample(&layer.shown);
            if (layer.rectangle) {
                gst_video_overlay_rectangle_unref(layer.rectangle);
            }
        }
    }
};

namespace {

using SharedPtr = std::shared_ptr<GstSceneSource::Shared>;
using Layer = GstSceneSource::Shared::Layer;

void deleteShared(gpointer data)
{
    delete static_cast<SharedPtr*>(data);
}

int scaled(double fraction, int size)
{
    return static_cast<int>(std::lround(fraction * size));
}

// Crop in pixels needs the source size, which is known once the layer's first frame
// arrived; applied again whenever the source size changes.
void applyCrop(const Layer& layer)
{
    if (layer.sourceWidth <= 0 || layer.sourceHeight <= 0) {
        return;
    }
    const SceneItem& item = layer.item;
    g_object_set(layer.crop, "left", scaled(item.cropLeft, layer.sourceWidth), "right",
                 scaled(item.cropRight, layer.sourceWidth), "top",
                 scaled(item.cropTop, layer.sourceHeight), "bottom",
                 scaled(item.cropBottom, layer.sourceHeight), nullptr);
}

void applyChromaKey(GstElement* keyer, const application::ChromaKey& key)
{
    if (!keyer || !key.enabled) {
        return; // a layer without chroma key has no keyer element
    }
    switch (key.color) {
    case KeyColor::Green:
        gst_util_set_object_arg(G_OBJECT(keyer), "method", "green");
        break;
    case KeyColor::Blue:
        gst_util_set_object_arg(G_OBJECT(keyer), "method", "blue");
        break;
    case KeyColor::Custom: {
        // Validated as #rrggbb.
        const uint rgb = key.customColor.mid(1).toUInt(nullptr, 16);
        gst_util_set_object_arg(G_OBJECT(keyer), "method", "custom");
        g_object_set(keyer, "target-r", (rgb >> 16) & 0xffu, "target-g", (rgb >> 8) & 0xffu, "target-b",
                     rgb & 0xffu, nullptr);
        break;
    }
    }
    g_object_set(keyer, "alpha", 1.0, "angle", static_cast<float>(key.similarity), "noise-level",
                 static_cast<float>(key.smoothness), nullptr);
}

void applyLayer(const Layer& layer, const application::VideoFormat& format)
{
    const SceneItem& item = layer.item;
    g_object_set(layer.pad, "xpos", scaled(item.x, format.width), "ypos",
                 scaled(item.y, format.height), "width",
                 std::max(1, scaled(item.width, format.width)), "height",
                 std::max(1, scaled(item.height, format.height)), "alpha",
                 item.visible ? item.opacity : 0.0, nullptr);
    applyCrop(layer);
}

// Pushes an input sample into every layer that shows the input.
void pushSample(const SharedPtr& shared, const QUuid& inputId, GstSample* sample)
{
    GstBuffer* input = gst_sample_get_buffer(sample);
    if (!input) {
        return;
    }
    GstCaps* caps = gst_sample_get_caps(sample);
    std::lock_guard pushLock(shared->pushMutex);

    struct Target {
        GstElement* appSrc; // reference
        GstCaps* newCaps;   // reference, or nullptr
    };
    std::vector<Target> targets;
    {
        std::lock_guard lock(shared->mutex);
        if (!shared->owner) {
            return;
        }
        for (Layer& layer : shared->layers) {
            if (layer.item.sourceId != inputId) {
                continue;
            }
            GstCaps* newCaps = nullptr;
            if (caps && (!layer.caps || !gst_caps_is_equal(layer.caps, caps))) {
                gst_caps_replace(&layer.caps, caps);
                newCaps = gst_caps_ref(caps);
                const GstStructure* structure = gst_caps_get_structure(caps, 0);
                gst_structure_get_int(structure, "width", &layer.sourceWidth);
                gst_structure_get_int(structure, "height", &layer.sourceHeight);
                applyCrop(layer);
            }
            targets.push_back({GST_ELEMENT(gst_object_ref(layer.appSrc)), newCaps});
        }
        for (GstSceneSource::Shared::Drawn& layer : shared->drawn) {
            if (layer.item.sourceId == inputId && layer.appSrc) {
                GstCaps* newCaps = nullptr;
                if (caps && (!layer.caps || !gst_caps_is_equal(layer.caps, caps))) {
                    gst_caps_replace(&layer.caps, caps);
                    newCaps = gst_caps_ref(caps);
                }
                targets.push_back({GST_ELEMENT(gst_object_ref(layer.appSrc)), newCaps});
            } else if (layer.item.sourceId == inputId) {
                gst_sample_ref(sample);
                gst_clear_sample(&layer.newest);
                layer.newest = sample;
            }
        }
    }

    for (const Target& target : targets) {
        if (target.newCaps) {
            gst_app_src_set_caps(GST_APP_SRC(target.appSrc), target.newCaps);
            gst_caps_unref(target.newCaps);
        }
        // Shares the memory; appsrc stamps the arrival time, and a buffer without duration
        // stays on its compositor pad until the next one arrives.
        GstBuffer* buffer = gst_buffer_copy(input);
        GST_BUFFER_PTS(buffer) = GST_CLOCK_TIME_NONE;
        GST_BUFFER_DTS(buffer) = GST_CLOCK_TIME_NONE;
        GST_BUFFER_DURATION(buffer) = GST_CLOCK_TIME_NONE;
        gst_app_src_push_buffer(GST_APP_SRC(target.appSrc), buffer);
        gst_object_unref(target.appSrc);
    }
}

// Where a drawn layer's picture goes: inside its box, keeping its shape (centred, like the
// compositor's keep-aspect-ratio), after the crop.
PixelGeometry drawnGeometry(const SceneItem& item, const GstVideoInfo& source, const GstVideoInfo& canvas)
{
    const int width = GST_VIDEO_INFO_WIDTH(&source);
    const int height = GST_VIDEO_INFO_HEIGHT(&source);
    const int canvasWidth = GST_VIDEO_INFO_WIDTH(&canvas);
    const int canvasHeight = GST_VIDEO_INFO_HEIGHT(&canvas);
    application::PictureGeometry g;
    g.sourceX = item.cropLeft;
    g.sourceY = item.cropTop;
    g.sourceWidth = std::max(0.0, 1.0 - item.cropLeft - item.cropRight);
    g.sourceHeight = std::max(0.0, 1.0 - item.cropTop - item.cropBottom);
    if (width <= 0 || height <= 0 || g.sourceWidth <= 0.0 || g.sourceHeight <= 0.0) {
        return {};
    }
    const double par = GST_VIDEO_INFO_PAR_D(&source) > 0
                           ? static_cast<double>(GST_VIDEO_INFO_PAR_N(&source)) / GST_VIDEO_INFO_PAR_D(&source)
                           : 1.0;
    const double shape = width * g.sourceWidth * par / (height * g.sourceHeight);
    const double boxWidth = item.width * canvasWidth;
    const double boxHeight = item.height * canvasHeight;
    double drawnWidth = boxWidth;
    double drawnHeight = boxHeight;
    if (shape > boxWidth / boxHeight) {
        drawnHeight = boxWidth / shape;
    } else {
        drawnWidth = boxHeight * shape;
    }
    g.x = (item.x * canvasWidth + (boxWidth - drawnWidth) / 2.0) / canvasWidth;
    g.y = (item.y * canvasHeight + (boxHeight - drawnHeight) / 2.0) / canvasHeight;
    g.width = drawnWidth / canvasWidth;
    g.height = drawnHeight / canvasHeight;
    return pixelGeometry(g, width, height, canvasWidth, canvasHeight);
}

// Draws the drawn layers onto a finished frame (writable, with the given caps).
void drawLayers(GstSceneSource::Shared& shared, GstBuffer* frame, GstCaps* caps)
{
    GstVideoInfo canvas;
    if (!gst_video_info_from_caps(&canvas, caps)) {
        return;
    }
    const bool resized = shared.canvasCaps && !gst_caps_is_equal(shared.canvasCaps, caps);
    gst_caps_replace(&shared.canvasCaps, caps);
    GstVideoOverlayComposition* composition = nullptr;
    for (std::size_t i = 0; i < shared.drawn.size(); ++i) {
        GstSceneSource::Shared::Drawn& layer = shared.drawn[i];
        SceneItem item;
        GstSample* newest = nullptr;
        bool moved = false;
        {
            std::lock_guard lock(shared.mutex);
            item = layer.item;
            newest = std::exchange(layer.newest, nullptr);
            moved = std::exchange(layer.moved, false) || resized;
        }
        if (newest) {
            if (newest != layer.shown) {
                gst_clear_sample(&layer.shown);
                layer.shown = newest;
                moved = true;
            } else {
                gst_sample_unref(newest);
            }
        }
        if (moved) {
            if (layer.rectangle) {
                gst_video_overlay_rectangle_unref(layer.rectangle);
                layer.rectangle = nullptr;
            }
            GstVideoInfo source;
            GstCaps* sourceCaps = layer.shown ? gst_sample_get_caps(layer.shown) : nullptr;
            if (sourceCaps && gst_video_info_from_caps(&source, sourceCaps)) {
                layer.rectangle = layer.picture->render(layer.shown, drawnGeometry(item, source, canvas), canvas);
            }
        }
        if (!layer.rectangle || !item.visible || item.opacity <= 0.0) {
            continue;
        }
        gst_video_overlay_rectangle_set_global_alpha(layer.rectangle, static_cast<gfloat>(item.opacity));
        if (!composition) {
            composition = gst_video_overlay_composition_new(layer.rectangle);
        } else {
            gst_video_overlay_composition_add_rectangle(composition, layer.rectangle);
        }
    }
    if (composition) {
        GstVideoFrame target;
        if (gst_video_frame_map(&target, &canvas, frame, GST_MAP_READWRITE)) {
            gst_video_overlay_composition_blend(composition, &target);
            gst_video_frame_unmap(&target);
        }
        gst_video_overlay_composition_unref(composition);
    }
}

GstPadProbeReturn onFinishedFrame(GstPad* pad, GstPadProbeInfo* info, gpointer data)
{
    GstSceneSource::Shared& shared = **static_cast<SharedPtr*>(data);
    if (GstCaps* caps = gst_pad_get_current_caps(pad)) {
        GstBuffer* buffer = gst_buffer_make_writable(GST_PAD_PROBE_INFO_BUFFER(info));
        GST_PAD_PROBE_INFO_DATA(info) = buffer;
        drawLayers(shared, buffer, caps);
        gst_caps_unref(caps);
    }
    return GST_PAD_PROBE_OK;
}

// A keyed frame of a drawn layer with chroma key.
struct KeyedSink {
    SharedPtr shared;
    std::size_t index; // in Shared::drawn
};

GstFlowReturn onKeyedSample(GstAppSink* sink, gpointer data)
{
    const auto& keyed = *static_cast<KeyedSink*>(data);
    GstSample* sample = gst_app_sink_pull_sample(sink);
    if (!sample) {
        return GST_FLOW_OK;
    }
    std::lock_guard lock(keyed.shared->mutex);
    GstSample*& newest = keyed.shared->drawn[keyed.index].newest;
    gst_clear_sample(&newest);
    newest = sample;
    return GST_FLOW_OK;
}

void pushLastSamples(const SharedPtr& shared, const std::vector<QUuid>& sources)
{
    for (const QUuid& id : sources) {
        if (GstSample* sample = shared->sampleHub->lastSample(id)) {
            pushSample(shared, id, sample);
            gst_sample_unref(sample);
        }
    }
}

GstFlowReturn onNewSample(GstAppSink* sink, gpointer data)
{
    const SharedPtr shared = *static_cast<SharedPtr*>(data);
    GstSample* sample = gst_app_sink_pull_sample(sink);
    if (!sample) {
        return GST_FLOW_OK;
    }
    // Outside the shared mutex: consumers of the hub may call back into pushSample.
    if (shared->publishing.load()) {
        shared->sampleHub->publish(shared->sceneId, sample);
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
                GstSceneSource* owner = nullptr;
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
    case GST_MESSAGE_WARNING: {
        GError* error = nullptr;
        gst_message_parse_warning(message, &error, nullptr);
        qCWarning(lcMedia).noquote() << "GStreamer warning from scene"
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
                GstSceneSource* owner = nullptr;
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
    return makeError(ErrorCode::Unknown, kModule, QStringLiteral("Could not build the scene pipeline."));
}

struct BuiltPipeline {
    GstElement* pipeline = nullptr; // floating reference
    GstElement* appSink = nullptr;  // borrowed
    // Appsinks of the keyed drawn layers (borrowed) and their index in Shared::drawn.
    std::vector<std::pair<GstElement*, std::size_t>> keyedSinks;
};

// First layer drawn onto the finished frames: the first with a chroma key or whose source
// has alpha. The number of layers if none.
std::size_t drawnFrom(const SceneDefinition& scene, const AlphaSources& alphaSources)
{
    const auto first = std::find_if(scene.items.begin(), scene.items.end(), [&](const SceneItem& item) {
        return item.chromaKey.enabled || (alphaSources && alphaSources(item.sourceId));
    });
    return static_cast<std::size_t>(first - scene.items.begin());
}

// Builds the pipeline and fills the shared layers.
Result<BuiltPipeline> buildPipeline(const SceneDefinition& scene,
                                    const application::VideoFormat& format,
                                    GstSceneSource::Shared& shared, std::size_t drawnFrom)
{
    GstElement* compositor = makeCompositor();
    if (!compositor) {
        return missingElement("compositor", kModule);
    }
    auto made = makeElements({"videotestsrc", "capsfilter", "capsfilter", "videoconvert",
                              "capsfilter", "appsink"},
                             kModule);
    if (!made) {
        gst_object_unref(gst_object_ref_sink(compositor));
        return made.error();
    }
    auto& e = made.value();
    GstElement* background = e[0];
    GstElement* appSink = e[5];

    GstElement* pipeline = gst_pipeline_new("fusion-scene");
    gst_bin_add_many(GST_BIN(pipeline), compositor, e[0], e[1], e[2], e[3], e[4], e[5], nullptr);
    const auto fail = [pipeline](core::Error error) -> Result<BuiltPipeline> {
        gst_object_unref(gst_object_ref_sink(pipeline));
        return error;
    };

    const char* blendFormat = kCompositeFormat;
    g_object_set(background, "is-live", TRUE, nullptr);
    gst_util_set_object_arg(G_OBJECT(background), "pattern", "black");
    setCaps(e[1], clockSourceCaps(format, blendFormat));

    gst_util_set_object_arg(G_OBJECT(compositor), "background", "black");
    // One frame of latency absorbs scheduling jitter of the layer branches.
    g_object_set(compositor, "latency", static_cast<guint64>(frameDuration(format)), nullptr);
    if (hasProperty(compositor, "ignore-inactive-pads")) {
        g_object_set(compositor, "ignore-inactive-pads", TRUE, nullptr);
    }
    setCaps(e[2], formatCaps(format, true, blendFormat));
    configureConverter(e[3]);
    setCaps(e[4], appSinkCaps());
    g_object_set(appSink, "max-buffers", 2u, "drop", TRUE, "sync", FALSE, "enable-last-sample",
                 FALSE, nullptr);

    GstPad* backgroundPad = nullptr;
    if (!gst_element_link(e[0], e[1]) ||
        !(backgroundPad = linkToCompositor(e[1], compositor, 0, 1.0)) ||
        !gst_element_link_many(compositor, e[2], e[3], e[4], appSink, nullptr)) {
        if (backgroundPad) {
            gst_object_unref(backgroundPad);
        }
        return fail(buildFailure());
    }
    gst_object_unref(backgroundPad);

    BuiltPipeline built{pipeline, appSink, {}};
    for (std::size_t i = drawnFrom; i < scene.items.size(); ++i) {
        GstSceneSource::Shared::Drawn layer;
        layer.item = scene.items[i];
        if (layer.item.chromaKey.enabled) {
            // Keyed at the input's size; drawn like a picture with alpha.
            auto branch = makeElements({"appsrc", "videoconvert", "alpha", "capsfilter", "appsink"}, kModule);
            if (!branch) {
                return fail(branch.error());
            }
            auto& b = branch.value();
            configureLiveAppSrc(b[0]);
            configureConverter(b[1]);
            setCaps(b[3], gst_caps_from_string("video/x-raw, format=(string)AYUV"));
            g_object_set(b[4], "max-buffers", 1u, "drop", TRUE, "sync", FALSE, "async", FALSE,
                         "enable-last-sample", FALSE, nullptr);
            for (GstElement* element : b) {
                gst_bin_add(GST_BIN(pipeline), element);
            }
            if (!gst_element_link_many(b[0], b[1], b[2], b[3], b[4], nullptr)) {
                return fail(buildFailure());
            }
            layer.appSrc = GST_ELEMENT(gst_object_ref(b[0]));
            layer.keyer = GST_ELEMENT(gst_object_ref(b[2]));
            applyChromaKey(layer.keyer, layer.item.chromaKey);
            built.keyedSinks.emplace_back(b[4], shared.drawn.size());
        }
        shared.drawn.push_back(std::move(layer));
    }
    for (std::size_t i = 0; i < drawnFrom; ++i) {
        auto branch = makeElements({"appsrc", "videoconvert", "videocrop"}, kModule);
        if (!branch) {
            return fail(branch.error());
        }
        auto& b = branch.value();
        configureLiveAppSrc(b[0]);
        configureConverter(b[1]);
        for (GstElement* element : b) {
            gst_bin_add(GST_BIN(pipeline), element);
        }
        GstPad* pad = nullptr;
        if (!gst_element_link_many(b[0], b[1], b[2], nullptr) ||
            !(pad = linkToCompositor(b.back(), compositor, static_cast<guint>(i + 1), 0.0))) {
            return fail(buildFailure());
        }
        // The layer keeps its aspect ratio inside its box.
        if (hasProperty(pad, "sizing-policy")) {
            gst_util_set_object_arg(G_OBJECT(pad), "sizing-policy", "keep-aspect-ratio");
        }
        Layer layer;
        layer.item = scene.items[i];
        layer.appSrc = GST_ELEMENT(gst_object_ref(b[0]));
        layer.crop = GST_ELEMENT(gst_object_ref(b[2]));
        layer.pad = pad;
        applyLayer(layer, format);
        shared.layers.push_back(std::move(layer));
    }

    return built;
}

// Adding, removing or reordering layers, changing a layer's input, or switching its
// chroma key on or off (a keyed layer is drawn, with its own keyer branch).
bool isStructuralChange(const SceneDefinition& before, const SceneDefinition& after)
{
    return !std::equal(before.items.begin(), before.items.end(), after.items.begin(),
                       after.items.end(), [](const SceneItem& a, const SceneItem& b) {
                           return a.id == b.id && a.sourceId == b.sourceId &&
                                  a.chromaKey.enabled == b.chromaKey.enabled;
                       });
}

std::vector<QUuid> layerSources(const SceneDefinition& scene)
{
    std::vector<QUuid> sources;
    for (const SceneItem& item : scene.items) {
        if (std::find(sources.begin(), sources.end(), item.sourceId) == sources.end()) {
            sources.push_back(item.sourceId);
        }
    }
    return sources;
}

} // namespace

GstSceneSource::GstSceneSource(const SceneDefinition& scene, const application::VideoFormat& format,
                               SampleHub& sampleHub, core::SerialExecutor& executor,
                               AlphaSources alphaSources, QObject* parent)
    : SceneSource(scene.id, parent), m_scene(scene), m_format(format),
      m_alphaSources(std::move(alphaSources)), m_sampleHub(sampleHub), m_executor(executor)
{
}

GstSceneSource::~GstSceneSource()
{
    teardown(false);
}

void GstSceneSource::start()
{
    if (m_pipeline) {
        return;
    }
    if (auto initialized = initializeGStreamer(); !initialized) {
        setStatus(inputs::InputStatus::Error, initialized.error().userMessage());
        return;
    }
    auto shared = std::make_shared<Shared>();
    shared->sceneId = m_scene.id;
    shared->sampleHub = &m_sampleHub;
    shared->format = m_format;
    m_drawnFrom = drawnFrom(m_scene, m_alphaSources);
    auto built = buildPipeline(m_scene, m_format, *shared, m_drawnFrom);
    if (!built) {
        qCWarning(lcMedia).noquote() << built.error().toString();
        setStatus(inputs::InputStatus::Error, built.error().userMessage());
        return;
    }
    m_pipeline = GST_ELEMENT(gst_object_ref_sink(built.value().pipeline));
    shared->owner = this;
    shared->pipeline = m_pipeline;
    m_shared = shared;

    GstAppSinkCallbacks callbacks{};
    callbacks.new_sample = &onNewSample;
    gst_app_sink_set_callbacks(GST_APP_SINK(built.value().appSink), &callbacks,
                               new SharedPtr(shared), &deleteShared);
    for (const auto& [sink, index] : built.value().keyedSinks) {
        GstAppSinkCallbacks keyedCallbacks{};
        keyedCallbacks.new_sample = &onKeyedSample;
        gst_app_sink_set_callbacks(GST_APP_SINK(sink), &keyedCallbacks, new KeyedSink{shared, index},
                                   [](gpointer data) { delete static_cast<KeyedSink*>(data); });
    }
    if (!shared->drawn.empty()) {
        GstPad* sinkPad = gst_element_get_static_pad(built.value().appSink, "sink");
        gst_pad_add_probe(sinkPad, GST_PAD_PROBE_TYPE_BUFFER, &onFinishedFrame, new SharedPtr(shared),
                          &deleteShared);
        gst_object_unref(sinkPad);
    }
    GstBus* bus = gst_element_get_bus(m_pipeline);
    gst_bus_set_sync_handler(bus, &onBusMessage, new SharedPtr(shared), &deleteShared);
    gst_object_unref(bus);

    const QUuid sceneId = m_scene.id;
    m_consumerId = m_sampleHub.addConsumer([shared, sceneId](const QUuid& id, GstSample* sample) {
        if (id != sceneId) {
            pushSample(shared, id, sample);
        }
    });
    setStatus(inputs::InputStatus::Starting);

    auto* pipeline = GST_ELEMENT(gst_object_ref(m_pipeline));
    const std::vector<QUuid> sources = layerSources(m_scene);
    m_executor.post([pipeline, shared, sources]() {
        if (gst_element_set_state(pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
            gst_element_post_message(
                pipeline, gst_message_new_application(GST_OBJECT(pipeline),
                                                      gst_structure_new_empty(kStateChangeFailed)));
        } else {
            // Show the layers at once instead of waiting for each input's next frame.
            pushLastSamples(shared, sources);
        }
        gst_object_unref(pipeline);
    });
}

void GstSceneSource::stop()
{
    teardown(false);
    setStatus(inputs::InputStatus::Stopped);
}

void GstSceneSource::stopBlocking()
{
    teardown(true);
    setStatus(inputs::InputStatus::Stopped);
}

void GstSceneSource::update(const SceneDefinition& scene)
{
    const bool structural =
        isStructuralChange(m_scene, scene) || drawnFrom(scene, m_alphaSources) != m_drawnFrom;
    m_scene = scene;
    if (!m_pipeline) {
        return;
    }
    if (structural) {
        teardown(false);
        start();
        return;
    }
    std::lock_guard lock(m_shared->mutex);
    for (std::size_t i = 0; i < m_shared->layers.size(); ++i) {
        Layer& layer = m_shared->layers[i];
        if (!(layer.item == scene.items[i])) {
            layer.item = scene.items[i];
            applyLayer(layer, m_format);
        }
    }
    for (std::size_t i = 0; i < m_shared->drawn.size(); ++i) {
        Shared::Drawn& layer = m_shared->drawn[i];
        const SceneItem& item = scene.items[m_drawnFrom + i];
        if (!(layer.item == item)) {
            // Opacity and visibility need no new picture; the place does.
            SceneItem placeOnly = item;
            placeOnly.opacity = layer.item.opacity;
            placeOnly.visible = layer.item.visible;
            layer.moved = layer.moved || !(placeOnly == layer.item);
            if (!(item.chromaKey == layer.item.chromaKey)) {
                applyChromaKey(layer.keyer, item.chromaKey);
            }
            layer.item = item;
        }
    }
}

void GstSceneSource::teardown(bool blocking)
{
    if (!m_pipeline) {
        return;
    }
    // After this, no input thread pushes into this pipeline any more.
    m_sampleHub.removeConsumer(m_consumerId);
    SharedPtr shared = std::exchange(m_shared, nullptr);
    {
        std::lock_guard lock(shared->mutex);
        shared->owner = nullptr;
        shared->pendingFrame = QVideoFrame();
        shared->publishing = false;
    }
    m_sampleHub.forget(m_scene.id);

    GstElement* pipeline = std::exchange(m_pipeline, nullptr);
    m_executor.post([pipeline]() {
        gst_element_set_state(pipeline, GST_STATE_NULL);
        gst_object_unref(pipeline);
    });
    if (blocking) {
        m_executor.waitIdle();
    }
}

void GstSceneSource::handleFrame(const QVideoFrame& frame)
{
    if (status() != inputs::InputStatus::Running) {
        setStatus(inputs::InputStatus::Running);
    }
    deliverFrame(frame);
}

void GstSceneSource::handleBusMessage(GstMessage* message)
{
    QString text;
    if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_ERROR) {
        GError* error = nullptr;
        gchar* debug = nullptr;
        gst_message_parse_error(message, &error, &debug);
        text = takeGErrorMessage(error);
        qCWarning(lcMedia).noquote() << "Scene pipeline error:" << text << "|"
                                     << QString::fromUtf8(debug ? debug : "");
        g_free(debug);
    } else if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_APPLICATION) {
        const GstStructure* structure = gst_message_get_structure(message);
        if (!structure || !gst_structure_has_name(structure, kStateChangeFailed)) {
            return;
        }
        text = tr("The scene could not be started.");
    } else {
        return;
    }
    teardown(false);
    setStatus(inputs::InputStatus::Error, text);
}

GstSceneSourceFactory::GstSceneSourceFactory(SampleHub& sampleHub) : m_sampleHub(sampleHub) {}

GstSceneSourceFactory::~GstSceneSourceFactory() = default;

std::unique_ptr<scenes::SceneSource>
GstSceneSourceFactory::create(const SceneDefinition& scene, const application::VideoFormat& format)
{
    return std::make_unique<GstSceneSource>(scene, format, m_sampleHub, m_executor, m_alphaSources);
}

} // namespace fusion::media
