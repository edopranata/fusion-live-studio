#include "inputs/input_source.h"

#include "core/logging.h"

#include <QVideoSink>

#include <algorithm>
#include <utility>

namespace fusion::inputs {

QString inputStatusName(InputStatus status)
{
    switch (status) {
    case InputStatus::Stopped:
        return QStringLiteral("stopped");
    case InputStatus::Starting:
        return QStringLiteral("starting");
    case InputStatus::Running:
        return QStringLiteral("running");
    case InputStatus::Disconnected:
        return QStringLiteral("disconnected");
    case InputStatus::Error:
        return QStringLiteral("error");
    }
    return QStringLiteral("stopped");
}

InputSource::InputSource(QUuid inputId, QObject* parent)
    : QObject(parent), m_inputId(std::move(inputId))
{
    m_thumbnailTimer.setSingleShot(true);
    m_thumbnailTimer.setInterval(1000 / kThumbnailFps);
    connect(&m_thumbnailTimer, &QTimer::timeout, this, [this]() {
        if (m_thumbnailsStale) {
            deliverThumbnails(); // the newest frame that had to wait
        }
    });
}

InputSource::~InputSource()
{
    // Leave attached views on a black frame instead of a stale image.
    for (const QPointer<QVideoSink>& sink : std::as_const(m_sinks)) {
        if (sink) {
            sink->setVideoFrame(QVideoFrame());
        }
    }
}

void InputSource::addVideoSink(QVideoSink* sink, SinkKind kind)
{
    if (!sink || m_sinks.contains(sink) || m_thumbnailSinks.contains(sink)) {
        return;
    }
    (kind == SinkKind::Thumbnail ? m_thumbnailSinks : m_sinks).append(sink);
    sink->setVideoFrame(m_lastFrame);
}

void InputSource::removeVideoSink(QVideoSink* sink)
{
    const auto gone = [sink](const QPointer<QVideoSink>& existing) { return existing.isNull() || existing == sink; };
    m_sinks.removeIf(gone);
    m_thumbnailSinks.removeIf(gone);
}

void InputSource::setStatus(InputStatus status, const QString& message)
{
    if (m_status == status && m_statusMessage == message) {
        return;
    }
    m_status = status;
    m_statusMessage = message;
    if (status == InputStatus::Error) {
        qCWarning(lcInputs).noquote() << "Input" << m_inputId.toString(QUuid::WithoutBraces)
                                      << "error:" << message;
    } else {
        qCInfo(lcInputs).noquote() << "Input" << m_inputId.toString(QUuid::WithoutBraces)
                                   << inputStatusName(status) << message;
    }
    emit statusChanged();
}

void InputSource::setFrozen(bool frozen)
{
    if (m_frozen == frozen) {
        return;
    }
    m_frozen = frozen;
    applyFrozen(frozen);
    qCInfo(lcInputs).noquote() << "Input" << m_inputId.toString(QUuid::WithoutBraces)
                               << (frozen ? "frozen" : "unfrozen");
}

void InputSource::deliverFrame(const QVideoFrame& frame)
{
    m_lastFrame = frame;
    ++m_frameCount;
    m_sinks.removeIf([](const QPointer<QVideoSink>& sink) { return sink.isNull(); });
    for (const QPointer<QVideoSink>& sink : std::as_const(m_sinks)) {
        sink->setVideoFrame(frame);
    }
    m_thumbnailsStale = true;
    if (!m_thumbnailTimer.isActive()) {
        deliverThumbnails();
    }
    emit frameDelivered();
}

void InputSource::setThumbnailFps(int fps)
{
    m_thumbnailTimer.setInterval(1000 / std::clamp(fps, 1, 30));
}

void InputSource::deliverThumbnails()
{
    m_thumbnailsStale = false;
    m_thumbnailSinks.removeIf([](const QPointer<QVideoSink>& sink) { return sink.isNull(); });
    if (m_thumbnailSinks.isEmpty()) {
        return;
    }
    for (const QPointer<QVideoSink>& sink : std::as_const(m_thumbnailSinks)) {
        sink->setVideoFrame(m_lastFrame);
    }
    m_thumbnailTimer.start();
}

void InputSource::setPlayback(const PlaybackState& playback)
{
    if (playback == m_playback) {
        return;
    }
    m_playback = playback;
    emit playbackChanged();
}

} // namespace fusion::inputs
