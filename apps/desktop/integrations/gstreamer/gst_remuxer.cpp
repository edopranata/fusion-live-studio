#include "gstreamer/gst_remuxer.h"

#include "core/logging.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/gst_utils.h"

#include <QFile>
#include <QMetaObject>
#include <QPointer>

#include <gst/gst.h>

namespace fusion::media {

using core::ErrorCode;

using core::makeError;
using core::Result;
using output::Container;

namespace {

constexpr auto kModule = "media.remux";
constexpr GstClockTime kTimeout = 300 * GST_SECOND;

// Parser that converts a stream into the form the muxers take (AAC from MPEG-TS arrives
// as ADTS, Matroska and MP4 need raw AAC; H.264 needs the avc stream format).
const char* parserFor(GstCaps* caps)
{
    const GstStructure* structure = caps && gst_caps_get_size(caps) > 0 ? gst_caps_get_structure(caps, 0) : nullptr;
    const gchar* name = structure ? gst_structure_get_name(structure) : "";
    if (g_str_equal(name, "video/x-h264")) {
        return "h264parse";
    }
    if (g_str_equal(name, "video/x-h265")) {
        return "h265parse";
    }
    if (g_str_equal(name, "audio/mpeg")) {
        return "aacparse";
    }
    return nullptr;
}

// Links each elementary stream from parsebin through a queue (and a parser) to the muxer.
void onParsedPad(GstElement*, GstPad* pad, gpointer data)
{
    auto* muxer = static_cast<GstElement*>(data);
    GstElement* bin = GST_ELEMENT(gst_element_get_parent(muxer));
    if (!bin) {
        return;
    }
    GstCaps* caps = gst_pad_get_current_caps(pad);
    if (!caps) {
        caps = gst_pad_query_caps(pad, nullptr);
    }
    GstElement* queue = gst_element_factory_make("queue", nullptr);
    g_object_set(queue, "max-size-buffers", 0u, "max-size-bytes", 0u, "max-size-time",
                 static_cast<guint64>(0), nullptr);
    const char* parserName = parserFor(caps);
    GstElement* parser = parserName ? gst_element_factory_make(parserName, nullptr) : nullptr;
    gst_bin_add(GST_BIN(bin), queue);
    if (parser) {
        gst_bin_add(GST_BIN(bin), parser);
    }
    GstElement* last = parser ? parser : queue;
    GstPad* queueSink = gst_element_get_static_pad(queue, "sink");
    const bool linked = gst_pad_link(pad, queueSink) == GST_PAD_LINK_OK &&
                        (!parser || gst_element_link(queue, parser)) && gst_element_link(last, muxer);
    gst_object_unref(queueSink);
    if (parser) {
        gst_element_sync_state_with_parent(parser);
    }
    gst_element_sync_state_with_parent(queue);
    if (!linked) {
        gchar* text = caps ? gst_caps_to_string(caps) : g_strdup("unknown");
        qCWarning(lcOutput).noquote() << "Remux: a stream could not be linked:" << text;
        g_free(text);
    }
    if (caps) {
        gst_caps_unref(caps);
    }
    gst_object_unref(bin);
}

Result<void> joinParts(const QStringList& inputs, const QString& joined)
{
    QFile out(joined);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return makeError(ErrorCode::IoError, kModule,
                         QStringLiteral("Could not write '%1': %2").arg(joined, out.errorString()));
    }
    for (const QString& path : inputs) {
        QFile in(path);
        if (!in.open(QIODevice::ReadOnly)) {
            return makeError(ErrorCode::IoError, kModule,
                             QStringLiteral("Could not read '%1': %2").arg(path, in.errorString()));
        }
        while (!in.atEnd()) {
            const QByteArray chunk = in.read(1 << 20);
            if (out.write(chunk) != chunk.size()) {
                return makeError(ErrorCode::IoError, kModule,
                                 QStringLiteral("Could not write '%1': %2").arg(joined, out.errorString()));
            }
        }
    }
    return {};
}

} // namespace

Result<void> GstRemuxer::remuxNow(const QStringList& inputs, const QString& output, Container container)
{
    if (inputs.isEmpty()) {
        return makeError(ErrorCode::InvalidArgument, kModule, QStringLiteral("Nothing to remux."));
    }
    if (container != Container::Matroska && container != Container::Mp4) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Remuxing writes Matroska or MP4 only."));
    }
    if (auto initialized = initializeGStreamer(); !initialized) {
        return initialized.error();
    }

    QString source = inputs.first();
    const QString joined = output + QStringLiteral(".parts.ts");
    if (inputs.size() > 1) {
        if (auto result = joinParts(inputs, joined); !result) {
            QFile::remove(joined);
            return result;
        }
        source = joined;
    }

    auto made = makeElements({"filesrc", "parsebin", container == Container::Mp4 ? "mp4mux" : "matroskamux",
                              "filesink"},
                             kModule);
    if (!made) {
        QFile::remove(joined);
        return made.error();
    }
    auto& e = made.value();
    GstElement* pipeline = gst_pipeline_new("fusion-remux");
    for (GstElement* element : e) {
        gst_bin_add(GST_BIN(pipeline), element);
    }
    const QByteArray sourcePath = source.toUtf8();
    const QByteArray outputPath = output.toUtf8();
    g_object_set(e[0], "location", sourcePath.constData(), nullptr);
    g_object_set(e[3], "location", outputPath.constData(), "sync", FALSE, nullptr);
    g_signal_connect(e[1], "pad-added", G_CALLBACK(onParsedPad), e[2]);

    Result<void> result;
    if (!gst_element_link(e[0], e[1]) || !gst_element_link(e[2], e[3])) {
        result = makeError(ErrorCode::Unknown, kModule, QStringLiteral("The remux pipeline could not be built."));
    } else if (gst_element_set_state(pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
        result = makeError(ErrorCode::Unknown, kModule, QStringLiteral("The remux pipeline could not start."));
    } else {
        GstBus* bus = gst_element_get_bus(pipeline);
        GstMessage* message = gst_bus_timed_pop_filtered(
            bus, kTimeout, static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR));
        if (!message) {
            result = makeError(ErrorCode::Unknown, kModule, QStringLiteral("Remuxing took too long."));
        } else if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_ERROR) {
            GError* error = nullptr;
            gst_message_parse_error(message, &error, nullptr);
            result = makeError(ErrorCode::Unknown, kModule,
                               QStringLiteral("The file could not be converted: %1").arg(takeGErrorMessage(error)));
        }
        if (message) {
            gst_message_unref(message);
        }
        gst_object_unref(bus);
    }
    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_object_unref(pipeline);
    QFile::remove(joined);
    if (!result) {
        QFile::remove(output);
    }
    return result;
}

void GstRemuxer::remux(const QStringList& inputs, const QString& output, Container container,
                       QObject* context, Done done)
{
    QPointer<QObject> guard(context);
    m_executor.post([inputs, output, container, guard, done = std::move(done)]() {
        auto result = remuxNow(inputs, output, container);
        if (!result) {
            qCWarning(lcOutput).noquote() << "Remux to" << output << "failed:" << result.error().toString();
        }
        if (QObject* target = guard.data()) {
            QMetaObject::invokeMethod(target, [done, result]() { done(result); }, Qt::QueuedConnection);
        }
    });
}

} // namespace fusion::media
