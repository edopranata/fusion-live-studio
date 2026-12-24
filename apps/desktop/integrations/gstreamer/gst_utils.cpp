#include "gstreamer/gst_utils.h"

#include "gstreamer/gst_frame_converter.h"

#include <QString>

#include <gst/gst.h>

#include <algorithm>

namespace fusion::media {

core::Error missingElement(const char* factory, const char* module)
{
    return core::makeError(core::ErrorCode::NotFound, module,
                           QStringLiteral("The GStreamer element '%1' is not installed.")
                               .arg(QLatin1String(factory)),
                           QStringLiteral("Install the GStreamer plugins listed in docs/BUILD_GUIDE.md."),
                           core::ErrorSeverity::Critical);
}

core::Result<std::vector<GstElement*>> makeElements(std::initializer_list<const char*> factories,
                                                    const char* module)
{
    std::vector<GstElement*> elements;
    for (const char* factory : factories) {
        GstElement* element = gst_element_factory_make(factory, nullptr);
        if (!element) {
            for (GstElement* created : elements) {
                gst_object_unref(gst_object_ref_sink(created));
            }
            return missingElement(factory, module);
        }
        elements.push_back(element);
    }
    return elements;
}

GstCaps* appSinkCaps()
{
    const QByteArray description =
        QStringLiteral("video/x-raw, format=(string){ %1 }").arg(QLatin1String(kAppSinkFormats)).toUtf8();
    return gst_caps_from_string(description.constData());
}

GstCaps* formatCaps(const application::VideoFormat& format, bool withRate,
                    const char* pixelFormat)
{
    GstCaps* caps = gst_caps_new_simple("video/x-raw", "width", G_TYPE_INT, format.width, "height",
                                        G_TYPE_INT, format.height, "pixel-aspect-ratio",
                                        GST_TYPE_FRACTION, 1, 1, nullptr);
    if (withRate) {
        gst_caps_set_simple(caps, "framerate", GST_TYPE_FRACTION, format.frameRate.numerator,
                            format.frameRate.denominator, nullptr);
    }
    if (pixelFormat) {
        gst_caps_set_simple(caps, "format", G_TYPE_STRING, pixelFormat, nullptr);
    }
    return caps;
}

GstCaps* clockSourceCaps(const application::VideoFormat& format, const char* pixelFormat)
{
    return formatCaps({16, 16, format.frameRate}, true, pixelFormat);
}

void configureConverter(GstElement* videoConvert)
{
    constexpr guint kConverterThreads = 4;
    if (videoConvert && hasProperty(videoConvert, "n-threads")) {
        g_object_set(videoConvert, "n-threads", kConverterThreads, nullptr);
    }
}

void setCaps(GstElement* filter, GstCaps* caps)
{
    g_object_set(filter, "caps", caps, nullptr);
    gst_caps_unref(caps);
}

bool hasProperty(void* object, const char* name)
{
    return g_object_class_find_property(G_OBJECT_GET_CLASS(object), name) != nullptr;
}

unsigned long long frameDuration(const application::VideoFormat& format)
{
    return gst_util_uint64_scale_int(GST_SECOND, format.frameRate.denominator,
                                     std::max(1, format.frameRate.numerator));
}

GstElement* makeLiveAggregator(const char* factory)
{
    guint major = 0;
    guint minor = 0;
    guint micro = 0;
    guint nano = 0;
    gst_version(&major, &minor, &micro, &nano);
    if (major > 1 || (major == 1 && minor >= 22)) {
        return gst_element_factory_make_full(factory, "force-live", TRUE, nullptr);
    }
    return gst_element_factory_make(factory, nullptr);
}

GstElement* makeCompositor()
{
    return makeLiveAggregator("compositor");
}

GstPad* linkToCompositor(GstElement* src, GstElement* compositor, unsigned int zorder,
                         double alpha)
{
    GstPad* sinkPad = gst_element_request_pad_simple(compositor, "sink_%u");
    if (!sinkPad) {
        return nullptr;
    }
    g_object_set(sinkPad, "zorder", zorder, "alpha", alpha, nullptr);
    GstPad* srcPad = gst_element_get_static_pad(src, "src");
    const bool linked = gst_pad_link(srcPad, sinkPad) == GST_PAD_LINK_OK;
    gst_object_unref(srcPad);
    if (!linked) {
        gst_element_release_request_pad(compositor, sinkPad);
        gst_object_unref(sinkPad);
        return nullptr;
    }
    return sinkPad;
}

void configureLiveAppSrc(GstElement* appSrc)
{
    // An explicit min-latency makes appsrc answer latency queries with an unbounded
    // maximum; its default answer (max 0) lets the compositor reject the latency.
    g_object_set(appSrc, "is-live", TRUE, "format", GST_FORMAT_TIME, "do-timestamp", TRUE,
                 "block", FALSE, "min-latency", static_cast<gint64>(0), "max-latency",
                 static_cast<gint64>(-1), nullptr);
    if (hasProperty(appSrc, "max-buffers")) {
        g_object_set(appSrc, "max-buffers", static_cast<guint64>(2), nullptr);
    }
    if (hasProperty(appSrc, "leaky-type")) {
        gst_util_set_object_arg(G_OBJECT(appSrc), "leaky-type", "downstream");
    }
}

GstBusSyncReply dropBusMessage(GstMessage* message)
{
    gst_message_unref(message);
    return GST_BUS_DROP;
}

std::optional<SampleLag> sampleLag(GstElement* sink, GstSample* sample, bool toItsEnd)
{
    GstBuffer* buffer = gst_sample_get_buffer(sample);
    const GstSegment* segment = gst_sample_get_segment(sample);
    if (!buffer || !segment || !GST_BUFFER_PTS_IS_VALID(buffer)) {
        return std::nullopt;
    }
    GstClock* clock = gst_element_get_clock(sink);
    if (!clock) {
        return std::nullopt;
    }
    const GstClockTime clockNow = gst_clock_get_time(clock);
    gst_object_unref(clock);
    const GstClockTime base = gst_element_get_base_time(sink);
    GstClockTime at = GST_BUFFER_PTS(buffer);
    if (toItsEnd && GST_BUFFER_DURATION_IS_VALID(buffer)) {
        at += GST_BUFFER_DURATION(buffer);
    }
    const GstClockTime running = gst_segment_to_running_time(segment, GST_FORMAT_TIME, at);
    if (!GST_CLOCK_TIME_IS_VALID(running) || clockNow < base) {
        return std::nullopt;
    }
    const auto now = static_cast<long long>(clockNow - base);
    return SampleLag{now - static_cast<long long>(running), now};
}

} // namespace fusion::media
