#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUuid>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>

class QQuickWindow;

namespace fusion::application {
class ProjectManager;
}
namespace fusion::inputs {
class InputManager;
}
namespace fusion::switcher {
class ProgramOutput;
}
namespace fusion::media {
class SampleHub;
}

namespace fusion::ui {

// Writes one health line (core::formatHealthReport) to the log at a fixed interval: the
// process's CPU and memory, the program frame rate, the main window's render rate and, for
// every running source, the frames leaving its pipeline and the frames shown on screen.
// All rates are averages over the interval.
class HealthLogger : public QObject {
    Q_OBJECT

public:
    HealthLogger(application::ProjectManager& projects, inputs::InputManager& inputs,
                 switcher::ProgramOutput& program, media::SampleHub& videoHub,
                 std::chrono::milliseconds interval = std::chrono::seconds(30), QObject* parent = nullptr);

    // Counts the frames the window renders (frameSwapped, render thread).
    void watchWindow(QQuickWindow* window);

    void start();
    void stop();

    // Logs the line now (also called by the timer).
    void logNow();

private:
    application::ProjectManager& m_projects;
    inputs::InputManager& m_inputs;
    switcher::ProgramOutput& m_program;
    media::SampleHub& m_videoHub;
    QTimer m_timer;

    QElapsedTimer m_wallClock;
    std::optional<std::chrono::nanoseconds> m_lastCpu;
    QHash<QUuid, quint64> m_lastPublished;
    QHash<QUuid, quint64> m_lastDisplayed;
    std::atomic<std::uint64_t> m_windowFrames{0};
    std::uint64_t m_lastWindowFrames = 0;
    bool m_watchingWindow = false;
};

} // namespace fusion::ui
