#include "application/input_definition.h"
#include "application/picture_placement.h"

#include <QJsonArray>
#include <QJsonObject>

#include <gtest/gtest.h>

#include <limits>

using namespace fusion::application;

namespace {

constexpr double kWide = 16.0 / 9.0;

InputDefinition input()
{
    return makeInputDefinition(InputType::TestPattern, QStringLiteral("A"));
}

} // namespace

TEST(PicturePlacement, FitKeepsTheWholePictureAndItsShape)
{
    const PictureGeometry same = pictureGeometry({}, kWide, kWide);
    EXPECT_DOUBLE_EQ(same.width, 1.0);
    EXPECT_DOUBLE_EQ(same.height, 1.0);

    const PictureGeometry narrow = pictureGeometry({}, 4.0 / 3.0, kWide); // bars left and right
    EXPECT_NEAR(narrow.width, 0.75, 1e-9);
    EXPECT_NEAR(narrow.x, 0.125, 1e-9);
    EXPECT_DOUBLE_EQ(narrow.height, 1.0);
    EXPECT_DOUBLE_EQ(narrow.sourceWidth, 1.0);

    const PictureGeometry wide = pictureGeometry({}, 2.0 * kWide, kWide); // bars above and below
    EXPECT_NEAR(wide.height, 0.5, 1e-9);
    EXPECT_NEAR(wide.y, 0.25, 1e-9);
}

TEST(PicturePlacement, FillCutsTheOverhangingEdges)
{
    PicturePlacement fill;
    fill.fit = PictureFit::Fill;
    const PictureGeometry narrow = pictureGeometry(fill, 4.0 / 3.0, kWide);
    EXPECT_DOUBLE_EQ(narrow.width, 1.0);
    EXPECT_DOUBLE_EQ(narrow.height, 1.0);
    EXPECT_NEAR(narrow.sourceHeight, 0.75, 1e-9);
    EXPECT_NEAR(narrow.sourceY, 0.125, 1e-9);
    EXPECT_DOUBLE_EQ(narrow.sourceWidth, 1.0);

    // After a crop, the rest is filled: the top quarter away leaves exactly 16:9.
    fill.cropTop = 0.25;
    const PictureGeometry cropped = pictureGeometry(fill, 4.0 / 3.0, kWide);
    EXPECT_NEAR(cropped.sourceY, 0.25, 1e-9);
    EXPECT_NEAR(cropped.sourceHeight, 0.75, 1e-9);
    EXPECT_NEAR(cropped.sourceWidth, 1.0, 1e-9);
}

TEST(PicturePlacement, CustomStretchesIntoItsBox)
{
    PicturePlacement custom;
    custom.fit = PictureFit::Custom;
    custom.x = -0.1;
    custom.width = 1.2;
    custom.cropLeft = 0.1;
    const PictureGeometry g = pictureGeometry(custom, 4.0 / 3.0, kWide);
    EXPECT_DOUBLE_EQ(g.x, -0.1);
    EXPECT_DOUBLE_EQ(g.width, 1.2);
    EXPECT_DOUBLE_EQ(g.sourceX, 0.1);
    EXPECT_DOUBLE_EQ(g.sourceWidth, 0.9);
}

TEST(PicturePlacement, IsStoredInTheInputAndTheDefaultIsNot)
{
    InputDefinition a = input();
    const QJsonObject before = a.settings;
    EXPECT_TRUE(picturePlacement(a).isDefault());

    PicturePlacement custom;
    custom.fit = PictureFit::Custom;
    custom.x = 0.25;
    custom.width = 0.5;
    custom.cropBottom = 0.2;
    setPicturePlacement(a, custom);
    EXPECT_EQ(picturePlacement(a), custom);
    EXPECT_TRUE(validateInputDefinition(a));

    setPicturePlacement(a, {});
    EXPECT_EQ(a.settings, before);
}

TEST(PicturePlacement, OddValuesAreBroughtWithinTheLimits)
{
    InputDefinition a = input();
    a.settings.insert(QLatin1String(input_settings::kPicture),
                      QJsonObject{{QStringLiteral("fit"), QStringLiteral("custom")},
                                  {QStringLiteral("width"), 0.0},
                                  {QStringLiteral("height"), 1e9},
                                  {QStringLiteral("x"), QStringLiteral("left")},
                                  {QStringLiteral("crop_left"), 0.9},
                                  {QStringLiteral("crop_right"), 0.9}});
    const PicturePlacement p = picturePlacement(a);
    EXPECT_GT(p.width, 0.0);
    EXPECT_LE(p.height, 4.0);
    EXPECT_DOUBLE_EQ(p.x, 0.0);
    EXPECT_LE(p.cropLeft + p.cropRight, 0.951);

    a.settings.insert(QLatin1String(input_settings::kPicture), QJsonArray{1, 2});
    EXPECT_TRUE(picturePlacement(a).isDefault());

    PicturePlacement broken;
    broken.fit = PictureFit::Custom;
    broken.x = std::numeric_limits<double>::quiet_NaN();
    EXPECT_DOUBLE_EQ(clampedPlacement(broken).x, 0.0);
}

TEST(PicturePlacement, StyleIsStoredAndKeptWithinItsLimits)
{
    auto a = makeInputDefinition(InputType::TestPattern, QStringLiteral("A"));
    PicturePlacement styled;
    styled.style.borderWidth = 6;
    styled.style.borderColor = 0xff12ab34;
    styled.style.cornerRadius = 24;
    styled.style.opacity = 0.5;
    styled.style.mirror = true;
    styled.style.shadow = 12;
    setPicturePlacement(a, styled);
    EXPECT_EQ(picturePlacement(a), styled);
    EXPECT_EQ(a.settings.value(QStringLiteral("picture")).toObject().value(QStringLiteral("border_color")).toString(),
              QStringLiteral("#12ab34"));

    PicturePlacement odd;
    odd.style.borderWidth = 999;
    odd.style.cornerRadius = -3;
    odd.style.opacity = 7.0;
    odd.style.shadow = 500;
    const PicturePlacement clamped = clampedPlacement(odd);
    EXPECT_EQ(clamped.style.borderWidth, kMaxBorderWidth);
    EXPECT_EQ(clamped.style.cornerRadius, 0);
    EXPECT_EQ(clamped.style.opacity, 1.0);
    EXPECT_EQ(clamped.style.shadow, kMaxShadow);
}
