#include <QGuiApplication>

#ifdef FUSION_HAS_WEBENGINE
#include "browser/web_page_renderer.h"
#endif

#include <gtest/gtest.h>

// Integration tests use real GStreamer pipelines and Qt Multimedia types.
// The offscreen platform keeps them runnable without a display (CI).
int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
#ifdef FUSION_HAS_WEBENGINE
    // Chromium's sandbox does not run as root (CI containers).
    if (qEnvironmentVariableIsEmpty("QTWEBENGINE_DISABLE_SANDBOX")) {
        qputenv("QTWEBENGINE_DISABLE_SANDBOX", "1");
    }
    // The remote guest's page opens a camera and a microphone: Chromium's own test devices
    // (a moving picture and a beep), never this computer's.
    QByteArray flags = qgetenv("QTWEBENGINE_CHROMIUM_FLAGS");
    flags += " --use-fake-device-for-media-stream";
    qputenv("QTWEBENGINE_CHROMIUM_FLAGS", flags.trimmed());
    fusion::browser::initializeBeforeApplication();
#endif
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("FusionLiveStudioIntegrationTests"));
    return RUN_ALL_TESTS();
}
