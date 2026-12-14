#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QUuid>

namespace fusion::application {
class ProjectManager;
}
namespace fusion::recording {
class RecordingManager;
}
namespace fusion::replay {
class ReplayManager;
}
namespace fusion::streaming {
class StreamingManager;
}
namespace fusion::switcher {
class Switcher;
}

namespace fusion::ui {

// Endurance test (scripts/endurance): works the program like an operator for hours, so that
// memory, frame rate and outputs can be watched over a long run. Only active when the
// environment variable FUSION_ENDURANCE names a folder; the application is then given a
// secret store in memory (no keychain) by main().
//
// The folder holds media/ (made by scripts/endurance/prepare.sh), rec/ for the recording
// and endurance.flsproj, which is created here on the first run with the current schema.
// Every second: switching, Program layers, freeze on air, replays, text and page changes;
// once a minute a "ENDURANCE min" line in the log. A file named "stop" in the folder ends
// the application normally (with the usual shutdown).
class EnduranceDriver : public QObject {
    Q_OBJECT

public:
    EnduranceDriver(QString folder, application::ProjectManager& projects, switcher::Switcher& switcher,
                    recording::RecordingManager& recording, streaming::StreamingManager& streaming,
                    replay::ReplayManager& replay, QObject* parent = nullptr);

    // FUSION_ENDURANCE, or empty when the test is not running.
    [[nodiscard]] static QString folderFromEnvironment();

    // Opens (or first creates) the test project and starts working it.
    bool start();

private:
    bool createProject(const QString& path);
    void tick();
    [[nodiscard]] QUuid idOf(const char* name) const;

    QString m_folder;
    application::ProjectManager& m_projects;
    switcher::Switcher& m_switcher;
    recording::RecordingManager& m_recording;
    streaming::StreamingManager& m_streaming;
    replay::ReplayManager& m_replay;
    QTimer m_timer;
    int m_second = -1;
};

} // namespace fusion::ui
