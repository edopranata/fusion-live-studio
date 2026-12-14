#pragma once

#include "switcher/program_state.h"

#include <QUuid>

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

typedef struct _GstBuffer GstBuffer;
typedef struct _GstCaps GstCaps;
typedef struct _GstSample GstSample;

namespace fusion::media {

// Draws the Program layers (switcher::ProgramState::layers) onto finished program frames.
//
// The program compositor blends in NV12, without per-pixel alpha, and rebuilding it for
// the first transparent layer would interrupt the program. So layers are blended into its
// finished frames on the CPU: each input frame is converted once to AYUV at its size on
// Program and cut to its visible part, so a ticker only costs its strip. Layers fade in
// and out over kLayerFadeMs. With no layer on, nothing is done.
//
// set(): UI thread. push(): input streaming threads. draw(): program streaming thread.
class ProgramLayers {
public:
    ProgramLayers();
    ~ProgramLayers();
    ProgramLayers(const ProgramLayers&) = delete;
    ProgramLayers& operator=(const ProgramLayers&) = delete;

    using Layers = std::array<switcher::ProgramLayer, switcher::kLayerCount>;

    // Returns the inputs that were not on that layer before and need a first frame.
    [[nodiscard]] std::vector<QUuid> set(const Layers& layers);
    // Newest frame of an input; ignored unless it is on a layer.
    void push(const QUuid& inputId, GstSample* sample);
    // True while a layer is on or still fading out.
    [[nodiscard]] bool active() const { return m_active.load(std::memory_order_relaxed); }
    // Draws all layers onto a writable frame with the given raw video caps.
    void draw(GstBuffer* frame, GstCaps* caps);

private:
    struct Channel;

    std::mutex m_mutex; // the wanted layers and newest samples
    std::array<std::unique_ptr<Channel>, switcher::kLayerCount> m_channels;
    std::atomic<bool> m_active{false};
    GstCaps* m_programCaps = nullptr; // owned; only used by draw()
};

inline constexpr int kLayerFadeMs = 250;

} // namespace fusion::media
