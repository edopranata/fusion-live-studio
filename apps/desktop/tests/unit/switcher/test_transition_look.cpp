#include "switcher/transition_look.h"

#include <gtest/gtest.h>

#include <cmath>

using namespace fusion;
using application::TransitionType;
using switcher::PictureLook;
using switcher::TransitionLook;
using switcher::transitionLook;

TEST(TransitionLook, EveryTypeStartsWithProgramAndEndsWithPreview)
{
    for (const TransitionType type : application::transitionTypes()) {
        const TransitionLook start = transitionLook(type, 0.0);
        const TransitionLook end = transitionLook(type, 1.0);
        const std::string name = application::transitionTypeName(type).toStdString();
        EXPECT_EQ(start.from, PictureLook{}) << name << ": Program whole at the start";
        EXPECT_EQ(end.to, PictureLook{}) << name << ": Preview whole at the end";
        // Nothing of Preview shows at the start (hidden, out of the frame, or under Program).
        const bool hidden = start.to.alpha == 0.0 || start.to.x >= 1.0 || start.to.x <= -1.0 ||
                            start.to.y >= 1.0 || start.to.y <= -1.0 || start.fromOnTop;
        EXPECT_TRUE(hidden) << name;
    }
    // Out of range: held at the ends.
    EXPECT_EQ(transitionLook(TransitionType::PushLeft, -1.0), transitionLook(TransitionType::PushLeft, 0.0));
    EXPECT_EQ(transitionLook(TransitionType::PushLeft, 2.0), transitionLook(TransitionType::PushLeft, 1.0));
}

TEST(TransitionLook, FadesMixOrPassThroughBlack)
{
    const TransitionLook fade = transitionLook(TransitionType::Fade, 0.25);
    EXPECT_DOUBLE_EQ(fade.from.alpha, 1.0);
    EXPECT_DOUBLE_EQ(fade.to.alpha, 0.25);

    const TransitionLook first = transitionLook(TransitionType::FadeThroughBlack, 0.25);
    EXPECT_DOUBLE_EQ(first.from.alpha, 0.5);
    EXPECT_DOUBLE_EQ(first.to.alpha, 0.0);
    const TransitionLook middle = transitionLook(TransitionType::FadeThroughBlack, 0.5);
    EXPECT_DOUBLE_EQ(middle.from.alpha, 0.0) << "black in the middle";
    EXPECT_DOUBLE_EQ(middle.to.alpha, 0.0);
    const TransitionLook second = transitionLook(TransitionType::FadeThroughBlack, 0.75);
    EXPECT_DOUBLE_EQ(second.to.alpha, 0.5);
}

TEST(TransitionLook, PushesMoveBothPicturesSideBySide)
{
    // Halfway (eased: 0.5 is still 0.5) the new picture covers half of the frame.
    const TransitionLook left = transitionLook(TransitionType::PushLeft, 0.5);
    EXPECT_DOUBLE_EQ(left.from.x, -0.5);
    EXPECT_DOUBLE_EQ(left.to.x, 0.5);
    const TransitionLook right = transitionLook(TransitionType::PushRight, 0.5);
    EXPECT_DOUBLE_EQ(right.from.x, 0.5);
    EXPECT_DOUBLE_EQ(right.to.x, -0.5);
    const TransitionLook up = transitionLook(TransitionType::PushUp, 0.5);
    EXPECT_DOUBLE_EQ(up.from.y, -0.5);
    EXPECT_DOUBLE_EQ(up.to.y, 0.5);
    const TransitionLook down = transitionLook(TransitionType::PushDown, 0.5);
    EXPECT_DOUBLE_EQ(down.from.y, 0.5);
    EXPECT_DOUBLE_EQ(down.to.y, -0.5);
    for (const TransitionLook& look : {left, right, up, down}) {
        EXPECT_DOUBLE_EQ(look.from.alpha, 1.0);
        EXPECT_DOUBLE_EQ(look.to.alpha, 1.0);
        // Always one frame apart: no gap and no overlap.
        EXPECT_DOUBLE_EQ(std::abs(look.to.x - look.from.x) + std::abs(look.to.y - look.from.y), 1.0);
    }
    // Slow at the start.
    EXPECT_LT(-transitionLook(TransitionType::PushLeft, 0.1).from.x, 0.1);
}

