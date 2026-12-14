#pragma once

#include "application/picture_placement.h"

#include <cstdint>

typedef struct _GstBuffer GstBuffer;
typedef struct _GstVideoFrame GstVideoFrame;

namespace fusion::media {

// A picture style (application::PictureStyle) in pixels of one canvas, with the border
// colour in BT.709 limited range, as the program's pictures are.
struct StylePixels {
    int border = 0;
    int radius = 0;
    int shadow = 0;
    bool mirror = false;
    double opacity = 1.0;
    std::uint8_t borderY = 235;
    std::uint8_t borderU = 128;
    std::uint8_t borderV = 128;

    // The outline of the picture changes (border or round corners).
    [[nodiscard]] bool shapes() const { return border > 0 || radius > 0; }
    // Anything to draw besides the opacity.
    [[nodiscard]] bool draws() const { return shapes() || mirror || shadow > 0; }
};
[[nodiscard]] StylePixels stylePixels(const application::PictureStyle& style, int canvasHeight);

// Mirrors an AYUV picture of the whole box, makes its corners transparent and draws the
// border. The opacity is left to the caller (global alpha of the overlay).
void styleAyuv(GstVideoFrame* frame, const StylePixels& style);

// The same, and the opacity, on the box (even place and size) of an NV12 picture whose
// surroundings are black: the corners and a fading picture go towards black.
void styleNv12(GstVideoFrame* frame, int x, int y, int width, int height, const StylePixels& style);

// AYUV picture (owned by the caller) of the shadow of a box of the given size, or nullptr
// without a shadow. Its top left lies at (offsetX, offsetY) from the box's top left.
[[nodiscard]] GstBuffer* makeShadow(int width, int height, const StylePixels& style, int& offsetX, int& offsetY,
                                    int& shadowWidth, int& shadowHeight);

} // namespace fusion::media
