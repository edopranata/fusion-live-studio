#pragma once

#include "application/slideshow.h"

#include <QImage>
#include <QSize>
#include <QString>

namespace fusion::slideshow {

// A picture file drawn into a frame of the given size (QImage::Format_ARGB32, opaque, black
// where the picture does not reach), placed as the placement says (fit, fill, stretched into
// its box; cropped) with application::pictureGeometry, as Preview and Program place an
// input's picture; turned upright as its camera noted (EXIF). Large files are decoded at
// the size needed. Null if the file cannot be read. The placement's style is not drawn.
[[nodiscard]] QImage slidePicture(const QString& file, QSize frame, const application::PicturePlacement& placement);

// The frame of a change from one picture to the next at progress 0..1 (0: from, 1: to).
// Both have the same size; Random must have been replaced by a transition before.
[[nodiscard]] QImage composeSlides(const QImage& from, const QImage& to, application::SlideTransition transition,
                                   double progress);

} // namespace fusion::slideshow
