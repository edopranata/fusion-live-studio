#include "core/preflight.h"

#include <QStringList>

#include <algorithm>
#include <cmath>

namespace fusion::core {
namespace {

QString names(const std::vector<const PreflightInput*>& inputs)
{
    QStringList list;
    for (const PreflightInput* input : inputs) {
        list << (input->message.isEmpty() ? input->name
                                          : QStringLiteral("%1 (%2)").arg(input->name, input->message));
    }
    return list.join(QStringLiteral(", "));
}

QString lufs(double value)
{
    return QString::number(value, 'f', 1);
}

QString megabits(int kbps)
{
    return QString::number(kbps / 1000.0, 'f', 1);
}

QString gigabytes(std::uint64_t bytes)
{
    return QString::number(static_cast<double>(bytes) / (1024.0 * 1024 * 1024), 'f', 1);
}

void checkInputs(const PreflightFacts& facts, std::vector<CheckItem>& items)
{
    std::vector<const PreflightInput*> problems;
    std::vector<const PreflightInput*> starting;
    int running = 0;
    for (const PreflightInput& input : facts.inputs) {
        switch (input.state) {
        case PreflightInput::State::Problem: problems.push_back(&input); break;
        case PreflightInput::State::Starting: starting.push_back(&input); break;
        case PreflightInput::State::Running: ++running; break;
        case PreflightInput::State::Stopped: break;
        }
    }
    const QString area = QStringLiteral("Inputs");
    if (!problems.empty()) {
        items.push_back({area, CheckLevel::Problem,
                         QStringLiteral("Not working: %1").arg(names(problems)),
                         QStringLiteral("Check the cable, network or device, then Reconnect "
                                        "the input (its menu), or remove it from the show.")});
    }
    if (!starting.empty()) {
        items.push_back({area, CheckLevel::Warning,
                         QStringLiteral("Still connecting: %1").arg(names(starting)),
                         QStringLiteral("Wait a moment and check again.")});
    }
    if (problems.empty() && starting.empty()) {
        items.push_back({area, running > 0 ? CheckLevel::Ok : CheckLevel::Warning,
                         running > 0 ? QStringLiteral("%1 working").arg(running)
                                     : QStringLiteral("No inputs"),
                         running > 0 ? QString() : QStringLiteral("Add an input.")});
    }
}

void checkProgram(const PreflightFacts& facts, std::vector<CheckItem>& items)
{
    const QString area = QStringLiteral("Program");
    if (!facts.programFpsHealthy) {
        items.push_back({area, CheckLevel::Problem,
                         QStringLiteral("Runs at %1 of %2 frames a second")
                             .arg(std::lround(facts.programFps))
                             .arg(std::lround(facts.programTargetFps)),
                         QStringLiteral("The computer is too busy: close other applications, "
                                        "connect the power adapter, or use fewer inputs.")});
    }
    if (facts.programBlack) {
        items.push_back({area, CheckLevel::Warning, QStringLiteral("Black: nothing on Program"),
                         QStringLiteral("Put the opening picture on Preview and press CUT, "
                                        "unless the show starts from black on purpose.")});
    } else if (facts.programFpsHealthy) {
        items.push_back({area, CheckLevel::Ok,
                         QStringLiteral("%1 frames a second").arg(std::lround(facts.programFps)), {}});
    }
}

void checkSound(const PreflightFacts& facts, std::vector<CheckItem>& items)
{
    const QString area = QStringLiteral("Sound");
    if (facts.masterMuted) {
        items.push_back({area, CheckLevel::Problem, QStringLiteral("Master is muted"),
                         QStringLiteral("Unmute the master in the Audio Mixer.")});
    } else if (!(facts.masterPeakDb > kSilentMasterDb)) { // also −∞ and NaN
        items.push_back({area, CheckLevel::Warning, QStringLiteral("No sound on the master"),
                         QStringLiteral("Check the microphone and the faders, or ignore this "
                                        "if nobody spoke during the check.")});
    } else if (facts.masterPeakDb >= kClippingMasterDb) {
        items.push_back({area, CheckLevel::Warning, QStringLiteral("Too loud: peaks reach 0 dB"),
                         QStringLiteral("Lower the loudest channel or the master; keep peaks "
                                        "below −6 dB.")});
    } else if (facts.masterLoudness &&
               *facts.masterLoudness - facts.loudnessTarget < kQuietLoudnessLu) {
        items.push_back({area, CheckLevel::Warning,
                         QStringLiteral("Quiet: %1 LUFS (target %2)")
                             .arg(lufs(*facts.masterLoudness))
                             .arg(facts.loudnessTarget),
                         QStringLiteral("Raise the voices' faders or the master; viewers would "
                                        "have to turn the sound up.")});
    } else if (facts.masterLoudness &&
               *facts.masterLoudness - facts.loudnessTarget > kLoudLoudnessLu) {
        items.push_back({area, CheckLevel::Warning,
                         QStringLiteral("Loud: %1 LUFS (target %2)")
                             .arg(lufs(*facts.masterLoudness))
                             .arg(facts.loudnessTarget),
                         QStringLiteral("Lower the master: the platform turns loud streams down, "
                                        "and the limiter works hard.")});
    } else {
        items.push_back({area, CheckLevel::Ok,
                         facts.masterLoudness
                             ? QStringLiteral("Peaks at %1 dB, %2 LUFS (target %3)")
                                   .arg(std::lround(facts.masterPeakDb))
                                   .arg(lufs(*facts.masterLoudness))
                                   .arg(facts.loudnessTarget)
                             : QStringLiteral("Peaks at %1 dB").arg(std::lround(facts.masterPeakDb)),
                         {}});
    }
}

void checkStream(const PreflightFacts& facts, std::vector<CheckItem>& items)
{
    int totalKbps = 0;
    int live = 0;
    for (const PreflightDestination& destination : facts.destinations) {
        if (!destination.configured || !destination.enabled) {
            continue;
        }
        ++live;
        totalKbps += destination.bitrateKbps;
        const QString area = QStringLiteral("Stream: %1").arg(destination.name);
        if (destination.needsKey && !destination.hasKey) {
            items.push_back({area, CheckLevel::Problem, QStringLiteral("No stream key"),
                             QStringLiteral("Enter the key from the platform in Output Settings.")});
            continue;
        }
        if (!destination.reachable) {
            items.push_back({area, CheckLevel::Ok,
                             QStringLiteral("Key set; the server is tested when the stream starts (SRT)"), {}});
        } else if (!*destination.reachable) {
            items.push_back({area, CheckLevel::Problem,
                             destination.reachError.isEmpty()
                                 ? QStringLiteral("Server does not answer")
                                 : QStringLiteral("Server does not answer: %1").arg(destination.reachError),
                             QStringLiteral("Check the internet connection and the server address "
                                            "in Output Settings.")});
        } else {
            items.push_back({area, CheckLevel::Ok, QStringLiteral("Key set, server answers"), {}});
        }
    }
    if (live == 0) {
        items.push_back({QStringLiteral("Stream"), CheckLevel::Warning,
                         QStringLiteral("No stream destination"),
                         QStringLiteral("Add the platform's server and key in Output Settings, "
                                        "unless the show is only recorded.")});
    } else {
        items.push_back({QStringLiteral("Stream"), CheckLevel::Ok,
                         QStringLiteral("Needs about %1 Mbit/s upload for %2 destination(s); "
                                        "keep half of the upload speed free")
                             .arg(megabits(totalKbps))
                             .arg(live),
                         {}});
    }
}

void checkRecording(const PreflightFacts& facts, std::vector<CheckItem>& items)
{
    const QString area = QStringLiteral("Recording");
    if (!facts.recordingDirectoryWritable || !facts.recordingFreeBytes) {
        items.push_back({area, CheckLevel::Warning,
                         QStringLiteral("Folder cannot be written: %1").arg(facts.recordingDirectory),
                         QStringLiteral("Choose another folder in Output Settings, or connect "
                                        "the drive.")});
        return;
    }
    const std::uint64_t freeBytes = *facts.recordingFreeBytes;
    if (freeBytes < kMinRecordingFreeBytes) {
        items.push_back({area, CheckLevel::Warning,
                         QStringLiteral("Only %1 GB free").arg(gigabytes(freeBytes)),
                         QStringLiteral("Recording does not start with less than 1 GB free: "
                                        "free some space or choose another drive.")});
        return;
    }
    const double bytesPerHour = std::max(1, facts.recordingBitrateKbps) * 1000.0 / 8.0 * 3600.0;
    const double hours = static_cast<double>(freeBytes) / bytesPerHour;
    const QString text = QStringLiteral("%1 GB free, about %2 h of recording")
                             .arg(gigabytes(freeBytes), QString::number(hours, 'f', hours < 10 ? 1 : 0));
    if (hours < kShortRecordingHours) {
        items.push_back({area, CheckLevel::Warning, text,
                         QStringLiteral("Free some space or choose another drive for a longer show.")});
    } else {
        items.push_back({area, CheckLevel::Ok, text, {}});
    }
}

void checkComputer(const PreflightFacts& facts, std::vector<CheckItem>& items)
{
    const QString area = QStringLiteral("Computer");
    const double ratio = facts.cpuPercent / (100.0 * std::max(1, facts.cpuCores));
    // As in the status bar (of one core), and of the whole processor.
    const QString load = QStringLiteral("CPU %1% (of %2 cores: %3% busy)")
                             .arg(std::lround(facts.cpuPercent))
                             .arg(std::max(1, facts.cpuCores))
                             .arg(std::lround(ratio * 100.0));
    if (facts.framesDropping) {
        items.push_back({area, CheckLevel::Problem, QStringLiteral("Outputs lose frames"),
                         QStringLiteral("Use fewer outputs at once, close other applications, "
                                        "or connect the power adapter.")});
    }
    if (ratio >= kOverloadedCpuRatio) {
        items.push_back({area, CheckLevel::Problem, load,
                         QStringLiteral("Close other applications; set Tile pictures to Light in "
                                        "Application Settings.")});
    } else if (ratio >= kBusyCpuRatio) {
        items.push_back({area, CheckLevel::Warning, load,
                         QStringLiteral("Streaming adds work: close other applications if you can.")});
    } else if (!facts.framesDropping) {
        items.push_back({area, CheckLevel::Ok, load, {}});
    }
}

} // namespace

std::vector<CheckItem> evaluatePreflight(const PreflightFacts& facts)
{
    std::vector<CheckItem> items;
    checkInputs(facts, items);
    checkProgram(facts, items);
    checkSound(facts, items);
    checkStream(facts, items);
    checkRecording(facts, items);
    checkComputer(facts, items);
    return items;
}

CheckLevel worstLevel(const std::vector<CheckItem>& items)
{
    CheckLevel worst = CheckLevel::Ok;
    for (const CheckItem& item : items) {
        worst = std::max(worst, item.level);
    }
    return worst;
}

QString checkLevelName(CheckLevel level)
{
    switch (level) {
    case CheckLevel::Ok: return QStringLiteral("ok");
    case CheckLevel::Warning: return QStringLiteral("warning");
    case CheckLevel::Problem: return QStringLiteral("problem");
    }
    return QStringLiteral("ok");
}

} // namespace fusion::core
