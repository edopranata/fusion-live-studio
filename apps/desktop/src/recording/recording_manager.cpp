#include "recording/recording_manager.h"

#include "core/logging.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStorageInfo>

#include <algorithm>

namespace fusion::recording {

using output::SinkState;

namespace {

// The path, or "<name> (n).ext" if a file of that name exists.
QString uniquePath(const QString& path)
{
    QString candidate = path;
    const QFileInfo info(path);
    for (int n = 2; QFileInfo::exists(candidate); ++n) {
        candidate = info.dir().filePath(QStringLiteral("%1 (%2).%3").arg(info.completeBaseName()).arg(n).arg(info.suffix()));
    }
    return candidate;
}

QString sanitized(QString name)
{
    static const QRegularExpression notAllowed(QStringLiteral(R"([\\/:*?"<>|\x00-\x1f])"));
    name = name.trimmed();
    name.replace(notAllowed, QStringLiteral("_"));
    return name;
}

} // namespace

QString recordingStateName(RecordingState state)
{
    switch (state) {
    case RecordingState::Idle:
        return QStringLiteral("idle");
    case RecordingState::Starting:
        return QStringLiteral("starting");
    case RecordingState::Recording:
        return QStringLiteral("recording");
    case RecordingState::Stopping:
        return QStringLiteral("stopping");
    case RecordingState::Error:
        return QStringLiteral("error");
    }
    return {};
}

RecordingManager::RecordingManager(application::ProjectManager& projectManager,
                                   output::OutputSinkFactory& sinkFactory,
                                   QString defaultDirectory, QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_sinkFactory(sinkFactory),
      m_defaultDirectory(std::move(defaultDirectory))
{
    m_statsTimer.setInterval(1000);
    connect(&m_statsTimer, &QTimer::timeout, this, &RecordingManager::updateStats);
    connect(&m_projectManager, &application::ProjectManager::projectChanged, this,
            &RecordingManager::onProjectChanged);
    onProjectChanged();
}

RecordingManager::~RecordingManager()
{
    shutdown(5000);
}

bool RecordingManager::isActive() const
{
    return m_status.state == RecordingState::Starting ||
           m_status.state == RecordingState::Recording ||
           m_status.state == RecordingState::Stopping;
}

void RecordingManager::setFreeSpaceProvider(std::function<std::uint64_t(const QString&)> provider)
{
    m_freeSpace = std::move(provider);
}

std::uint64_t RecordingManager::freeBytes(const QString& directory) const
{
    if (m_freeSpace) {
        return m_freeSpace(directory);
    }
    const QStorageInfo storage(directory);
    return storage.isValid() ? static_cast<std::uint64_t>(storage.bytesAvailable()) : 0;
}

QString RecordingManager::recordingDirectory() const
{
    const auto& project = m_projectManager.currentProject();
    const QString configured = project ? project->outputs.recording.directory.trimmed() : QString();
    return configured.isEmpty() ? m_defaultDirectory : configured;
}

QString RecordingManager::fileNameFor(const QString& projectName, const QDateTime& time,
                                      application::RecordingFormat format)
{
    static const QRegularExpression notAllowed(QStringLiteral(R"([\\/:*?"<>|\x00-\x1f])"));
    QString base = projectName.trimmed();
    base.replace(notAllowed, QStringLiteral("_"));
    if (base.isEmpty()) {
        base = QStringLiteral("Recording");
    }
    return QStringLiteral("%1 %2.%3")
        .arg(base, time.toString(QStringLiteral("yyyy-MM-dd HH-mm-ss")),
             application::recordingExtension(format));
}

QString RecordingManager::snapshotPath(const QDateTime& time) const
{
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        return {};
    }
    QString base = sanitized(project->settings.name);
    if (base.isEmpty()) {
        base = QStringLiteral("Snapshot");
    }
    return uniquePath(QDir(recordingDirectory())
                          .filePath(QStringLiteral("%1 Program %2.png")
                                        .arg(base, time.toString(QStringLiteral("yyyy-MM-dd HH-mm-ss")))));
}

void RecordingManager::onProjectChanged()
{
    const auto& project = m_projectManager.currentProject();
    const QUuid id = project ? project->id : QUuid();
    if (id == m_projectId) {
        return;
    }
    m_projectId = id;
    if (isActive()) {
        qCInfo(lcOutput) << "Project changed: stopping the recording";
        stop();
    }
}

void RecordingManager::start()
{
    if (isActive()) {
        return;
    }
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        fail(tr("Open a project before recording."));
        return;
    }
    const application::RecordingSettings& settings = project->outputs.recording;
    const QString directory = recordingDirectory();
    if (directory.isEmpty() || !QDir().mkpath(directory)) {
        fail(tr("Cannot create the recording folder \"%1\".").arg(directory));
        return;
    }
    const std::uint64_t free = freeBytes(directory);
    if (free < kMinFreeBytesToStart) {
        fail(tr("Not enough free disk space in \"%1\" (%2 MB free; at least 1 GB is needed).")
                 .arg(directory)
                 .arg(free / (1024 * 1024)));
        return;
    }
    const QString basePath = QDir(directory).filePath(
        fileNameFor(project->settings.name, QDateTime::currentDateTime(), settings.format));
    const QString path = uniquePath(basePath);

