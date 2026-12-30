#include "gstreamer/gst_runtime.h"

#include "core/logging.h"
#include "gstreamer/asio_devices.h"
#include "gstreamer/gst_ndi.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

// GIO has a struct member named signals, which Qt defines as a macro.
#pragma push_macro("signals")
#undef signals
#include <gio/gio.h>
#pragma pop_macro("signals")
#include <gst/gst.h>

#include <mutex>
#include <optional>

namespace fusion::media {

namespace {

constexpr auto kModule = "media.gstreamer";

// A packaged application (disk image or installer, scripts/packaging) carries its own GStreamer plugins,
// plugin scanner, GIO modules (TLS for RTMPS) and CA certificates. A development build has
// none of them and uses the installed GStreamer.
struct BundledRuntime {
    QString plugins;
    QString scanner;
    QString gioModules;
    QString certificates;
};

std::optional<BundledRuntime> findBundledRuntime()
{
    if (!QCoreApplication::instance()) {
        return std::nullopt; // tests
    }
#if defined(Q_OS_MACOS)
    // <App>.app/Contents/MacOS/<executable>
    const QDir contents(QCoreApplication::applicationDirPath() + QStringLiteral("/.."));
    BundledRuntime runtime{contents.absoluteFilePath(QStringLiteral("PlugIns/gstreamer")),
                           contents.absoluteFilePath(QStringLiteral("Helpers/gst-plugin-scanner")),
                           contents.absoluteFilePath(QStringLiteral("PlugIns/gio-modules")),
                           contents.absoluteFilePath(QStringLiteral("Resources/certs/cert.pem"))};
#elif defined(Q_OS_WIN)
    // <install folder>\FusionLiveStudio.exe beside GStreamer's DLLs and the plugin scanner
    // (scripts/packaging/windows): the plugins find their DLLs in the application folder.
    const QDir folder(QCoreApplication::applicationDirPath());
    BundledRuntime runtime{folder.absoluteFilePath(QStringLiteral("lib/gstreamer-1.0")),
                           folder.absoluteFilePath(QStringLiteral("gst-plugin-scanner.exe")),
                           folder.absoluteFilePath(QStringLiteral("lib/gio/modules")),
                           folder.absoluteFilePath(QStringLiteral("etc/ssl/certs/ca-certificates.crt"))};
#else
    BundledRuntime runtime;
#endif
    if (runtime.plugins.isEmpty() || !QFileInfo(runtime.plugins).isDir()) {
        return std::nullopt;
    }
    return runtime;
}

// Before gst_init: GStreamer and GIO look only inside the application.
void useBundledRuntime(const BundledRuntime& runtime)
{
    qputenv("GST_PLUGIN_SYSTEM_PATH_1_0", QFile::encodeName(runtime.plugins));
    qunsetenv("GST_PLUGIN_PATH_1_0");
    qunsetenv("GST_PLUGIN_PATH");
    qputenv("GST_PLUGIN_SCANNER_1_0", QFile::encodeName(runtime.scanner));
    // The registry of the bundled plugins, apart from one of an installed GStreamer.
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QDir().mkpath(cache);
    qputenv("GST_REGISTRY_1_0", QFile::encodeName(QDir(cache).filePath(QStringLiteral("gstreamer-registry.bin"))));
    if (QFileInfo(runtime.gioModules).isDir()) {
        qputenv("GIO_MODULE_DIR", QFile::encodeName(runtime.gioModules));
    }
    qCInfo(lcMedia) << "Using the GStreamer of the application package";
}

// After gst_init: TLS connections (RTMPS) trust the CA certificates of the package, as the
// TLS library looks for them where it was built (not present on other computers).
void useBundledCertificates(const BundledRuntime& runtime)
{
    if (!QFileInfo(runtime.certificates).isFile()) {
        return;
    }
    GTlsBackend* backend = g_tls_backend_get_default();
    if (!backend || !g_tls_backend_supports_tls(backend)) {
        qCWarning(lcMedia) << "No TLS support in the application package: RTMPS streams cannot connect";
        return;
    }
    GError* error = nullptr;
    GTlsDatabase* database = g_tls_file_database_new(QFile::encodeName(runtime.certificates).constData(), &error);
    if (!database) {
        qCWarning(lcMedia).noquote() << "CA certificates of the package could not be read:" << takeGErrorMessage(error);
        return;
    }
    g_tls_backend_set_default_database(backend, database);
    g_object_unref(database);
}

} // namespace

QString takeGErrorMessage(GError* error)
{
    if (!error) {
        return QStringLiteral("unknown error");
    }
    QString message = QString::fromUtf8(error->message);
    g_error_free(error);
    return message;
}

core::Result<void> initializeGStreamer()
{
    static std::once_flag once;
    static std::optional<core::Error> failure;

    std::call_once(once, []() {
        prepareNdiRuntime(); // before the NDI plugin can look for its runtime
        const std::optional<BundledRuntime> bundled = findBundledRuntime();
        if (bundled) {
            useBundledRuntime(*bundled);
        }
        GError* error = nullptr;
        if (!gst_init_check(nullptr, nullptr, &error)) {
            failure = core::makeError(
                core::ErrorCode::Unknown, kModule,
                QStringLiteral("GStreamer could not be initialized: %1").arg(takeGErrorMessage(error)),
                QStringLiteral("Check the GStreamer installation (see docs/BUILD_GUIDE.md)."),
                core::ErrorSeverity::Critical);
            qCCritical(lcMedia).noquote() << failure->toString();
            return;
        }
        if (bundled) {
            useBundledCertificates(*bundled);
        }
        excludeNdiFromDeviceMonitors();
        replaceAsioDeviceProvider();
        qCInfo(lcMedia).noquote() << "Initialized" << gstreamerVersion();
    });

    if (failure) {
        return *failure;
    }
    return {};
}

QString gstreamerVersion()
{
    gchar* version = gst_version_string();
    QString text = QString::fromUtf8(version);
    g_free(version);
    return text;
}

} // namespace fusion::media
