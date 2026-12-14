#include "gstreamer/picture_placer.h"

#include "core/logging.h"
#include "gstreamer/picture_style.h"

#include <gst/gst.h>
#include <gst/video/video.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace fusion::media {

namespace {

int even(double value)
{
    return static_cast<int>(std::lround(value / 2.0)) * 2;
}

// Cuts off what lies outside the canvas, together with its part of the source. An empty
// size means that nothing is visible.
void span(double start, double size, double sourceStart, double sourceSize, int canvas, int source, PixelSpan& from,
          PixelSpan& to)
{
    const double first = std::max(0.0, start);
    const double last = std::min(1.0, start + size);
    if (last <= first || size <= 0.0) {
        return;
    }
    const double scale = sourceSize / size;
    const double sourceFirst = sourceStart + (first - start) * scale;
    const double sourceLast = sourceStart + (last - start) * scale;
    to.start = std::clamp(even(first * canvas), 0, canvas - 2);
    to.size = std::clamp(even(last * canvas) - to.start, 2, canvas - to.start);
    from.start = std::clamp(even(sourceFirst * source), 0, std::max(0, source - 2));
    from.size = std::clamp(even(sourceLast * source) - from.start, std::min(2, source), source - from.start);
}

} // namespace

PixelGeometry pixelGeometry(const application::PictureGeometry& g, int sourceWidth, int sourceHeight, int canvasWidth,
                            int canvasHeight)
{
    PixelGeometry pixels;
    span(g.x, g.width, g.sourceX, g.sourceWidth, canvasWidth, sourceWidth, pixels.sourceX, pixels.canvasX);
    span(g.y, g.height, g.sourceY, g.sourceHeight, canvasHeight, sourceHeight, pixels.sourceY, pixels.canvasY);
    return pixels;
}

struct PicturePlacer::Private {
    GstVideoConverter* converter = nullptr;
    GstVideoInfo in;
    GstVideoInfo out;
    PixelGeometry pixels;
    bool warned = false;

    ~Private() { reset(); }
    void reset()
    {
        if (converter) {
            gst_video_converter_free(converter);
            converter = nullptr;
        }
    }
};

PicturePlacer::PicturePlacer() : d(std::make_unique<Private>()) {}

PicturePlacer::~PicturePlacer() = default;

GstSample* PicturePlacer::place(GstSample* sample, const application::PicturePlacement& placement,
                                const application::VideoFormat& canvas)
{
    GstVideoInfo in;
    GstCaps* caps = gst_sample_get_caps(sample);
    GstBuffer* buffer = gst_sample_get_buffer(sample);
    if (!caps || !buffer || !gst_video_info_from_caps(&in, caps)) {
        return nullptr;
    }
    const int width = GST_VIDEO_INFO_WIDTH(&in);
    const int height = GST_VIDEO_INFO_HEIGHT(&in);
    const double shape = static_cast<double>(width) * GST_VIDEO_INFO_PAR_N(&in) /
                         (static_cast<double>(height) * GST_VIDEO_INFO_PAR_D(&in));
    const application::PictureGeometry g =
        application::pictureGeometry(placement, shape, static_cast<double>(canvas.width) / canvas.height);
    const PixelGeometry pixels = pixelGeometry(g, width, height, canvas.width, canvas.height);

    GstVideoInfo out;
    gst_video_info_set_format(&out, GST_VIDEO_FORMAT_NV12, static_cast<guint>(canvas.width),
                              static_cast<guint>(canvas.height));
    gst_video_colorimetry_from_string(&out.colorimetry, "bt709");
    out.fps_n = in.fps_n; // the converter insists on equal rates and fields
    out.fps_d = in.fps_d;
    out.interlace_mode = in.interlace_mode;

    GstBuffer* picture = gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&out), nullptr);
    if (!picture) {
        return nullptr;
    }
    GstVideoFrame target;
    if (!gst_video_frame_map(&target, &out, picture, GST_MAP_READWRITE)) {
        gst_buffer_unref(picture);
        return nullptr;
    }
    bool done = false;
    if (pixels.isEmpty()) {
        // Moved off the canvas altogether.
        std::memset(GST_VIDEO_FRAME_PLANE_DATA(&target, 0), 16,
                    static_cast<std::size_t>(GST_VIDEO_FRAME_PLANE_STRIDE(&target, 0)) * static_cast<std::size_t>(canvas.height));
        std::memset(GST_VIDEO_FRAME_PLANE_DATA(&target, 1), 128,
                    static_cast<std::size_t>(GST_VIDEO_FRAME_PLANE_STRIDE(&target, 1)) *
                        static_cast<std::size_t>((canvas.height + 1) / 2));
        done = true;
    } else {
        if (!d->converter || !gst_video_info_is_equal(&d->in, &in) || !gst_video_info_is_equal(&d->out, &out) ||
            !(d->pixels == pixels)) {
            d->reset();
            d->in = in;
            d->out = out;
            d->pixels = pixels;
            d->converter = gst_video_converter_new(
                &in, &out,
                gst_structure_new("options", GST_VIDEO_CONVERTER_OPT_SRC_X, G_TYPE_INT, pixels.sourceX.start,
                                  GST_VIDEO_CONVERTER_OPT_SRC_Y, G_TYPE_INT, pixels.sourceY.start,
                                  GST_VIDEO_CONVERTER_OPT_SRC_WIDTH, G_TYPE_INT, pixels.sourceX.size,
                                  GST_VIDEO_CONVERTER_OPT_SRC_HEIGHT, G_TYPE_INT, pixels.sourceY.size,
                                  GST_VIDEO_CONVERTER_OPT_DEST_X, G_TYPE_INT, pixels.canvasX.start,
                                  GST_VIDEO_CONVERTER_OPT_DEST_Y, G_TYPE_INT, pixels.canvasY.start,
                                  GST_VIDEO_CONVERTER_OPT_DEST_WIDTH, G_TYPE_INT, pixels.canvasX.size,
                                  GST_VIDEO_CONVERTER_OPT_DEST_HEIGHT, G_TYPE_INT, pixels.canvasY.size,
                                  GST_VIDEO_CONVERTER_OPT_FILL_BORDER, G_TYPE_BOOLEAN, TRUE,
                                  GST_VIDEO_CONVERTER_OPT_BORDER_ARGB, G_TYPE_UINT, 0xff000000u,
                                  GST_VIDEO_CONVERTER_OPT_THREADS, G_TYPE_UINT, 4u, nullptr));
        }
        GstVideoFrame source;
        if (!d->converter) {
            if (!std::exchange(d->warned, true)) {
                qCWarning(lcMedia) << "The picture of an input cannot be placed: its format cannot be converted";
            }
        } else if (gst_video_frame_map(&source, &in, buffer, GST_MAP_READ)) {
            gst_video_converter_frame(d->converter, &source, &target);
            gst_video_frame_unmap(&source);
            if (!placement.style.isDefault()) {
                styleNv12(&target, pixels.canvasX.start, pixels.canvasY.start, pixels.canvasX.size,
                          pixels.canvasY.size, stylePixels(placement.style, canvas.height));
            }
            done = true;
        }
    }
    gst_video_frame_unmap(&target);
    GstSample* result = nullptr;
    if (done) {
        GstCaps* outCaps = gst_video_info_to_caps(&out);
        result = gst_sample_new(picture, outCaps, nullptr, nullptr);
        gst_caps_unref(outCaps);
    }
    gst_buffer_unref(picture);
    return result;
}

} // namespace fusion::media
