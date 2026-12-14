#include "gstreamer/program_layers.h"

#include "core/logging.h"
#include "gstreamer/picture_placer.h"
#include "gstreamer/overlay_picture.h"
#include "gstreamer/picture_style.h"

#include <gst/gst.h>
#include <gst/video/video-overlay-composition.h>
#include <gst/video/video.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace fusion::media {

using application::LayerPosition;

namespace {

constexpr double kCornerSize = 0.3;    // of the picture, for corner positions
constexpr double kCornerMargin = 0.03; // of the picture height

// Where a source picture goes on the program picture.
PixelGeometry placeOn(const GstVideoInfo& program, const GstVideoInfo& source, LayerPosition position,
                      const application::PicturePlacement& placement)
{
    const double canvasShape = static_cast<double>(GST_VIDEO_INFO_WIDTH(&program)) / GST_VIDEO_INFO_HEIGHT(&program);
    const double shape = static_cast<double>(GST_VIDEO_INFO_WIDTH(&source)) * GST_VIDEO_INFO_PAR_N(&source) /
                         (static_cast<double>(GST_VIDEO_INFO_HEIGHT(&source)) * GST_VIDEO_INFO_PAR_D(&source));
    application::PicturePlacement wanted = placement;
    if (position != LayerPosition::Auto) {
        wanted.fit = application::PictureFit::Fit;
    }
    application::PictureGeometry g = application::pictureGeometry(wanted, shape, canvasShape);
    if (position != LayerPosition::Auto && position != LayerPosition::Full) {
        g.width *= kCornerSize;
        g.height *= kCornerSize;
        const bool left = position == LayerPosition::TopLeft || position == LayerPosition::BottomLeft;
        const bool top = position == LayerPosition::TopLeft || position == LayerPosition::TopRight;
        const double side = kCornerMargin / canvasShape;
        g.x = left ? side : 1.0 - g.width - side;
        g.y = top ? kCornerMargin : 1.0 - g.height - kCornerMargin;
    }
    return pixelGeometry(g, GST_VIDEO_INFO_WIDTH(&source), GST_VIDEO_INFO_HEIGHT(&source),
                         GST_VIDEO_INFO_WIDTH(&program), GST_VIDEO_INFO_HEIGHT(&program));
}

// Smallest part of a mapped frame with four bytes a pixel that is not fully transparent.
PixelBox visiblePart(const GstVideoFrame& frame, int alphaByte)
{
    return media::visiblePart(static_cast<const guint8*>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0)),
                              GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0), GST_VIDEO_FRAME_WIDTH(&frame),
                              GST_VIDEO_FRAME_HEIGHT(&frame), alphaByte);
}

} // namespace

struct ProgramLayers::Channel {
    // Guarded by m_mutex.
    QUuid input;
    LayerPosition position = LayerPosition::Auto;
    application::PicturePlacement placement;
    GstSample* newest = nullptr; // owned; not yet drawn
    bool restart = false;        // another input: forget the picture
    bool moved = false;          // another place for the same picture

    // Only used by draw().
    GstSample* shown = nullptr;                   // owned; the sample in rectangle
    GstVideoOverlayRectangle* rectangle = nullptr; // owned; null: nothing to see
    GstVideoOverlayRectangle* shadow = nullptr;    // owned; under rectangle, or null
    double opacity = 0.0;      // fading in and out
    double styleOpacity = 1.0; // of the picture's style
    GstVideoConverter* converter = nullptr;
    GstVideoInfo converterIn;
    GstVideoInfo converterOut;
    PixelSpan converterX; // part of the source
    PixelSpan converterY;

    ~Channel()
    {
        gst_clear_sample(&newest);
        forget();
        if (converter) {
            gst_video_converter_free(converter);
        }
    }

    void forget()
    {
        gst_clear_sample(&shown);
        if (rectangle) {
            gst_video_overlay_rectangle_unref(rectangle);
            rectangle = nullptr;
        }
        if (shadow) {
            gst_video_overlay_rectangle_unref(shadow);
            shadow = nullptr;
        }
    }

