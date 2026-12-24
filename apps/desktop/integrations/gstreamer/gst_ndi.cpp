#include "gstreamer/gst_ndi.h"

#include "core/logging.h"
#include "gstreamer/gst_runtime.h"

#include <QDir>
#include <QFileInfo>
#include <QLibrary>
#include <QStringList>

#include <gst/gst.h>

#include <mutex>
#include <optional>

namespace fusion::media {
namespace {

constexpr auto kModule = "media.ndi";

// Names the plugin loads, per platform.
QStringList libraryNames()
{
#if defined(Q_OS_WIN)
    return {QStringLiteral("Processing.NDI.Lib.x64.dll")};
#elif defined(Q_OS_MACOS)
    return {QStringLiteral("libndi.dylib")};
#else
    return {QStringLiteral("libndi.so.6"), QStringLiteral("libndi.so.5")};
#endif
}

// Standard install folders of the NDI runtime and SDK. On macOS a library is no longer
// looked for in /usr/local/lib by its bare name, so that folder is named (the libndi
// package of Homebrew and the NDI runtime installers put libndi.dylib there). On Windows the
// runtime is found through NDI_RUNTIME_DIR_V6, but removing NDI Tools deletes that variable
// even when the NDI Runtime stays installed: its folders are named too.
QStringList sdkFolders()
{
#if defined(Q_OS_MACOS)
    return {QStringLiteral("/usr/local/lib"), QStringLiteral("/Library/NDI SDK for Apple/lib/macOS")};
#elif defined(Q_OS_WIN)
    const QDir programs(qEnvironmentVariable("ProgramFiles", QStringLiteral("C:/Program Files")));
    return {programs.filePath(QStringLiteral("NDI/NDI 6 Runtime/v6")),
            programs.filePath(QStringLiteral("NDI/NDI 6 Tools/Runtime"))};
#else
    return {QStringLiteral("/usr/local/lib"), QStringLiteral("/usr/lib/x86_64-linux-gnu"),
            QStringLiteral("/usr/lib/aarch64-linux-gnu")};
#endif
}

QString configuredFolder()
{
    for (const char* variable : {"NDI_RUNTIME_DIR_V6", "NDI_RUNTIME_DIR_V5"}) {
        const QString folder = qEnvironmentVariable(variable);
        if (!folder.isEmpty()) {
            return folder;
        }
    }
    return {};
}

struct Availability {
    std::optional<core::Error> error;
    QString path;
    bool runtimeMissing = false; // the plugin is there, the runtime library is not
};

Availability check()
{
    Availability result;
    if (auto initialized = initializeGStreamer(); !initialized) {
        result.error = initialized.error();
        return result;
    }
    for (const char* element : {"ndisrc", "ndisrcdemux", "ndisink", "ndisinkcombiner"}) {
        GstElementFactory* factory = gst_element_factory_find(element);
        if (!factory) {
            result.error = core::makeError(
                core::ErrorCode::NotFound, kModule,
                QStringLiteral("The GStreamer NDI plugin is not installed (element '%1' is missing).")
                    .arg(QLatin1String(element)),
                QStringLiteral("Install GStreamer with the NDI plugin (gst-plugin-ndi from gst-plugins-rs)."));
            return result;
        }
        gst_object_unref(factory);
    }

    // Same order as the plugin: the configured folder, then the system library path.
    QStringList candidates;
    const QString folder = configuredFolder();
    for (const QString& name : libraryNames()) {
        if (!folder.isEmpty()) {
            candidates << QDir(folder).filePath(name);
        }
        candidates << name;
    }
    for (const QString& candidate : candidates) {
        QLibrary library(candidate);
        if (library.load()) {
            result.path = library.fileName();
            return result; // stays loaded: the plugin loads the same library
        }
    }
    result.runtimeMissing = true;
    result.error = core::makeError(
        core::ErrorCode::NotFound, kModule, QStringLiteral("The NDI runtime is not installed."),
#if defined(Q_OS_MACOS)
        // NDI Tools for Mac keeps its library inside its own applications.
        QStringLiteral("Install the NDI Runtime (free, from ndi.video: Get NDI Runtime; with Homebrew: "
                       "brew install --cask libndi), then restart Fusion Live Studio."),
#elif defined(Q_OS_WIN)
        QStringLiteral("Install the NDI Runtime or NDI Tools (free, from ndi.video: Get NDI Runtime), "
                       "then restart Fusion Live Studio."),
#else
        QStringLiteral("Install the NDI SDK (free, from ndi.video: Get NDI Runtime), then restart "
                       "Fusion Live Studio."),
#endif
        core::ErrorSeverity::Warning);
    return result;
}

const Availability& availability()
{
    static std::once_flag once;
    static Availability result;
    std::call_once(once, []() {
        result = check();
        if (result.error) {
            qCInfo(lcMedia).noquote() << "NDI not available:" << result.error->description;
        } else {
            qCInfo(lcMedia).noquote() << "NDI runtime:" << result.path;
        }
    });
    return result;
}

} // namespace

void prepareNdiRuntime()
{
    if (!configuredFolder().isEmpty()) {
        return;
    }
    for (const QString& folder : sdkFolders()) {
        for (const QString& name : libraryNames()) {
            if (QFileInfo(QDir(folder).filePath(name)).isFile()) {
                qputenv("NDI_RUNTIME_DIR_V6", QFile::encodeName(folder));
                return;
            }
        }
    }
}

void excludeNdiFromDeviceMonitors()
{
    // GstDeviceMonitor only uses providers with a rank above GST_RANK_NONE.
    if (GstPluginFeature* feature =
            gst_registry_lookup_feature(gst_registry_get(), "ndideviceprovider")) {
        gst_plugin_feature_set_rank(feature, GST_RANK_NONE);
        gst_object_unref(feature);
    }
}

core::Result<void> ndiAvailability()
{
    const Availability& result = availability();
    if (result.error) {
        return *result.error;
    }
    return {};
}

QString ndiRuntimePath()
{
    return availability().path;
}

bool ndiRuntimeMissing()
{
    return availability().runtimeMissing;
}

QString ndiRuntimeDownloadUrl()
{
    // NDI's short links to its current version 6 downloads (they move with NDI's updates).
#if defined(Q_OS_WIN)
    return QStringLiteral("https://ndi.link/NDIRedistV6");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("https://ndi.link/NDIRedistV6Apple");
#else
    return QStringLiteral("https://ndi.video/for-developers/ndi-sdk/download/");
#endif
}

} // namespace fusion::media
