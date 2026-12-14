#include "streaming/streaming_manager.h"

#include "core/logging.h"

#include <QPointer>

#include <algorithm>

namespace fusion::streaming {

namespace {

// Order in which a combined state wins: being live matters most to the operator.
int statePriority(StreamState state)
{
    switch (state) {
    case StreamState::Live:
        return 5;
    case StreamState::Reconnecting:
        return 4;
    case StreamState::Connecting:
        return 3;
    case StreamState::Stopping:
        return 2;
    case StreamState::Error:
        return 1;
    case StreamState::Offline:
        return 0;
    }
    return 0;
}

} // namespace

StreamingManager::StreamingManager(application::ProjectManager& projectManager,
                                   output::OutputSinkFactory& sinkFactory,
                                   core::SecretStore& secrets, QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_sinkFactory(sinkFactory),
      m_secrets(secrets)
{
    m_main.reset(addConnection({}));
    connect(&m_projectManager, &application::ProjectManager::projectChanged, this,
            &StreamingManager::onProjectChanged);
    connect(&m_projectManager, &application::ProjectManager::outputsChanged, this,
            &StreamingManager::syncDestinations);
    onProjectChanged();
}

StreamingManager::~StreamingManager()
{
    shutdown(3000);
}

QString StreamingManager::keyAccount(const QUuid& projectId)
{
    return application::streamKeyAccount(projectId);
}

StreamConnection* StreamingManager::addConnection(const QUuid& destinationId)
{
    auto* connection = new StreamConnection(m_projectManager, m_sinkFactory, m_secrets, destinationId);
    connect(connection, &StreamConnection::statusChanged, this, &StreamingManager::updateStatus);
    connect(connection, &StreamConnection::errorOccurred, this, [this, connection](const QString& message) {
        emit errorOccurred(m_extras.empty() ? message : QStringLiteral("%1: %2").arg(connection->name(), message));
    });
    return connection;
}

StreamConnection* StreamingManager::connection(const QUuid& destinationId) const
{
    if (destinationId.isNull()) {
        return m_main.get();
    }
    const auto it = m_extras.find(destinationId);
    return it == m_extras.end() ? nullptr : it->second.get();
}

bool StreamingManager::isActive() const
{
    if (m_main->isActive()) {
        return true;
    }
    return std::any_of(m_extras.begin(), m_extras.end(),
                       [](const auto& entry) { return entry.second->isActive(); });
}

void StreamingManager::onProjectChanged()
{
    const auto& project = m_projectManager.currentProject();
    const QUuid id = project ? project->id : QUuid();
    if (id == m_projectId) {
        return;
    }
    if (isActive()) {
        qCInfo(lcOutput) << "Project changed: stopping the stream";
    }
    // Streams of the previous project stop; additional destinations belong to it.
    m_main->stop();
    while (!m_extras.empty()) {
        retire(std::move(m_extras.begin()->second));
        m_extras.erase(m_extras.begin());
    }
    m_projectId = id;
    m_hasKey.clear();
    ++m_keyGeneration;
    m_failedState = StreamState::Offline;
    m_status = {};
    emit streamKeyChanged();
    syncDestinations();
    updateStatus();
}

void StreamingManager::syncDestinations()
{
    const auto& project = m_projectManager.currentProject();
    std::vector<application::StreamDestination> none;
    const auto& destinations = project ? project->outputs.extraStreams : none;

    // Removed or disabled destinations stop; removed ones go. Their keys stay in the
    // keychain: the removal is final only when the project is saved.
    for (auto it = m_extras.begin(); it != m_extras.end();) {
        const auto found = std::find_if(destinations.begin(), destinations.end(),
                                        [&](const auto& d) { return d.id == it->first; });
        if (found == destinations.end()) {
            m_hasKey.remove(it->first);
            retire(std::move(it->second));
            it = m_extras.erase(it);
            continue;
        }
        if (!found->enabled && it->second->isActive()) {
            it->second->stop();
        }
        ++it;
    }
    for (const auto& destination : destinations) {
        if (!m_extras.count(destination.id)) {
            m_extras.emplace(destination.id, std::unique_ptr<StreamConnection>(addConnection(destination.id)));
        }
    }
    if (!m_projectId.isNull()) {
        if (!m_hasKey.contains(QUuid())) {
            readKey({});
        }
        for (const auto& destination : destinations) {
            if (!m_hasKey.contains(destination.id)) {
                readKey(destination.id);
            }
        }
    }
    emit destinationsChanged();
    updateStatus();
}

void StreamingManager::retire(std::unique_ptr<StreamConnection> connection)
{
    disconnect(connection.get(), nullptr, this, nullptr);
    connection->stop();
    if (connection->status().state == StreamState::Offline || connection->status().state == StreamState::Error) {
        connection.release()->deleteLater();
        return;
    }
    StreamConnection* raw = connection.get();
    connect(raw, &StreamConnection::statusChanged, this, [this, raw]() {
        if (raw->isActive()) {
            return;
        }
        const auto it = std::find_if(m_retiring.begin(), m_retiring.end(),
                                     [raw](const auto& c) { return c.get() == raw; });
        if (it != m_retiring.end()) {
            disconnect(raw, nullptr, this, nullptr);
            it->release()->deleteLater(); // inside its own signal
            m_retiring.erase(it);
        }
    });
    m_retiring.push_back(std::move(connection));
}

void StreamingManager::readKey(const QUuid& destinationId)
{
    m_hasKey.insert(destinationId, false); // until the store answers
    const std::uint64_t generation = m_keyGeneration;
    QPointer<StreamingManager> self(this);
    m_secrets.readSecret(application::streamKeyAccount(m_projectId, destinationId),
                         [self, generation, destinationId](core::Result<QString> key) {
                             if (!self || generation != self->m_keyGeneration) {
                                 return;
                             }
                             if (!key) {
                                 qCWarning(lcOutput).noquote()
                                     << "Cannot read the stream key:" << key.error().toString();
                                 return;
                             }
                             self->m_hasKey.insert(destinationId, !key.value().isEmpty());
                             emit self->streamKeyChanged();
                             emit self->destinationsChanged();
                         });
}

bool StreamingManager::hasDestinationKey(const QUuid& destinationId) const
{
    return m_hasKey.value(destinationId, false);
}

void StreamingManager::setStreamKey(const QString& key)
{
    setDestinationKey({}, key);
}

void StreamingManager::setDestinationKey(const QUuid& destinationId, const QString& key)
{
    if (m_projectId.isNull()) {
        emit errorOccurred(tr("Open a project before setting the stream key."));
        return;
    }
    QPointer<StreamingManager> self(this);
    const QString trimmed = key.trimmed();
    const std::uint64_t generation = m_keyGeneration;
    m_secrets.writeSecret(application::streamKeyAccount(m_projectId, destinationId), trimmed,
                          [self, trimmed, destinationId, generation](core::Result<void> done) {
                              if (!self) {
                                  return;
                              }
                              if (!done) {
                                  qCWarning(lcOutput).noquote()
                                      << "Cannot save the stream key:" << done.error().toString();
                                  emit self->errorOccurred(done.error().userMessage());
                                  return;
                              }
                              qCInfo(lcOutput) << (trimmed.isEmpty() ? "Stream key removed" : "Stream key saved");
                              if (generation != self->m_keyGeneration) {
                                  return;
                              }
                              self->m_hasKey.insert(destinationId, !trimmed.isEmpty());
                              emit self->streamKeyChanged();
                              emit self->destinationsChanged();
                          });
}

void StreamingManager::start()
{
    if (isActive()) {
        return;
    }
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        fail(tr("Open a project before streaming."));
        return;
    }
    std::vector<StreamConnection*> targets;
    if (!project->outputs.stream.serverUrl.trimmed().isEmpty()) {
        targets.push_back(m_main.get());
    }
    for (const auto& destination : project->outputs.extraStreams) {
        if (destination.enabled && !destination.settings.serverUrl.trimmed().isEmpty()) {
            if (StreamConnection* extra = connection(destination.id)) {
                targets.push_back(extra);
            }
        }
    }
    if (targets.empty()) {
        fail(tr("Set the stream server in Output Settings."));
        return;
    }
    m_failedState = StreamState::Offline;
    m_status.error.clear();
    for (StreamConnection* target : targets) {
        target->start();
    }
    updateStatus();
}

void StreamingManager::startDestination(const QUuid& destinationId)
{
    if (StreamConnection* target = connection(destinationId)) {
        m_failedState = StreamState::Offline;
        target->start();
    }
}

void StreamingManager::stopDestination(const QUuid& destinationId)
{
    if (StreamConnection* target = connection(destinationId)) {
        target->stop();
    }
}

void StreamingManager::stop()
{
    m_failedState = StreamState::Offline;
    m_main->stop();
    for (auto& [id, extra] : m_extras) {
        extra->stop();
    }
    updateStatus();
}

void StreamingManager::shutdown(int timeoutMs)
{
    m_main->shutdown(timeoutMs);
    for (auto& [id, extra] : m_extras) {
        extra->shutdown(timeoutMs);
    }
    for (auto& retiring : m_retiring) {
        disconnect(retiring.get(), nullptr, this, nullptr);
        retiring->shutdown(timeoutMs);
    }
    m_retiring.clear();
    m_status = {};
}

std::vector<DestinationStatus> StreamingManager::destinations() const
{
    std::vector<DestinationStatus> list;
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        return list;
    }
    DestinationStatus main;
    main.name = m_main->name();
    main.configured = !project->outputs.stream.serverUrl.trimmed().isEmpty();
    main.hasKey = hasDestinationKey({});
    main.status = m_main->status();
    list.push_back(main);
    for (const auto& destination : project->outputs.extraStreams) {
        DestinationStatus entry;
        entry.id = destination.id;
        entry.name = destination.name;
        entry.enabled = destination.enabled;
        entry.configured = !destination.settings.serverUrl.trimmed().isEmpty();
        entry.hasKey = hasDestinationKey(destination.id);
        if (const StreamConnection* extra = connection(destination.id)) {
            entry.status = extra->status();
        }
        list.push_back(entry);
    }
    return list;
}

