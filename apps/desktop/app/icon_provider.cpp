#include "icon_provider.h"

#include "core/logging.h"

#include <QColor>
#include <QFile>
#include <QPainter>
#include <QSvgRenderer>

namespace fusion::ui {

namespace {

constexpr int kDefaultSize = 24;

} // namespace

IconProvider::IconProvider()
    : QQuickImageProvider(QQuickImageProvider::Image)
{
}

QImage IconProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize)
{
    const int slash = id.indexOf(QLatin1Char('/'));
    const QString name = slash < 0 ? id : id.left(slash);
    const QColor color(slash < 0 ? QStringLiteral("#ffffff")
                                 : QLatin1Char('#') + id.mid(slash + 1));

    const QSize outSize(requestedSize.width() > 0 ? requestedSize.width() : kDefaultSize,
                        requestedSize.height() > 0 ? requestedSize.height() : kDefaultSize);
    if (size != nullptr) {
        *size = outSize;
    }
    QImage image(outSize, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);

    QFile file(QStringLiteral(":/icons/lucide/%1.svg").arg(name));
    if (!file.open(QIODevice::ReadOnly)) {
        qCWarning(lcUi) << "Unknown icon" << name;
        return image;
    }
    QByteArray svg = file.readAll();
    svg.replace("currentColor", color.name(QColor::HexRgb).toLatin1());

    QSvgRenderer renderer(svg);
    if (!renderer.isValid()) {
        qCWarning(lcUi) << "Icon" << name << "could not be read";
        return image;
    }
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(color.alphaF());
    renderer.render(&painter);
    return image;
}

} // namespace fusion::ui
