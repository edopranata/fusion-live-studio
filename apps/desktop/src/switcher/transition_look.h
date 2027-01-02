#pragma once

#include "application/transition_settings.h"

namespace fusion::switcher {

// How one picture of a transition is shown in the frame: its opacity, the position of its
// top left corner and its size, as parts of the frame's width and height (0, 0, 1: the
// whole frame). A picture may lie partly or wholly outside the frame.
struct PictureLook {
    double alpha = 1.0;
    double x = 0.0;
    double y = 0.0;
    double scale = 1.0;

    bool operator==(const PictureLook&) const = default;
};

// The two pictures of a transition; to is drawn over from, unless fromOnTop.
struct TransitionLook {
    PictureLook from;
    PictureLook to;
    bool fromOnTop = false; // uncover, zoom out: the old picture moves over the new one

    bool operator==(const TransitionLook&) const = default;
};

// The look at progress (0: all Program, 1: all Preview), over a black background. The
// movements are those of a slideshow's pictures (slideshow::composeSlides): slow at the
// start and the end; a zoom in starts at 30 % of the size, a zoom out ends there.
[[nodiscard]] TransitionLook transitionLook(application::TransitionType type, double progress);

} // namespace fusion::switcher
