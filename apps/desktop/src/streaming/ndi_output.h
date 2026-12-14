#pragma once

#include "application/project_manager.h"
#include "output/output_sink.h"

#include <QObject>
#include <QString>
#include <QUuid>

#include <memory>
#include <optional>

namespace fusion::streaming {

enum class NdiOutputState {
    Off,
    Starting,
    On,
    Error, // could not start or stopped unexpectedly; see NdiOutput::error()
};

[[nodiscard]] QString ndiOutputStateName(NdiOutputState state);

// Longest NDI source name accepted (receivers show "MACHINE (name)").
inline constexpr int kMaxNdiNameLength = 64;
inline constexpr auto kDefaultNdiName = "Fusion Live Studio";

// Trimmed name, or nothing if it is empty or too long.
[[nodiscard]] std::optional<QString> normalizedNdiName(const QString& name);

// Sends the program (program output video, master audio) to the local network as an NDI
// source, uncompressed (OutputSink with Container::Ndi). It runs while the user wants it
// and a project is open: closing or switching the project stops it, and a change of the
// project's video format restarts it in the new format. There is no reconnection: an NDI
// sender does not connect anywhere, so a failure is reported as an error.
class NdiOutput : public QObject {
    Q_OBJECT

public:
    NdiOutput(application::ProjectManager& projectManager, output::OutputSinkFactory& sinkFactory,
              QObject* parent = nullptr);
    ~NdiOutput() override;

    // Starts sending under the name (see normalizedNdiName). A running output with another
    // name is restarted.
    void start(const QString& name);
    void stop();
    // Stops and waits for the pipeline (application exit).
    void shutdown(int timeoutMs);

    [[nodiscard]] NdiOutputState state() const { return m_state; }
    [[nodiscard]] bool isActive() const
    {
        return m_state == NdiOutputState::Starting || m_state == NdiOutputState::On;
    }
    [[nodiscard]] const QString& error() const { return m_error; }
    // Name in use (or last used).
    [[nodiscard]] const QString& name() const { return m_name; }

signals:
    void stateChanged();
    // A user-facing problem (start failure, output stopped).
    void errorOccurred(const QString& message);

private:
    void onProjectChanged();
    void startSink();
    void onSinkState(output::SinkState state);
    void releaseSink();
    void setState(NdiOutputState state, const QString& error = {});

    application::ProjectManager& m_projectManager;
    output::OutputSinkFactory& m_sinkFactory;
    std::unique_ptr<output::OutputSink> m_sink;
    QUuid m_projectId;
    application::VideoFormat m_format;
    QString m_name = QString::fromLatin1(kDefaultNdiName);
    NdiOutputState m_state = NdiOutputState::Off;
    QString m_error;
};

} // namespace fusion::streaming
