#include "health_logger.h"

#include "application/project_manager.h"
#include "core/health_report.h"
#include "core/logging.h"
#include "core/resource_monitor.h"
#include "gstreamer/gst_program_output.h"
#include "gstreamer/sample_hub.h"
#include "inputs/input_manager.h"
#include "inputs/input_source.h"

#include <QQuickWindow>

namespace fusion::ui {
namespace {

double rate(quint64 now, quint64 before, double seconds)
{
    return now >= before && seconds > 0.0 ? static_cast<double>(now - before) / seconds : 0.0;
}

} // namespace

HealthLogger::HealthLogger(application::ProjectManager& projects, inputs::InputManager& inputs,
                           switcher::ProgramOutput& program, media::SampleHub& videoHub,
                           std::chrono::milliseconds interval, QObject* parent)
    : QObject(parent), m_projects(projects), m_inputs(inputs), m_program(program), m_videoHub(videoHub)
{
    m_timer.setInterval(interval);
    connect(&m_timer, &QTimer::timeout, this, &HealthLogger::logNow);
}

void HealthLogger::watchWindow(QQuickWindow* window)
{
    if (!window) {
        return;
    }
    m_watchingWindow = true;
    // frameSwapped is emitted on the render thread: count only.
    connect(window, &QQuickWindow::frameSwapped, this,
            [this]() { m_windowFrames.fetch_add(1, std::memory_order_relaxed); }, Qt::DirectConnection);
}

void HealthLogger::start()
{
    // Baseline: the first line covers the first interval.
    m_wallClock.start();
    m_lastCpu = core::processCpuTime();
    m_lastPublished = m_videoHub.publishCounts();
    m_lastDisplayed.clear();
    if (const auto& project = m_projects.currentProject()) {
        for (const application::InputDefinition& input : project->inputs) {
            if (const inputs::InputSource* source = m_inputs.source(input.id)) {
                m_lastDisplayed.insert(input.id, source->frameCount());
            }
        }
    }
    m_lastWindowFrames = m_windowFrames.load(std::memory_order_relaxed);
    m_timer.start();
}

void HealthLogger::stop()
{
    m_timer.stop();
}

void HealthLogger::logNow()
{
    const double seconds = static_cast<double>(m_wallClock.nsecsElapsed()) / 1e9;
    m_wallClock.restart();
    if (seconds <= 0.0) {
        return;
    }

    core::HealthReport report;
    const std::optional<std::chrono::nanoseconds> cpu = core::processCpuTime();
    if (cpu && m_lastCpu) {
        report.cpuPercent = static_cast<double>((*cpu - *m_lastCpu).count()) / 1e9 / seconds * 100.0;
    }
    m_lastCpu = cpu;
    report.residentBytes = core::processResidentBytes();

    const QHash<QUuid, quint64> published = m_videoHub.publishCounts();
    const auto pipelineRate = [&](const QUuid& id) {
        return rate(published.value(id), m_lastPublished.value(id), seconds);
    };
    report.programFps = pipelineRate(media::GstProgramOutput::programId());
    report.programTargetFps = m_program.targetFrameRate();

    const std::uint64_t windowFrames = m_windowFrames.load(std::memory_order_relaxed);
    if (m_watchingWindow) {
        report.uiFps = rate(windowFrames, m_lastWindowFrames, seconds);
    }
    m_lastWindowFrames = windowFrames;

    QHash<QUuid, quint64> displayed;
    if (const auto& project = m_projects.currentProject()) {
        for (const application::InputDefinition& input : project->inputs) {
            const inputs::InputSource* source = m_inputs.source(input.id);
            if (!source) {
                continue;
            }
            displayed.insert(input.id, source->frameCount());
            const double pipeline = pipelineRate(input.id);
            const double display = rate(source->frameCount(), m_lastDisplayed.value(input.id), seconds);
            if (pipeline > 0.0 || display > 0.0) {
                report.sources.push_back({input.name, pipeline, display});
            }
        }
        for (const application::SceneDefinition& scene : project->scenes) {
            if (const double pipeline = pipelineRate(scene.id); pipeline > 0.0) {
                report.sources.push_back({scene.name, pipeline, std::nullopt});
            }
        }
    }
    m_lastPublished = published;
    m_lastDisplayed = displayed;

    qCInfo(lcCore).noquote() << core::formatHealthReport(report);
}

} // namespace fusion::ui