    // Converts the shown sample to its size and place on the program picture.
    void render(const GstVideoInfo& program, LayerPosition where, const application::PicturePlacement& how)
    {
        if (rectangle) {
            gst_video_overlay_rectangle_unref(rectangle);
            rectangle = nullptr;
        }
        const StylePixels style = stylePixels(how.style, GST_VIDEO_INFO_HEIGHT(&program));
        styleOpacity = style.opacity;
        GstVideoInfo in;
        GstCaps* caps = shown ? gst_sample_get_caps(shown) : nullptr;
        GstBuffer* buffer = shown ? gst_sample_get_buffer(shown) : nullptr;
        if (!caps || !buffer || !gst_video_info_from_caps(&in, caps)) {
            return;
        }
        const PixelGeometry place = placeOn(program, in, where, how);
        if (place.isEmpty()) {
            return;
        }
        PixelBox box{place.canvasX.start, place.canvasY.start, place.canvasX.size, place.canvasY.size};
        PixelSpan sourceX = place.sourceX;
        PixelSpan sourceY = place.sourceY;
        GstVideoFrame source;
        if (!gst_video_frame_map(&source, &in, buffer, GST_MAP_READ)) {
            return;
        }
        // A text at its full size: convert only the part with something in it.
        // Not with a border, round corners or a shadow: they follow the whole box.
        const bool cut = GST_VIDEO_INFO_FORMAT(&in) == GST_VIDEO_FORMAT_BGRA && box.width == sourceX.size &&
                         box.height == sourceY.size && !style.draws();
        if (cut) {
            const auto take = [&](const PixelBox& part) {
                source.data[0] = static_cast<guint8*>(source.data[0]) +
                                 static_cast<gsize>(part.y) * GST_VIDEO_FRAME_PLANE_STRIDE(&source, 0) + static_cast<gsize>(part.x) * 4;
                source.info.width = in.width = part.width;
                source.info.height = in.height = part.height;
            };
            take({sourceX.start, sourceY.start, sourceX.size, sourceY.size});
            const PixelBox part = visiblePart(source, 3);
            if (part.width == 0) {
                gst_video_frame_unmap(&source);
                return;
            }
            take(part);
            sourceX = {0, part.width};
            sourceY = {0, part.height};
            box = {box.x + part.x, box.y + part.y, part.width, part.height};
        }
        GstVideoInfo out;
        gst_video_info_set_format(&out, GST_VIDEO_FORMAT_AYUV, static_cast<guint>(box.width),
                                  static_cast<guint>(box.height));
        out.colorimetry = program.colorimetry; // blended without another color conversion
        out.fps_n = in.fps_n; // the converter insists on equal rates
        out.fps_d = in.fps_d;
        out.interlace_mode = in.interlace_mode;
        if (!converter || !gst_video_info_is_equal(&converterIn, &in) || !gst_video_info_is_equal(&converterOut, &out) ||
            !(converterX == sourceX) || !(converterY == sourceY)) {
            if (converter) {
                gst_video_converter_free(converter);
            }
            converter = gst_video_converter_new(
                &in, &out,
                gst_structure_new("options", GST_VIDEO_CONVERTER_OPT_THREADS, G_TYPE_UINT, 4u,
                                  GST_VIDEO_CONVERTER_OPT_SRC_X, G_TYPE_INT, sourceX.start,
                                  GST_VIDEO_CONVERTER_OPT_SRC_Y, G_TYPE_INT, sourceY.start,
                                  GST_VIDEO_CONVERTER_OPT_SRC_WIDTH, G_TYPE_INT, sourceX.size,
                                  GST_VIDEO_CONVERTER_OPT_SRC_HEIGHT, G_TYPE_INT, sourceY.size, nullptr));
            converterX = sourceX;
            converterY = sourceY;
            converterIn = in;
            converterOut = out;
            if (!converter) {
                qCWarning(lcMedia) << "A layer's picture format cannot be shown";
                gst_video_frame_unmap(&source);
                return;
            }
        }
        GstBuffer* picture = gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&out), nullptr);
        GstVideoFrame target;
        if (!gst_video_frame_map(&target, &out, picture, GST_MAP_READWRITE)) {
            gst_video_frame_unmap(&source);
            gst_buffer_unref(picture);
            return;
        }
        gst_video_converter_frame(converter, &source, &target);
        if (style.draws()) {
            styleAyuv(&target, style);
        }
        const PixelBox part = GST_VIDEO_INFO_HAS_ALPHA(&in) && !cut && !style.draws() ? visiblePart(target, 0)
                                                                                 : PixelBox{0, 0, box.width, box.height};
        gst_video_frame_unmap(&target);
        gst_video_frame_unmap(&source);
        if (part.width > 0) {
            gsize offset[GST_VIDEO_MAX_PLANES] = {static_cast<gsize>(part.y) * GST_VIDEO_INFO_PLANE_STRIDE(&out, 0) +
                                                  static_cast<gsize>(part.x) * 4};
            gint stride[GST_VIDEO_MAX_PLANES] = {GST_VIDEO_INFO_PLANE_STRIDE(&out, 0)};
            gst_buffer_add_video_meta_full(picture, GST_VIDEO_FRAME_FLAG_NONE, GST_VIDEO_FORMAT_AYUV,
                                           static_cast<guint>(part.width), static_cast<guint>(part.height), 1, offset, stride);
            rectangle = gst_video_overlay_rectangle_new_raw(picture, box.x + part.x, box.y + part.y,
                                                            static_cast<guint>(part.width), static_cast<guint>(part.height),
                                                            GST_VIDEO_OVERLAY_FORMAT_FLAG_NONE);
        }
        gst_buffer_unref(picture);
        renderShadow(box, style);
    }

    // The shadow only changes with the box and the style, not with every frame.
    PixelBox shadowBox;
    StylePixels shadowStyle;
    void renderShadow(const PixelBox& box, const StylePixels& style)
    {
        const bool same = shadow && box.x == shadowBox.x && box.y == shadowBox.y && box.width == shadowBox.width &&
                          box.height == shadowBox.height && style.shadow == shadowStyle.shadow &&
                          style.radius == shadowStyle.radius;
        if (same) {
            return;
        }
        if (shadow) {
            gst_video_overlay_rectangle_unref(shadow);
            shadow = nullptr;
        }
        int dx = 0, dy = 0, width = 0, height = 0;
        GstBuffer* picture = makeShadow(box.width, box.height, style, dx, dy, width, height);
        if (!picture) {
            return;
        }
        shadow = gst_video_overlay_rectangle_new_raw(picture, box.x + dx, box.y + dy, static_cast<guint>(width),
                                                     static_cast<guint>(height), GST_VIDEO_OVERLAY_FORMAT_FLAG_NONE);
        gst_buffer_unref(picture);
        shadowBox = box;
        shadowStyle = style;
    }
};