    output::OutputConfig config;
    config.name = QStringLiteral("recording");
    config.video = project->settings.video;
    config.audioSampleRate = project->settings.audioSampleRate;
    config.encoder = settings.encoder;
    config.videoBitrateKbps = settings.videoBitrateKbps;
    config.audioBitrateKbps = settings.audioBitrateKbps;
    config.keyframeIntervalSec = 2;
    config.container = settings.format == application::RecordingFormat::Mp4
                           ? output::Container::Mp4
                           : output::Container::Matroska;
    config.target = path;
    config.displayTarget = path;
    if (settings.audioBus != application::AudioBus::Master) {
        config.audioSourceId = application::audioBusHubId(settings.audioBus);
    }

    m_status = {};
    m_status.filePath = path;
    m_status.freeBytes = free;
    setState(RecordingState::Starting);
    qCInfo(lcOutput).noquote() << "Starting recording to" << path;

    releaseSink();
    m_sink = m_sinkFactory.create();
    m_programDone = false;
    m_convertToMp4 = settings.convertToMp4 && settings.format == application::RecordingFormat::Mkv;
    connect(m_sink.get(), &output::OutputSink::stateChanged, this, &RecordingManager::onSinkState);
    m_statsTimer.start();
    m_sink->start(config);
    startIso(*project, config, basePath);
}

void RecordingManager::startIso(const application::Project& project,
                                const output::OutputConfig& programConfig, const QString& basePath)
{
    m_iso.clear();
    const QFileInfo base(basePath);
    for (const application::InputDefinition& input : project.inputs) {
        if (!application::recordsIso(input)) {
            continue;
        }
        IsoRecording iso;
        iso.inputId = input.id;
        iso.inputName = input.name;
        iso.path = uniquePath(base.dir().filePath(
            QStringLiteral("%1 - %2.%3").arg(base.completeBaseName(), sanitized(input.name), base.suffix())));
        output::OutputConfig config = programConfig;
        config.name = QStringLiteral("ISO %1").arg(input.name);
        config.target = iso.path;
        config.displayTarget = iso.path;
        config.videoSourceId = input.id;
        config.audioSourceId = application::hasAudio(input) ? input.id : QUuid();
        iso.sink = m_sinkFactory.create();
        const QUuid id = input.id;
        connect(iso.sink.get(), &output::OutputSink::stateChanged, this,
                [this, id](SinkState state) { onIsoState(id, state); });
        qCInfo(lcOutput).noquote() << "Starting ISO recording of" << input.name << "to" << iso.path;
        m_status.isoFiles << iso.path;
        output::OutputSink* sink = iso.sink.get();
        m_iso.push_back(std::move(iso));
        sink->start(config);
    }
    m_status.isoActive = static_cast<int>(m_iso.size());
}

void RecordingManager::onIsoState(const QUuid& inputId, SinkState state)
{
    const auto it = std::find_if(m_iso.begin(), m_iso.end(),
                                 [&inputId](const IsoRecording& iso) { return iso.inputId == inputId; });
    if (it == m_iso.end()) {
        return;
    }
    if (state == SinkState::Failed) {
        const QString message = tr("ISO recording of \"%1\" failed: %2").arg(it->inputName, it->sink->lastError());
        qCWarning(lcOutput).noquote() << message;
        m_status.isoFiles.removeAll(it->path);
        emit errorOccurred(message);
    } else if (state == SinkState::Stopped) {
        qCInfo(lcOutput).noquote() << "ISO recording finished:" << it->path;
    } else {
        return;
    }
    disconnect(it->sink.get(), nullptr, this, nullptr);
    it->sink.release()->deleteLater();
    m_iso.erase(it);
    m_status.isoActive = static_cast<int>(m_iso.size());
    finishIfDone();
    emit statusChanged();
}

void RecordingManager::stopIso()
{
    for (IsoRecording& iso : m_iso) {
        if (iso.sink->state() == SinkState::Starting || iso.sink->state() == SinkState::Running) {
            iso.sink->stop();
        }
    }
}

void RecordingManager::finishIfDone()
{
    if (!m_programDone || !m_iso.empty() || m_status.state != RecordingState::Stopping) {
        return;
    }
    const QString path = m_status.filePath;
    qCInfo(lcOutput).noquote() << "Recording finished:" << path;
    setState(RecordingState::Idle);
    emit recordingFinished(path);
    if (m_convertToMp4) {
        convert(path);
        for (const QString& iso : m_status.isoFiles) {
            convert(iso);
        }
    }
}

