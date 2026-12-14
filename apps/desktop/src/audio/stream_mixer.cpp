#include "audio/stream_mixer.h"

#include <algorithm>

namespace fusion::audio {

std::vector<float> StreamMixer::add(const QString& stream, const float* samples, std::size_t frames,
                                    Clock::time_point now)
{
    // Streams that went quiet (a frame closed, its page left) no longer count.
    std::erase_if(m_streams, [&](const Stream& s) { return s.id != stream && now - s.last > kQuietAfter; });

    auto it = std::find_if(m_streams.begin(), m_streams.end(), [&](const Stream& s) { return s.id == stream; });
    if (it == m_streams.end()) {
        m_streams.push_back({stream, {}, now});
        it = std::prev(m_streams.end());
    }
    it->last = now;

    if (it != m_streams.begin()) {
        // Follows the leader: waits to be mixed into its next block.
        it->waiting.insert(it->waiting.end(), samples, samples + frames * 2);
        if (it->waiting.size() > kMaxWaitingFrames * 2) {
            it->waiting.erase(it->waiting.begin(),
                              it->waiting.begin() + static_cast<std::ptrdiff_t>(it->waiting.size() - kMaxWaitingFrames * 2));
        }
        return {};
    }

    // The leader: what it held back from before it led, then this block.
    std::vector<float> out(it->waiting.begin(), it->waiting.end());
    it->waiting.clear();
    out.insert(out.end(), samples, samples + frames * 2);
    for (auto other = std::next(m_streams.begin()); other != m_streams.end(); ++other) {
        const std::size_t count = std::min(out.size(), other->waiting.size());
        for (std::size_t i = 0; i < count; ++i) {
            out[i] += other->waiting[i];
        }
        other->waiting.erase(other->waiting.begin(), other->waiting.begin() + static_cast<std::ptrdiff_t>(count));
    }
    return out;
}

} // namespace fusion::audio
