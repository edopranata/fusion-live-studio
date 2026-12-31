#pragma once

#include "core/result.h"

namespace fusion::power {

// Asks the OS not to slow the application down to save power while its window is in the
// background or hidden: a live production mixes sound and pictures whatever window is in
// front.
//  - Windows 11: process power throttling (EcoQoS) off for execution speed and for the
//    timer resolution (Windows otherwise coarsens the timers of a hidden window). On
//    Windows 10 the timer part is not known; only execution speed is then turned off.
//  - Other systems: nothing to do (returns success).
// Call once at startup.
core::Result<void> keepFullSpeedInBackground();

} // namespace fusion::power
