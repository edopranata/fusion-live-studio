#pragma once

#include "application/project_manager.h"
#include "core/secret_store.h"
#include "output/output_sink.h"
#include "streaming/stream_connection.h"

#include <QHash>
#include <QObject>
#include <QUuid>

#include <cstdint>
#include <map>
#include <memory>
#include <vector>

namespace fusion::streaming {

// One destination as shown in the UI.
struct DestinationStatus {
    QUuid id;            // null for the main destination
    QString name;
    bool enabled = true; // started by start(); the main destination always is when configured
    bool configured = false; // has a server URL
    bool hasKey = false;
    StreamStatus status;
};

// Streams the program (video of the program output, a chosen audio bus) to the project's
// stream destinations at the same time (Milestone 7f): the main destination
// (OutputSettings::stream) and up to four additional ones (OutputSettings::extraStreams).
// Each destination is a StreamConnection with its own encoder pipeline, reconnection and
// statistics, so one failing destination does not affect the others.
//
// start() starts the main destination (if it has a server) and every enabled additional
// destination with a server; stop() stops all. status() combines them for the top bar:
// live while any destination is live, totals for bitrate, dropped frames and reconnects.
//
// Stream keys are kept in the SecretStore (application::streamKeyAccount) and only read
// to build the target URL, which is never logged.
class StreamingManager : public QObject {
    Q_OBJECT

public:
    StreamingManager(application::ProjectManager& projectManager,
                     output::OutputSinkFactory& sinkFactory, core::SecretStore& secrets,
                     QObject* parent = nullptr);
    ~StreamingManager() override;

    void start();
    void stop();
    // Stops and waits for the encoders to finish (application exit).
    void shutdown(int timeoutMs);

    // Starts or stops one destination (null id: the main one) independently.
    void startDestination(const QUuid& destinationId);
    void stopDestination(const QUuid& destinationId);

    // Combined status of all destinations.
    [[nodiscard]] const StreamStatus& status() const { return m_status; }
    [[nodiscard]] bool isActive() const;
    // Main destination first, then the additional ones in project order.
    [[nodiscard]] std::vector<DestinationStatus> destinations() const;

    // Stream key of the main destination of the current project.
    void setStreamKey(const QString& key);
    [[nodiscard]] bool hasStreamKey() const { return hasDestinationKey({}); }
    // Stream key of a destination (null id: the main one).
    void setDestinationKey(const QUuid& destinationId, const QString& key);
    [[nodiscard]] bool hasDestinationKey(const QUuid& destinationId) const;
    [[nodiscard]] bool keysArePersistent() const { return m_secrets.isPersistent(); }
    // Account of the main destination's key.
    [[nodiscard]] static QString keyAccount(const QUuid& projectId);

    // Delay before reconnection attempt n (1-based), in seconds.
    [[nodiscard]] static int retryDelaySec(int attempt) { return StreamConnection::retryDelaySec(attempt); }

signals:
    void statusChanged();
    // The destination list, their settings or their key presence changed.
    void destinationsChanged();
    void streamKeyChanged();
    // A user-facing problem (start failure, key store failure).
    void errorOccurred(const QString& message);

private:
    void onProjectChanged();
    void syncDestinations();
    void readKey(const QUuid& destinationId);
    void updateStatus();
    [[nodiscard]] StreamConnection* connection(const QUuid& destinationId) const;
    StreamConnection* addConnection(const QUuid& destinationId);
    // Stops a connection that leaves (destination removed, project changed) without
    // blocking, and deletes it once it is offline.
    void retire(std::unique_ptr<StreamConnection> connection);
    void fail(const QString& message);

    application::ProjectManager& m_projectManager;
    output::OutputSinkFactory& m_sinkFactory;
    core::SecretStore& m_secrets;

    QUuid m_projectId;
    std::unique_ptr<StreamConnection> m_main;
    std::map<QUuid, std::unique_ptr<StreamConnection>> m_extras;
    std::vector<std::unique_ptr<StreamConnection>> m_retiring;
    QHash<QUuid, bool> m_hasKey;          // by destination id (null: main)
    std::uint64_t m_keyGeneration = 0;    // ignores key reads of an earlier project
    StreamStatus m_status;
    StreamState m_failedState = StreamState::Offline; // set by fail() until the next start
};

} // namespace fusion::streaming
