#include "gstreamer/overlay_picture.h"

#include "core/logging.h"

#include <gst/video/video-overlay-composition.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace fusion::media {

namespace {

// Two pixels at a time: a row of a full-size text is mostly transparent.
int firstVisible(const guint8* row, int width, int alphaByte, std::uint64_t mask)
{
    int x = 0;
    for (; x + 2 <= width; x += 2) {
        std::uint64_t pair = 0;
        std::memcpy(&pair, row + static_cast<std::size_t>(x) * 4, sizeof(pair));
        if (pair & mask) {
            break;
        }
    }
    for (; x < width; ++x) {
        if (row[x * 4 + alphaByte] != 0) {
            return x;
        }
    }
    return width;
}

int lastVisible(const guint8* row, int first, int width, int alphaByte, std::uint64_t mask)
{
    int x = width - 1;
    for (; x - 1 > first; x -= 2) {
        std::uint64_t pair = 0;
        std::memcpy(&pair, row + static_cast<std::size_t>(x - 1) * 4, sizeof(pair));
        if (pair & mask) {
            break;
        }
    }
    while (x > first && row[x * 4 + alphaByte] == 0) {
        --x;
    }
    return x;
}

} // namespace

PixelBox visiblePart(const guint8* data, int stride, int width, int height, int alphaByte)
{
    const std::uint64_t mask = (std::uint64_t{0xff} << (8 * alphaByte)) | (std::uint64_t{0xff} << (8 * (alphaByte + 4)));
    int left = width;
    int right = -1;
    int top = -1;
    int bottom = -1;
    for (int y = 0; y < height; ++y) {
        const guint8* row = data + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride);
        const int first = firstVisible(row, width, alphaByte, mask);
        if (first == width) {
            continue;
        }
        left = std::min(left, first);
        right = std::max(right, lastVisible(row, first, width, alphaByte, mask));
        top = top < 0 ? y : top;
        bottom = y;
    }
    return right < 0 ? PixelBox{} : PixelBox{left, top, right - left + 1, bottom - top + 1};
}

int alphaByteOf(GstVideoFormat format)
{
    switch (format) {
    case GST_VIDEO_FORMAT_BGRA:
    case GST_VIDEO_FORMAT_RGBA:
        return 3;
    case GST_VIDEO_FORMAT_ARGB:
    case GST_VIDEO_FORMAT_ABGR:
    case GST_VIDEO_FORMAT_AYUV:
        return 0;
    default:
        return -1;
    }
}

OverlayPicture::~OverlayPicture()
{
    if (m_converter) {
        gst_video_converter_free(m_converter);
    }
}