void RecordingManager::convert(const QString& path)
{
    if (!m_remuxer || !QFileInfo(path).isFile()) {
        return;
    }
    const QFileInfo info(path);
    const QString mp4 = uniquePath(info.dir().filePath(info.completeBaseName() + QStringLiteral(".mp4")));
    ++m_status.converting;
    emit statusChanged();
    qCInfo(lcOutput).noquote() << "Converting" << path << "to MP4";
    m_remuxer->remux({path}, mp4, output::Container::Mp4, this, [this, mp4](core::Result<void> result) {
        m_status.converting = std::max(0, m_status.converting - 1);
        if (result) {
            qCInfo(lcOutput).noquote() << "MP4 written:" << mp4;
            emit conversionFinished(mp4);
        } else {
            emit errorOccurred(tr("The recording could not be converted to MP4: %1").arg(result.error().userMessage()));
        }
        emit statusChanged();
    });
}

void RecordingManager::onSinkState(SinkState state)
{
    switch (state) {
    case SinkState::Running:
        m_clock.start();
        qCInfo(lcOutput) << "Recording";
        setState(RecordingState::Recording);
        break;
    case SinkState::Failed: {
        const QString error = m_sink ? m_sink->lastError() : QString();
        fail(error.isEmpty() ? tr("The recording failed.") : error);
        break;
    }
    case SinkState::Stopped:
        updateStats();
        releaseSink();
        m_statsTimer.stop();
        m_programDone = true;
        if (m_status.state != RecordingState::Stopping) {
            setState(RecordingState::Stopping); // stopped by itself; ISO recordings follow
            stopIso();
        }
        finishIfDone();
        break;
    case SinkState::Starting:
    case SinkState::Stopping:
        break;
    }
}

void RecordingManager::stop()
{
    if (m_sink && (m_sink->state() == SinkState::Starting || m_sink->state() == SinkState::Running)) {
        setState(RecordingState::Stopping);
        m_sink->stop();
        stopIso();
        return;
    }
    if (m_status.state == RecordingState::Starting) {
        releaseSink();
        m_statsTimer.stop();
        setState(RecordingState::Idle);
    }
}

void RecordingManager::shutdown(int timeoutMs)
{
    if (m_sink) {
        disconnect(m_sink.get(), nullptr, this, nullptr);
        m_sink->stopBlocking(timeoutMs);
        m_sink.reset();
        qCInfo(lcOutput).noquote() << "Recording finished at exit:" << m_status.filePath;
    }
    for (IsoRecording& iso : m_iso) {
        disconnect(iso.sink.get(), nullptr, this, nullptr);
        iso.sink->stopBlocking(timeoutMs);
        qCInfo(lcOutput).noquote() << "ISO recording finished at exit:" << iso.path;
    }
    m_iso.clear();
    m_status.isoActive = 0;
    m_statsTimer.stop();
    m_status.state = RecordingState::Idle;
}

void RecordingManager::releaseSink()
{
    if (m_sink) {
        disconnect(m_sink.get(), nullptr, this, nullptr);
        m_sink.release()->deleteLater();
    }
}

void RecordingManager::updateStats()
{
    if (m_sink) {
        const output::SinkStats stats = m_sink->stats();
        m_status.droppedFrames = stats.droppedFrames;
        for (const IsoRecording& iso : m_iso) {
            m_status.droppedFrames += iso.sink->stats().droppedFrames;
        }
        m_status.encoder = stats.videoEncoder;
    }
    if (!m_status.filePath.isEmpty()) {
        m_status.fileBytes = static_cast<std::uint64_t>(std::max<qint64>(0, QFileInfo(m_status.filePath).size()));
    }
    if (m_status.state == RecordingState::Recording) {
        m_status.durationMs = m_clock.elapsed();
        m_status.freeBytes = freeBytes(QFileInfo(m_status.filePath).absolutePath());
        if (m_status.freeBytes < kMinFreeBytesWhileRecording) {
            const QString message = tr("The disk is almost full; the recording was stopped.");
            qCWarning(lcOutput) << "Disk almost full; stopping the recording";
            emit errorOccurred(message);
            m_status.error = message;
            setState(RecordingState::Stopping, message);
            m_sink->stop();
            stopIso();
            return;
        }
    }
    emit statusChanged();
}

void RecordingManager::setState(RecordingState state, const QString& error)
{
    m_status.state = state;
    m_status.error = error;
    emit statusChanged();
}

void RecordingManager::fail(const QString& message)
{
    qCWarning(lcOutput).noquote() << "Recording error:" << message;
    stopIso(); // ISO files are still finished properly
    releaseSink();
    m_statsTimer.stop();
    setState(RecordingState::Error, message);
    emit errorOccurred(message);
}

} // namespace fusion::recording
