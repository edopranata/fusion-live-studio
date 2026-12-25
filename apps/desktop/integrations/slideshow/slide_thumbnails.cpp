#include "slideshow/slide_thumbnails.h"

#include "slideshow/slide_pictures.h"

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace fusion::slideshow {

namespace {

constexpr auto kKeyOptions = QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals;
constexpr int kMaxSide = 4096; // a preview larger than this is not asked for by the dialog

} // namespace

QString slidePreviewKey(const SlidePreview& preview)
{
    const QJsonObject json{{QStringLiteral("file"), preview.file},
                           {QStringLiteral("picture"), application::placementToJson(preview.placement)},
                           {QStringLiteral("w"), preview.frame.width()},
                           {QStringLiteral("h"), preview.frame.height()}};
    return QString::fromLatin1(QJsonDocument(json).toJson(QJsonDocument::Compact).toBase64(kKeyOptions));
}

std::optional<SlidePreview> slidePreviewFromKey(const QString& key)
{
    const auto decoded = QByteArray::fromBase64Encoding(key.toLatin1(), kKeyOptions | QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded) {
        return std::nullopt;
    }
    const QJsonObject json = QJsonDocument::fromJson(*decoded).object();
    SlidePreview preview;
    preview.file = json.value(QStringLiteral("file")).toString();
    if (preview.file.isEmpty()) {
        return std::nullopt;
    }
    preview.placement = application::placementFromJson(json.value(QStringLiteral("picture")).toObject());
    const QSize frame(json.value(QStringLiteral("w")).toInt(), json.value(QStringLiteral("h")).toInt());
    if (frame.width() > 0 && frame.height() > 0) {
        preview.frame = frame;
    }
    return preview;
}

SlideThumbnailProvider::SlideThumbnailProvider()
    : QQuickImageProvider(QQuickImageProvider::Image, QQmlImageProviderBase::ForceAsynchronousImageLoading)
{
}

QImage SlideThumbnailProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize)
{
    QImage image;
    if (const std::optional<SlidePreview> preview = slidePreviewFromKey(id)) {
        const QSize box = requestedSize.isValid() && !requestedSize.isEmpty()
                              ? requestedSize.boundedTo(QSize(kMaxSide, kMaxSide))
                              : QSize(160, 90);
        const QSize frame = preview->frame.scaled(box, Qt::KeepAspectRatio).expandedTo(QSize(1, 1));
        image = slidePicture(preview->file, frame, preview->placement);
    }
    if (size) {
        *size = image.size();
    }
    return image;
}

} // namespace fusion::slideshow
