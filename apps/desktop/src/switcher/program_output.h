#pragma once

#include "application/project.h"
#include "switcher/frame_rate_meter.h"
#include "switcher/program_state.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QVideoFrame>

#include <cstdint>

class QVideoSink;

namespace fusion::switcher {

enum class OutputStatus {
    Stopped,
    Starting,
    Running,
    Error, // see ProgramOutput::statusMessage()
};

[[nodiscard]] QString outputStatusName(OutputStatus status);

// Renders the Program signal: the program input, or a transition between two inputs, at
// the project's format and frame rate. The rendered signal is what later milestones
// stream and record.
//
// Lives on the UI thread. Implementations render on their own threads; they call
// deliverFrame() / setStatus() on this object's thread and expose a thread-safe frame
// counter, from which this class measures the output frame rate once per second.
class ProgramOutput : public QObject {
    Q_OBJECT

public:
    explicit ProgramOutput(QObject* parent = nullptr);
    ~ProgramOutput() override;

    // Starts rendering at the given format; restarts when the format differs.
    virtual void start(const application::VideoFormat& format) = 0;
    // Stops rendering. Must not block.
    virtual void stop() = 0;
    // Stops and releases all resources before returning (application shutdown).
    virtual void stopBlocking() { stop(); }
    // Takes effect from the next rendered frame.
    virtual void setState(const ProgramState& state) = 0;

    [[nodiscard]] OutputStatus status() const { return m_status; }
    [[nodiscard]] const QString& statusMessage() const { return m_statusMessage; }
    [[nodiscard]] double measuredFrameRate() const { return m_measuredFps; }
    [[nodiscard]] double targetFrameRate() const { return m_targetFps; }
    // False while the measured frame rate is below kHealthyFrameRateRatio of the target.
    [[nodiscard]] bool isFrameRateHealthy() const { return m_healthy; }
    [[nodiscard]] const QVideoFrame& lastFrame() const { return m_lastFrame; }

    void addVideoSink(QVideoSink* sink);
    void removeVideoSink(QVideoSink* sink);

    // Samples the frame counter and updates the measured frame rate. Called once per
    // second while running; public so that tests can drive it. When a running output
    // renders no frame for kStalledSecondsBeforeRecovery seconds, recover() is called.
    void measure(Clock::time_point now);

signals:
    void statusChanged();
    void statsChanged();

protected:
    void setStatus(OutputStatus status, const QString& message = {});
    void setTargetFrameRate(double fps);
    void deliverFrame(const QVideoFrame& frame);
    // Total frames rendered since start; may be called from any thread.
    [[nodiscard]] virtual std::uint64_t renderedFrameCount() const = 0;
    // Restarts rendering after a stall (watchdog). Default: nothing.
    virtual void recover() {}

private:
    OutputStatus m_status = OutputStatus::Stopped;
    QString m_statusMessage;
    QVideoFrame m_lastFrame;
    QList<QPointer<QVideoSink>> m_sinks;
    QTimer m_measureTimer;
    FrameRateMeter m_meter;
    double m_measuredFps = 0.0;
    double m_targetFps = 0.0;
    bool m_healthy = true;
    int m_unhealthySeconds = 0;
    int m_stalledSeconds = 0;
};

// Seconds without any rendered frame after which a running output is restarted.
inline constexpr int kStalledSecondsBeforeRecovery = 3;

} // namespace fusion::switcher
