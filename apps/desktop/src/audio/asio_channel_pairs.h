#pragma once

#include <QString>
#include <QStringList>

#include <vector>

namespace fusion::audio {

// The channels of a sound card's ASIO driver as Fusion offers them: in pairs, one stereo
// input or output each ("In 1/2", "Playback 3/4", "OTG Input 1/2"), and an odd last channel
// on its own. The driver names each channel ("In 1", "In 2"); the names are read once from
// the driver (Windows) and kept in the application settings, since loading a driver to
// list its channels takes the sound card from the programs that use it for a moment.
struct AsioChannelPair {
    int first = 0; // index of the first channel
    int count = 2; // 2, or 1 for an odd last channel
    QString label; // "In 1/2", "Playback 3/4"; "Channels 5/6" when the driver names none

    bool operator==(const AsioChannelPair&) const = default;
};

[[nodiscard]] std::vector<AsioChannelPair> asioChannelPairs(const QStringList& channelNames);

// The label of two channels: "In 1" and "In 2" give "In 1/2"; names that do not share a
// beginning and end in consecutive numbers are joined ("Left + Right"). firstIndex (from
// 0) names channels the driver gave no name: "Channels 1/2".
[[nodiscard]] QString asioPairLabel(const QString& first, const QString& second, int firstIndex);

// The channels of a pair for asiosrc / asiosink ("0,1", "2,3"; "4" for one channel).
[[nodiscard]] QString asioChannelList(const AsioChannelPair& pair);

} // namespace fusion::audio
