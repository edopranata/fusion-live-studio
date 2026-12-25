#include "viewmodels/output_view_model.h"

#include "application/project_manager.h"
#include "core/logging.h"
#include "core/resource_monitor.h"
#include "recording/recording_manager.h"
#include "replay/replay_manager.h"
#include "streaming/streaming_manager.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QUrl>

#include <algorithm>

namespace fusion::ui {

using application::OutputSettings;
using recording::RecordingState;
using streaming::StreamState;

OutputViewModel::OutputViewModel(application::ProjectManager& projectManager,
                                 streaming::StreamingManager& streaming,
                                 recording::RecordingManager& recording,
                                 core::ResourceMonitor& resources, QString autoEncoderName, replay::ReplayManager* replay,
                                 QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_streaming(streaming),
      m_recording(recording), m_resources(resources), m_replay(replay),
      m_autoEncoder(std::move(autoEncoderName))
{
    connect(&m_streaming, &streaming::StreamingManager::statusChanged, this,
            &OutputViewModel::streamChanged);
    connect(&m_streaming, &streaming::StreamingManager::streamKeyChanged, this,
            &OutputViewModel::streamKeyChanged);
    connect(&m_streaming, &streaming::StreamingManager::errorOccurred, this,
            &OutputViewModel::setLastError);
    connect(&m_streaming, &streaming::StreamingManager::statusChanged, this,
            &OutputViewModel::destinationsChanged);
    connect(&m_streaming, &streaming::StreamingManager::destinationsChanged, this,
            &OutputViewModel::destinationsChanged);
    connect(&m_recording, &recording::RecordingManager::statusChanged, this,
            &OutputViewModel::recordChanged);
    connect(&m_recording, &recording::RecordingManager::errorOccurred, this,
            &OutputViewModel::setLastError);
    connect(&m_resources, &core::ResourceMonitor::usageChanged, this,
            &OutputViewModel::resourcesChanged);
    connect(&m_projectManager, &application::ProjectManager::outputsChanged, this,
            &OutputViewModel::settingsChanged);
    connect(&m_projectManager, &application::ProjectManager::inputsChanged, this,
            &OutputViewModel::settingsChanged);
    connect(&m_projectManager, &application::ProjectManager::projectChanged, this,
            &OutputViewModel::settingsChanged);
    m_dropTimer.setInterval(1000);
    connect(&m_dropTimer, &QTimer::timeout, this, &OutputViewModel::checkDrops);
    m_dropTimer.start();
}

void OutputViewModel::checkDrops()
{
    const bool wasDropping = m_drops.dropping();
    const bool changed = m_drops.update(
        {{tr("Recording"), m_recording.status().droppedFrames},
         {tr("Stream"), m_streaming.status().droppedFrames},
         {tr("Replay buffer"), m_replay ? m_replay->droppedFrames() : 0}},
        QDateTime::currentMSecsSinceEpoch());
    if (!changed) {
        return;
    }
    if (m_drops.dropping() && !wasDropping) {
        qCWarning(lcUi).noquote() << "Outputs lose frames, the encoders cannot keep up:"
                                  << m_drops.droppingOutputs().join(QStringLiteral(", "));
    } else if (!m_drops.dropping()) {
        qCInfo(lcUi) << "Outputs keep up again;" << m_drops.lostInEpisode() << "frames were lost";
    }
    emit droppingChanged();
}

QString OutputViewModel::droppingOutputs() const
{
    return m_drops.droppingOutputs().join(QStringLiteral(", "));
}

QString OutputViewModel::formatBytes(std::uint64_t bytes)
{
    constexpr double kKB = 1000.0;
    const auto value = static_cast<double>(bytes);
    if (value >= kKB * kKB * kKB) {
        return QStringLiteral("%1 GB").arg(value / (kKB * kKB * kKB), 0, 'f', 2);
    }
    if (value >= kKB * kKB) {
        return QStringLiteral("%1 MB").arg(value / (kKB * kKB), 0, 'f', value >= 100 * kKB * kKB ? 0 : 1);
    }
    return QStringLiteral("%1 KB").arg(static_cast<int>(value / kKB));
}

QString OutputViewModel::formatDuration(std::int64_t milliseconds)
{
    const std::int64_t total = std::max<std::int64_t>(0, milliseconds / 1000);
    return QStringLiteral("%1:%2:%3")
        .arg(total / 3600, 2, 10, QLatin1Char('0'))
        .arg((total / 60) % 60, 2, 10, QLatin1Char('0'))
        .arg(total % 60, 2, 10, QLatin1Char('0'));
}

// ---------------------------------------------------------------------------- Streaming

QString OutputViewModel::streamState() const
{
    return streaming::streamStateName(m_streaming.status().state);
}

bool OutputViewModel::streaming() const
{
    return m_streaming.isActive();
}

QString OutputViewModel::streamTime() const
{
    return formatDuration(m_streaming.status().liveMs);
}

double OutputViewModel::streamBitrateKbps() const
{
    return m_streaming.status().bitrateKbps;
}

int OutputViewModel::streamDroppedFrames() const
{
    return static_cast<int>(m_streaming.status().droppedFrames);
}

int OutputViewModel::streamReconnects() const
{
    return m_streaming.status().reconnects;
}

int OutputViewModel::streamRetryInSec() const
{
    return m_streaming.status().retryInSec;
}

QString OutputViewModel::streamError() const
{
    return m_streaming.status().error;
}

QString OutputViewModel::streamEncoder() const
{
    return m_streaming.status().encoder;
}

bool OutputViewModel::hasStreamKey() const
{
    return m_streaming.hasStreamKey();
}

bool OutputViewModel::streamKeysPersistent() const
{
    return m_streaming.keysArePersistent();
}

QVariantList OutputViewModel::destinations() const
{
    QVariantList list;
    for (const streaming::DestinationStatus& d : m_streaming.destinations()) {
        list.append(QVariantMap{
            {QStringLiteral("id"), d.id.isNull() ? QString() : d.id.toString(QUuid::WithoutBraces)},
            {QStringLiteral("name"), d.name},
            {QStringLiteral("isMain"), d.id.isNull()},
            {QStringLiteral("enabled"), d.enabled},
            {QStringLiteral("configured"), d.configured},
            {QStringLiteral("hasKey"), d.hasKey},
            {QStringLiteral("state"), streaming::streamStateName(d.status.state)},
            {QStringLiteral("time"), formatDuration(d.status.liveMs)},
            {QStringLiteral("bitrateKbps"), d.status.bitrateKbps},
            {QStringLiteral("droppedFrames"), static_cast<int>(d.status.droppedFrames)},
            {QStringLiteral("reconnects"), d.status.reconnects},
            {QStringLiteral("retryInSec"), d.status.retryInSec},
            {QStringLiteral("error"), d.status.error},
        });
    }
    return list;
}

int OutputViewModel::maxExtraStreams() const
{
    return application::kMaxExtraStreams;
}

// ---------------------------------------------------------------------------- Recording

QString OutputViewModel::recordState() const
{
    return recording::recordingStateName(m_recording.status().state);
}

bool OutputViewModel::recording() const
{
    return m_recording.isActive();
}

QString OutputViewModel::recordTime() const
{
    return formatDuration(m_recording.status().durationMs);
}

QString OutputViewModel::recordFileSize() const
{
    return formatBytes(m_recording.status().fileBytes);
}

QString OutputViewModel::recordFreeSpace() const
{
    return formatBytes(m_recording.status().freeBytes);
}

QString OutputViewModel::recordFile() const
{
    return m_recording.status().filePath;
}

QString OutputViewModel::recordError() const
{
    return m_recording.status().error;
}

int OutputViewModel::recordDroppedFrames() const
{
    return static_cast<int>(m_recording.status().droppedFrames);
}

int OutputViewModel::recordIsoCount() const
{
    return m_recording.status().isoActive;
}

bool OutputViewModel::recordConverting() const
{
    return m_recording.status().converting > 0;
}

// ---------------------------------------------------------------------------- Resources

double OutputViewModel::cpuPercent() const
{
    return m_resources.usage().cpuPercent;
}

double OutputViewModel::cpuSharePercent() const
{
    return m_resources.usage().cpuPercent / std::max(1, m_resources.usage().logicalCores);
}

int OutputViewModel::logicalCores() const
{
    return std::max(1, m_resources.usage().logicalCores);
}

double OutputViewModel::networkUploadMbps() const
{
    const auto& bits = m_resources.usage().uploadBitsPerSecond;
    return bits ? *bits / 1e6 : -1.0;
}

double OutputViewModel::networkDownloadMbps() const
{
    const auto& bits = m_resources.usage().downloadBitsPerSecond;
    return bits ? *bits / 1e6 : -1.0;
}

QString OutputViewModel::memoryText() const
{
    return formatBytes(m_resources.usage().residentBytes);
}

// ---------------------------------------------------------------------------- Settings

QString OutputViewModel::defaultRecordingDirectory() const
{
    return m_recording.defaultDirectory();
}

void OutputViewModel::setDefaultRecordingDirectory(const QString& directory)
{
    if (directory == m_recording.defaultDirectory()) {
        return;
    }
    m_recording.setDefaultDirectory(directory);
    emit defaultRecordingDirectoryChanged();
}

bool OutputViewModel::hasProject() const
{
    return m_projectManager.hasProject();
}

QVariantMap OutputViewModel::settings() const
{
    const auto& project = m_projectManager.currentProject();
    const OutputSettings outputs = project ? project->outputs : OutputSettings{};
    // Inputs that can be recorded to their own file, with their ISO choice.
    QVariantList isoInputs;
    if (project) {
        for (const application::InputDefinition& input : project->inputs) {
            if (application::canRecordIso(input)) {
                isoInputs.append(QVariantMap{
                    {QStringLiteral("id"), input.id.toString(QUuid::WithoutBraces)},
                    {QStringLiteral("name"), input.name},
                    {QStringLiteral("iso"), input.settings.value(QLatin1String(application::input_settings::kIsoRecord)).toBool(false)},
                });
            }
        }
    }
    QVariantList extraStreams;
    for (const application::StreamDestination& d : outputs.extraStreams) {
        extraStreams.append(QVariantMap{
            {QStringLiteral("id"), d.id.toString(QUuid::WithoutBraces)},
            {QStringLiteral("name"), d.name},
            {QStringLiteral("enabled"), d.enabled},
            {QStringLiteral("protocol"), application::streamProtocolName(d.settings.protocol)},
            {QStringLiteral("serverUrl"), d.settings.serverUrl},
            {QStringLiteral("videoKbps"), d.settings.videoBitrateKbps},
            {QStringLiteral("audioKbps"), d.settings.audioBitrateKbps},
            {QStringLiteral("encoder"), application::videoEncoderChoiceName(d.settings.encoder)},
            {QStringLiteral("keyframeSec"), d.settings.keyframeIntervalSec},
            {QStringLiteral("audioBus"), application::audioBusName(d.settings.audioBus)},
        });
    }
    return {
        {QStringLiteral("extraStreams"), extraStreams},
        {QStringLiteral("protocol"), application::streamProtocolName(outputs.stream.protocol)},
        {QStringLiteral("serverUrl"), outputs.stream.serverUrl},
        {QStringLiteral("streamVideoKbps"), outputs.stream.videoBitrateKbps},
        {QStringLiteral("streamAudioKbps"), outputs.stream.audioBitrateKbps},
        {QStringLiteral("streamEncoder"), application::videoEncoderChoiceName(outputs.stream.encoder)},
        {QStringLiteral("keyframeSec"), outputs.stream.keyframeIntervalSec},
        {QStringLiteral("streamAudioBus"), application::audioBusName(outputs.stream.audioBus)},
        {QStringLiteral("recordFormat"), application::recordingFormatName(outputs.recording.format)},
        {QStringLiteral("recordDirectory"), outputs.recording.directory},
        {QStringLiteral("recordVideoKbps"), outputs.recording.videoBitrateKbps},
        {QStringLiteral("recordAudioKbps"), outputs.recording.audioBitrateKbps},
        {QStringLiteral("recordEncoder"), application::videoEncoderChoiceName(outputs.recording.encoder)},
        {QStringLiteral("convertToMp4"), outputs.recording.convertToMp4},
        {QStringLiteral("recordAudioBus"), application::audioBusName(outputs.recording.audioBus)},
        {QStringLiteral("isoInputs"), isoInputs},
    };
}

bool OutputViewModel::saveSettings(const QVariantMap& values)
{
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        setLastError(tr("Open a project first."));
        return false;
    }
    OutputSettings outputs = project->outputs;
    const auto text = [&values](const char* key) { return values.value(QLatin1String(key)).toString(); };
    const auto number = [&values](const char* key, int fallback) {
        return values.value(QLatin1String(key), fallback).toInt();
    };
    const auto protocol = application::streamProtocolFromName(text("protocol"));
    const auto streamEncoder = application::videoEncoderChoiceFromName(text("streamEncoder"));
    const auto format = application::recordingFormatFromName(text("recordFormat"));
    const auto recordEncoder = application::videoEncoderChoiceFromName(text("recordEncoder"));
    if (!protocol || !streamEncoder || !format || !recordEncoder) {
        setLastError(tr("The output settings are incomplete."));
        return false;
    }
    outputs.stream.protocol = *protocol;
    outputs.stream.serverUrl = text("serverUrl").trimmed();
    outputs.stream.videoBitrateKbps = number("streamVideoKbps", outputs.stream.videoBitrateKbps);
    outputs.stream.audioBitrateKbps = number("streamAudioKbps", outputs.stream.audioBitrateKbps);
    outputs.stream.encoder = *streamEncoder;
    outputs.stream.keyframeIntervalSec = number("keyframeSec", outputs.stream.keyframeIntervalSec);
    outputs.recording.format = *format;
    outputs.recording.directory = text("recordDirectory").trimmed();
    outputs.recording.videoBitrateKbps = number("recordVideoKbps", outputs.recording.videoBitrateKbps);
    outputs.recording.audioBitrateKbps = number("recordAudioKbps", outputs.recording.audioBitrateKbps);
    outputs.recording.encoder = *recordEncoder;
    outputs.recording.convertToMp4 = values.value(QStringLiteral("convertToMp4"), outputs.recording.convertToMp4).toBool();
    // Missing or unknown bus names keep the current choice.
    if (const auto bus = application::audioBusFromName(text("streamAudioBus"))) {
        outputs.stream.audioBus = *bus;
    }
    if (const auto bus = application::audioBusFromName(text("recordAudioBus"))) {
        outputs.recording.audioBus = *bus;
    }

    // Additional destinations ("extraStreams": list of maps, same keys as settings()).
    if (values.contains(QStringLiteral("extraStreams"))) {
        std::vector<application::StreamDestination> extras;
        for (const QVariant& entry : values.value(QStringLiteral("extraStreams")).toList()) {
            const QVariantMap map = entry.toMap();
            const auto field = [&map](const char* key) { return map.value(QLatin1String(key)).toString(); };
            application::StreamDestination destination;
            destination.id = QUuid::fromString(field("id"));
            // Keep fields the map leaves out from the stored destination.
            for (const auto& stored : outputs.extraStreams) {
                if (stored.id == destination.id) {
                    destination = stored;
                }
            }
            destination.name = field("name").trimmed();
            destination.enabled = map.value(QStringLiteral("enabled"), destination.enabled).toBool();
            if (const auto p = application::streamProtocolFromName(field("protocol"))) {
                destination.settings.protocol = *p;
            }
            destination.settings.serverUrl = field("serverUrl").trimmed();
            destination.settings.videoBitrateKbps =
                map.value(QStringLiteral("videoKbps"), destination.settings.videoBitrateKbps).toInt();
            destination.settings.audioBitrateKbps =
                map.value(QStringLiteral("audioKbps"), destination.settings.audioBitrateKbps).toInt();
            if (const auto e = application::videoEncoderChoiceFromName(field("encoder"))) {
                destination.settings.encoder = *e;
            }
            destination.settings.keyframeIntervalSec =
                map.value(QStringLiteral("keyframeSec"), destination.settings.keyframeIntervalSec).toInt();
            if (const auto bus = application::audioBusFromName(field("audioBus"))) {
                destination.settings.audioBus = *bus;
            }
            extras.push_back(std::move(destination));
        }
        outputs.extraStreams = std::move(extras);
    }

    if (auto updated = m_projectManager.updateOutputSettings(outputs); !updated) {
        setLastError(updated.error().userMessage());
        return false;
    }

    // ISO choices are input options ("isoSelected": ids of the inputs to record).
    if (values.contains(QStringLiteral("isoSelected"))) {
        const QStringList selected = values.value(QStringLiteral("isoSelected")).toStringList();
        const std::vector<application::InputDefinition> inputs = project->inputs; // copy: updates change it
        for (const application::InputDefinition& input : inputs) {
            if (!application::canRecordIso(input)) {
                continue;
            }
            const bool wanted = selected.contains(input.id.toString(QUuid::WithoutBraces));
            const bool current = input.settings.value(QLatin1String(application::input_settings::kIsoRecord)).toBool(false);
            if (wanted == current) {
                continue;
            }
            application::InputDefinition changed = input;
            changed.settings.insert(QLatin1String(application::input_settings::kIsoRecord), wanted);
            if (auto updated = m_projectManager.updateInput(changed); !updated) {
                setLastError(updated.error().userMessage());
                return false;
            }
        }
    }
    return true;
}

void OutputViewModel::setStreamKey(const QString& key)
{
    m_streaming.setStreamKey(key);
}

QString OutputViewModel::newDestinationId() const
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

void OutputViewModel::setDestinationKey(const QString& destinationId, const QString& key)
{
    m_streaming.setDestinationKey(destinationId.isEmpty() ? QUuid() : QUuid::fromString(destinationId), key);
}

void OutputViewModel::startDestination(const QString& destinationId)
{
    m_streaming.startDestination(destinationId.isEmpty() ? QUuid() : QUuid::fromString(destinationId));
}

void OutputViewModel::stopDestination(const QString& destinationId)
{
    m_streaming.stopDestination(destinationId.isEmpty() ? QUuid() : QUuid::fromString(destinationId));
}

QString OutputViewModel::folderFromUrl(const QUrl& url) const
{
    return QDir::toNativeSeparators(url.toLocalFile());
}

void OutputViewModel::openRecordingFolder()
{
    const QString file = m_recording.status().filePath;
    const QString folder = file.isEmpty() ? m_recording.recordingDirectory() : QFileInfo(file).absolutePath();
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(folder))) {
        setLastError(tr("Cannot open the folder \"%1\".").arg(folder));
    }
}

// ---------------------------------------------------------------------------- Commands

void OutputViewModel::toggleStreaming()
{
    if (m_streaming.isActive()) {
        m_streaming.stop();
    } else {
        m_streaming.start();
    }
}

void OutputViewModel::stopStreaming()
{
    m_streaming.stop();
}

void OutputViewModel::toggleRecording()
{
    if (m_recording.isActive()) {
        m_recording.stop();
    } else {
        m_recording.start();
    }
}

void OutputViewModel::setLastError(const QString& message)
{
    m_lastError = message;
    emit lastErrorChanged();
}

} // namespace fusion::ui