GstVideoOverlayRectangle* OverlayPicture::render(GstSample* sample, const PixelGeometry& place,
                                                 const GstVideoInfo& canvas)
{
    GstVideoInfo in;
    GstCaps* caps = sample ? gst_sample_get_caps(sample) : nullptr;
    GstBuffer* buffer = sample ? gst_sample_get_buffer(sample) : nullptr;
    if (!caps || !buffer || !gst_video_info_from_caps(&in, caps) || place.isEmpty()) {
        return nullptr;
    }
    GstVideoFrame source;
    if (!gst_video_frame_map(&source, &in, buffer, GST_MAP_READ)) {
        return nullptr;
    }
    PixelSpan sourceX = place.sourceX;
    PixelSpan sourceY = place.sourceY;
    PixelSpan canvasX = place.canvasX;
    PixelSpan canvasY = place.canvasY;
    const int alphaByte = alphaByteOf(GST_VIDEO_INFO_FORMAT(&in));
    if (alphaByte >= 0) {
        const int stride = GST_VIDEO_FRAME_PLANE_STRIDE(&source, 0);
        const auto* data = static_cast<const guint8*>(GST_VIDEO_FRAME_PLANE_DATA(&source, 0)) +
                           static_cast<std::size_t>(sourceY.start) * static_cast<std::size_t>(stride) +
                           static_cast<std::size_t>(sourceX.start) * 4;
        const PixelBox part = visiblePart(data, stride, sourceX.size, sourceY.size, alphaByte);
        if (part.isEmpty()) {
            gst_video_frame_unmap(&source);
            return nullptr;
        }
        // The visible part's place on the canvas, at the picture's scale.
        const auto cut = [](PixelSpan& from, PixelSpan& to, int start, int size) {
            const double scale = static_cast<double>(to.size) / from.size;
            const int first = to.start + static_cast<int>(std::floor(start * scale));
            const int end = to.start + std::min(to.size, static_cast<int>(std::ceil((start + size) * scale)));
            from = {from.start + start, size};
            to = {first, std::max(1, end - first)};
        };
        cut(sourceX, canvasX, part.x, part.width);
        cut(sourceY, canvasY, part.y, part.height);
    }

    GstVideoInfo out;
    gst_video_info_set_format(&out, GST_VIDEO_FORMAT_AYUV, static_cast<guint>(canvasX.size),
                              static_cast<guint>(canvasY.size));
    out.colorimetry = canvas.colorimetry; // blended without another colour conversion
    out.fps_n = in.fps_n; // the converter insists on equal rates
    out.fps_d = in.fps_d;
    out.interlace_mode = in.interlace_mode;
    if (!m_converter || !gst_video_info_is_equal(&m_in, &in) || !gst_video_info_is_equal(&m_out, &out) ||
        !(m_sourceX == sourceX) || !(m_sourceY == sourceY)) {
        if (m_converter) {
            gst_video_converter_free(m_converter);
        }
        m_converter = gst_video_converter_new(
            &in, &out,
            gst_structure_new("options", GST_VIDEO_CONVERTER_OPT_THREADS, G_TYPE_UINT, 4u,
                              GST_VIDEO_CONVERTER_OPT_SRC_X, G_TYPE_INT, sourceX.start,
                              GST_VIDEO_CONVERTER_OPT_SRC_Y, G_TYPE_INT, sourceY.start,
                              GST_VIDEO_CONVERTER_OPT_SRC_WIDTH, G_TYPE_INT, sourceX.size,
                              GST_VIDEO_CONVERTER_OPT_SRC_HEIGHT, G_TYPE_INT, sourceY.size, nullptr));
        m_in = in;
        m_out = out;
        m_sourceX = sourceX;
        m_sourceY = sourceY;
        if (!m_converter) {
            if (!m_warned) {
                qCWarning(lcMedia) << "A scene layer's picture format cannot be shown";
                m_warned = true;
            }
            gst_video_frame_unmap(&source);
            return nullptr;
        }
    }
    GstBuffer* picture = gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&out), nullptr);
    GstVideoFrame target;
    if (!gst_video_frame_map(&target, &out, picture, GST_MAP_WRITE)) {
        gst_video_frame_unmap(&source);
        gst_buffer_unref(picture);
        return nullptr;
    }
    gst_video_converter_frame(m_converter, &source, &target);
    gst_video_frame_unmap(&target);
    gst_video_frame_unmap(&source);
    gsize offset[GST_VIDEO_MAX_PLANES] = {0};
    gint stride[GST_VIDEO_MAX_PLANES] = {GST_VIDEO_INFO_PLANE_STRIDE(&out, 0)};
    gst_buffer_add_video_meta_full(picture, GST_VIDEO_FRAME_FLAG_NONE, GST_VIDEO_FORMAT_AYUV,
                                   static_cast<guint>(canvasX.size), static_cast<guint>(canvasY.size), 1, offset,
                                   stride);
    GstVideoOverlayRectangle* rectangle = gst_video_overlay_rectangle_new_raw(
        picture, canvasX.start, canvasY.start, static_cast<guint>(canvasX.size), static_cast<guint>(canvasY.size),
        GST_VIDEO_OVERLAY_FORMAT_FLAG_NONE);
    gst_buffer_unref(picture);
    return rectangle;
}

} // namespace fusion::media
