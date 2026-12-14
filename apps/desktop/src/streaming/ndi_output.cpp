#include "streaming/ndi_output.h"

#include "core/logging.h"

namespace fusion::streaming {

QString ndiOutputStateName(NdiOutputState state)
{
    switch (state) {
    case NdiOutputState::Off:
        return QStringLiteral("off");
    case NdiOutputState::Starting:
        return QStringLiteral("starting");
    case NdiOutputState::On:
        return QStringLiteral("on");
    case NdiOutputState::Error:
        return QStringLiteral("error");
    }
    return QStringLiteral("off");
}

std::optional<QString> normalizedNdiName(const QString& name)
{
    const QString trimmed = name.simplified();
    if (trimmed.isEmpty() || trimmed.size() > kMaxNdiNameLength) {
        return std::nullopt;
    }
    return trimmed;
}

NdiOutput::NdiOutput(application::ProjectManager& projectManager, output::OutputSinkFactory& sinkFactory,
                     QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_sinkFactory(sinkFactory)
{
    connect(&m_projectManager, &application::ProjectManager::projectChanged, this,
            &NdiOutput::onProjectChanged);
    onProjectChanged();
}

NdiOutput::~NdiOutput()
{
    shutdown(3000);
}

void NdiOutput::start(const QString& name)
{
    const std::optional<QString> normalized = normalizedNdiName(name);
    if (!normalized) {
        const QString message = tr("Enter an NDI name of 1 to %1 characters.").arg(kMaxNdiNameLength);
        setState(NdiOutputState::Error, message);
        emit errorOccurred(message);
        return;
    }
    if (!m_projectManager.currentProject()) {
        const QString message = tr("Open a project first.");
        setState(NdiOutputState::Error, message);
        emit errorOccurred(message);
        return;
    }
    if (isActive() && *normalized == m_name) {
        return;
    }
    m_name = *normalized;
    startSink();
}

void NdiOutput::stop()
{
    if (m_sink) {
        qCInfo(lcOutput).noquote() << "Stopping NDI output" << m_name;
        disconnect(m_sink.get(), nullptr, this, nullptr);
        m_sink->stop(); // finishes on its own; deleted with the next start or later
        releaseSink();
    }
    setState(NdiOutputState::Off);
}

void NdiOutput::shutdown(int timeoutMs)
{
    if (m_sink) {
        disconnect(m_sink.get(), nullptr, this, nullptr);
        m_sink->stopBlocking(timeoutMs);
        m_sink.reset();
    }
    m_state = NdiOutputState::Off;
}

void NdiOutput::onProjectChanged()
{
    const auto& project = m_projectManager.currentProject();
    const QUuid id = project ? project->id : QUuid();
    if (id != m_projectId) {
        m_projectId = id;
        if (isActive()) {
            qCInfo(lcOutput) << "Project changed: stopping the NDI output";
            stop();
        }
        return;
    }
    // Same project: follow a change of its video format.
    if (project && isActive() && project->settings.video != m_format) {
        qCInfo(lcOutput) << "Video format changed: restarting the NDI output";
        startSink();
    }
}

void NdiOutput::startSink()
{
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        return;
    }
    if (m_sink) {
        disconnect(m_sink.get(), nullptr, this, nullptr);
        m_sink->stop();
        releaseSink();
    }
    m_format = project->settings.video;
    output::OutputConfig config;
    config.name = QStringLiteral("NDI");
    config.video = project->settings.video;
    config.audioSampleRate = project->settings.audioSampleRate;
    config.container = output::Container::Ndi;
    config.target = m_name;
    config.displayTarget = QStringLiteral("NDI \"%1\"").arg(m_name);

    m_sink = m_sinkFactory.create();
    connect(m_sink.get(), &output::OutputSink::stateChanged, this, &NdiOutput::onSinkState);
    setState(NdiOutputState::Starting);
    qCInfo(lcOutput).noquote() << "Starting NDI output" << m_name;
    m_sink->start(config);
}

void NdiOutput::onSinkState(output::SinkState state)
{
    switch (state) {
    case output::SinkState::Running:
        if (m_state != NdiOutputState::On) {
            qCInfo(lcOutput).noquote() << "NDI output" << m_name << "is on";
        }
        setState(NdiOutputState::On);
        return;
    case output::SinkState::Failed:
    case output::SinkState::Stopped: {
        const QString message = m_sink && !m_sink->lastError().isEmpty()
                                    ? tr("NDI output stopped: %1").arg(m_sink->lastError())
                                    : tr("NDI output stopped.");
        qCWarning(lcOutput).noquote() << message;
        releaseSink();
        setState(NdiOutputState::Error, message);
        emit errorOccurred(message);
        return;
    }
    case output::SinkState::Starting:
    case output::SinkState::Stopping:
        return;
    }
}

void NdiOutput::releaseSink()
{
    if (m_sink) {
        disconnect(m_sink.get(), nullptr, this, nullptr);
        // May be inside the sink's signal: delete later.
        m_sink.release()->deleteLater();
    }
}

void NdiOutput::setState(NdiOutputState state, const QString& error)
{
    if (state == m_state && error == m_error) {
        return;
    }
    m_state = state;
    m_error = error;
    emit stateChanged();
}

} // namespace fusion::streaming
