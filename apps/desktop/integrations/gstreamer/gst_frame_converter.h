#pragma once

#include <QVideoFrame>
#include <QVideoFrameFormat>

#include <optional>

typedef struct _GstSample GstSample;

namespace fusion::media {

// Pixel formats requested from GStreamer, in order of preference. All of them map to a
// QVideoFrameFormat that Qt renders on the GPU without CPU conversion.
inline constexpr auto kAppSinkFormats = "NV12, I420, BGRA, BGRx, RGBA, UYVY, YUY2";

// Maps a GStreamer video format name (e.g. "NV12") to Qt, or Format_Invalid.
[[nodiscard]] QVideoFrameFormat::PixelFormat toQtPixelFormat(int gstVideoFormat);

// Copies a raw video sample into a new QVideoFrame. Returns nullopt for unsupported
// formats or unmappable buffers. Safe to call from any thread.
[[nodiscard]] std::optional<QVideoFrame> videoFrameFromSample(GstSample* sample);

} // namespace fusion::media
