#include "streaming/stream_connection.h"

#include "core/logging.h"

#include <QPointer>

#include <algorithm>

namespace fusion::streaming {

using output::SinkState;

namespace {

output::Container containerFor(application::StreamProtocol protocol)
{
    return protocol == application::StreamProtocol::Srt ? output::Container::MpegTs
                                                        : output::Container::Flv;
}

} // namespace

QString streamStateName(StreamState state)
{
    switch (state) {
    case StreamState::Offline:
        return QStringLiteral("offline");
    case StreamState::Connecting:
        return QStringLiteral("connecting");
    case StreamState::Live:
        return QStringLiteral("live");
    case StreamState::Reconnecting:
        return QStringLiteral("reconnecting");
    case StreamState::Stopping:
        return QStringLiteral("stopping");
    case StreamState::Error:
        return QStringLiteral("error");
    }
    return {};
}

StreamConnection::StreamConnection(application::ProjectManager& projectManager,
                                   output::OutputSinkFactory& sinkFactory,
                                   core::SecretStore& secrets, QUuid destinationId, QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_sinkFactory(sinkFactory),
      m_secrets(secrets), m_destinationId(destinationId)
{
    m_retryTimer.setSingleShot(true);
    m_retryTimer.setTimerType(Qt::PreciseTimer); // the countdown is shown in seconds
    connect(&m_retryTimer, &QTimer::timeout, this, [this]() {
        if (m_wanted && m_status.state == StreamState::Reconnecting) {
            qCInfo(lcOutput).noquote() << "Reconnecting stream" << name() << "attempt" << m_attempt;
            requestConnection();
        }
    });
    m_statsTimer.setInterval(1000);
    connect(&m_statsTimer, &QTimer::timeout, this, &StreamConnection::updateStats);
}

StreamConnection::~StreamConnection()
{
    shutdown(3000);
}

QString StreamConnection::name() const
{
    if (isMain()) {
        return tr("Main");
    }
    const auto& project = m_projectManager.currentProject();
    if (project) {
        for (const auto& destination : project->outputs.extraStreams) {
            if (destination.id == m_destinationId) {
                return destination.name;
            }
        }
    }
    return tr("Stream");
}

const application::StreamSettings* StreamConnection::settings() const
{
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        return nullptr;
    }
    if (isMain()) {
        return &project->outputs.stream;
    }
    for (const auto& destination : project->outputs.extraStreams) {
        if (destination.id == m_destinationId) {
            return &destination.settings;
        }
    }
    return nullptr;
}

QString StreamConnection::keyAccount() const
{
    const auto& project = m_projectManager.currentProject();
    return application::streamKeyAccount(project ? project->id : QUuid(), m_destinationId);
}

bool StreamConnection::isActive() const
{
    return m_status.state != StreamState::Offline && m_status.state != StreamState::Error;
}

int StreamConnection::retryDelaySec(int attempt)
{
    if (attempt <= 1) {
        return 2;
    }
    return std::min(30, 2 << std::min(attempt - 1, 4)); // 2, 4, 8, 16, 30, 30, ...
}

void StreamConnection::start()
{
    if (isActive()) {
        return;
    }
    const application::StreamSettings* current = settings();
    if (!current) {
        fail(m_projectManager.hasProject() ? tr("This stream destination no longer exists.")
                                           : tr("Open a project before streaming."));
        return;
    }
    if (current->serverUrl.trimmed().isEmpty()) {
        fail(tr("Set the stream server in Output Settings."));
        return;
    }
    if (auto valid = application::validateStreamSettings(*current); !valid) {
        fail(valid.error().userMessage());
        return;
    }
    m_wanted = true;
    m_everLive = false;
    m_attempt = 0;
    m_status = {};
    m_lastBytes = 0;
    setState(StreamState::Connecting);
    qCInfo(lcOutput).noquote() << "Starting stream" << name() << "to"
                               << application::redactedServerUrl(current->serverUrl);
    requestConnection();
}

void StreamConnection::requestConnection()
{
    if (!m_projectManager.hasProject()) {
        fail(tr("Open a project before streaming."));
        return;
    }
    const std::uint64_t request = ++m_keyRequest;
    QPointer<StreamConnection> self(this);
    m_secrets.readSecret(keyAccount(), [self, request](core::Result<QString> key) {
        if (!self || request != self->m_keyRequest || !self->m_wanted) {
            return;
        }
        if (!key) {
            self->fail(tr("Cannot read the stream key: %1").arg(key.error().userMessage()));
            return;
        }
        self->connectSink(key.value());
    });
}

void StreamConnection::connectSink(const QString& key)
{
    const auto& project = m_projectManager.currentProject();
    const application::StreamSettings* current = settings();
    if (!project || !current) {
        fail(tr("This stream destination no longer exists."));
        return;
    }
    if (key.isEmpty()) {
        qCWarning(lcOutput).noquote() << "No stream key is set for" << name()
                                      << "; streaming to the server URL as is";
    }
    output::OutputConfig config;
    config.name = isMain() ? QStringLiteral("stream") : QStringLiteral("stream ") + name();
    config.video = project->settings.video;
    config.audioSampleRate = project->settings.audioSampleRate;
    config.encoder = current->encoder;
    config.videoBitrateKbps = current->videoBitrateKbps;
    config.audioBitrateKbps = current->audioBitrateKbps;
    config.keyframeIntervalSec = current->keyframeIntervalSec;
    config.container = containerFor(current->protocol);
    config.target = application::streamTargetUrl(*current, key);
    config.displayTarget = application::redactedServerUrl(current->serverUrl);
    if (current->audioBus != application::AudioBus::Master) {
        config.audioSourceId = application::audioBusHubId(current->audioBus);
    }

    releaseSink();
    m_sink = m_sinkFactory.create();
    connect(m_sink.get(), &output::OutputSink::stateChanged, this, &StreamConnection::onSinkState);
    m_lastBytes = 0;
    m_statsClock.start();
    m_statsTimer.start();
    m_sink->start(config);
}

void StreamConnection::onSinkState(SinkState state)
{
    switch (state) {
    case SinkState::Running:
        if (!m_everLive) {
            m_everLive = true;
            m_liveClock.start();
            qCInfo(lcOutput).noquote() << "Stream" << name() << "is live";
        } else {
            qCInfo(lcOutput).noquote() << "Stream" << name() << "reconnected";
        }
        m_attempt = 0;
        m_status.retryInSec = 0;
        setState(StreamState::Live);
        break;
    case SinkState::Failed: {
        const QString error = m_sink ? m_sink->lastError() : QString();
        if (m_status.state == StreamState::Stopping) {
            qCWarning(lcOutput).noquote() << "Stream" << name() << "failed while stopping:" << error;
            releaseSink();
            m_statsTimer.stop();
            setState(StreamState::Offline);
            break;
        }
        qCWarning(lcOutput).noquote() << "Stream" << name() << "output failed:" << error;
        if (m_wanted && m_everLive) {
            scheduleReconnect(error);
        } else if (m_wanted) {
            fail(error.isEmpty() ? tr("The stream could not start.") : error);
        }
        break;
    }
    case SinkState::Stopped:
        if (m_status.state == StreamState::Stopping) {
            releaseSink();
            m_statsTimer.stop();
            qCInfo(lcOutput).noquote() << "Stream" << name() << "stopped";
            setState(StreamState::Offline);
        }
        break;
    case SinkState::Starting:
    case SinkState::Stopping:
        break;
    }
}

void StreamConnection::scheduleReconnect(const QString& cause)
{
    releaseSink();
    ++m_attempt;
    ++m_status.reconnects;
    const int delay = retryDelaySec(m_attempt);
    m_status.retryInSec = delay;
    m_status.bitrateKbps = 0.0;
    qCInfo(lcOutput).noquote() << "Stream" << name() << "lost its connection; retrying in" << delay << "s";
    m_retryTimer.start(delay * 1000);
    setState(StreamState::Reconnecting, cause);
}

void StreamConnection::stop()
{
    m_wanted = false;
    m_retryTimer.stop();
    ++m_keyRequest; // ignore a pending key read
    if (m_sink && (m_sink->state() == SinkState::Starting || m_sink->state() == SinkState::Running)) {
        setState(StreamState::Stopping);
        m_sink->stop();
        return;
    }
    releaseSink();
    m_statsTimer.stop();
    if (m_status.state != StreamState::Offline) {
        setState(StreamState::Offline);
    }
}

void StreamConnection::shutdown(int timeoutMs)
{
    m_wanted = false;
    m_retryTimer.stop();
    ++m_keyRequest;
    if (m_sink) {
        disconnect(m_sink.get(), nullptr, this, nullptr);
        m_sink->stopBlocking(timeoutMs);
        m_sink.reset();
    }
    m_statsTimer.stop();
    m_status.state = StreamState::Offline;
}

void StreamConnection::releaseSink()
{
    if (m_sink) {
        disconnect(m_sink.get(), nullptr, this, nullptr);
        // May be inside the sink's signal: delete later.
        m_sink.release()->deleteLater();
    }
}

void StreamConnection::updateStats()
{
    if (m_sink) {
        const output::SinkStats stats = m_sink->stats();
        const double seconds = std::max(0.001, m_statsClock.restart() / 1000.0);
        const std::uint64_t bytes = stats.bytesWritten;
        m_status.bitrateKbps = bytes >= m_lastBytes ? (bytes - m_lastBytes) * 8.0 / 1000.0 / seconds
                                                    : 0.0;
        m_lastBytes = bytes;
        m_status.droppedFrames = stats.droppedFrames;
        m_status.frames = stats.videoFrames;
        m_status.encoder = stats.videoEncoder;
    }
    if (m_status.state == StreamState::Reconnecting) {
        m_status.retryInSec = std::max(0, (m_retryTimer.remainingTime() + 999) / 1000);
    }
    m_status.liveMs = m_everLive ? m_liveClock.elapsed() : 0;
    emit statusChanged();
}

void StreamConnection::setState(StreamState state, const QString& error)
{
    m_status.state = state;
    m_status.error = error;
    updateStats();
}

void StreamConnection::fail(const QString& message)
{
    qCWarning(lcOutput).noquote() << "Streaming error (" << name() << "):" << message;
    m_wanted = false;
    m_retryTimer.stop();
    releaseSink();
    m_statsTimer.stop();
    setState(StreamState::Error, message);
    emit errorOccurred(message);
}

} // namespace fusion::streaming
