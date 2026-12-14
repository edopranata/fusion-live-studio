#pragma once

#include <QString>
#include <QStringList>

#include <cstdint>
#include <map>
#include <vector>

namespace fusion::output {

// Watches the frames that outputs drop because the computer cannot encode them in time
// (too many encoders at once, power saving, other applications). Fed about once a second
// with the drop counters of the outputs; a counter that starts again from zero (a new
// recording) counts from there.
class DropMonitor {
public:
    struct Count {
        QString output; // name shown to the user, e.g. "Recording"
        std::uint64_t dropped = 0;
    };

    // How long the warning stays after the last lost frame.
    static constexpr std::int64_t kHoldMs = 10000;

    // Returns true when dropping() or droppingOutputs() changed.
    bool update(const std::vector<Count>& counts, std::int64_t nowMs);

    // Frames were lost within the last kHoldMs.
    [[nodiscard]] bool dropping() const { return !m_recent.empty(); }
    // Outputs that lost frames within the last kHoldMs, in the order they were given.
    [[nodiscard]] QStringList droppingOutputs() const;
    // Frames lost since dropping() last became true.
    [[nodiscard]] std::uint64_t lostInEpisode() const { return m_episodeLost; }

private:
    std::map<QString, std::uint64_t> m_last;     // last counter per output
    std::map<QString, std::int64_t> m_recent;    // output -> time of its last loss
    QStringList m_order;                         // outputs in the order given
    std::uint64_t m_episodeLost = 0;
};

} // namespace fusion::output
