#include "gstreamer/picture_style.h"

#include <gst/gst.h>
#include <gst/video/video.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace fusion::media {

namespace {

constexpr double kShadowAlpha = 0.6;

// Signed distance of a point to a box with round corners (negative inside).
double boxDistance(double px, double py, double width, double height, double radius)
{
    radius = std::min({radius, width / 2.0, height / 2.0});
    const double qx = std::abs(px - width / 2.0) - (width / 2.0 - radius);
    const double qy = std::abs(py - height / 2.0) - (height / 2.0 - radius);
    const double outside = std::hypot(std::max(qx, 0.0), std::max(qy, 0.0));
    return outside + std::min(std::max(qx, qy), 0.0) - radius;
}

double coverage(double distance)
{
    return std::clamp(0.5 - distance, 0.0, 1.0);
}

// Share of the pixel at (px, py) (its centre) covered by the picture, and by the picture
// inside its border.
std::pair<double, double> covers(double px, double py, int width, int height, const StylePixels& s)
{
    const double outer = coverage(boxDistance(px, py, width, height, s.radius));
    if (s.border <= 0) {
        return {outer, 1.0};
    }
    const double innerWidth = width - 2.0 * s.border;
    const double innerHeight = height - 2.0 * s.border;
    if (innerWidth <= 0.0 || innerHeight <= 0.0) {
        return {outer, 0.0};
    }
    const double inner = coverage(boxDistance(px - s.border, py - s.border, innerWidth, innerHeight,
                                              std::max(0, s.radius - s.border)));
    return {outer, inner};
}

std::uint8_t mix(double from, double to, double share)
{
    return static_cast<std::uint8_t>(std::clamp(std::lround(from + (to - from) * share), 0L, 255L));
}

// Calls visit(x, y) for the pixels near the edges, where the outline changes anything, or
// for every pixel.
template <typename Visit>
void forEdges(int width, int height, int band, bool all, Visit visit)
{
    for (int y = 0; y < height; ++y) {
        if (all || y < band || y >= height - band) {
            for (int x = 0; x < width; ++x) {
                visit(x, y);
            }
        } else {
            for (int x = 0; x < std::min(band, width); ++x) {
                visit(x, y);
            }
            for (int x = std::max(band, width - band); x < width; ++x) {
                visit(x, y);
            }
        }
    }
}

} // namespace

StylePixels stylePixels(const application::PictureStyle& style, int canvasHeight)
{
    const double scale = canvasHeight / 1080.0;
    const auto pixels = [scale](int value) { return value > 0 ? std::max(1, static_cast<int>(std::lround(value * scale))) : 0; };
    StylePixels s;
    s.border = pixels(style.borderWidth);
    s.radius = pixels(style.cornerRadius);
    s.shadow = pixels(style.shadow);
    s.mirror = style.mirror;
    s.opacity = style.opacity;
    const double r = ((style.borderColor >> 16) & 0xff) / 255.0;
    const double g = ((style.borderColor >> 8) & 0xff) / 255.0;
    const double b = (style.borderColor & 0xff) / 255.0;
    const double luma = 0.2126 * r + 0.7152 * g + 0.0722 * b;
    s.borderY = static_cast<std::uint8_t>(std::lround(16.0 + 219.0 * luma));
    s.borderU = static_cast<std::uint8_t>(std::clamp(std::lround(128.0 + 224.0 * (b - luma) / 1.8556), 16L, 240L));
    s.borderV = static_cast<std::uint8_t>(std::clamp(std::lround(128.0 + 224.0 * (r - luma) / 1.5748), 16L, 240L));
    return s;
}

void styleAyuv(GstVideoFrame* frame, const StylePixels& s)
{
    const int width = GST_VIDEO_FRAME_WIDTH(frame);
    const int height = GST_VIDEO_FRAME_HEIGHT(frame);
    auto* data = static_cast<std::uint8_t*>(GST_VIDEO_FRAME_PLANE_DATA(frame, 0));
    const int stride = GST_VIDEO_FRAME_PLANE_STRIDE(frame, 0);
    if (s.mirror) {
        for (int y = 0; y < height; ++y) {
            auto* row = reinterpret_cast<std::uint32_t*>(data + static_cast<std::ptrdiff_t>(y) * stride);
            std::reverse(row, row + width);
        }
    }
    if (!s.shapes()) {
        return;
    }
    const int band = std::max(s.radius, s.border) + 1;
    forEdges(width, height, band, false, [&](int x, int y) {
        const auto [outer, inner] = covers(x + 0.5, y + 0.5, width, height, s);
        if (outer >= 1.0 && inner >= 1.0) {
            return;
        }
        std::uint8_t* p = data + static_cast<std::ptrdiff_t>(y) * stride + static_cast<std::ptrdiff_t>(x) * 4;
        p[0] = static_cast<std::uint8_t>(std::lround(p[0] * outer));
        if (inner < 1.0) {
            p[1] = mix(s.borderY, p[1], inner);
            p[2] = mix(s.borderU, p[2], inner);
            p[3] = mix(s.borderV, p[3], inner);
        }
    });
}

