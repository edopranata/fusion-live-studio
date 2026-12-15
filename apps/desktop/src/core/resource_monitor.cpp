#include "core/resource_monitor.h"

#include <QFile>
#include <QThread>

#include <algorithm>
#include <limits>

#if defined(Q_OS_WIN)
// IP Helper (GetIfTable2): winsock2.h before windows.h, and ws2ipdef.h before iphlpapi.h,
// which declares the interface table (netioapi.h) only then.
#  include <winsock2.h>
#  include <ws2ipdef.h>
#  include <windows.h>
#  include <iphlpapi.h>
#  include <psapi.h>
#else
#  include <cerrno>
#  include <csignal>
#  include <sys/resource.h>
#  include <unistd.h>
#endif
#if defined(Q_OS_MACOS)
#  include <mach/mach.h>
#  include <net/if.h>
#  include <net/route.h>
#  include <sys/socket.h>
#  include <sys/sysctl.h>
#  include <vector>
#endif

namespace fusion::core {

std::optional<std::chrono::nanoseconds> processCpuTime()
{
#if defined(Q_OS_WIN)
    FILETIME creation, exit, kernel, user;
    if (!GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user)) {
        return std::nullopt;
    }
    const auto ticks = [](const FILETIME& t) {
        return (static_cast<std::uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime;
    };
    // FILETIME counts 100 ns intervals.
    return std::chrono::nanoseconds((ticks(kernel) + ticks(user)) * 100);
#else
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) != 0) {
        return std::nullopt;
    }
    const auto toNs = [](const timeval& t) {
        return std::chrono::seconds(t.tv_sec) + std::chrono::microseconds(t.tv_usec);
    };
    return std::chrono::duration_cast<std::chrono::nanoseconds>(toNs(usage.ru_utime) +
                                                                toNs(usage.ru_stime));
#endif
}

std::uint64_t processResidentBytes()
{
#if defined(Q_OS_WIN)
    PROCESS_MEMORY_COUNTERS counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) {
        return counters.WorkingSetSize;
    }
    return 0;
#elif defined(Q_OS_MACOS)
    mach_task_basic_info info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info),
                  &count) == KERN_SUCCESS) {
        return info.resident_size;
    }
    return 0;
#else
    QFile statm(QStringLiteral("/proc/self/statm"));
    if (!statm.open(QIODevice::ReadOnly)) {
        return 0;
    }
    const QList<QByteArray> fields = statm.readAll().split(' ');
    if (fields.size() < 2) {
        return 0;
    }
    return fields.at(1).toULongLong() * static_cast<std::uint64_t>(sysconf(_SC_PAGESIZE));
#endif
}

