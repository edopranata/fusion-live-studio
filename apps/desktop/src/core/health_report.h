#pragma once

#include <QString>

#include <cstdint>
#include <optional>
#include <vector>

namespace fusion::core {

// One video source in the periodic health log line.
struct SourceHealth {
    QString name;
    // Frames per second leaving the source's pipeline (video hub).
    double pipelineFps = 0.0;
    // Frames per second shown in the user interface; nullopt for sources the UI does not
    // receive directly (scenes, Program).
    std::optional<double> displayFps;
};

// What the application logs about its own health at a fixed interval, so that a slowdown
// reported later can be traced in the log file: when it started and which part slowed down
// (the whole process, the program output, one source's decoding, or the display).
struct HealthReport {
    double cpuPercent = 0.0; // of one core, averaged over the interval (like Activity Monitor)
    std::uint64_t residentBytes = 0;
    double programFps = 0.0;
    double programTargetFps = 0.0;
    // Frames the main window rendered per second; Qt Quick renders only when something
    // changes, so a low value is normal while nothing moves.
    std::optional<double> uiFps;
    std::vector<SourceHealth> sources;
};

// Maximum length of a source name in the line; longer names are shortened with "…".
inline constexpr int kHealthNameLength = 24;

// "Health: CPU 45%, RAM 410 MB; Program 59.9/60 fps; UI 60 fps; sources (pipeline/display
// fps): Camera 30/30, Scene 1 60"
[[nodiscard]] QString formatHealthReport(const HealthReport& report);

} // namespace fusion::core
