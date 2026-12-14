#pragma once

#include "core/result.h"

#include <QString>

#include <memory>

namespace fusion::power {

// Keeps the display on while active: no screensaver, no display sleep and no idle
// system sleep (a live production must not go dark).
//  - macOS: IOKit power assertion PreventUserIdleDisplaySleep.
//  - Windows: SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED |
//    ES_SYSTEM_REQUIRED) on the UI thread.
//  - Linux: D-Bus org.freedesktop.ScreenSaver.Inhibit, falling back to
//    org.gnome.SessionManager.Inhibit (idle) when Qt D-Bus is available.
// Released when deactivated or destroyed (the OS also releases it when the process ends).
// Use from the UI thread.
class DisplaySleepInhibitor {
public:
    explicit DisplaySleepInhibitor(QString reason);
    ~DisplaySleepInhibitor();
    DisplaySleepInhibitor(const DisplaySleepInhibitor&) = delete;
    DisplaySleepInhibitor& operator=(const DisplaySleepInhibitor&) = delete;

    // Turns the inhibition on or off. Errors leave it off and describe why (for example
    // no screensaver service on the session bus).
    core::Result<void> setActive(bool active);
    [[nodiscard]] bool active() const { return m_active; }

private:
    struct Platform;

    QString m_reason;
    bool m_active = false;
    std::unique_ptr<Platform> m_platform;
};

} // namespace fusion::power
