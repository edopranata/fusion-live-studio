#include "switcher/program_state.h"

#include <algorithm>

namespace fusion::switcher {

double transitionProgress(const ActiveTransition& transition, Clock::time_point now)
{
    if (transition.position) {
        return std::clamp(*transition.position, 0.0, 1.0);
    }
    if (transition.duration.count() <= 0) {
        return 1.0;
    }
    const std::chrono::duration<double, std::milli> elapsed = now - transition.start;
    return std::clamp(elapsed.count() / static_cast<double>(transition.duration.count()), 0.0, 1.0);
}

} // namespace fusion::switcher
