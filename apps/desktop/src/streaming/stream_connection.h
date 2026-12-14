#pragma once

#include "application/project_manager.h"
#include "core/secret_store.h"
#include "output/output_sink.h"

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QUuid>

#include <cstdint>
#include <memory>

namespace fusion::streaming {

enum class StreamState {
    Offline,
    Connecting,   // first connection of this stream
    Live,
    Reconnecting, // the connection was lost while live; retrying after a delay
    Stopping,
    Error,        // the stream could not start; see StreamStatus::error
};

[[nodiscard]] QString streamStateName(StreamState state);

struct StreamStatus {
    StreamState state = StreamState::Offline;
    QString error;             // user-facing, for Error and the last reconnect cause
    std::int64_t liveMs = 0;   // time since the stream first went live
    double bitrateKbps = 0.0;  // measured over the last second
    std::uint64_t droppedFrames = 0;
    std::uint64_t frames = 0;
    int reconnects = 0;        // reconnections since start
    int retryInSec = 0;        // seconds until the next attempt while Reconnecting
    QString encoder;
};

// One stream destination of the project: the main one (null destination id, settings in
// OutputSettings::stream) or an additional one (OutputSettings::extraStreams). Owns the
// destination's encoder pipeline (an OutputSink) and its reconnection: after the stream
// has been live, a lost connection is retried with growing delays (2, 4, 8, 16, then every
// 30 s) until it is back or the user stops. A stream that fails before it was ever live is
// reported as an error (wrong URL or key).
//
// The key is read from the SecretStore (application::streamKeyAccount) only to build the
// target URL, which is never logged.
class StreamConnection : public QObject {
    Q_OBJECT

public:
    StreamConnection(application::ProjectManager& projectManager,
                     output::OutputSinkFactory& sinkFactory, core::SecretStore& secrets,
                     QUuid destinationId, QObject* parent = nullptr);
    ~StreamConnection() override;

    [[nodiscard]] const QUuid& destinationId() const { return m_destinationId; }
    [[nodiscard]] bool isMain() const { return m_destinationId.isNull(); }
    // Name shown to the user ("Main" or the destination's name).
    [[nodiscard]] QString name() const;
    // The destination's current settings, or null if it is not in the project (any more).
    [[nodiscard]] const application::StreamSettings* settings() const;

    void start();
    void stop();
    void shutdown(int timeoutMs);

    [[nodiscard]] const StreamStatus& status() const { return m_status; }
    [[nodiscard]] bool isActive() const;

    // Delay before reconnection attempt n (1-based), in seconds.
    [[nodiscard]] static int retryDelaySec(int attempt);

signals:
    void statusChanged();
    // A user-facing problem (start failure).
    void errorOccurred(const QString& message);

private:
    [[nodiscard]] QString keyAccount() const;
    void requestConnection();
    void connectSink(const QString& key);
    void onSinkState(output::SinkState state);
    void scheduleReconnect(const QString& cause);
    void releaseSink();
    void updateStats();
    void setState(StreamState state, const QString& error = {});
    void fail(const QString& message);

    application::ProjectManager& m_projectManager;
    output::OutputSinkFactory& m_sinkFactory;
    core::SecretStore& m_secrets;
    QUuid m_destinationId;

    std::uint64_t m_keyRequest = 0; // ignores answers to outdated key reads
    bool m_wanted = false;          // the user wants this destination live
    bool m_everLive = false;
    std::unique_ptr<output::OutputSink> m_sink;
    QTimer m_retryTimer;
    QTimer m_statsTimer;
    QElapsedTimer m_liveClock;
    QElapsedTimer m_statsClock;
    std::uint64_t m_lastBytes = 0;
    int m_attempt = 0;
    StreamStatus m_status;
};

} // namespace fusion::streaming
