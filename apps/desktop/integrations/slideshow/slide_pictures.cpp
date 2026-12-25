#include "slideshow/slide_pictures.h"

#include <QImageReader>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace fusion::slideshow {

using application::SlideTransition;

QImage slidePicture(const QString& file, QSize frame, const application::PicturePlacement& placement)
{
    if (frame.isEmpty()) {
        return {};
    }
    QImageReader reader(file);
    reader.setAutoTransform(true);
    QSize size = reader.size();
    if (!size.isValid() || size.isEmpty()) {
        return {};
    }
    // Upright size: a picture taken with the camera turned is stored on its side.
    const bool turned = reader.transformation().testFlag(QImageIOHandler::TransformationRotate90);
    if (turned) {
        size.transpose();
    }
    const application::PictureGeometry g = application::pictureGeometry(
        application::clampedPlacement(placement), static_cast<double>(size.width()) / size.height(),
        static_cast<double>(frame.width()) / frame.height());
    const QRectF target(g.x * frame.width(), g.y * frame.height(), g.width * frame.width(), g.height * frame.height());
    if (target.isEmpty() || g.sourceWidth <= 0.0 || g.sourceHeight <= 0.0) {
        return {};
    }
    // Decoding at the size needed is much faster for large photos: the shown part of the
    // picture at the size it gets in the frame, never larger than the file. The reader
    // scales before it turns the picture, so it gets the stored (not the upright) shape.
    const double scale = std::min(1.0, std::max(target.width() / (g.sourceWidth * size.width()),
                                                target.height() / (g.sourceHeight * size.height())));
    QSize decoded(std::max(1, static_cast<int>(std::ceil(size.width() * scale))),
                  std::max(1, static_cast<int>(std::ceil(size.height() * scale))));
    if (scale < 1.0 && reader.supportsOption(QImageIOHandler::ScaledSize)) {
        reader.setScaledSize(turned ? decoded.transposed() : decoded);
    }
    const QImage picture = reader.read();
    if (picture.isNull()) {
        return {};
    }
    QImage image(frame, QImage::Format_ARGB32);
    image.fill(Qt::black);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRectF source(g.sourceX * picture.width(), g.sourceY * picture.height(), g.sourceWidth * picture.width(),
                        g.sourceHeight * picture.height());
    painter.drawImage(target, picture, source);
    painter.end();
    return image;
}

namespace {

// Slow at the start and the end: movements look calm.
double eased(double t)
{
    return t * t * (3.0 - 2.0 * t);
}

} // namespace

QImage composeSlides(const QImage& from, const QImage& to, SlideTransition transition, double progress)
{
    const double t = std::clamp(progress, 0.0, 1.0);
    if (to.isNull()) {
        return from;
    }
    if (from.isNull() || transition == SlideTransition::Cut || t >= 1.0) {
        return t > 0.0 || from.isNull() ? to : from;
    }
    if (t <= 0.0) {
        return from;
    }
    const int w = to.width();
    const int h = to.height();
    QImage frame(to.size(), QImage::Format_ARGB32);
    frame.fill(Qt::black);
    QPainter painter(&frame);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const double e = eased(t);
    switch (transition) {
    case SlideTransition::Cut:
    case SlideTransition::Random:
    case SlideTransition::Fade:
        painter.drawImage(0, 0, from);
        painter.setOpacity(t);
        painter.drawImage(0, 0, to);
        break;
    case SlideTransition::FadeThroughBlack:
        if (t < 0.5) {
            painter.setOpacity(1.0 - 2.0 * t);
            painter.drawImage(0, 0, from);
        } else {
            painter.setOpacity(2.0 * t - 1.0);
            painter.drawImage(0, 0, to);
        }
        break;
    case SlideTransition::PushLeft: {
        const int shift = qRound(e * w);
        painter.drawImage(-shift, 0, from);
        painter.drawImage(w - shift, 0, to);
        break;
    }
    case SlideTransition::PushRight: {
        const int shift = qRound(e * w);
        painter.drawImage(shift, 0, from);
        painter.drawImage(shift - w, 0, to);
        break;
    }
    case SlideTransition::PushUp: {
        const int shift = qRound(e * h);
        painter.drawImage(0, -shift, from);
        painter.drawImage(0, h - shift, to);
        break;
    }
    case SlideTransition::PushDown: {
        const int shift = qRound(e * h);
        painter.drawImage(0, shift, from);
        painter.drawImage(0, shift - h, to);
        break;
    }
    case SlideTransition::WipeLeft: {
        // The edge comes in from the right; the new picture is behind it.
        const int edge = w - qRound(e * w);
        painter.drawImage(0, 0, from);
        painter.drawImage(QRect(edge, 0, w - edge, h), to, QRect(edge, 0, w - edge, h));
        break;
    }
    case SlideTransition::WipeRight: {
        const int edge = qRound(e * w);
        painter.drawImage(0, 0, from);
        painter.drawImage(QRect(0, 0, edge, h), to, QRect(0, 0, edge, h));
        break;
    }
    case SlideTransition::ZoomIn: {
        const double scale = 0.3 + 0.7 * e;
        const QSize size(qRound(w * scale), qRound(h * scale));
        painter.drawImage(0, 0, from);
        painter.setOpacity(std::min(1.0, 2.0 * t));
        painter.drawImage(QRect(QPoint((w - size.width()) / 2, (h - size.height()) / 2), size), to);
        break;
    }
    }
    painter.end();
    return frame;
}

} // namespace fusion::slideshow
