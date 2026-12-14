#pragma once

#include "core/result.h"
#include "output/output_sink.h"

#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

namespace fusion::output {

// Rewrites encoded files into another container without encoding again: MKV recordings
// to MP4, and instant-replay segments to one clip. Implemented with GStreamer in
// integrations/gstreamer; tests use a fake.
class Remuxer {
public:
    using Done = std::function<void(core::Result<void>)>;

    virtual ~Remuxer() = default;

    // Joins the inputs (in order; they must be parts of one MPEG-TS stream, or a single
    // file of any supported container) into output, in the given container (Matroska or
    // Mp4). Never blocks: done is called later on context's thread, unless context has
    // been destroyed. An existing output file is replaced.
    virtual void remux(const QStringList& inputs, const QString& output, Container container,
                       QObject* context, Done done) = 0;
};

} // namespace fusion::output
