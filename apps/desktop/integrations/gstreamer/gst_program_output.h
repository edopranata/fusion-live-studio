#pragma once

#include "core/serial_executor.h"
#include "gstreamer/program_layers.h"
#include "gstreamer/sample_hub.h"
#include "switcher/program_output.h"

#include <memory>
#include <mutex>
#include <optional>

typedef struct _GstElement GstElement;
typedef struct _GstMessage GstMessage;

namespace fusion::media {

// Program output rendered by a GStreamer compositor.
//
//   videotestsrc (black, live) ───────────────────────────────┐ zorder 0
//   appsrc slot 0 → videoconvert → videoscale (letterbox) ────┤ zorder 1
//   appsrc slot 1 → videoconvert → videoscale (letterbox) ────┤ zorder 2
//                                                    compositor → appsink
//
// Every output frame is also published to the video hub under programId(), where the
// stream and recording encoders take it.
//
// The black live source makes the compositor produce frames at the project rate even
// when no input is on Program. Input samples come from the SampleHub on the inputs'
// streaming threads; the program input (and during a transition both inputs) is routed
// to one of the two slots. Pad alpha is set for every output frame in the compositor's
// "samples-selected" callback, so a fade advances with the output clock, not with the
// UI thread. A slot is only made visible once a buffer of its current input has reached
// the compositor, so a switch never shows a stale image of a previous input.
//
// Program layers (ProgramState::layers) are drawn onto every finished frame by
// ProgramLayers, just before the appsink.
//
// Threads: UI thread (this object), the program executor (state changes), the
// compositor's and appsrc streaming threads, and the input streaming threads.
class GstProgramOutput final : public switcher::ProgramOutput {
    Q_OBJECT

public:
    explicit GstProgramOutput(SampleHub& sampleHub, QObject* parent = nullptr);
    ~GstProgramOutput() override;

    // Id under which every program frame is published to the video hub (encoders).
    [[nodiscard]] static QUuid programId();

    void start(const application::VideoFormat& format) override;
    void stop() override;
    void stopBlocking() override;
    void setState(const switcher::ProgramState& state) override;

    // Implementation details shared with the GStreamer callbacks (C functions).
    struct Shared;
    void handleFrame(const QVideoFrame& frame);
    void handleBusMessage(GstMessage* message);

protected:
    [[nodiscard]] std::uint64_t renderedFrameCount() const override;
    void recover() override;

private:
    void teardown(bool blocking);
    void routeSamples(const std::shared_ptr<Shared>& shared);

    SampleHub& m_sampleHub;
    SampleHub::ConsumerId m_consumerId = 0;
    core::SerialExecutor m_executor{"fusion-program"};
    GstElement* m_pipeline = nullptr;
    std::optional<application::VideoFormat> m_format;
    switcher::ProgramState m_state;
    std::shared_ptr<ProgramLayers> m_layers = std::make_shared<ProgramLayers>();

    // Read by the SampleHub consumer on input streaming threads.
    mutable std::mutex m_sharedMutex;
    std::shared_ptr<Shared> m_shared;
    std::vector<QUuid> m_held; // frozen on air: their samples are not taken; m_sharedMutex
};

} // namespace fusion::media
