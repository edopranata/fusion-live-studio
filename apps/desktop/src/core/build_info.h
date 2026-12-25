#pragma once

#include <QString>

namespace fusion::core {

// What a binary was built from, for the first line of the log.
struct BuildInfo {
    QString version;            // e.g. 0.3.0
    int buildNumber = 0;        // commits up to the build's commit; 0 when unknown
    QString commit;             // short commit hash; empty when unknown
    bool localChanges = false;  // built with changes that were not committed
    QString buildType;          // Debug, Release, ...
};

// "Fusion Live Studio 0.3.0 build 46 (8449a80, Release)"; the parts that are unknown are
// left out.
[[nodiscard]] QString describeBuild(const BuildInfo& info);

// "Qt 6.12.1 (built with 6.12.1), macOS 27.2, arm64": the Qt in use, the system and the
// processor architecture.
[[nodiscard]] QString describeRuntime();

} // namespace fusion::core
