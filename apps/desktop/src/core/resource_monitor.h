#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <chrono>
#include <cstdint>
#include <optional>

namespace fusion::core {

// Resource use of this process.
struct ResourceUsage {
    // CPU time used since the previous sample, as a percentage of one core (like Activity
    // Monitor and top): 200 means two cores fully busy.
    double cpuPercent = 0.0;
    std::uint64_t residentBytes = 0;
    int logicalCores = 1;
    // Network traffic of the whole computer (all applications, loopback excluded) since
    // the previous sample, in bits a second; nullopt where it cannot be read.
    std::optional<double> uploadBitsPerSecond;
    std::optional<double> downloadBitsPerSecond;
};

// Bytes sent and received by all network interfaces but loopback since they came up.
struct NetworkTotals {
    std::uint64_t sentBytes = 0;
    std::uint64_t receivedBytes = 0;
};
// Current totals, or nullopt where they cannot be read (Windows for now).
[[nodiscard]] std::optional<NetworkTotals> networkTotals();
// Bits a second between two readings; 0 when a counter went back (an interface restarted).
[[nodiscard]] double networkRate(std::uint64_t before, std::uint64_t after, double seconds);

// Total CPU time (user + system) used by this process so far, or nullopt if unknown.
[[nodiscard]] std::optional<std::chrono::nanoseconds> processCpuTime();
// Resident memory of this process in bytes, or 0 if unknown.
[[nodiscard]] std::uint64_t processResidentBytes();
// True if a process with this id exists (it may belong to another program).
[[nodiscard]] bool isProcessRunning(qint64 pid);

// Samples the process's CPU and memory use at a fixed interval (UI thread).
class ResourceMonitor : public QObject {
    Q_OBJECT

public:
    explicit ResourceMonitor(std::chrono::milliseconds interval = std::chrono::seconds(2),
                             QObject* parent = nullptr);

    [[nodiscard]] const ResourceUsage& usage() const { return m_usage; }

    // Takes a sample now (also called by the timer).
    void sample();

signals:
    void usageChanged();

private:
    QTimer m_timer;
    QElapsedTimer m_wallClock;
    std::optional<std::chrono::nanoseconds> m_lastCpu;
    qint64 m_lastWallNs = 0;
    std::optional<NetworkTotals> m_lastNetwork;
    ResourceUsage m_usage;
};

} // namespace fusion::core
