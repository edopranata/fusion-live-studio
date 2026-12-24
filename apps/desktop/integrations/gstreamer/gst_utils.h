#pragma once

#include "application/project.h"
#include "core/result.h"

#include <gst/gstbus.h>

#include <initializer_list>
#include <optional>
#include <vector>

typedef struct _GstElement GstElement;
typedef struct _GstCaps GstCaps;
typedef struct _GstPad GstPad;
typedef struct _GstSample GstSample;

namespace fusion::media {

// Error for a GStreamer element factory that is not installed.
[[nodiscard]] core::Error missingElement(const char* factory, const char* module);

// Creates elements (floating references); on failure releases the ones already created.
[[nodiscard]] core::Result<std::vector<GstElement*>>
makeElements(std::initializer_list<const char*> factories, const char* module);

// Caps accepted by the appsinks that feed Qt (see kAppSinkFormats). Caller owns the result.
[[nodiscard]] GstCaps* appSinkCaps();

// Pixel format in which compositors blend when no layer needs per-pixel alpha. It is the
// first format the Qt appsinks accept, so composited frames reach the monitors and the
// program output without conversion. Leaving the compositor format open lets it pick
// AYUV, and converting every 1080p frame back costs about 40 % of the frame rate.
inline constexpr auto kCompositeFormat = "NV12";
// Pixel format with alpha, for scenes with chroma-keyed layers.
inline constexpr auto kCompositeAlphaFormat = "AYUV";

// Raw video caps at the format's size with square pixels, optionally with its frame rate
// and a pixel format. Caller owns the result.
[[nodiscard]] GstCaps* formatCaps(const application::VideoFormat& format, bool withRate,
                                  const char* pixelFormat = nullptr);

// Caps of the black live source that drives a compositor at the output's rate: a few black
// pixels under everything (the compositor paints the rest black itself), instead of a full
// picture that is copied for every frame. Caller owns the result.
[[nodiscard]] GstCaps* clockSourceCaps(const application::VideoFormat& format, const char* pixelFormat);

// Lets videoconvert use several threads for the conversions it cannot pass through.
void configureConverter(GstElement* videoConvert);

// Sets the caps of a capsfilter and releases the given reference.
void setCaps(GstElement* filter, GstCaps* caps);

[[nodiscard]] bool hasProperty(void* object, const char* name);

// Duration of one frame of the format, in nanoseconds.
[[nodiscard]] unsigned long long frameDuration(const application::VideoFormat& format);

// Creates an aggregator (compositor, audiomixer) with force-live on GStreamer 1.22+.
// Floating reference, or nullptr.
[[nodiscard]] GstElement* makeLiveAggregator(const char* factory);

// Creates a compositor that always aggregates on its clock (force-live, GStreamer 1.22+).
// Without force-live the compositor decides from a latency query whether it is live; when
// that query fails it waits for data on every pad, and pads without an input never
// deliver data, so the output would stall. Floating reference, or nullptr.
[[nodiscard]] GstElement* makeCompositor();

// Links src to a new compositor sink pad with the given z-order; returns the pad (owned),
// or nullptr.
[[nodiscard]] GstPad* linkToCompositor(GstElement* src, GstElement* compositor,
                                       unsigned int zorder, double alpha);

// Configures an appsrc fed with frames of a live input: timestamps on arrival, never
// blocks, keeps at most two buffers and drops the oldest.
void configureLiveAppSrc(GstElement* appSrc);

// Ends a bus sync handler that keeps no message for the bus. GStreamer leaves releasing a
// dropped message to the handler: a message that is only dropped is never freed, and keeps
// its sender alive, for the messages of a pipeline the whole pipeline with its buffers.
[[nodiscard]] GstBusSyncReply dropBusMessage(GstMessage* message);

// How late a sample reaches a sink: the running time of the sink's pipeline now minus the
// running time the sample's end (its start for pictures) stands for, i.e. when a live
// source captured it or a mixer made it. With the running time now, for LagStats.
// Nothing without a clock or a timestamp.
struct SampleLag {
    long long lagNs = 0;
    long long nowNs = 0;
};
[[nodiscard]] std::optional<SampleLag> sampleLag(GstElement* sink, GstSample* sample, bool toItsEnd);

} // namespace fusion::media