ProgramLayers::ProgramLayers()
{
    for (auto& channel : m_channels) {
        channel = std::make_unique<Channel>();
    }
}

ProgramLayers::~ProgramLayers()
{
    gst_clear_caps(&m_programCaps);
}

std::vector<QUuid> ProgramLayers::set(const Layers& layers)
{
    std::vector<QUuid> fresh;
    std::lock_guard lock(m_mutex);
    for (std::size_t i = 0; i < layers.size(); ++i) {
        Channel& channel = *m_channels[i];
        const bool otherInput = channel.input != layers[i].input;
        if (!layers[i].input.isNull() && otherInput) {
            fresh.push_back(layers[i].input);
            gst_clear_sample(&channel.newest);
            channel.restart = true;
        } else if (!layers[i].input.isNull() &&
                   (channel.position != layers[i].position || !(channel.placement == layers[i].placement))) {
            channel.moved = true; // the picture stays in view while it is dragged
        }
        // A layer that goes off keeps its picture and place while it fades out.
        channel.input = layers[i].input;
        if (!layers[i].input.isNull()) {
            channel.position = layers[i].position;
            channel.placement = layers[i].placement;
            m_active = true;
        }
    }
    return fresh;
}

void ProgramLayers::push(const QUuid& inputId, GstSample* sample)
{
    if (!active() || inputId.isNull()) {
        return;
    }
    std::lock_guard lock(m_mutex);
    for (auto& channel : m_channels) {
        if (channel->input == inputId) {
            gst_sample_ref(sample);
            gst_clear_sample(&channel->newest);
            channel->newest = sample;
        }
    }
}