void styleNv12(GstVideoFrame* frame, int left, int top, int width, int height, const StylePixels& s)
{
    auto* luma = static_cast<std::uint8_t*>(GST_VIDEO_FRAME_PLANE_DATA(frame, 0));
    auto* chroma = static_cast<std::uint8_t*>(GST_VIDEO_FRAME_PLANE_DATA(frame, 1));
    const int lumaStride = GST_VIDEO_FRAME_PLANE_STRIDE(frame, 0);
    const int chromaStride = GST_VIDEO_FRAME_PLANE_STRIDE(frame, 1);
    const auto lumaAt = [&](int x, int y) {
        return luma + static_cast<std::ptrdiff_t>(top + y) * lumaStride + left + x;
    };
    const auto chromaAt = [&](int x, int y) { // x, y in luma pixels of the box, even
        return chroma + static_cast<std::ptrdiff_t>((top + y) / 2) * chromaStride + ((left + x) / 2) * 2;
    };
    if (s.mirror) {
        for (int y = 0; y < height; ++y) {
            std::reverse(lumaAt(0, y), lumaAt(0, y) + width);
        }
        for (int y = 0; y < height; y += 2) {
            auto* row = reinterpret_cast<std::uint16_t*>(chromaAt(0, y));
            std::reverse(row, row + width / 2);
        }
    }
    // The opacity: towards black, by table, over the whole box.
    const bool fades = s.opacity < 1.0;
    std::uint8_t borderY = s.borderY;
    std::uint8_t borderU = s.borderU;
    std::uint8_t borderV = s.borderV;
    if (fades) {
        std::array<std::uint8_t, 256> lumaTable{};
        std::array<std::uint8_t, 256> chromaTable{};
        for (int v = 0; v < 256; ++v) {
            lumaTable[static_cast<std::size_t>(v)] = mix(16.0, v, s.opacity);
            chromaTable[static_cast<std::size_t>(v)] = mix(128.0, v, s.opacity);
        }
        for (int y = 0; y < height; ++y) {
            std::uint8_t* p = lumaAt(0, y);
            for (int x = 0; x < width; ++x) {
                p[x] = lumaTable[p[x]];
            }
        }
        for (int y = 0; y < height; y += 2) {
            std::uint8_t* p = chromaAt(0, y);
            for (int x = 0; x < width; ++x) {
                p[x] = chromaTable[p[x]];
            }
        }
        borderY = lumaTable[borderY];
        borderU = chromaTable[borderU];
        borderV = chromaTable[borderV];
    }
    if (!s.shapes()) {
        return;
    }
    // The outline: only near the edges.
    const int band = std::max(s.radius, s.border) + 2;
    forEdges(width, height, band, false, [&](int x, int y) {
        const auto [outer, inner] = covers(x + 0.5, y + 0.5, width, height, s);
        if (outer >= 1.0 && inner >= 1.0) {
            return;
        }
        std::uint8_t* p = lumaAt(x, y);
        *p = mix(16.0, borderY + (*p - borderY) * inner, outer);
    });
    forEdges(width / 2, height / 2, band / 2 + 1, false, [&](int cx, int cy) {
        const auto [outer, inner] = covers(cx * 2 + 1.0, cy * 2 + 1.0, width, height, s);
        if (outer >= 1.0 && inner >= 1.0) {
            return;
        }
        std::uint8_t* p = chromaAt(cx * 2, cy * 2);
        p[0] = mix(128.0, borderU + (p[0] - borderU) * inner, outer);
        p[1] = mix(128.0, borderV + (p[1] - borderV) * inner, outer);
    });
}

GstBuffer* makeShadow(int width, int height, const StylePixels& s, int& offsetX, int& offsetY, int& shadowWidth,
                      int& shadowHeight)
{
    if (s.shadow <= 0 || width <= 0 || height <= 0) {
        return nullptr;
    }
    const int margin = s.shadow;
    const int shift = std::max(1, s.shadow / 2);
    shadowWidth = width + 2 * margin;
    shadowHeight = height + 2 * margin;
    offsetX = shift - margin;
    offsetY = shift - margin;
    GstVideoInfo info;
    gst_video_info_set_format(&info, GST_VIDEO_FORMAT_AYUV, static_cast<guint>(shadowWidth),
                              static_cast<guint>(shadowHeight));
    GstBuffer* buffer = gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&info), nullptr);
    GstVideoFrame frame;
    if (!buffer || !gst_video_frame_map(&frame, &info, buffer, GST_MAP_WRITE)) {
        if (buffer) {
            gst_buffer_unref(buffer);
        }
        return nullptr;
    }
    auto* data = static_cast<std::uint8_t*>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0));
    const int stride = GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0);
    for (int y = 0; y < shadowHeight; ++y) {
        std::uint8_t* p = data + static_cast<std::ptrdiff_t>(y) * stride;
        for (int x = 0; x < shadowWidth; ++x, p += 4) {
            const double d = boxDistance(x + 0.5 - margin, y + 0.5 - margin, width, height, s.radius);
            const double t = std::clamp(d / margin, 0.0, 1.0);
            const double fade = (1.0 - t) * (1.0 - t);
            p[0] = static_cast<std::uint8_t>(std::lround(255.0 * kShadowAlpha * fade));
            p[1] = 16;
            p[2] = 128;
            p[3] = 128;
        }
    }
    gst_video_frame_unmap(&frame);
    gst_buffer_add_video_meta(buffer, GST_VIDEO_FRAME_FLAG_NONE, GST_VIDEO_FORMAT_AYUV,
                              static_cast<guint>(shadowWidth), static_cast<guint>(shadowHeight));
    return buffer;
}

} // namespace fusion::media
