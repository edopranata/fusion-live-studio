#pragma once

#include "core/result.h"

#include <QJsonObject>
#include <QString>
#include <QUuid>

#include <optional>
#include <vector>

namespace fusion::application {

// Colour removed by a scene item's chroma key.
enum class KeyColor {
    Green,
    Blue,
    Custom, // ChromaKey::customColor
};

[[nodiscard]] QString keyColorName(KeyColor color);
[[nodiscard]] std::optional<KeyColor> keyColorFromName(const QString& name);

struct ChromaKey {
    bool enabled = false;
    KeyColor color = KeyColor::Green;
    QString customColor = QStringLiteral("#00ff00"); // #rrggbb, used with KeyColor::Custom
    // Hue range keyed out around the key colour, in degrees (GStreamer alpha "angle").
    int similarity = 20;
    // Chroma noise tolerance (GStreamer alpha "noise-level").
    double smoothness = 2.0;

    bool operator==(const ChromaKey&) const = default;
};

// One layer of a scene: a source placed on the canvas.
//
// Geometry is stored as fractions of the canvas (0–1), so a scene keeps its layout when
// the project resolution changes. Crop is a fraction of the source frame per edge.
struct SceneItem {
    QUuid id;
    QUuid sourceId; // input id
    double x = 0.0;
    double y = 0.0;
    double width = 1.0;
    double height = 1.0;
    double opacity = 1.0;
    double cropLeft = 0.0;
    double cropTop = 0.0;
    double cropRight = 0.0;
    double cropBottom = 0.0;
    bool visible = true;
    ChromaKey chromaKey;

    bool operator==(const SceneItem&) const = default;
};

// A composition of sources. Items are ordered bottom to top (the last item is drawn on
// top), which is the layer order.
struct SceneDefinition {
    QUuid id;
    QString name;
    std::vector<SceneItem> items;

    bool operator==(const SceneDefinition&) const = default;
};

inline constexpr int kMaxSceneNameLength = 100;
inline constexpr double kMinItemSize = 0.01;
inline constexpr double kMaxItemSize = 4.0;
inline constexpr double kMinItemPosition = -2.0;
inline constexpr double kMaxItemPosition = 3.0;
inline constexpr double kMaxCropPerAxis = 0.95; // left + right, top + bottom
inline constexpr int kMinKeySimilarity = 1;
inline constexpr int kMaxKeySimilarity = 90;
inline constexpr double kMaxKeySmoothness = 64.0;

// JSON form of a chroma key (project file, exported configuration). Missing keys take
// default values; an unknown colour name yields nothing.
[[nodiscard]] QJsonObject chromaKeyToJson(const ChromaKey& key);
[[nodiscard]] std::optional<ChromaKey> chromaKeyFromJson(const QJsonObject& json);

[[nodiscard]] core::Result<void> validateSceneItem(const SceneItem& item);
// Validates the scene and its items; does not check that sources exist.
[[nodiscard]] core::Result<void> validateSceneDefinition(const SceneDefinition& scene);

[[nodiscard]] SceneDefinition makeSceneDefinition(const QString& name);
// A full-screen item showing the source, with a fresh id.
[[nodiscard]] SceneItem makeSceneItem(const QUuid& sourceId);

// Common layouts. Sizes keep the canvas aspect ratio.
enum class LayoutPreset {
    FullScreen,
    PipTopLeft,
    PipTopRight,
    PipBottomLeft,
    PipBottomRight,
    LeftHalf,
    RightHalf,
};

[[nodiscard]] std::optional<LayoutPreset> layoutPresetFromName(const QString& name);

// Sets the item's position and size (crop, opacity and keying are unchanged).
void applyLayoutPreset(SceneItem& item, LayoutPreset preset);

// Size and margin of picture-in-picture presets, as fractions of the canvas.
inline constexpr double kPipSize = 0.3;
inline constexpr double kPipMargin = 0.03;

} // namespace fusion::application
