#include "gstreamer/gst_frame_converter.h"

#include <QtVersionChecks>
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
#include <QAbstractVideoBuffer>
#define FUSION_SHARED_VIDEO_FRAMES 1
#endif

#include <gst/gst.h>
#include <gst/video/video.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <utility>

namespace fusion::media {

QVideoFrameFormat::PixelFormat toQtPixelFormat(int gstVideoFormat)
{
    switch (static_cast<GstVideoFormat>(gstVideoFormat)) {
    case GST_VIDEO_FORMAT_NV12:
        return QVideoFrameFormat::Format_NV12;
    case GST_VIDEO_FORMAT_I420:
        return QVideoFrameFormat::Format_YUV420P;
    case GST_VIDEO_FORMAT_BGRA:
        return QVideoFrameFormat::Format_BGRA8888;
    case GST_VIDEO_FORMAT_BGRx:
        return QVideoFrameFormat::Format_BGRX8888;
    case GST_VIDEO_FORMAT_RGBA:
        return QVideoFrameFormat::Format_RGBA8888;
    case GST_VIDEO_FORMAT_UYVY:
        return QVideoFrameFormat::Format_UYVY;
    case GST_VIDEO_FORMAT_YUY2:
        return QVideoFrameFormat::Format_YUYV;
    default:
        return QVideoFrameFormat::Format_Invalid;
    }
}

namespace {

void applyColorimetry(QVideoFrameFormat& format, const GstVideoInfo& info)
{
    if (!GST_VIDEO_INFO_IS_YUV(&info)) {
        return;
    }
    switch (info.colorimetry.matrix) {
    case GST_VIDEO_COLOR_MATRIX_BT709:
        format.setColorSpace(QVideoFrameFormat::ColorSpace_BT709);
        break;
    case GST_VIDEO_COLOR_MATRIX_BT601:
        format.setColorSpace(QVideoFrameFormat::ColorSpace_BT601);
        break;
    case GST_VIDEO_COLOR_MATRIX_BT2020:
        format.setColorSpace(QVideoFrameFormat::ColorSpace_BT2020);
        break;
    default:
        // Common convention: HD and larger is BT.709, SD is BT.601.
        format.setColorSpace(GST_VIDEO_INFO_HEIGHT(&info) >= 720
                                 ? QVideoFrameFormat::ColorSpace_BT709
                                 : QVideoFrameFormat::ColorSpace_BT601);
        break;
    }
    format.setColorRange(info.colorimetry.range == GST_VIDEO_COLOR_RANGE_0_255
                             ? QVideoFrameFormat::ColorRange_Full
                             : QVideoFrameFormat::ColorRange_Video);
}

#ifdef FUSION_SHARED_VIDEO_FRAMES
// Hands a GStreamer buffer to Qt without copying it: the frame keeps the buffer mapped for
// reading as long as anything shows it.
class SampleVideoBuffer final : public QAbstractVideoBuffer {
public:
    SampleVideoBuffer(const GstVideoFrame& mapped, QVideoFrameFormat format)
        : m_mapped(mapped), m_format(std::move(format))
    {
    }
    ~SampleVideoBuffer() override { gst_video_frame_unmap(&m_mapped); }
    SampleVideoBuffer(const SampleVideoBuffer&) = delete;
    SampleVideoBuffer& operator=(const SampleVideoBuffer&) = delete;

