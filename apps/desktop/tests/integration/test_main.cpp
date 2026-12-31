#include <QGuiApplication>

#ifdef FUSION_HAS_WEBENGINE
#include "browser/web_page_renderer.h"
#endif

#include <gtest/gtest.h>

#ifdef _WIN32
#include <QByteArrayList>

#include <algorithm>
#include <string>

#include <dxgi.h>
#include <windows.h>

namespace {

// Tests of web pages: Chromium draws them with the graphics card.
constexpr const char* kPageSuites[] = {"BrowserInputTest.", "TextInputTest.", "PresentationInputTest."};

// Every test the filter names is a test of web pages (ctest runs one test per process).
bool onlyPageTests(const std::string& filter)
{
    const QByteArrayList patterns = QByteArray::fromStdString(filter).split(':');
    return std::all_of(patterns.begin(), patterns.end(), [](const QByteArray& pattern) {
        return std::any_of(std::begin(kPageSuites), std::end(kPageSuites),
                           [&](const char* suite) { return pattern.startsWith(suite); });
    });
}

// A graphics card, not only Windows' software adapter (CI runners have none).
bool hasGraphicsCard()
{
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) {
        return false;
    }
    bool found = false;
    IDXGIAdapter1* adapter = nullptr;
    for (UINT i = 0; !found && factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_ADAPTER_DESC1 description{};
        found = SUCCEEDED(adapter->GetDesc1(&description)) && !(description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) &&
                description.VendorId != 0x1414; // Microsoft: the Basic Render Driver
        adapter->Release();
    }
    factory->Release();
    return found;
}

} // namespace
#endif

// Integration tests use real GStreamer pipelines and Qt Multimedia types.
// The offscreen platform keeps them runnable without a display (CI).
int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
#ifdef _WIN32
    // With the offscreen platform Chromium gets no graphics context on Windows ("Failed to
    // create GLES3 context") and draws pages without transparency: 11 page tests failed on a
    // laptop with a graphics card (2027-01-01). The minimal platform with Direct3D, the
    // application's own graphics path, shows no window either.
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && onlyPageTests(GTEST_FLAG_GET(filter)) &&
        hasGraphicsCard()) {
        qputenv("QT_QPA_PLATFORM", "minimal");
        qputenv("QT_QUICK_BACKEND", "rhi");
        qputenv("QSG_RHI_BACKEND", "d3d11");
    }
#endif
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
