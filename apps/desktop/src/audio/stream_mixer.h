#pragma once

#include <QString>

#include <chrono>
#include <deque>
#include <vector>

namespace fusion::audio {

// Mixes blocks of interleaved stereo float samples that arrive from several streams of one
// source (a web page and its frames: each sends its own sound) into one stream.
//
// The stream that sent first leads: each block of it goes out at once, with what the other
// streams have sent meanwhile added in (missing samples count as silence). A stream that
// has sent nothing for kQuietAfter is dropped; the next one leads. With one stream, its
// blocks pass through unchanged.
class StreamMixer {
public:
    using Clock = std::chrono::steady_clock;

    static constexpr std::chrono::milliseconds kQuietAfter{300};
    // Samples a following stream may hold before the oldest are dropped (drift, a leader
    // that sends in larger blocks): 0.25 s at 48 kHz.
    static constexpr std::size_t kMaxWaitingFrames = 12000;

    // Adds a block of `frames` stereo frames (2 × frames values) from a stream; returns the
    // samples to send now (interleaved stereo, may be empty).
    std::vector<float> add(const QString& stream, const float* samples, std::size_t frames,
                           Clock::time_point now = Clock::now());

    [[nodiscard]] std::size_t streamCount() const { return m_streams.size(); }

private:
    struct Stream {
        QString id;
        std::deque<float> waiting;
        Clock::time_point last;
    };

    std::vector<Stream> m_streams; // in the order they started: the first leads
};

} // namespace fusion::audio
