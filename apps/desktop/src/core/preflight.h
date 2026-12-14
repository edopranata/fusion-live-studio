#pragma once

#include <QString>

#include <cstdint>
#include <optional>
#include <vector>

namespace fusion::core {

// Pre-flight check: what the application can find out before going live, judged in one
// place so the rules can be tested without pipelines. The caller gathers the facts (inputs,
// Program, sound, stream destinations, recording folder, computer) and shows the items.

enum class CheckLevel { Ok, Warning, Problem };

struct CheckItem {
    QString area;   // "Inputs", "Program", "Sound", "Stream: <name>", "Recording", "Computer"
    CheckLevel level = CheckLevel::Ok;
    QString text;   // what was found
    QString fix;    // what to do about it; empty when nothing is to be done
};

struct PreflightInput {
    enum class State { Running, Starting, Problem, Stopped };
    QString name;
    State state = State::Running;
    QString message; // why it has a problem
};

struct PreflightDestination {
    QString name;
    bool configured = false; // has a server address
    bool enabled = true;     // goes live with STREAM
    bool needsKey = true;    // RTMP needs a stream key; SRT carries it in the address
    bool hasKey = false;
    int bitrateKbps = 0;     // video and audio
    // Result of the connection test: nullopt when it was not tested (SRT runs over UDP).
    std::optional<bool> reachable;
    QString reachError;
};

struct PreflightFacts {
    std::vector<PreflightInput> inputs;

    bool programBlack = false; // nothing on Program
    double programFps = 0.0;
    double programTargetFps = 0.0;
    bool programFpsHealthy = true;

    bool masterMuted = false;
    // Loudest peak of the master bus while the check ran, in dBFS (−∞: silence).
    double masterPeakDb = 0.0;
    // Short-term loudness of the master at the end of the check (LUFS), and the target.
    std::optional<double> masterLoudness;
    int loudnessTarget = -14;

    std::vector<PreflightDestination> destinations;

    QString recordingDirectory;
    bool recordingDirectoryWritable = true;
    std::optional<std::uint64_t> recordingFreeBytes;
    int recordingBitrateKbps = 0;

    double cpuPercent = 0.0; // of one core (as Activity Monitor)
    int cpuCores = 1;
    bool framesDropping = false;
};

// Thresholds, also used by the tests.
inline constexpr double kSilentMasterDb = -50.0;
inline constexpr double kClippingMasterDb = -0.5;
// Loudness this far from the target (LU) is worth a warning: quieter, louder.
inline constexpr double kQuietLoudnessLu = -8.0;
inline constexpr double kLoudLoudnessLu = 4.0;
inline constexpr double kBusyCpuRatio = 0.7;
inline constexpr double kOverloadedCpuRatio = 0.9;
inline constexpr std::uint64_t kMinRecordingFreeBytes = 1024ULL * 1024 * 1024; // as RecordingManager
inline constexpr double kShortRecordingHours = 1.0;

// Items in a fixed order: inputs, Program, sound, each stream destination, recording,
// computer.
[[nodiscard]] std::vector<CheckItem> evaluatePreflight(const PreflightFacts& facts);

// The worst level of the items (Ok for none).
[[nodiscard]] CheckLevel worstLevel(const std::vector<CheckItem>& items);

[[nodiscard]] QString checkLevelName(CheckLevel level); // "ok", "warning", "problem"

} // namespace fusion::core
