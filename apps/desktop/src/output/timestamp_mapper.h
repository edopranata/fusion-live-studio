#pragma once

#include <cstdint>
#include <deque>
#include <optional>

namespace fusion::output {

// Maps buffer timestamps of another pipeline (program output, audio engine) into the
// running time of an encoder pipeline.
//
// The first buffer is anchored at its arrival time; later buffers keep the source's
// spacing (no arrival jitter in the output). The mapping is anchored again at once when
// the source restarted: its timestamps go back, or a buffer arrives more than maxDrift
// earlier than its mapped time. Buffers that arrive late (the computer stalled for a
// moment) keep their place: sound and picture are mapped separately, and anchoring each
// again at its late arrival left them apart for good (45 ms after one stall of 100 ms in
// the endurance test). Only when every buffer within the last window arrived more than
// maxDrift late (the source's clock drifts, or it was held up for longer) does the mapping
// move forward to the shortest delay. Output timestamps never go backwards: a buffer that
// would overlap the previous one by less than half its duration is moved behind it, a
// larger overlap is dropped.
//
// Buffers that arrive late (an overloaded computer) can anchor the mapping too late, and
// within maxDrift it would stay there: sound and picture, mapped separately, would keep
// the difference. So the mapping follows the shortest delay (arrival minus source time)
// seen within the last window: when the mapping lies more than resync behind it, it moves
// back there. The buffers that then overlap are dropped once.
//
// After the source restarted (the audio engine was rebuilt for another output device), its
// first buffers arrive later than the ones after them (the new pipeline is starting). The
// mapping, anchored at the first one, would stay that late for a whole window: the first
// move to the shortest delay is made after settleNs instead.
class TimestampMapper {
public:
    explicit TimestampMapper(std::int64_t maxDriftNs = 100'000'000, std::int64_t resyncNs = 20'000'000,
                             std::int64_t windowNs = 2'000'000'000, std::int64_t settleNs = 500'000'000);

    // Output timestamp in nanoseconds, or nullopt to drop the buffer.
    [[nodiscard]] std::optional<std::int64_t> map(std::int64_t sourcePts,
                                                  std::int64_t arrivalNs,
                                                  std::int64_t durationNs);

    [[nodiscard]] int reanchorCount() const { return m_reanchors; }
    // Times the mapping moved to the shortest delay (back after an overload, or forward when
    // every buffer of a window was late).
    [[nodiscard]] int resyncCount() const { return m_resyncs; }
    // Output time minus source time of the present mapping.
    [[nodiscard]] std::int64_t offset() const { return m_anchorOutput - m_anchorSource; }
    void reset();

private:
    struct Delay {
        std::int64_t arrival;
        std::int64_t delay;
    };

    std::int64_t m_maxDrift;
    std::int64_t m_resync;
    std::int64_t m_window;
    std::int64_t m_settle;
    bool m_settling = false; // anchored again after a restart, not yet moved to the shortest delay
    std::deque<Delay> m_shortest; // increasing delays within the window (front: shortest)
    std::int64_t m_firstArrival = 0;
    int m_resyncs = 0;
    bool m_anchored = false;
    std::int64_t m_anchorSource = 0;
    std::int64_t m_anchorOutput = 0;
    std::optional<std::int64_t> m_lastEnd;
    std::optional<std::int64_t> m_lastSource;
    int m_reanchors = 0;
};

} // namespace fusion::output