    MapData map(QVideoFrame::MapMode mode) override
    {
        MapData data;
        if (mode != QVideoFrame::ReadOnly) {
            return data; // shared with the encoders and compositors
        }
        data.planeCount = static_cast<int>(GST_VIDEO_FRAME_N_PLANES(&m_mapped));
        for (int plane = 0; plane < data.planeCount; ++plane) {
            gint components[GST_VIDEO_MAX_COMPONENTS];
            gst_video_format_info_component(m_mapped.info.finfo, static_cast<guint>(plane), components);
            data.bytesPerLine[plane] = GST_VIDEO_FRAME_PLANE_STRIDE(&m_mapped, plane);
            data.data[plane] = static_cast<uchar*>(GST_VIDEO_FRAME_PLANE_DATA(&m_mapped, plane));
            data.dataSize[plane] = data.bytesPerLine[plane] * GST_VIDEO_FRAME_COMP_HEIGHT(&m_mapped, components[0]);
        }
        return data;
    }
    QVideoFrameFormat format() const override { return m_format; }

private:
    GstVideoFrame m_mapped; // holds a reference to the buffer
    QVideoFrameFormat m_format;
};
#endif

} // namespace

std::optional<QVideoFrame> videoFrameFromSample(GstSample* sample)
{
    GstCaps* caps = sample ? gst_sample_get_caps(sample) : nullptr;
    GstBuffer* buffer = sample ? gst_sample_get_buffer(sample) : nullptr;
    GstVideoInfo info;
    if (!caps || !buffer || !gst_video_info_from_caps(&info, caps)) {
        return std::nullopt;
    }
    const QVideoFrameFormat::PixelFormat pixelFormat = toQtPixelFormat(GST_VIDEO_INFO_FORMAT(&info));
    if (pixelFormat == QVideoFrameFormat::Format_Invalid) {
        return std::nullopt;
    }

    GstVideoFrame source;
    if (!gst_video_frame_map(&source, &info, buffer, GST_MAP_READ)) {
        return std::nullopt;
    }

    QVideoFrameFormat format(QSize(GST_VIDEO_INFO_WIDTH(&info), GST_VIDEO_INFO_HEIGHT(&info)),
                             pixelFormat);
    if (GST_VIDEO_INFO_FPS_D(&info) > 0) {
        format.setStreamFrameRate(static_cast<qreal>(GST_VIDEO_INFO_FPS_N(&info)) /
                                  GST_VIDEO_INFO_FPS_D(&info));
    }
    applyColorimetry(format, info);

#ifdef FUSION_SHARED_VIDEO_FRAMES
    // Qt reads whole lines from the start of each plane; unusual strides are copied below.
    bool shareable = true;
    for (guint plane = 0; plane < GST_VIDEO_FRAME_N_PLANES(&source); ++plane) {
        shareable = shareable && GST_VIDEO_FRAME_PLANE_STRIDE(&source, plane) > 0 && GST_VIDEO_FRAME_PLANE_DATA(&source, plane);
    }
    if (shareable) {
        QVideoFrame shared(std::make_unique<SampleVideoBuffer>(source, format));
        if (GST_BUFFER_PTS_IS_VALID(buffer)) {
            shared.setStartTime(static_cast<qint64>(GST_BUFFER_PTS(buffer) / GST_USECOND));
        }
        return shared;
    }
#endif

    QVideoFrame frame(format);
    if (!frame.map(QVideoFrame::WriteOnly)) {
        gst_video_frame_unmap(&source);
        return std::nullopt;
    }

    const GstVideoFormatInfo* formatInfo = info.finfo;
    const int planes = std::min<int>(static_cast<int>(GST_VIDEO_FRAME_N_PLANES(&source)),
                                     frame.planeCount());
    for (int plane = 0; plane < planes; ++plane) {
        // First component stored in this plane determines the plane's size.
        gint components[GST_VIDEO_MAX_COMPONENTS];
        gst_video_format_info_component(formatInfo, static_cast<guint>(plane), components);
        const int component = components[0];

        const auto* src = static_cast<const guint8*>(GST_VIDEO_FRAME_PLANE_DATA(&source, plane));
        const int srcStride = GST_VIDEO_FRAME_PLANE_STRIDE(&source, plane);
        uchar* dst = frame.bits(plane);
        const int dstStride = frame.bytesPerLine(plane);
        const int rows = GST_VIDEO_FRAME_COMP_HEIGHT(&source, component);
        const int rowBytes = std::min({srcStride, dstStride,
                                       GST_VIDEO_FRAME_COMP_WIDTH(&source, component) *
                                           GST_VIDEO_FRAME_COMP_PSTRIDE(&source, component)});
        if (!src || !dst || rowBytes <= 0) {
            continue;
        }
        for (int row = 0; row < rows; ++row) {
            std::memcpy(dst + static_cast<qsizetype>(row) * dstStride,
                        src + static_cast<qsizetype>(row) * srcStride,
                        static_cast<std::size_t>(rowBytes));
        }
    }

    frame.unmap();
    gst_video_frame_unmap(&source);

    if (GST_BUFFER_PTS_IS_VALID(buffer)) {
        frame.setStartTime(static_cast<qint64>(GST_BUFFER_PTS(buffer) / GST_USECOND));
    }
    return frame;
}

} // namespace fusion::media
