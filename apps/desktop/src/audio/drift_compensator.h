#pragma once

#include <cstdint>
#include <vector>

namespace fusion::audio {

// Keeps the sound of a source whose sample clock runs a little fast or slow (an IP camera:
// 0.1–1 % is common) in step with the computer's clock, without jumps.
//
// Each block comes with the time it belongs to on the computer's clock (an RTSP receiver's
// timestamps follow its arrival clock). The compensator compares the samples received with
// the time they span and resamples by a ratio close to 1 (linear interpolation), so the
// samples it gives out fill exactly that time. Without it the mixer finds the sound ahead or
// behind and restarts it there: a click every few seconds.
//
// Interleaved stereo float samples. Not thread-safe: one stream, one thread.
class DriftCompensator {
public:
    // Largest correction: 2 % (more is no clock drift, and would change the pitch audibly).
    static constexpr double kMaxCorrection = 0.02;
    // Time over which an accumulated difference is worked off.
    static constexpr double kCatchUpSeconds = 2.0;
    // A timestamp this far from where the previous block ended starts anew (a gap, a seek).
    static constexpr std::int64_t kRestartNs = 250'000'000;

    // Resamples a block of `frames` stereo frames at `sampleRate`, starting at `ptsNs` (ns on
    // the reference clock); returns the frames to send (2 values each).
    std::vector<float> process(const float* samples, std::size_t frames, int sampleRate,
                               std::int64_t ptsNs);

    // Reference time of the first frame the last process() gave out: the output's own
    // timeline, even where the input's timestamps were uneven.
    [[nodiscard]] std::int64_t outputPtsNs() const { return m_outputPtsNs; }
    // Output frames per input frame used for the last block (1: no correction).
    [[nodiscard]] double ratio() const { return m_ratio; }
    // Starts anew (the next block sets the reference).
    void reset();

    // For the log: blocks whose timestamp did not continue the previous block (more than
    // kGapNs off: lost or late packets, a camera stamping unevenly) and restarts after a
    // jump, since the compensator was made.
    static constexpr std::int64_t kGapNs = 10'000'000;
    [[nodiscard]] int gaps() const { return m_gaps; }
    [[nodiscard]] int restarts() const { return m_restarts; }
    // Of those gaps: time the timestamps jumped ahead (sound missing) and back (overlap).
    [[nodiscard]] std::int64_t gapAheadNs() const { return m_gapAheadNs; }
    [[nodiscard]] std::int64_t gapBackNs() const { return m_gapBackNs; }

private:
    int m_rate = 0;
    std::int64_t m_startNs = 0;     // reference time of the first block since the start
    std::int64_t m_nextNs = -1;     // where the previous block ended (its pts + duration)
    double m_inFrames = 0.0;        // frames received since the start
    double m_outFrames = 0.0;       // frames given out since the start
    double m_ratio = 1.0;
    std::int64_t m_outputPtsNs = 0;
    double m_position = 0.0;        // read position in the current block (frames, may be < 0)
    float m_previous[2] = {0.0F, 0.0F}; // last frame of the previous block (interpolation)
    bool m_started = false;
    int m_gaps = 0;     // kept by reset()
    int m_restarts = 0; // kept by reset()
    std::int64_t m_gapAheadNs = 0; // kept by reset()
    std::int64_t m_gapBackNs = 0;  // kept by reset()
};

} // namespace fusion::audio
