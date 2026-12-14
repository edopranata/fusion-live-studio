#include "audio/aac_rtp_timestamps.h"

#include <QByteArray>

#include <cstdlib>

namespace fusion::audio {

namespace {

// Reads bits from the front of a byte array (most significant first).
class BitReader {
public:
    explicit BitReader(const QByteArray& bytes) : m_bytes(bytes) {}

    std::optional<unsigned> read(int count)
    {
        unsigned value = 0;
        for (int i = 0; i < count; ++i) {
            if (m_position >= m_bytes.size() * 8) {
                return std::nullopt;
            }
            const auto byte = static_cast<unsigned char>(m_bytes.at(static_cast<qsizetype>(m_position / 8)));
            value = (value << 1) | ((byte >> (7 - m_position % 8)) & 1U);
            ++m_position;
        }
        return value;
    }

private:
    const QByteArray& m_bytes;
    qsizetype m_position = 0;
};

constexpr int kDefaultFrameLength = 1024;

} // namespace

int aacFrameLength(const QString& hexConfig)
{
    const QByteArray bytes = QByteArray::fromHex(hexConfig.toLatin1());
    BitReader reader(bytes);
    auto objectType = reader.read(5);
    if (objectType && *objectType == 31) {
        const auto extended = reader.read(6);
        objectType = extended ? std::optional<unsigned>(32 + *extended) : std::nullopt;
    }
    const auto frequencyIndex = reader.read(4);
    if (!objectType || !frequencyIndex) {
        return kDefaultFrameLength;
    }
    if (*frequencyIndex == 15 && !reader.read(24)) {
        return kDefaultFrameLength;
    }
    if (*objectType == 5 || *objectType == 29) {
        return 2048; // HE-AAC (SBR, PS): two core frames per AU at the output rate
    }
    if (!reader.read(4)) { // channel configuration
        return kDefaultFrameLength;
    }
    switch (*objectType) {
    case 1: case 2: case 3: case 4: case 6: case 7: case 17: case 19: case 20: case 21: case 22: case 23: {
        const auto shortFrames = reader.read(1); // GASpecificConfig frameLengthFlag
        return shortFrames && *shortFrames == 1 ? 960 : kDefaultFrameLength;
    }
    default:
        return kDefaultFrameLength;
    }
}

int AacRtpTimestamps::frameCount(const std::uint8_t* payload, std::size_t size) const
{
    if (m_layout.sizeLength <= 0 || size < 2) {
        return 1;
    }
    const int bits = (payload[0] << 8) | payload[1]; // AU-headers-length
    const int first = m_layout.sizeLength + m_layout.indexLength;
    const int next = m_layout.sizeLength + m_layout.indexDeltaLength;
    if (bits < first || next <= 0) {
        return 1;
    }
    return 1 + (bits - first) / next;
}

std::optional<std::uint32_t> AacRtpTimestamps::fix(std::uint16_t sequence, std::uint32_t timestamp,
                                                   const std::uint8_t* payload, std::size_t size)
{
    const int frames = frameCount(payload, size);
    std::optional<std::uint32_t> result;
    std::uint32_t sent = timestamp;
    if (m_started && static_cast<std::uint16_t>(m_lastSequence + 1) == sequence) {
        const std::uint32_t expected =
            m_lastTimestamp + static_cast<std::uint32_t>(m_lastFrames * m_layout.frameLength);
        const auto offset = static_cast<std::int32_t>(timestamp - expected); // wraps correctly
        if (offset != 0 && std::abs(offset) <= kMaxOffsetFrames * m_layout.frameLength) {
            sent = expected;
            result = expected;
            ++m_fixed;
        } else if (offset != 0) {
            ++m_resyncs;
        }
    } else if (m_started) {
        ++m_resyncs; // lost or reordered packets: the camera's time again
    }
    m_started = true;
    m_lastSequence = sequence;
    m_lastTimestamp = sent;
    m_lastFrames = frames;
    return result;
}

} // namespace fusion::audio
