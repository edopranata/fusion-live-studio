#include "switcher/transition_look.h"

#include <algorithm>

namespace fusion::switcher {

namespace {

// Slow at the start and the end: movements look calm (as slideshow's eased()).
double eased(double t)
{
    return t * t * (3.0 - 2.0 * t);
}

} // namespace

TransitionLook transitionLook(application::TransitionType type, double progress)
{
    using application::TransitionType;
    const double t = std::clamp(progress, 0.0, 1.0);
    const double e = eased(t);
    TransitionLook look;
    switch (type) {
    case TransitionType::Cut:
        look.from.alpha = t < 1.0 ? 1.0 : 0.0;
        look.to.alpha = t < 1.0 ? 0.0 : 1.0;
        break;
    case TransitionType::Fade:
        look.to.alpha = t; // over an opaque picture: t * to + (1 - t) * from
        break;
    case TransitionType::FadeThroughBlack:
        look.from.alpha = t < 0.5 ? 1.0 - 2.0 * t : 0.0;
        look.to.alpha = t < 0.5 ? 0.0 : 2.0 * t - 1.0;
        break;
    case TransitionType::PushLeft:
        look.from.x = -e;
        look.to.x = 1.0 - e;
        break;
    case TransitionType::PushRight:
        look.from.x = e;
        look.to.x = e - 1.0;
        break;
    case TransitionType::PushUp:
        look.from.y = -e;
        look.to.y = 1.0 - e;
        break;
    case TransitionType::PushDown:
        look.from.y = e;
        look.to.y = e - 1.0;
        break;
    case TransitionType::CoverLeft: // the new picture slides in; the old one stays
        look.to.x = 1.0 - e;
        break;
    case TransitionType::CoverRight:
        look.to.x = e - 1.0;
        break;
    case TransitionType::CoverUp:
        look.to.y = 1.0 - e;
        break;
    case TransitionType::CoverDown:
        look.to.y = e - 1.0;
        break;
    case TransitionType::UncoverLeft: // the old picture slides out over the new one
        look.fromOnTop = true;
        look.from.x = -e;
        break;
    case TransitionType::UncoverRight:
        look.fromOnTop = true;
        look.from.x = e;
        break;
    case TransitionType::UncoverUp:
        look.fromOnTop = true;
        look.from.y = -e;
        break;
    case TransitionType::UncoverDown:
        look.fromOnTop = true;
        look.from.y = e;
        break;
    case TransitionType::ZoomIn:
        look.to.scale = 0.3 + 0.7 * e;
        look.to.x = (1.0 - look.to.scale) / 2.0;
        look.to.y = (1.0 - look.to.scale) / 2.0;
        look.to.alpha = std::min(1.0, 2.0 * t);
        break;
    case TransitionType::ZoomOut: // zoom in played backwards, the old picture on top
        look.fromOnTop = true;
        look.from.scale = 1.0 - 0.7 * e;
        look.from.x = (1.0 - look.from.scale) / 2.0;
        look.from.y = (1.0 - look.from.scale) / 2.0;
        look.from.alpha = std::min(1.0, 2.0 * (1.0 - t));
        break;
    }
    return look;
}

} // namespace fusion::switcher
