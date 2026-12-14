#pragma once

#include "core/preflight.h"

#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>

#include <memory>
#include <vector>

class QTcpSocket;

namespace fusion::application {
class ProjectManager;
}
namespace fusion::core {
class AppSettings;
}
namespace fusion::audio {
class AudioEngine;
}
namespace fusion::inputs {
class InputManager;
}
namespace fusion::recording {
class RecordingManager;
}
namespace fusion::streaming {
class StreamingManager;
}
namespace fusion::switcher {
class ProgramOutput;
class Switcher;
}

namespace fusion::ui {

class OutputViewModel;

// Pre-flight check (user request, 2026-12-14): before going live, gathers what the
// application knows (inputs, Program, sound, stream keys, recording folder, computer),
// listens to the master for a few seconds and tests whether each RTMP server answers
// (a TCP connection, nothing is sent), then lists the items of core::evaluatePreflight.
class PreflightModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("PreflightModel is provided by the application.")
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    // {area, level ("ok", "warning", "problem"), text, fix}
    Q_PROPERTY(QVariantList items READ items NOTIFY finished)
    // Worst level of the items: "ok", "warning" or "problem".
    Q_PROPERTY(QString result READ result NOTIFY finished)

public:
    // How long the check listens to the master, and waits for a server at most.
    static constexpr int kListenMs = 3000;
    static constexpr int kConnectTimeoutMs = 5000;

    PreflightModel(application::ProjectManager& projectManager, inputs::InputManager& inputs,
                   switcher::Switcher& switcher, switcher::ProgramOutput& programOutput,
                   audio::AudioEngine& audioEngine, streaming::StreamingManager& streaming,
                   recording::RecordingManager& recording, OutputViewModel& outputs,
                   core::AppSettings& settings, QObject* parent = nullptr);
    ~PreflightModel() override;

    [[nodiscard]] bool running() const { return m_running; }
    [[nodiscard]] const QVariantList& items() const { return m_items; }
    [[nodiscard]] QString result() const { return core::checkLevelName(m_result); }

    // Starts a check; ignored while one runs.
    Q_INVOKABLE void run();

signals:
    void runningChanged();
    void finished();

private:
    struct ServerTest {
        std::size_t destination = 0; // index in m_facts.destinations
        QTcpSocket* socket = nullptr;
    };

    void sampleSound();
    void finishServerTest(QTcpSocket* socket, bool reachable, const QString& error);
    void finishIfDone();
    void gatherFacts();

    application::ProjectManager& m_projectManager;
    inputs::InputManager& m_inputs;
    switcher::Switcher& m_switcher;
    switcher::ProgramOutput& m_programOutput;
    audio::AudioEngine& m_audioEngine;
    streaming::StreamingManager& m_streaming;
    recording::RecordingManager& m_recording;
    OutputViewModel& m_outputs;
    core::AppSettings& m_settings;

    QTimer m_soundTimer;
    QTimer m_listenTimer;
    QTimer m_connectTimer;
    bool m_running = false;
    bool m_listening = false;
    core::PreflightFacts m_facts;
    std::vector<ServerTest> m_serverTests;
    QVariantList m_items;
    core::CheckLevel m_result = core::CheckLevel::Ok;
};

} // namespace fusion::ui
