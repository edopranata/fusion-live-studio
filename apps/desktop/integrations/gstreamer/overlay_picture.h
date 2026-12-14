#pragma once

#include "gstreamer/picture_placer.h"

#include <gst/video/video.h>

typedef struct _GstVideoOverlayRectangle GstVideoOverlayRectangle;

namespace fusion::media {

struct PixelBox {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    [[nodiscard]] bool isEmpty() const { return width <= 0 || height <= 0; }
};

// Smallest part of a picture with four bytes a pixel that is not fully transparent; empty
// if none. alphaByte: where the alpha is in a pixel (3 for BGRA, 0 for AYUV).
[[nodiscard]] PixelBox visiblePart(const guint8* data, int stride, int width, int height, int alphaByte);

// Byte of the alpha in a pixel of a format with four bytes a pixel and alpha, or -1.
[[nodiscard]] int alphaByteOf(GstVideoFormat format);

// Turns a picture into an AYUV overlay rectangle at its place on a canvas, for blending onto
// NV12 frames. A picture with alpha is cut to its visible part first, so a lower third
// costs its strip and not the whole picture. Keeps its converter for the next picture of
// the same size and place. One thread at a time.
class OverlayPicture {
public:
    OverlayPicture() = default;
    ~OverlayPicture();
    OverlayPicture(const OverlayPicture&) = delete;
    OverlayPicture& operator=(const OverlayPicture&) = delete;

    // nullptr when nothing of it shows. The caller owns the rectangle.
    [[nodiscard]] GstVideoOverlayRectangle* render(GstSample* sample, const PixelGeometry& place,
                                                   const GstVideoInfo& canvas);

private:
    GstVideoConverter* m_converter = nullptr;
    GstVideoInfo m_in{};
    GstVideoInfo m_out{};
    PixelSpan m_sourceX;
    PixelSpan m_sourceY;
    bool m_warned = false;
};

} // namespace fusion::media
