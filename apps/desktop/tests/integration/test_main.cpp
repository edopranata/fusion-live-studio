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
    fusion::browser::initializeBeforeApplication();
#endif
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("FusionLiveStudioIntegrationTests"));
    return RUN_ALL_TESTS();
}