std::optional<NetworkTotals> networkTotals()
{
#if defined(Q_OS_MACOS)
    // The routing table's interface list with 64-bit counters (if_data64), as netstat -ib.
    int mib[] = {CTL_NET, PF_ROUTE, 0, 0, NET_RT_IFLIST2, 0};
    std::size_t length = 0;
    if (sysctl(mib, 6, nullptr, &length, nullptr, 0) != 0 || length == 0) {
        return std::nullopt;
    }
    std::vector<char> buffer(length);
    if (sysctl(mib, 6, buffer.data(), &length, nullptr, 0) != 0) {
        return std::nullopt;
    }
    NetworkTotals totals;
    for (std::size_t offset = 0; offset + sizeof(if_msghdr) <= length;) {
        const auto* header = reinterpret_cast<const if_msghdr*>(buffer.data() + offset);
        if (header->ifm_msglen == 0) {
            break;
        }
        if (header->ifm_type == RTM_IFINFO2) {
            const auto* info = reinterpret_cast<const if_msghdr2*>(header);
            if (!(info->ifm_flags & IFF_LOOPBACK)) {
                totals.sentBytes += info->ifm_data.ifi_obytes;
                totals.receivedBytes += info->ifm_data.ifi_ibytes;
            }
        }
        offset += header->ifm_msglen;
    }
    return totals;
#elif defined(Q_OS_LINUX)
    // "  eth0: rx_bytes rx_packets ... (8 receive fields) tx_bytes ..."
    QFile file(QStringLiteral("/proc/net/dev"));
    if (!file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    NetworkTotals totals;
    const QList<QByteArray> lines = file.readAll().split('\n');
    for (const QByteArray& line : lines) {
        const int colon = line.indexOf(':');
        if (colon < 0) {
            continue;
        }
        if (line.left(colon).trimmed() == "lo") {
            continue;
        }
        const QList<QByteArray> fields = line.mid(colon + 1).simplified().split(' ');
        if (fields.size() < 9) {
            continue;
        }
        totals.receivedBytes += fields.at(0).toULongLong();
        totals.sentBytes += fields.at(8).toULongLong();
    }
    return totals;
#elif defined(Q_OS_WIN)
    // The interface table with 64-bit counters. Only hardware interfaces, and not their
    // filter layers (NDIS filters repeat an adapter's counters under another row).
    MIB_IF_TABLE2* table = nullptr;
    if (GetIfTable2(&table) != NO_ERROR || !table) {
        return std::nullopt;
    }
    NetworkTotals totals;
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const MIB_IF_ROW2& row = table->Table[i];
        if (row.Type == IF_TYPE_SOFTWARE_LOOPBACK || !row.InterfaceAndOperStatusFlags.HardwareInterface
            || row.InterfaceAndOperStatusFlags.FilterInterface) {
            continue;
        }
        totals.sentBytes += row.OutOctets;
        totals.receivedBytes += row.InOctets;
    }
    FreeMibTable(table);
    return totals;
#else
    return std::nullopt;
#endif
}

double networkRate(std::uint64_t before, std::uint64_t after, double seconds)
{
    if (after < before || seconds <= 0.0) {
        return 0.0;
    }
    return static_cast<double>(after - before) * 8.0 / seconds;
}

ResourceMonitor::ResourceMonitor(std::chrono::milliseconds interval, QObject* parent)
    : QObject(parent)
{
    m_usage.logicalCores = std::max(1, QThread::idealThreadCount());
    m_wallClock.start();
    m_lastCpu = processCpuTime();
    m_usage.residentBytes = processResidentBytes(); // CPU needs two samples; memory does not
    m_lastNetwork = networkTotals();
    m_timer.setInterval(interval);
    connect(&m_timer, &QTimer::timeout, this, &ResourceMonitor::sample);
    m_timer.start();
}

void ResourceMonitor::sample()
{
    const qint64 wallNs = m_wallClock.nsecsElapsed();
    const auto cpu = processCpuTime();
    if (cpu && m_lastCpu && wallNs > m_lastWallNs) {
        const double busy = static_cast<double>((*cpu - *m_lastCpu).count());
        m_usage.cpuPercent = 100.0 * busy / static_cast<double>(wallNs - m_lastWallNs);
    }
    const auto network = networkTotals();
    if (network && m_lastNetwork && wallNs > m_lastWallNs) {
        const double seconds = static_cast<double>(wallNs - m_lastWallNs) / 1e9;
        m_usage.uploadBitsPerSecond = networkRate(m_lastNetwork->sentBytes, network->sentBytes, seconds);
        m_usage.downloadBitsPerSecond =
            networkRate(m_lastNetwork->receivedBytes, network->receivedBytes, seconds);
    }
    m_lastNetwork = network;
    m_lastCpu = cpu;
    m_lastWallNs = wallNs;
    m_usage.residentBytes = processResidentBytes();
    emit usageChanged();
}

bool isProcessRunning(qint64 pid)
{
    if (pid <= 0) {
        return false;
    }
#if defined(Q_OS_WIN)
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (!process) {
        return GetLastError() == ERROR_ACCESS_DENIED; // exists, but not ours to open
    }
    const bool running = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    CloseHandle(process);
    return running;
#else
    if (pid > std::numeric_limits<pid_t>::max()) {
        return false;
    }
    // Signal 0 only checks: EPERM means the process exists but belongs to another user.
    return ::kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM;
#endif
}

} // namespace fusion::core
