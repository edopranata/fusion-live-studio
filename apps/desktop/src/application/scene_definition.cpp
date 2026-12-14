#include "application/scene_definition.h"

#include <QRegularExpression>

#include <cmath>
#include <set>

namespace fusion::application {

using core::ErrorCode;
using core::makeError;

namespace {

constexpr auto kModule = "application.scene";

core::Error invalid(const QString& description)
{
    return makeError(ErrorCode::InvalidArgument, kModule, description);
}

bool inRange(double value, double low, double high)
{
    return std::isfinite(value) && value >= low && value <= high;
}

} // namespace

QString keyColorName(KeyColor color)
{
    switch (color) {
    case KeyColor::Green:
        return QStringLiteral("green");
    case KeyColor::Blue:
        return QStringLiteral("blue");
    case KeyColor::Custom:
        return QStringLiteral("custom");
    }
    return QStringLiteral("green");
}

std::optional<KeyColor> keyColorFromName(const QString& name)
{
    for (const KeyColor color : {KeyColor::Green, KeyColor::Blue, KeyColor::Custom}) {
        if (keyColorName(color) == name) {
            return color;
        }
    }
    return std::nullopt;
}

QJsonObject chromaKeyToJson(const ChromaKey& key)
{
    return QJsonObject{{QStringLiteral("enabled"), key.enabled},
                       {QStringLiteral("color"), keyColorName(key.color)},
                       {QStringLiteral("custom_color"), key.customColor},
                       {QStringLiteral("similarity"), key.similarity},
                       {QStringLiteral("smoothness"), key.smoothness}};
}

std::optional<ChromaKey> chromaKeyFromJson(const QJsonObject& json)
{
    ChromaKey key;
    key.enabled = json.value(QStringLiteral("enabled")).toBool(key.enabled);
    const auto color =
        keyColorFromName(json.value(QStringLiteral("color")).toString(keyColorName(key.color)));
    if (!color) {
        return std::nullopt;
    }
    key.color = *color;
    key.customColor = json.value(QStringLiteral("custom_color")).toString(key.customColor);
    key.similarity = json.value(QStringLiteral("similarity")).toInt(key.similarity);
    key.smoothness = json.value(QStringLiteral("smoothness")).toDouble(key.smoothness);
    return key;
}

core::Result<void> validateSceneItem(const SceneItem& item)
{
    if (item.id.isNull() || item.sourceId.isNull()) {
        return invalid(QStringLiteral("Scene item id or source is missing."));
    }
    if (!inRange(item.x, kMinItemPosition, kMaxItemPosition) ||
        !inRange(item.y, kMinItemPosition, kMaxItemPosition)) {
        return invalid(QStringLiteral("Scene item position is out of range."));
    }
    if (!inRange(item.width, kMinItemSize, kMaxItemSize) ||
        !inRange(item.height, kMinItemSize, kMaxItemSize)) {
        return invalid(QStringLiteral("Scene item size is out of range."));
    }
    if (!inRange(item.opacity, 0.0, 1.0)) {
        return invalid(QStringLiteral("Scene item opacity must be between 0 and 1."));
    }
    for (const double crop : {item.cropLeft, item.cropTop, item.cropRight, item.cropBottom}) {
        if (!inRange(crop, 0.0, kMaxCropPerAxis)) {
            return invalid(QStringLiteral("Scene item crop is out of range."));
        }
    }
    if (item.cropLeft + item.cropRight > kMaxCropPerAxis ||
        item.cropTop + item.cropBottom > kMaxCropPerAxis) {
        return invalid(QStringLiteral("Scene item crop removes the whole picture."));
    }
    const ChromaKey& key = item.chromaKey;
    if (key.similarity < kMinKeySimilarity || key.similarity > kMaxKeySimilarity ||
        !inRange(key.smoothness, 0.0, kMaxKeySmoothness)) {
        return invalid(QStringLiteral("Chroma key settings are out of range."));
    }
    static const QRegularExpression hexColor(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    if (!hexColor.match(key.customColor).hasMatch()) {
        return invalid(QStringLiteral("Chroma key colour must be written as #rrggbb."));
    }
    return {};
}

core::Result<void> validateSceneDefinition(const SceneDefinition& scene)
{
    if (scene.id.isNull()) {
        return invalid(QStringLiteral("Scene id is missing."));
    }
    const QString name = scene.name.trimmed();
    if (name.isEmpty()) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Scene name must not be empty."),
                         QStringLiteral("Enter a name for the scene."));
    }
    if (name.size() > kMaxSceneNameLength) {
        return invalid(QStringLiteral("Scene name is longer than %1 characters.")
                           .arg(kMaxSceneNameLength));
    }
    std::set<QUuid> ids;
    for (const SceneItem& item : scene.items) {
        if (auto valid = validateSceneItem(item); !valid) {
            return valid;
        }
        if (!ids.insert(item.id).second) {
            return invalid(QStringLiteral("Scene '%1' contains the same item twice.").arg(name));
        }
    }
    return {};
}

SceneDefinition makeSceneDefinition(const QString& name)
{
    return SceneDefinition{QUuid::createUuid(), name.trimmed(), {}};
}

SceneItem makeSceneItem(const QUuid& sourceId)
{
    SceneItem item;
    item.id = QUuid::createUuid();
    item.sourceId = sourceId;
    return item;
}

std::optional<LayoutPreset> layoutPresetFromName(const QString& name)
{
    static const std::pair<const char*, LayoutPreset> names[] = {
        {"full", LayoutPreset::FullScreen},
        {"pip-top-left", LayoutPreset::PipTopLeft},
        {"pip-top-right", LayoutPreset::PipTopRight},
        {"pip-bottom-left", LayoutPreset::PipBottomLeft},
        {"pip-bottom-right", LayoutPreset::PipBottomRight},
        {"left-half", LayoutPreset::LeftHalf},
        {"right-half", LayoutPreset::RightHalf},
    };
    for (const auto& [text, preset] : names) {
        if (name == QLatin1String(text)) {
            return preset;
        }
    }
    return std::nullopt;
}

void applyLayoutPreset(SceneItem& item, LayoutPreset preset)
{
    const auto place = [&item](double x, double y, double size) {
        item.x = x;
        item.y = y;
        item.width = size;
        item.height = size;
    };
    const double far = 1.0 - kPipMargin - kPipSize;
    switch (preset) {
    case LayoutPreset::FullScreen:
        place(0.0, 0.0, 1.0);
        return;
    case LayoutPreset::PipTopLeft:
        place(kPipMargin, kPipMargin, kPipSize);
        return;
    case LayoutPreset::PipTopRight:
        place(far, kPipMargin, kPipSize);
        return;
    case LayoutPreset::PipBottomLeft:
        place(kPipMargin, far, kPipSize);
        return;
    case LayoutPreset::PipBottomRight:
        place(far, far, kPipSize);
        return;
    case LayoutPreset::LeftHalf:
        place(0.0, 0.25, 0.5);
        return;
    case LayoutPreset::RightHalf:
        place(0.5, 0.25, 0.5);
        return;
    }
}

} // namespace fusion::application
