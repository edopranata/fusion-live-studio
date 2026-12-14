#include "replay/replay_manager.h"

#include "core/logging.h"
#include "core/resource_monitor.h"
#include "inputs/input_source.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

#include <algorithm>

namespace fusion::replay {

using output::SinkState;

namespace {

constexpr qint64 kNsPerMs = 1000000;
constexpr qint64 kMinReplayNs = 500 * kNsPerMs;

} // namespace

QString bufferStateName(BufferState state)
{
    switch (state) {
    case BufferState::Off:
        return QStringLiteral("off");
    case BufferState::Starting:
        return QStringLiteral("starting");
    case BufferState::Buffering:
        return QStringLiteral("buffering");
    case BufferState::Error:
        return QStringLiteral("error");
    }
    return {};
}

ReplayManager::ReplayManager(application::ProjectManager& projectManager,
                             inputs::InputManager& inputManager,
                             output::OutputSinkFactory& sinkFactory, output::Remuxer& remuxer,
                             QString workDirectory, QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_inputManager(inputManager),
      m_sinkFactory(sinkFactory), m_remuxer(remuxer), m_workDirectory(std::move(workDirectory))
{
    connect(&m_projectManager, &application::ProjectManager::projectChanged, this, &ReplayManager::reconcile);
    connect(&m_projectManager, &application::ProjectManager::inputsChanged, this, &ReplayManager::reconcile);
    connect(&m_projectManager, &application::ProjectManager::outputsChanged, this, &ReplayManager::reconcile);
    connect(&m_inputManager, &inputs::InputManager::sourceReplaced, this, [this](const QUuid& id) {
        if (id != m_replayInputId || m_currentEvent == 0) {
            return;
        }
        const auto it = std::find_if(m_events.begin(), m_events.end(),
                                     [this](const ReplayEvent& e) { return e.number == m_currentEvent; });
        if (it != m_events.end()) {
            loadIntoInput(*it);
        }
    });
    reconcile();
}

ReplayManager::~ReplayManager()
{
    shutdown();
}

QString ReplayManager::bufferDirectory() const
{
    return QDir(m_workDirectory).filePath(QStringLiteral("buffer"));
}

QString ReplayManager::eventDirectory() const
{
    return QDir(m_workDirectory).filePath(QStringLiteral("clips"));
}

qint64 ReplayManager::now() const
{
    return m_sink ? m_sink->runningTimeNs() : -1;
}

std::uint64_t ReplayManager::droppedFrames() const
{
    return m_sink ? m_sink->stats().droppedFrames : 0;
}

double ReplayManager::bufferedSeconds() const
{
    const qint64 current = now();
    if (m_segments.empty() || current < 0) {
        return 0.0;
    }
    return std::max<double>(0.0, static_cast<double>(current - m_segments.front().startNs) / 1e9);
}

double ReplayManager::secondsSinceMarkIn() const
{
    const qint64 current = now();
    if (!m_markIn || current < 0) {
        return -1.0;
    }
    return static_cast<double>(current - *m_markIn) / 1e9;
}

void ReplayManager::reconcile()
{
    const auto& project = m_projectManager.currentProject();
    const application::InputDefinition* replayInput = nullptr;
    if (project) {
        for (const application::InputDefinition& input : project->inputs) {
            if (input.type == application::InputType::Replay && input.enabled) {
                replayInput = &input;
                break;
            }
        }
    }
    const QUuid projectId = project ? project->id : QUuid();
    const QUuid inputId = replayInput ? replayInput->id : QUuid();
    const int bufferSeconds = replayInput ? application::replayBufferSeconds(*replayInput) : 0;

    const bool sameTarget = projectId == m_projectId && inputId == m_replayInputId;
    if (sameTarget && bufferSeconds == m_bufferSeconds && (m_sink || !replayInput)) {
        return;
    }
    stopBuffer();
    if (!sameTarget) {
        m_markIn.reset();
        clearEvents();
        emit markChanged();
    }
    m_projectId = projectId;
    m_replayInputId = inputId;
    m_bufferSeconds = bufferSeconds;
    if (project && replayInput) {
        startBuffer(*project, *replayInput);
    } else {
        setState(BufferState::Off);
    }
}

void ReplayManager::startBuffer(const application::Project& project,
                                const application::InputDefinition& input)
{
    QDir buffer(bufferDirectory());
    buffer.removeRecursively();
    if (!QDir().mkpath(buffer.path()) || !QDir().mkpath(eventDirectory())) {
        const QString message = tr("Cannot create the replay folder \"%1\".").arg(m_workDirectory);
        setState(BufferState::Error, message);
        emit errorOccurred(message);
        return;
    }
    m_segments.clear();
    m_maxSegments = (m_bufferSeconds + kSegmentSeconds - 1) / kSegmentSeconds + 1;

    output::OutputConfig config;
    config.name = QStringLiteral("replay buffer");
    config.video = project.settings.video;
    config.audioSampleRate = project.settings.audioSampleRate;
    config.encoder = project.outputs.recording.encoder;
    config.videoBitrateKbps = project.outputs.recording.videoBitrateKbps;
    config.audioBitrateKbps = project.outputs.recording.audioBitrateKbps;
    config.keyframeIntervalSec = 1; // replays can start on any second
    config.container = output::Container::SegmentedTs;
    config.target = buffer.filePath(QStringLiteral("replay-%05d.ts"));
    config.displayTarget = config.target;
    config.segmentSeconds = kSegmentSeconds;
    config.maxSegments = m_maxSegments + 1; // one more on disk while it is being read

    qCInfo(lcOutput).noquote() << "Replay buffer for" << input.name << "(" << m_bufferSeconds << "s) in"
                               << buffer.path();
    m_sink = m_sinkFactory.create();
    connect(m_sink.get(), &output::OutputSink::stateChanged, this, &ReplayManager::onSinkState);
    connect(m_sink.get(), &output::OutputSink::segmentOpened, this, &ReplayManager::onSegmentOpened);
    setState(BufferState::Starting);
    m_sink->start(config);
}

void ReplayManager::stopBuffer()
{
    if (m_sink) {
        disconnect(m_sink.get(), nullptr, this, nullptr);
        m_sink->stopBlocking(1000);
        m_sink.reset();
    }
    m_segments.clear();
}

void ReplayManager::onSinkState(SinkState state)
{
    switch (state) {
    case SinkState::Running:
        setState(BufferState::Buffering);
        break;
    case SinkState::Failed: {
        const QString message = tr("The replay buffer stopped: %1").arg(m_sink ? m_sink->lastError() : QString());
        qCWarning(lcOutput).noquote() << message;
        if (m_sink) {
            disconnect(m_sink.get(), nullptr, this, nullptr);
            m_sink.release()->deleteLater();
        }
        m_segments.clear();
        setState(BufferState::Error, message);
        emit errorOccurred(message);
        break;
    }
    case SinkState::Stopped:
    case SinkState::Starting:
    case SinkState::Stopping:
        break;
    }
}

void ReplayManager::onSegmentOpened(const QString& path, qint64 startNs)
{
    m_segments.push_back({path, startNs});
    while (static_cast<int>(m_segments.size()) > m_maxSegments) {
        m_segments.pop_front();
    }
}

void ReplayManager::markIn()
{
    if (m_state != BufferState::Buffering) {
        emit errorOccurred(tr("The replay buffer is not running."));
        return;
    }
    m_markIn = now();
    emit markChanged();
}

void ReplayManager::markOut()
{
    if (!m_markIn) {
        emit errorOccurred(tr("Mark IN first."));
        return;
    }
    const qint64 in = *m_markIn;
    m_markIn.reset();
    emit markChanged();
    cut(in, now());
}

void ReplayManager::instantReplay()
{
    const auto& project = m_projectManager.currentProject();
    int seconds = application::kDefaultReplaySeconds;
    if (project) {
        for (const application::InputDefinition& input : project->inputs) {
            if (input.id == m_replayInputId) {
                seconds = application::replaySeconds(input);
            }
        }
    }
    const qint64 out = now();
    cut(out - static_cast<qint64>(seconds) * 1000 * kNsPerMs, out);
}

void ReplayManager::cut(qint64 inNs, qint64 outNs)
{
    if (m_state != BufferState::Buffering || m_segments.empty() || outNs < 0) {
        emit errorOccurred(tr("The replay buffer is not running."));
        return;
    }
    if (m_cutting) {
        emit errorOccurred(tr("A replay is still being prepared."));
        return;
    }
    inNs = std::max(inNs, m_segments.front().startNs);
    if (outNs - inNs < kMinReplayNs) {
        emit errorOccurred(tr("The replay is too short."));
        return;
    }
    m_cutting = true;
    emit eventsChanged();
    QTimer::singleShot(m_settleMs, this, [this, inNs, outNs]() { finishCut(inNs, outNs); });
}

void ReplayManager::finishCut(qint64 inNs, qint64 outNs)
{
    QStringList parts;
    qint64 firstStart = -1;
    for (std::size_t i = 0; i < m_segments.size(); ++i) {
        const Segment& segment = m_segments[i];
        const bool last = i + 1 == m_segments.size();
        const bool overlaps = segment.startNs < outNs && (last || m_segments[i + 1].startNs > inNs);
        if (overlaps && QFileInfo::exists(segment.path)) {
            if (firstStart < 0) {
                firstStart = segment.startNs;
            }
            parts << segment.path;
        }
    }
    if (parts.isEmpty()) {
        m_cutting = false;
        emit eventsChanged();
        emit errorOccurred(tr("The marked replay is no longer in the buffer."));
        return;
    }

    const int number = m_nextEvent++;
    const QString path = QDir(eventDirectory()).filePath(QStringLiteral("replay-%1.mkv").arg(number));
    const QUuid projectId = m_projectId;
    ReplayEvent event;
    event.number = number;
    event.path = path;
    event.startMs = (inNs - firstStart) / kNsPerMs;
    event.endMs = (outNs - firstStart) / kNsPerMs;
    event.createdAt = QDateTime::currentDateTime();
    qCInfo(lcOutput).noquote() << "Cutting replay" << number << "from" << parts.size() << "segments,"
                               << event.durationMs() << "ms";
    m_remuxer.remux(parts, path, output::Container::Matroska, this,
                    [this, event, projectId](core::Result<void> result) {
                        if (projectId != m_projectId) {
                            QFile::remove(event.path); // the project was closed meanwhile
                            return;
                        }
                        m_cutting = false;
                        if (!result) {
                            emit eventsChanged();
                            emit errorOccurred(tr("The replay could not be prepared: %1")
                                                   .arg(result.error().userMessage()));
                            return;
                        }
                        m_events.push_back(event);
                        while (static_cast<int>(m_events.size()) > kMaxEvents) {
                            QFile::remove(m_events.front().path);
                            m_events.erase(m_events.begin());
                        }
                        loadIntoInput(event);
                        emit eventsChanged();
                    });
}

void ReplayManager::loadEvent(int number)
{
    const auto it = std::find_if(m_events.begin(), m_events.end(),
                                 [number](const ReplayEvent& e) { return e.number == number; });
    if (it == m_events.end()) {
        return;
    }
    loadIntoInput(*it);
    emit eventsChanged();
}

void ReplayManager::loadIntoInput(const ReplayEvent& event)
{
    m_currentEvent = event.number;
    if (inputs::InputSource* source = m_inputManager.source(m_replayInputId)) {
        source->loadReplay({event.path, event.startMs, event.endMs, m_speed});
    }
}

void ReplayManager::setSpeed(double speed)
{
    speed = std::clamp(speed, 0.1, 1.0);
    if (qFuzzyCompare(speed, m_speed)) {
        return;
    }
    m_speed = speed;
    if (inputs::InputSource* source = m_inputManager.source(m_replayInputId)) {
        source->setPlaybackRate(speed);
    }
    emit speedChanged();
}

void ReplayManager::clearEvents()
{
    for (const ReplayEvent& event : m_events) {
        QFile::remove(event.path);
    }
    const bool had = !m_events.empty() || m_currentEvent != 0;
    m_events.clear();
    m_currentEvent = 0;
    m_nextEvent = 1;
    if (had) {
        emit eventsChanged();
    }
}

int ReplayManager::removeStaleWorkDirectories(const QString& root)
{
    int removed = 0;
    const QDir rootDir(root);
    const QStringList names = rootDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& name : names) {
        bool numeric = false;
        const qint64 pid = name.toLongLong(&numeric);
        if (!numeric || pid == QCoreApplication::applicationPid() || core::isProcessRunning(pid)) {
            continue;
        }
        if (QDir(rootDir.filePath(name)).removeRecursively()) {
            ++removed;
        } else {
            qCWarning(lcOutput).noquote() << "Cannot remove the old replay folder" << rootDir.filePath(name);
        }
    }
    return removed;
}

void ReplayManager::shutdown()
{
    stopBuffer();
    clearEvents();
    if (!m_workDirectory.isEmpty()) {
        QDir(m_workDirectory).removeRecursively();
    }
    m_state = BufferState::Off;
}

void ReplayManager::setState(BufferState state, const QString& error)
{
    if (state == m_state && error == m_error) {
        return;
    }
    m_state = state;
    m_error = error;
    emit stateChanged();
}

} // namespace fusion::replay
