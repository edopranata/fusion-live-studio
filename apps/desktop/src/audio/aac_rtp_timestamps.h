#pragma once

#include <QString>

#include <cstddef>
#include <cstdint>
#include <optional>

namespace fusion::audio {

// Layout of AAC in RTP (RFC 3640, "mpeg4-generic"), from the stream's SDP: AU header sizes
// and the frame length (samples per AU).
struct AacRtpLayout {
    int frameLength = 1024;
    int sizeLength = 13;
    int indexLength = 3;
    int indexDeltaLength = 3;
};

// Samples per AAC frame from the AudioSpecificConfig (SDP "config", hex): 1024, 960 (frame
// length flag) or 2048 (HE-AAC); 1024 if it cannot be read.
int aacFrameLength(const QString& hexConfig);

// Makes the RTP timestamps of an AAC stream follow its frames. Some IP cameras round them
// to a 20 ms grid, while an AAC frame lasts 21.3 ms: every 15 frames one step is 40 ms. The
// depayloader takes such a step for interleaving and reorders the frames, a click every
// 0.32 s. While the packets follow each other (sequence numbers without a gap), each
// timestamp is the previous one plus the previous packet's frames; after a gap, or when the
// camera's time is further off than kMaxOffsetFrames, its own timestamp is taken again.
class AacRtpTimestamps {
public:
    static constexpr int kMaxOffsetFrames = 3;

    explicit AacRtpTimestamps(AacRtpLayout layout = {}) : m_layout(layout) {}

    // For one RTP packet (sequence number, timestamp, payload): the timestamp it should
    // carry, or nothing to keep it.
    std::optional<std::uint32_t> fix(std::uint16_t sequence, std::uint32_t timestamp,
                                     const std::uint8_t* payload, std::size_t size);

    // Frames (AUs) in a payload, from its AU headers.
    [[nodiscard]] int frameCount(const std::uint8_t* payload, std::size_t size) const;

    [[nodiscard]] int fixedCount() const { return m_fixed; }
    [[nodiscard]] int resyncCount() const { return m_resyncs; }

private:
    AacRtpLayout m_layout;
    bool m_started = false;
    std::uint16_t m_lastSequence = 0;
    std::uint32_t m_lastTimestamp = 0; // as sent on (fixed)
    int m_lastFrames = 1;
    int m_fixed = 0;
    int m_resyncs = 0;
};

} // namespace fusion::audio
