#include "switcher/program_output.h"

#include "core/logging.h"

#include <QVideoSink>

namespace fusion::switcher {

namespace {

constexpr int kMeasureIntervalMs = 1000;
// Consecutive unhealthy measurements before the output is reported as degraded, so a
// single late second (e.g. while a camera starts) does not raise an alarm.
constexpr int kUnhealthySecondsBeforeWarning = 2;

} // namespace

QString outputStatusName(OutputStatus status)
{
    switch (status) {
    case OutputStatus::Stopped:
        return QStringLiteral("stopped");
    case OutputStatus::Starting:
        return QStringLiteral("starting");
    case OutputStatus::Running:
        return QStringLiteral("running");
    case OutputStatus::Error:
        return QStringLiteral("error");
    }
    return QStringLiteral("stopped");
}

ProgramOutput::ProgramOutput(QObject* parent) : QObject(parent)
{
    m_measureTimer.setInterval(kMeasureIntervalMs);
    connect(&m_measureTimer, &QTimer::timeout, this, [this]() { measure(Clock::now()); });
}

ProgramOutput::~ProgramOutput()
{
    for (const QPointer<QVideoSink>& sink : std::as_const(m_sinks)) {
        if (sink) {
            sink->setVideoFrame(QVideoFrame());
        }
    }
}

void ProgramOutput::addVideoSink(QVideoSink* sink)
{
    if (!sink) {
        return;
    }
    for (const QPointer<QVideoSink>& existing : std::as_const(m_sinks)) {
        if (existing == sink) {
            return;
        }
    }
    m_sinks.append(sink);
    sink->setVideoFrame(m_lastFrame);
}

void ProgramOutput::removeVideoSink(QVideoSink* sink)
{
    m_sinks.removeIf([sink](const QPointer<QVideoSink>& existing) {
        return existing.isNull() || existing == sink;
    });
}

void ProgramOutput::measure(Clock::time_point now)
{
    const std::optional<double> fps = m_meter.sample(renderedFrameCount(), now);
    if (!fps) {
        return;
    }
    m_measuredFps = *fps;

    m_stalledSeconds = (m_status == OutputStatus::Running && m_measuredFps <= 0.0)
                           ? m_stalledSeconds + 1
                           : 0;
    if (m_stalledSeconds >= kStalledSecondsBeforeRecovery) {
        qCWarning(lcSwitcher) << "Program output rendered no frame for" << m_stalledSeconds
                              << "seconds; restarting it";
        m_stalledSeconds = 0;
        emit statsChanged();
        recover();
        return;
    }

    const bool healthyNow = switcher::isFrameRateHealthy(m_measuredFps, m_targetFps);
    m_unhealthySeconds = healthyNow ? 0 : m_unhealthySeconds + 1;
    const bool healthy = m_unhealthySeconds < kUnhealthySecondsBeforeWarning;
    if (healthy != m_healthy) {
        m_healthy = healthy;
        if (healthy) {
            qCInfo(lcSwitcher) << "Program output frame rate recovered:" << m_measuredFps << "fps";
        } else {
            qCWarning(lcSwitcher) << "Program output frame rate below target:" << m_measuredFps
                                  << "of" << m_targetFps << "fps";
        }
    }
    emit statsChanged();
}

void ProgramOutput::setStatus(OutputStatus status, const QString& message)
{
    if (m_status == status && m_statusMessage == message) {
        return;
    }
    m_status = status;
    m_statusMessage = message;
    if (status == OutputStatus::Error) {
        qCWarning(lcSwitcher).noquote() << "Program output error:" << message;
    } else {
        qCInfo(lcSwitcher).noquote() << "Program output" << outputStatusName(status) << message;
    }

    if (status == OutputStatus::Running) {
        m_meter.reset();
        m_meter.sample(renderedFrameCount(), Clock::now());
        m_measureTimer.start();
    } else {
        m_measureTimer.stop();
        m_meter.reset();
        m_measuredFps = 0.0;
        m_unhealthySeconds = 0;
        m_stalledSeconds = 0;
        m_healthy = true;
        emit statsChanged();
    }
    emit statusChanged();
}

void ProgramOutput::setTargetFrameRate(double fps)
{
    if (m_targetFps != fps) {
        m_targetFps = fps;
        emit statsChanged();
    }
}

void ProgramOutput::deliverFrame(const QVideoFrame& frame)
{
    m_lastFrame = frame;
    m_sinks.removeIf([](const QPointer<QVideoSink>& sink) { return sink.isNull(); });
    for (const QPointer<QVideoSink>& sink : std::as_const(m_sinks)) {
        sink->setVideoFrame(frame);
    }
}

} // namespace fusion::switcher
