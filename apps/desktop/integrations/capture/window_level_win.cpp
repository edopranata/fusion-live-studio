#include "capture/window_level.h"

#include <QGuiApplication>
#include <QWindow>

#include <windows.h>

namespace fusion::capture {

// Windows: a topmost window stays above the windows of other applications (a meeting
// application's full-size window too) until it is made non-topmost again.
void keepAboveApplications(QWindow& window, bool above)
{
    if (QGuiApplication::platformName() != QLatin1String("windows")) {
        return; // offscreen: the window id is no HWND
    }
    const auto hwnd = reinterpret_cast<HWND>(window.winId());
    if (!hwnd) {
        return;
    }
    SetWindowPos(hwnd, above ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

} // namespace fusion::capture
