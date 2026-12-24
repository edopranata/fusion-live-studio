#pragma once

#include "core/result.h"

#include <QString>

namespace fusion::media {

// NDI support comes from GStreamer's NDI plugin (gst-plugin-ndi), which loads the NDI
// runtime library at run time. The runtime is proprietary and is not shipped with the
// application: the user installs it (NDI Tools or the NDI SDK, from ndi.video).

// Points the plugin at an NDI SDK installed in its standard folder when no runtime folder
// is configured (NDI_RUNTIME_DIR_V6 / _V5). Call before GStreamer loads its plugins.
void prepareNdiRuntime();

// Keeps the NDI device provider out of GstDeviceMonitor: its sources are also classed as
// cameras and microphones, and NDI discovery should only run when NDI is used. Call once
// after gst_init.
void excludeNdiFromDeviceMonitors();

// Whether NDI can be used: the GStreamer NDI elements exist and the NDI runtime library
// loads. The error tells the user what to install. Checked once; thread-safe.
[[nodiscard]] core::Result<void> ndiAvailability();

// Path of the NDI runtime library that was found, for the log (empty if none).
[[nodiscard]] QString ndiRuntimePath();

// True if NDI cannot be used only because the NDI runtime is not installed (the GStreamer
// NDI plugin is there). The user can then get the runtime (ndiRuntimeDownloadUrl) and
// restart the application: the check is done once per run.
[[nodiscard]] bool ndiRuntimeMissing();

// NDI's own download of its free runtime for this platform (Windows: the NDI 6 Runtime
// installer; macOS: the runtime package; Linux: the NDI SDK page). The application only
// links to it: the runtime is proprietary and is never shipped with the application.
[[nodiscard]] QString ndiRuntimeDownloadUrl();

} // namespace fusion::media
