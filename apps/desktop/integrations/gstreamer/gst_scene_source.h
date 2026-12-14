#pragma once

#include "core/serial_executor.h"
#include "gstreamer/sample_hub.h"
#include "scenes/scene_source.h"

#include <QUuid>

#include <functional>
#include <memory>

typedef struct _GstElement GstElement;
typedef struct _GstMessage GstMessage;

namespace fusion::media {

// Scene composited by a GStreamer compositor, one branch per layer:
//
//   videotestsrc (black, live) ─────────────────────────────────┐ zorder 0
//   appsrc (layer 1) → videoconvert → videocrop ────────────────┤ zorder 1
//   appsrc (layer n) → videoconvert → videocrop ────────────────┤ zorder n
//                          compositor (scales, positions, opacity) → appsink
//
// The scene blends in NV12, the format of its inputs and of the Qt appsinks, so no frame
// is converted.
//
// A layer whose source carries alpha (a text, a transparent browser input; see
// AlphaSources) or that has a chroma key is not a compositor branch: blending the whole
// scene in AYUV for it cost three to four times the CPU. From the first such layer up,
// layers are drawn onto the finished NV12 frames instead (OverlayPicture: converted once
// per input frame, cut to the visible part), in their order. A keyed layer's frames go
// through its own branch first, keyed at the input's size:
//
//   appsrc → videoconvert → alpha → appsink (AYUV) → drawn
//
// Whether a source has alpha is checked when the pipeline is built.
//
// Layer frames come from the SampleHub (the newest frame of each input stays on its
// compositor pad until the next one arrives). Each composited frame is published to the
// SampleHub under the scene id, so the program output takes a scene like an input, and
// delivered to the attached video sinks (Preview monitor).
//
// Position, size, opacity, visibility, crop and chroma key settings are element and pad
// properties and change while the scene runs. Adding, removing or reordering layers, and
// switching a chroma key on or off, rebuild the pipeline.
// Whether an input's frames carry per-pixel alpha (application::hasAlpha of the input).
using AlphaSources = std::function<bool(const QUuid& sourceId)>;

class GstSceneSource final : public scenes::SceneSource {
    Q_OBJECT

public:
    GstSceneSource(const application::SceneDefinition& scene,
                   const application::VideoFormat& format, SampleHub& sampleHub,
                   core::SerialExecutor& executor, AlphaSources alphaSources = {},
                   QObject* parent = nullptr);
    ~GstSceneSource() override;

    void start() override;
    void stop() override;
    void stopBlocking() override;
    void update(const application::SceneDefinition& scene) override;

    // Implementation details shared with the GStreamer callbacks (C functions).
    struct Shared;
    void handleFrame(const QVideoFrame& frame);
    void handleBusMessage(GstMessage* message);

private:
    void teardown(bool blocking);

    application::SceneDefinition m_scene;
    application::VideoFormat m_format;
    AlphaSources m_alphaSources;
    std::size_t m_drawnFrom = 0; // layers from here up are drawn onto the finished frames
    SampleHub& m_sampleHub;
    core::SerialExecutor& m_executor;
    SampleHub::ConsumerId m_consumerId = 0;
    GstElement* m_pipeline = nullptr;
    std::shared_ptr<Shared> m_shared;
};

// Creates GStreamer scene sources. Owns the executor on which their state changes run,
// so it must outlive every source it creates; the sample hub must outlive it.
class GstSceneSourceFactory final : public scenes::SceneSourceFactory {
public:
    explicit GstSceneSourceFactory(SampleHub& sampleHub);
    ~GstSceneSourceFactory() override;

    [[nodiscard]] std::unique_ptr<scenes::SceneSource>
    create(const application::SceneDefinition& scene,
           const application::VideoFormat& format) override;

    // Blocks until all pending pipeline operations have finished (tests, shutdown).
    void waitIdle() { m_executor.waitIdle(); }
    // Tells scenes which inputs carry alpha (transparent browser inputs).
    void setAlphaSources(AlphaSources alphaSources) { m_alphaSources = std::move(alphaSources); }

private:
    AlphaSources m_alphaSources;
    SampleHub& m_sampleHub;
    core::SerialExecutor m_executor{"fusion-scenes"};
};

} // namespace fusion::media
