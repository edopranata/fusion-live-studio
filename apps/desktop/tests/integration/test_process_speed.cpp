#include "power/process_speed.h"

#include <gtest/gtest.h>

#ifdef _WIN32
#include <windows.h>
#endif

using namespace fusion;

// The process asks Windows not to slow it down in the background: power throttling of
// execution speed is under the process's control and off.
TEST(ProcessSpeed, PowerThrottlingIsOffAfterTheRequest)
{
    ASSERT_TRUE(power::keepFullSpeedInBackground().hasValue());
#ifdef _WIN32
    PROCESS_POWER_THROTTLING_STATE state{};
    state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    // Reading the state back needs Windows 11 (the CI's Windows Server 2022 refuses it).
    if (!GetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof(state))) {
        GTEST_SKIP() << "This Windows does not report power throttling (error " << GetLastError()
                     << ")";
    }
    EXPECT_TRUE(state.ControlMask & PROCESS_POWER_THROTTLING_EXECUTION_SPEED);
    EXPECT_FALSE(state.StateMask & PROCESS_POWER_THROTTLING_EXECUTION_SPEED);
#endif
}