void ProgramLayers::draw(GstBuffer* frame, GstCaps* caps)
{
    GstVideoInfo program;
    if (!gst_video_info_from_caps(&program, caps)) {
        return;
    }
    const double fps = GST_VIDEO_INFO_FPS_N(&program) > 0
                           ? static_cast<double>(GST_VIDEO_INFO_FPS_N(&program)) / GST_VIDEO_INFO_FPS_D(&program)
                           : 30.0;
    const double step = 1000.0 / fps / kLayerFadeMs;
    // The project's format changed: the layers get a new size.
    const bool resized = m_programCaps && !gst_caps_is_equal(m_programCaps, caps);
    gst_caps_replace(&m_programCaps, caps);
    GstVideoOverlayComposition* composition = nullptr;
    bool active = false;
    for (auto& owned : m_channels) {
        Channel& channel = *owned;
        GstSample* newest = nullptr;
        bool on = false;
        bool moved = false;
        LayerPosition position = LayerPosition::Auto;
        application::PicturePlacement placement;
        {
            std::lock_guard lock(m_mutex);
            on = !channel.input.isNull();
            position = channel.position;
            placement = channel.placement;
            moved = std::exchange(channel.moved, false) || resized;
            newest = std::exchange(channel.newest, nullptr);
            if (std::exchange(channel.restart, false)) {
                channel.forget();
            }
        }
        if (newest) {
            if (newest != channel.shown) {
                gst_clear_sample(&channel.shown);
                channel.shown = newest;
                moved = true;
            } else {
                gst_sample_unref(newest);
            }
        }
        if (moved && channel.shown) {
            channel.render(program, position, placement);
        }
        if (on && channel.shown) {
            channel.opacity = std::min(1.0, channel.opacity + step);
        } else if (!on) {
            channel.opacity = std::max(0.0, channel.opacity - step);
            if (channel.opacity <= 0.0) {
                channel.forget();
            }
        }
        active = active || on || channel.opacity > 0.0;
        if (!channel.rectangle || channel.opacity <= 0.0) {
            continue;
        }
        const auto add = [&composition](GstVideoOverlayRectangle* rectangle, double alpha) {
            gst_video_overlay_rectangle_set_global_alpha(rectangle, static_cast<gfloat>(alpha));
            if (!composition) {
                composition = gst_video_overlay_composition_new(rectangle);
            } else {
                gst_video_overlay_composition_add_rectangle(composition, rectangle);
            }
        };
        if (channel.shadow) {
            add(channel.shadow, channel.opacity * channel.styleOpacity);
        }
        add(channel.rectangle, channel.opacity * channel.styleOpacity);
    }
    if (composition) {
        GstVideoFrame target;
        if (gst_video_frame_map(&target, &program, frame, GST_MAP_READWRITE)) {
            gst_video_overlay_composition_blend(composition, &target);
            gst_video_frame_unmap(&target);
        }
        gst_video_overlay_composition_unref(composition);
    }
    if (!active) {
        // Unless a layer went on meanwhile.
        std::lock_guard lock(m_mutex);
        m_active = std::any_of(m_channels.begin(), m_channels.end(),
                               [](const auto& channel) { return !channel->input.isNull(); });
    }
}

} // namespace fusion::media
