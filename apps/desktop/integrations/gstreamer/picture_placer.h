#pragma once

#include "application/picture_placement.h"
#include "application/project.h"

#include <memory>

typedef struct _GstSample GstSample;

namespace fusion::media {

// Part of an axis in pixels.
struct PixelSpan {
    int start = 0;
    int size = 0;

    bool operator==(const PixelSpan&) const = default;
};

// A picture geometry in pixels, without what lies outside the canvas. Even numbers: the
// formats share colour between two pixels.
struct PixelGeometry {
    PixelSpan sourceX, sourceY, canvasX, canvasY;

    bool operator==(const PixelGeometry&) const = default;
    [[nodiscard]] bool isEmpty() const { return canvasX.size == 0 || canvasY.size == 0; }
};
[[nodiscard]] PixelGeometry pixelGeometry(const application::PictureGeometry& geometry, int sourceWidth,
                                          int sourceHeight, int canvasWidth, int canvasHeight);

// Draws an input's picture onto a black canvas of the program's size, where its placement
// says (crop, stretch, position). One thread at a time.
class PicturePlacer {
public:
    PicturePlacer();
    ~PicturePlacer();
    PicturePlacer(const PicturePlacer&) = delete;
    PicturePlacer& operator=(const PicturePlacer&) = delete;

    // A new sample (owned by the caller) in the compositors' format, or nullptr if the
    // picture's format cannot be converted.
    [[nodiscard]] GstSample* place(GstSample* sample, const application::PicturePlacement& placement,
                                   const application::VideoFormat& canvas);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

} // namespace fusion::media
