#include "application/picture_placement.h"

#include "application/input_definition.h"
#include "application/scene_definition.h"

#include <QJsonObject>

#include <algorithm>
#include <cmath>

namespace fusion::application {

namespace {

double within(double value, double low, double high, double fallback)
{
    return std::isfinite(value) ? std::clamp(value, low, high) : fallback;
}

void clampCrop(double& first, double& second)
{
    first = within(first, 0.0, kMaxCropPerAxis, 0.0);
    second = within(second, 0.0, kMaxCropPerAxis - first, 0.0);
}

} // namespace

QString pictureFitName(PictureFit fit)
{
    switch (fit) {
    case PictureFit::Fit: return QStringLiteral("fit");
    case PictureFit::Fill: return QStringLiteral("fill");
    case PictureFit::Custom: return QStringLiteral("custom");
    }
    return QStringLiteral("fit");
}

PicturePlacement clampedPlacement(PicturePlacement p)
{
    if (p.fit == PictureFit::Custom) {
        p.x = within(p.x, kMinItemPosition, kMaxItemPosition, 0.0);
        p.y = within(p.y, kMinItemPosition, kMaxItemPosition, 0.0);
        p.width = within(p.width, kMinItemSize, kMaxItemSize, 1.0);
        p.height = within(p.height, kMinItemSize, kMaxItemSize, 1.0);
    } else {
        p.x = p.y = 0.0;
        p.width = p.height = 1.0;
    }
    clampCrop(p.cropLeft, p.cropRight);
    clampCrop(p.cropTop, p.cropBottom);
    p.style.borderWidth = std::clamp(p.style.borderWidth, 0, kMaxBorderWidth);
    p.style.borderColor |= 0xff000000u;
    p.style.cornerRadius = std::clamp(p.style.cornerRadius, 0, kMaxCornerRadius);
    p.style.opacity = within(p.style.opacity, 0.0, 1.0, 1.0);
    p.style.shadow = std::clamp(p.style.shadow, 0, kMaxShadow);
    return p;
}

PicturePlacement placementFromJson(const QJsonObject& json)
{
    if (json.isEmpty()) {
        return {};
    }
    PicturePlacement p;
    const QString fit = json.value(QStringLiteral("fit")).toString();
    for (const PictureFit known : {PictureFit::Fill, PictureFit::Custom}) {
        if (fit == pictureFitName(known)) {
            p.fit = known;
        }
    }
    p.x = json.value(QStringLiteral("x")).toDouble(0.0);
    p.y = json.value(QStringLiteral("y")).toDouble(0.0);
    p.width = json.value(QStringLiteral("width")).toDouble(1.0);
    p.height = json.value(QStringLiteral("height")).toDouble(1.0);
    p.cropLeft = json.value(QStringLiteral("crop_left")).toDouble(0.0);
    p.cropTop = json.value(QStringLiteral("crop_top")).toDouble(0.0);
    p.cropRight = json.value(QStringLiteral("crop_right")).toDouble(0.0);
    p.cropBottom = json.value(QStringLiteral("crop_bottom")).toDouble(0.0);
    p.style.borderWidth = json.value(QStringLiteral("border_width")).toInt(0);
    if (const QString color = json.value(QStringLiteral("border_color")).toString();
        color.size() == 7 && color.startsWith(QLatin1Char('#'))) {
        bool ok = false;
        const uint rgb = color.mid(1).toUInt(&ok, 16);
        if (ok) {
            p.style.borderColor = 0xff000000u | rgb;
        }
    }
    p.style.cornerRadius = json.value(QStringLiteral("corner_radius")).toInt(0);
    p.style.opacity = json.value(QStringLiteral("opacity")).toDouble(1.0);
    p.style.mirror = json.value(QStringLiteral("mirror")).toBool(false);
    p.style.shadow = json.value(QStringLiteral("shadow")).toInt(0);
    return clampedPlacement(p);
}

QJsonObject placementToJson(const PicturePlacement& placement)
{
    const PicturePlacement p = clampedPlacement(placement);
    QJsonObject json{{QStringLiteral("fit"), pictureFitName(p.fit)},
                     {QStringLiteral("x"), p.x},
                     {QStringLiteral("y"), p.y},
                     {QStringLiteral("width"), p.width},
                     {QStringLiteral("height"), p.height},
                     {QStringLiteral("crop_left"), p.cropLeft},
                     {QStringLiteral("crop_top"), p.cropTop},
                     {QStringLiteral("crop_right"), p.cropRight},
                     {QStringLiteral("crop_bottom"), p.cropBottom}};
    if (!p.style.isDefault()) {
        json.insert(QStringLiteral("border_width"), p.style.borderWidth);
        json.insert(QStringLiteral("border_color"),
                    QStringLiteral("#%1").arg(p.style.borderColor & 0xffffffu, 6, 16, QLatin1Char('0')));
        json.insert(QStringLiteral("corner_radius"), p.style.cornerRadius);
        json.insert(QStringLiteral("opacity"), p.style.opacity);
        json.insert(QStringLiteral("mirror"), p.style.mirror);
        json.insert(QStringLiteral("shadow"), p.style.shadow);
    }
    return json;
}

PicturePlacement picturePlacement(const InputDefinition& input)
{
    return placementFromJson(input.settings.value(QLatin1String(input_settings::kPicture)).toObject());
}

void setPicturePlacement(InputDefinition& input, const PicturePlacement& placement)
{
    const PicturePlacement p = clampedPlacement(placement);
    if (p.isDefault()) {
        input.settings.remove(QLatin1String(input_settings::kPicture));
        return;
    }
    input.settings.insert(QLatin1String(input_settings::kPicture), placementToJson(p));
}

PictureGeometry pictureGeometry(const PicturePlacement& placement, double sourceShape, double canvasShape)
{
    PictureGeometry g;
    g.sourceX = placement.cropLeft;
    g.sourceY = placement.cropTop;
    g.sourceWidth = 1.0 - placement.cropLeft - placement.cropRight;
    g.sourceHeight = 1.0 - placement.cropTop - placement.cropBottom;
    if (placement.fit == PictureFit::Custom) {
        g.x = placement.x;
        g.y = placement.y;
        g.width = placement.width;
        g.height = placement.height;
        return g;
    }
    // Above 1: the picture is wider than the canvas.
    const double ratio = sourceShape * g.sourceWidth / g.sourceHeight / canvasShape;
    if (!std::isfinite(ratio) || ratio <= 0.0) {
        return g;
    }
    if (placement.fit == PictureFit::Fit) {
        g.width = std::min(1.0, ratio);
        g.height = std::min(1.0, 1.0 / ratio);
        g.x = (1.0 - g.width) / 2.0;
        g.y = (1.0 - g.height) / 2.0;
    } else if (ratio > 1.0) {
        const double visible = g.sourceWidth / ratio;
        g.sourceX += (g.sourceWidth - visible) / 2.0;
        g.sourceWidth = visible;
    } else {
        const double visible = g.sourceHeight * ratio;
        g.sourceY += (g.sourceHeight - visible) / 2.0;
        g.sourceHeight = visible;
    }
    return g;
}

PicturePlacement placementWithFit(PicturePlacement placement, PictureFit fit)
{
    placement.fit = fit;
    placement.x = placement.y = 0.0;
    placement.width = placement.height = 1.0;
    return placement;
}

PicturePlacement placementWithBox(PicturePlacement placement, double sourceShape, double canvasShape, double x,
                                  double y, double width, double height)
{
    if (placement.fit == PictureFit::Fill) {
        const PictureGeometry g = pictureGeometry(placement, sourceShape, canvasShape);
        placement.cropLeft = g.sourceX;
        placement.cropTop = g.sourceY;
        placement.cropRight = 1.0 - g.sourceX - g.sourceWidth;
        placement.cropBottom = 1.0 - g.sourceY - g.sourceHeight;
    }
    placement.fit = PictureFit::Custom;
    placement.x = x;
    placement.y = y;
    placement.width = width;
    placement.height = height;
    return placement;
}

PicturePlacement placementWithCrop(PicturePlacement placement, CropEdge edge, double value)
{
    const auto limited = [value](double opposite) {
        return std::clamp(std::isfinite(value) ? value : 0.0, 0.0, std::max(0.0, kMaxCropPerAxis - opposite));
    };
    switch (edge) {
    case CropEdge::Left: placement.cropLeft = limited(placement.cropRight); break;
    case CropEdge::Right: placement.cropRight = limited(placement.cropLeft); break;
    case CropEdge::Top: placement.cropTop = limited(placement.cropBottom); break;
    case CropEdge::Bottom: placement.cropBottom = limited(placement.cropTop); break;
    }
    return placement;
}

} // namespace fusion::application
