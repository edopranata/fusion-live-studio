#pragma once

#include "core/result.h"

#include <QString>

typedef struct _GError GError;

namespace fusion::media {

// Initializes GStreamer once per process. Thread-safe; later calls return the first result.
[[nodiscard]] core::Result<void> initializeGStreamer();

[[nodiscard]] QString gstreamerVersion();

// Converts a GError (may be null) to text and frees it.
[[nodiscard]] QString takeGErrorMessage(GError* error);

} // namespace fusion::media
