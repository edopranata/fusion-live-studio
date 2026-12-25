#pragma once

#include <QJsonObject>
#include <QString>

namespace fusion::application {

struct InputDefinition;

enum class PictureFit {
    Fit,    // whole picture, black bars where its shape differs (default)
    Fill,   // no bars, the overhanging edges are cut off
    Custom, // stretched into the box
};

// Look of a placed picture. Sizes are pixels of a 1080-line picture (scaled with the
// program's height). The border lies inside the picture's box; the shadow falls outside it,
// down and to the right, and only shows over other pictures (Program layers).
struct PictureStyle {
    int borderWidth = 0;            // 0: no border
    quint32 borderColor = 0xffffffff; // opaque ARGB
    int cornerRadius = 0;
    double opacity = 1.0;           // of the picture with its border and shadow
    bool mirror = false;            // left and right swapped
    int shadow = 0;                 // softness of the shadow; 0: none

    bool operator==(const PictureStyle&) const = default;
    [[nodiscard]] bool isDefault() const { return *this == PictureStyle{}; }
};

inline constexpr int kMaxBorderWidth = 40;
inline constexpr int kMaxCornerRadius = 540;
inline constexpr int kMaxShadow = 60;

// How an input's picture fills the canvas when the input itself is on Preview or Program.
// Scene layers have a place of their own and do not use it; Program layers do, unless the
// input has another layer position. Box and crop
// are fractions, as in SceneItem; its limits apply.
struct PicturePlacement {
    PictureFit fit = PictureFit::Fit;
    double x = 0.0; // box, PictureFit::Custom only
    double y = 0.0;
    double width = 1.0;
    double height = 1.0;
    double cropLeft = 0.0;
    double cropTop = 0.0;
    double cropRight = 0.0;
    double cropBottom = 0.0;
    PictureStyle style;

    bool operator==(const PicturePlacement&) const = default;
    [[nodiscard]] bool isDefault() const { return *this == PicturePlacement{}; }
};

[[nodiscard]] QString pictureFitName(PictureFit fit);

// The same placement with every number within its limits.
[[nodiscard]] PicturePlacement clampedPlacement(PicturePlacement placement);

// A placement as stored in settings ("fit", "x", …, "crop_bottom", style values), and back.
// Missing or odd values take their defaults; the result is clamped. The style is written
// only when it is not the default one.
[[nodiscard]] PicturePlacement placementFromJson(const QJsonObject& json);
[[nodiscard]] QJsonObject placementToJson(const PicturePlacement& placement);

// The input's setting "picture"; missing or odd values take their defaults.
[[nodiscard]] PicturePlacement picturePlacement(const InputDefinition& input);
// Stores the placement in the input's settings (removes the setting for the default one).
void setPicturePlacement(InputDefinition& input, const PicturePlacement& placement);

// Which part of the source (fractions of it) goes where on the canvas (fractions of it).
struct PictureGeometry {
    double x = 0.0;
    double y = 0.0;
    double width = 1.0;
    double height = 1.0;
    double sourceX = 0.0;
    double sourceY = 0.0;
    double sourceWidth = 1.0;
    double sourceHeight = 1.0;

    bool operator==(const PictureGeometry&) const = default;
};

// Shapes are width / height of the displayed picture. Preview and Program both use this, so
// they always agree.
[[nodiscard]] PictureGeometry pictureGeometry(const PicturePlacement& placement, double sourceShape,
                                              double canvasShape);

// Edits as the Picture panel makes them (and the slideshow dialog, for one picture).
// Fit, Fill or stretched (Custom over the whole canvas); the crop stays.
[[nodiscard]] PicturePlacement placementWithFit(PicturePlacement placement, PictureFit fit);
// The picture into a box (canvas fractions): becomes Custom. From Fill, what Fill cut off
// stays cut off, or the picture would jump. Shapes as in pictureGeometry.
[[nodiscard]] PicturePlacement placementWithBox(PicturePlacement placement, double sourceShape, double canvasShape,
                                                double x, double y, double width, double height);
enum class CropEdge { Left, Right, Top, Bottom };
// One edge cropped; it gives way to the opposite one (together at most kMaxCropPerAxis).
[[nodiscard]] PicturePlacement placementWithCrop(PicturePlacement placement, CropEdge edge, double value);

} // namespace fusion::application