TEST(TransitionLook, CoverSlidesThePreviewInAndUncoverSlidesTheProgramOut)
{
    const struct {
        TransitionType cover;
        TransitionType uncover;
        double dx;
        double dy; // where Program goes on an uncover (and where Preview comes from, reversed, on a cover)
    } directions[] = {
        {TransitionType::CoverLeft, TransitionType::UncoverLeft, -1.0, 0.0},
        {TransitionType::CoverRight, TransitionType::UncoverRight, 1.0, 0.0},
        {TransitionType::CoverUp, TransitionType::UncoverUp, 0.0, -1.0},
        {TransitionType::CoverDown, TransitionType::UncoverDown, 0.0, 1.0},
    };
    for (const auto& d : directions) {
        const TransitionLook cover = transitionLook(d.cover, 0.5);
        EXPECT_EQ(cover.from, PictureLook{}) << "Program stays where it is";
        EXPECT_FALSE(cover.fromOnTop);
        EXPECT_DOUBLE_EQ(cover.to.x, -0.5 * d.dx) << "Preview half way in";
        EXPECT_DOUBLE_EQ(cover.to.y, -0.5 * d.dy);
        const TransitionLook uncover = transitionLook(d.uncover, 0.5);
        EXPECT_EQ(uncover.to, PictureLook{}) << "Preview stays where it is";
        EXPECT_TRUE(uncover.fromOnTop) << "Program slides over it";
        EXPECT_DOUBLE_EQ(uncover.from.x, 0.5 * d.dx) << "Program half way out";
        EXPECT_DOUBLE_EQ(uncover.from.y, 0.5 * d.dy);
        EXPECT_DOUBLE_EQ(std::abs(transitionLook(d.uncover, 1.0).from.x) + std::abs(transitionLook(d.uncover, 1.0).from.y), 1.0)
            << "out of the frame at the end";
    }
}

TEST(TransitionLook, ZoomGrowsFromTheMiddle)
{
    const TransitionLook start = transitionLook(TransitionType::ZoomIn, 0.0);
    EXPECT_DOUBLE_EQ(start.to.scale, 0.3);
    EXPECT_DOUBLE_EQ(start.to.alpha, 0.0);
    const TransitionLook middle = transitionLook(TransitionType::ZoomIn, 0.5);
    EXPECT_DOUBLE_EQ(middle.to.scale, 0.65);
    EXPECT_DOUBLE_EQ(middle.to.x, 0.175) << "centred";
    EXPECT_DOUBLE_EQ(middle.to.y, 0.175);
    EXPECT_DOUBLE_EQ(middle.to.alpha, 1.0);
    EXPECT_EQ(middle.from, PictureLook{}) << "Program stays behind it";
    EXPECT_FALSE(middle.fromOnTop);
}

TEST(TransitionLook, ZoomOutShrinksProgramIntoTheMiddle)
{
    const TransitionLook middle = transitionLook(TransitionType::ZoomOut, 0.5);
    EXPECT_TRUE(middle.fromOnTop);
    EXPECT_DOUBLE_EQ(middle.from.scale, 0.65);
    EXPECT_DOUBLE_EQ(middle.from.x, 0.175) << "centred";
    EXPECT_DOUBLE_EQ(middle.from.alpha, 1.0);
    EXPECT_EQ(middle.to, PictureLook{}) << "Preview whole behind it";
    const TransitionLook late = transitionLook(TransitionType::ZoomOut, 0.75);
    EXPECT_DOUBLE_EQ(late.from.alpha, 0.5) << "fades in the second half";
    EXPECT_DOUBLE_EQ(transitionLook(TransitionType::ZoomOut, 1.0).from.scale, 0.3);
}
