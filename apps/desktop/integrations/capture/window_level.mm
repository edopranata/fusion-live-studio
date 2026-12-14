#include "capture/window_level.h"

#include <QGuiApplication>
#include <QWindow>

#import <AppKit/AppKit.h>

namespace fusion::capture {

void keepAboveApplications(QWindow& window, bool above)
{
    if (QGuiApplication::platformName() != QLatin1String("cocoa")) {
        return; // offscreen: the window id is no NSView
    }
    NSView* view = (__bridge NSView*)reinterpret_cast<void*>(window.winId());
    NSWindow* native = view.window;
    if (!native) {
        return;
    }
    if (above) {
        native.level = NSScreenSaverWindowLevel;
        native.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorStationary |
                                    NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorIgnoresCycle;
        native.hasShadow = NO;
        [native orderFrontRegardless];
    } else {
        native.level = NSNormalWindowLevel;
        native.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;
    }
}

} // namespace fusion::capture
