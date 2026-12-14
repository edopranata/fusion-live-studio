#pragma once

#include "core/serial_executor.h"
#include "output/remuxer.h"

namespace fusion::media {

// Remuxer with GStreamer: filesrc ─ parsebin ─ queue (per stream) ─ matroskamux / mp4mux
// ─ filesink. Several inputs (MPEG-TS parts of one stream) are first joined into one
// temporary file. Jobs run one at a time on their own thread.
class GstRemuxer final : public output::Remuxer {
public:
    GstRemuxer() = default;

    void remux(const QStringList& inputs, const QString& output, output::Container container,
               QObject* context, Done done) override;

    // Runs a job on the calling thread (also used by remux()).
    [[nodiscard]] static core::Result<void> remuxNow(const QStringList& inputs, const QString& output,
                                                     output::Container container);

private:
    core::SerialExecutor m_executor{"fusion-remux"};
};

} // namespace fusion::media