void StreamingManager::updateStatus()
{
    std::vector<const StreamConnection*> involved;
    if (m_main->status().state != StreamState::Offline) {
        involved.push_back(m_main.get());
    }
    for (const auto& [id, extra] : m_extras) {
        if (extra->status().state != StreamState::Offline) {
            involved.push_back(extra.get());
        }
    }

    StreamStatus combined;
    if (involved.empty()) {
        combined.state = m_failedState;
        combined.error = m_failedState == StreamState::Error ? m_status.error : QString();
    } else if (involved.size() == 1 && m_extras.empty()) {
        combined = involved.front()->status();
    } else {
        int best = -1;
        combined.retryInSec = 0;
        for (const StreamConnection* item : involved) {
            const StreamStatus& s = item->status();
            if (statePriority(s.state) > best) {
                best = statePriority(s.state);
                combined.state = s.state;
            }
            if (combined.error.isEmpty() && !s.error.isEmpty()) {
                combined.error = QStringLiteral("%1: %2").arg(item->name(), s.error);
            }
            combined.liveMs = std::max(combined.liveMs, s.liveMs);
            combined.bitrateKbps += s.bitrateKbps;
            combined.droppedFrames += s.droppedFrames;
            combined.frames = std::max(combined.frames, s.frames);
            combined.reconnects += s.reconnects;
            if (s.state == StreamState::Reconnecting &&
                (combined.retryInSec == 0 || s.retryInSec < combined.retryInSec)) {
                combined.retryInSec = s.retryInSec;
            }
            if (combined.encoder.isEmpty()) {
                combined.encoder = s.encoder;
            }
        }
    }
    m_status = combined;
    emit statusChanged();
}

void StreamingManager::fail(const QString& message)
{
    qCWarning(lcOutput).noquote() << "Streaming error:" << message;
    m_failedState = StreamState::Error;
    m_status.error = message;
    updateStatus();
    emit errorOccurred(message);
}

} // namespace fusion::streaming
