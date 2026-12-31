#include "process_speed.h"

#ifdef _WIN32
#include "core/logging.h"

#include <windows.h>
#endif

namespace fusion::power {

#ifdef _WIN32

namespace {

constexpr auto kModule = "power";

// Defined by the Windows 11 SDK; older SDKs lack it.
#ifndef PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
#define PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION 0x4
#endif

bool setThrottling(ULONG controlMask)
{
    PROCESS_POWER_THROTTLING_STATE state{};
    state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    state.ControlMask = controlMask; // the policies this call decides
    state.StateMask = 0;             // all of them off
    return SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state,
                                 sizeof(state))
        != FALSE;
}

} // namespace

core::Result<void> keepFullSpeedInBackground()
{
    if (setThrottling(PROCESS_POWER_THROTTLING_EXECUTION_SPEED
                      | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION)) {
        return {};
    }
    // Windows 10 refuses the whole call for the timer flag it does not know.
    const DWORD timerError = GetLastError();
    if (!setThrottling(PROCESS_POWER_THROTTLING_EXECUTION_SPEED)) {
        return core::makeError(
            core::ErrorCode::Unknown, kModule,
            QStringLiteral("Windows refused to turn power throttling off (error %1).")
                .arg(GetLastError()));
    }
    qCInfo(lcCore) << "This Windows keeps its own timer resolution policy for hidden windows"
                   << "(error" << timerError << ")";
    return {};
}

#else

core::Result<void> keepFullSpeedInBackground()
{
    return {};
}

#endif

} // namespace fusion::power
