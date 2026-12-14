#include "viewmodels/preflight_model.h"

#include "application/output_settings.h"
#include "application/project_manager.h"
#include "audio/audio_engine.h"
#include "core/app_settings.h"
#include "core/logging.h"
#include "inputs/input_manager.h"
#include "inputs/input_source.h"
#include "recording/recording_manager.h"
#include "streaming/streaming_manager.h"
#include "switcher/program_output.h"
#include "switcher/switcher.h"
#include "viewmodels/output_view_model.h"

#include <QDir>
#include <QFileInfo>
#include <QStorageInfo>
#include <QTcpSocket>
#include <QThread>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <limits>

namespace fusion::ui {
namespace {

core::PreflightInput::State inputState(inputs::InputStatus status)
{
    switch (status) {
    case inputs::InputStatus::Running: return core::PreflightInput::State::Running;
    case inputs::InputStatus::Starting: return core::PreflightInput::State::Starting;
    case inputs::InputStatus::Disconnected:
    case inputs::InputStatus::Error: return core::PreflightInput::State::Problem;
    case inputs::InputStatus::Stopped: break;
    }
    return core::PreflightInput::State::Stopped;
}

} // namespace

PreflightModel::PreflightModel(application::ProjectManager& projectManager,
                               inputs::InputManager& inputs, switcher::Switcher& switcher,
                               switcher::ProgramOutput& programOutput,
                               audio::AudioEngine& audioEngine,
                               streaming::StreamingManager& streaming,
                               recording::RecordingManager& recording, OutputViewModel& outputs,
                               core::AppSettings& settings, QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_inputs(inputs), m_switcher(switcher),
      m_programOutput(programOutput), m_audioEngine(audioEngine), m_streaming(streaming),
      m_recording(recording), m_outputs(outputs), m_settings(settings)
{
    m_soundTimer.setInterval(100);
    connect(&m_soundTimer, &QTimer::timeout, this, &PreflightModel::sampleSound);
    m_listenTimer.setSingleShot(true);
    m_listenTimer.setInterval(kListenMs);
    connect(&m_listenTimer, &QTimer::timeout, this, [this]() {
        m_soundTimer.stop();
        m_listening = false;
        finishIfDone();
    });
    m_connectTimer.setSingleShot(true);
    m_connectTimer.setInterval(kConnectTimeoutMs);
    connect(&m_connectTimer, &QTimer::timeout, this, [this]() {
        // Copies: finishServerTest changes the list.
        std::vector<QTcpSocket*> waiting;
        for (const ServerTest& test : m_serverTests) {
            waiting.push_back(test.socket);
        }
        for (QTcpSocket* socket : waiting) {
            finishServerTest(socket, false, tr("no answer within %1 s").arg(kConnectTimeoutMs / 1000));
        }
    });
}

PreflightModel::~PreflightModel()
{
    for (const ServerTest& test : m_serverTests) {
        test.socket->disconnect(this);
        test.socket->abort();
    }
}

void PreflightModel::run()
{
    if (m_running) {
        return;
    }
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        return;
    }
    m_running = true;
    emit runningChanged();
    qCInfo(lcUi) << "Pre-flight check started";

    m_facts = {};
    m_facts.masterPeakDb = -std::numeric_limits<double>::infinity();

    // Destinations that go live with STREAM; the main one first, as the streaming manager
    // lists them. Each RTMP server gets a TCP connection, closed as soon as it opens.
    for (const streaming::DestinationStatus& status : m_streaming.destinations()) {
        const application::StreamSettings* settings = nullptr;
        if (status.id.isNull()) {
            settings = &project->outputs.stream;
        } else {
            const auto& extras = project->outputs.extraStreams;
            const auto it = std::find_if(extras.begin(), extras.end(),
                                         [&](const auto& extra) { return extra.id == status.id; });
            settings = it == extras.end() ? nullptr : &it->settings;
        }
        if (!settings) {
            continue;
        }
        core::PreflightDestination destination;
        destination.name = status.name;
        destination.configured = status.configured;
        destination.enabled = status.enabled;
        destination.needsKey = settings->protocol != application::StreamProtocol::Srt;
        destination.hasKey = status.hasKey;
        destination.bitrateKbps = settings->videoBitrateKbps + settings->audioBitrateKbps;
        const auto address = application::streamServerAddress(*settings);
        const bool test = destination.configured && destination.enabled && address &&
                          (!destination.needsKey || destination.hasKey);
        m_facts.destinations.push_back(destination);
        if (!test) {
            continue;
        }
        auto* socket = new QTcpSocket(this);
        m_serverTests.push_back({m_facts.destinations.size() - 1, socket});
        connect(socket, &QTcpSocket::connected, this,
                [this, socket]() { finishServerTest(socket, true, {}); });
        connect(socket, &QTcpSocket::errorOccurred, this,
                [this, socket]() { finishServerTest(socket, false, socket->errorString()); });
        socket->connectToHost(address->host, address->port);
    }
    if (!m_serverTests.empty()) {
        m_connectTimer.start();
    }

    m_listening = true;
    sampleSound();
    m_soundTimer.start();
    m_listenTimer.start();
}

void PreflightModel::sampleSound()
{
    const audio::Level master = m_audioEngine.levels().master;
    m_facts.masterPeakDb = std::max({m_facts.masterPeakDb, master.peak[0], master.peak[1]});
}

void PreflightModel::finishServerTest(QTcpSocket* socket, bool reachable, const QString& error)
{
    const auto it = std::find_if(m_serverTests.begin(), m_serverTests.end(),
                                 [socket](const ServerTest& test) { return test.socket == socket; });
    if (it == m_serverTests.end()) {
        return;
    }
    core::PreflightDestination& destination = m_facts.destinations[it->destination];
    destination.reachable = reachable;
    destination.reachError = error;
    m_serverTests.erase(it);
    socket->disconnect(this);
    socket->abort();
    socket->deleteLater();
    if (m_serverTests.empty()) {
        m_connectTimer.stop();
    }
    finishIfDone();
}

void PreflightModel::finishIfDone()
{
    if (!m_running || m_listening || !m_serverTests.empty()) {
        return;
    }
    gatherFacts();
    const std::vector<core::CheckItem> items = core::evaluatePreflight(m_facts);
    m_result = core::worstLevel(items);
    m_items.clear();
    int problems = 0;
    int warnings = 0;
    for (const core::CheckItem& item : items) {
        m_items.append(QVariantMap{{QStringLiteral("area"), item.area},
                                   {QStringLiteral("level"), core::checkLevelName(item.level)},
                                   {QStringLiteral("text"), item.text},
                                   {QStringLiteral("fix"), item.fix}});
        if (item.level == core::CheckLevel::Ok) {
            continue;
        }
        ++(item.level == core::CheckLevel::Problem ? problems : warnings);
        qCInfo(lcUi).noquote() << "Pre-flight" << core::checkLevelName(item.level) << '-' << item.area
                               << '-' << item.text;
    }
    qCInfo(lcUi) << "Pre-flight check done:" << problems << "problem(s)," << warnings << "warning(s)";
    m_running = false;
    emit finished();
    emit runningChanged();
}

// Everything but the sound and the servers, which were measured while the check ran.
void PreflightModel::gatherFacts()
{
    const auto& project = m_projectManager.currentProject();
    if (project) {
        for (const application::InputDefinition& definition : project->inputs) {
            if (!definition.enabled) {
                continue;
            }
            const inputs::InputSource* source = m_inputs.source(definition.id);
            if (!source) {
                continue;
            }
            m_facts.inputs.push_back({definition.name, inputState(source->status()), source->statusMessage()});
        }
        m_facts.masterMuted = project->masterAudio.muted;
        // Short-term loudness: the last 3 s, the time the check listened.
        const double loudness = m_audioEngine.masterLoudness().shortTerm;
        if (std::isfinite(loudness)) {
            m_facts.masterLoudness = loudness;
        }
        m_facts.loudnessTarget = m_settings.data().loudnessTarget;
        const auto& recording = project->outputs.recording;
        m_facts.recordingBitrateKbps = recording.videoBitrateKbps + recording.audioBitrateKbps;
    }

    m_facts.programBlack = m_switcher.program().isNull();
    m_facts.programFps = m_programOutput.measuredFrameRate();
    m_facts.programTargetFps = m_programOutput.targetFrameRate();
    m_facts.programFpsHealthy = m_programOutput.isFrameRateHealthy();

    // Recording creates its folder: a missing one is fine where its parent can be written.
    const QString directory = m_recording.recordingDirectory();
    m_facts.recordingDirectory = QDir::toNativeSeparators(directory);
    QString existing = QDir::cleanPath(directory);
    while (!existing.isEmpty() && !QFileInfo::exists(existing)) {
        const QString parent = QFileInfo(existing).path();
        existing = parent == existing ? QString() : parent;
    }
    const QFileInfo folder(existing);
    m_facts.recordingDirectoryWritable = !directory.isEmpty() && folder.isDir() && folder.isWritable();
    const QStorageInfo storage(existing);
    if (storage.isValid() && storage.isReady()) {
        m_facts.recordingFreeBytes = static_cast<std::uint64_t>(storage.bytesAvailable());
    }

    m_facts.cpuPercent = m_outputs.cpuPercent();
    m_facts.cpuCores = std::max(1, QThread::idealThreadCount());
    m_facts.framesDropping = m_outputs.framesDropping();
}

} // namespace fusion::ui
