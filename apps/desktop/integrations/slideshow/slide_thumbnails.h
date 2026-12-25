#pragma once

#include "application/picture_placement.h"

#include <QQuickImageProvider>
#include <QSize>
#include <QString>

#include <optional>

namespace fusion::slideshow {

// Pictures of a slideshow's pictures for QML, as they are shown in the frame (placed with
// slidePicture): image://slide/<key>, see slidePreviewKey. Drawn on Qt's image loading
// threads, never the UI thread, in the frame's shape, inside the size asked for
// (160 × 90 when none).
class SlideThumbnailProvider final : public QQuickImageProvider {
public:
    // Name under which the provider is added to the QML engine.
    static constexpr auto kName = "slide";

    SlideThumbnailProvider();

    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;
};

// What a preview shows: a picture file, its placement, in a frame of this shape.
struct SlidePreview {
    QString file;
    application::PicturePlacement placement;
    QSize frame{1920, 1080};

    bool operator==(const SlidePreview&) const = default;
};

// Text that names a preview in an image address, and back: URL-safe, so file names with any
// characters survive QML's handling of the address. Nothing if the key is not valid.
[[nodiscard]] QString slidePreviewKey(const SlidePreview& preview);
[[nodiscard]] std::optional<SlidePreview> slidePreviewFromKey(const QString& key);

} // namespace fusion::slideshow
