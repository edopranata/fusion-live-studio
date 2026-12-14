#include "endurance_driver.h"

#include "application/project_manager.h"
#include "application/text_input.h"
#include "core/logging.h"
#include "recording/recording_manager.h"
#include "replay/replay_manager.h"
#include "streaming/streaming_manager.h"
#include "switcher/switcher.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonObject>

#include <array>
#include <vector>

namespace fusion::ui {

namespace {

using application::InputType;
namespace keys = application::input_settings;
namespace text = application::text_settings;

constexpr auto kProjectFile = "endurance.flsproj";
// The local receiver of scripts/endurance/run.sh.
constexpr auto kStreamServer = "rtmp://127.0.0.1:19350/live";
constexpr auto kStreamKey = "endurance";

} // namespace

EnduranceDriver::EnduranceDriver(QString folder, application::ProjectManager& projects,
                                 switcher::Switcher& switcher, recording::RecordingManager& recording,
                                 streaming::StreamingManager& streaming, replay::ReplayManager& replay,
                                 QObject* parent)
    : QObject(parent), m_folder(std::move(folder)), m_projects(projects), m_switcher(switcher),
      m_recording(recording), m_streaming(streaming), m_replay(replay)
{
    connect(&m_timer, &QTimer::timeout, this, &EnduranceDriver::tick);
    connect(&m_recording, &recording::RecordingManager::errorOccurred, this,
            [](const QString& message) { qCWarning(lcUi).noquote() << "ENDURANCE recording error:" << message; });
    connect(&m_streaming, &streaming::StreamingManager::errorOccurred, this,
            [](const QString& message) { qCWarning(lcUi).noquote() << "ENDURANCE stream error:" << message; });
    connect(&m_replay, &replay::ReplayManager::errorOccurred, this,
            [](const QString& message) { qCWarning(lcUi).noquote() << "ENDURANCE replay error:" << message; });
}

QString EnduranceDriver::folderFromEnvironment()
{
    return qEnvironmentVariable("FUSION_ENDURANCE");
}

bool EnduranceDriver::start()
{
    const QString path = QDir(m_folder).filePath(QLatin1String(kProjectFile));
    const bool opened = QFile::exists(path) ? static_cast<bool>(m_projects.openProject(path)) : createProject(path);
    if (!opened) {
        qCCritical(lcUi).noquote() << "ENDURANCE cannot open or create" << path;
        return false;
    }
    qCInfo(lcUi).noquote() << "ENDURANCE started in" << m_folder;
    m_timer.start(1000);
    return true;
}

bool EnduranceDriver::createProject(const QString& path)
{
    application::ProjectSettings settings;
    settings.name = QStringLiteral("Endurance");
    settings.video = {1920, 1080, {60, 1}};
    if (!m_projects.createProject(path, settings)) {
        return false;
    }
    const QString media = QDir(m_folder).filePath(QStringLiteral("media")) + QLatin1Char('/');
    const auto add = [&](InputType type, const char* name, const QJsonObject& values) -> QUuid {
        auto added = m_projects.addInput(application::makeInputDefinition(type, QLatin1String(name), values));
        if (!added) {
            qCWarning(lcUi).noquote() << "ENDURANCE input" << name << "not added:" << added.error().toString();
            return {};
        }
        return added.value().id;
    };
    const QJsonObject clip{{keys::kLoop, true}, {keys::kAutoPlay, true}, {keys::kAutoPause, true}};
    auto with = [](QJsonObject values, const QJsonObject& more) {
        for (auto it = more.begin(); it != more.end(); ++it) {
            values.insert(it.key(), it.value());
        }
        return values;
    };
    // Flash and beep together every five seconds: sound and picture can be compared in the
    // recording and the stream (scripts/endurance/sync.py).
    add(InputType::VideoFile, "Sync", with(clip, {{keys::kFilePath, media + QStringLiteral("sync.mp4")}}));
    const QUuid clip2 = add(InputType::VideoFile, "Clip2", with(clip, {{keys::kFilePath, media + QStringLiteral("clip2.mp4")}}));
    const QUuid pattern = add(InputType::TestPattern, "Pattern", {{keys::kPattern, QStringLiteral("smpte")}, {keys::kTone, true}});
    const QUuid page = add(InputType::Browser, "Page",
                           {{keys::kUrl, QUrl::fromLocalFile(media + QStringLiteral("page.html")).toString()},
                            {keys::kPageFps, 30}});
    add(InputType::Document, "Document", {{keys::kFilePath, media + QStringLiteral("doc.pdf")}, {keys::kPage, 1}});
    add(InputType::Image, "Still", {{keys::kFilePath, media + QStringLiteral("still.png")}});
    add(InputType::Replay, "Replay", {{keys::kBufferSeconds, 60}, {keys::kReplaySeconds, 8}});
    add(InputType::Text, "Ticker", {{text::kKind, QStringLiteral("ticker")}, {text::kText, QStringLiteral("Berita pertama\nBerita kedua")}});
    add(InputType::Text, "Clock", {{text::kKind, QStringLiteral("clock")}, {text::kDate, true}});
    const QUuid lower = add(InputType::Text, "LowerThird",
                            {{text::kKind, QStringLiteral("lower_third")}, {text::kText, QStringLiteral("Nama")},
                             {text::kSubtitle, QStringLiteral("Jabatan")}});

    const auto item = [](const QUuid& source, double x, double y, double w, double h) {
        application::SceneItem i;
        i.id = QUuid::createUuid();
        i.sourceId = source;
        i.x = x;
        i.y = y;
        i.width = w;
        i.height = h;
        return i;
    };
    const auto addScene = [&](const char* name, std::vector<application::SceneItem> items) {
        if (auto added = m_projects.addScene({{}, QLatin1String(name), std::move(items)}); !added) {
            qCWarning(lcUi).noquote() << "ENDURANCE scene" << name << "not added:" << added.error().toString();
        }
    };
    addScene("PiP", {item(clip2, 0, 0, 1, 1), item(pattern, 0.65, 0.05, 0.3, 0.3), item(lower, 0, 0, 1, 1)});
    addScene("Two", {item(page, 0, 0.25, 0.5, 0.5), item(clip2, 0.5, 0.25, 0.5, 0.5)});

    application::OutputSettings outputs = m_projects.currentProject()->outputs;
    outputs.recording.directory = QDir(m_folder).filePath(QStringLiteral("rec"));
    outputs.recording.format = application::RecordingFormat::Mkv;
    outputs.recording.videoBitrateKbps = 5000;
    outputs.stream.serverUrl = QLatin1String(kStreamServer);
    outputs.stream.videoBitrateKbps = 4500;
    if (auto updated = m_projects.updateOutputSettings(outputs); !updated) {
        qCWarning(lcUi).noquote() << "ENDURANCE outputs:" << updated.error().toString();
    }
    return static_cast<bool>(m_projects.saveProject());
}

QUuid EnduranceDriver::idOf(const char* name) const
{
    const auto& project = m_projects.currentProject();
    if (!project) {
        return {};
    }
    for (const auto& input : project->inputs) {
        if (input.name == QLatin1String(name)) {
            return input.id;
        }
    }
    for (const auto& scene : project->scenes) {
        if (scene.name == QLatin1String(name)) {
            return scene.id;
        }
    }
    return {};
}

void EnduranceDriver::tick()
{
    ++m_second;
    if (QFile::exists(QDir(m_folder).filePath(QStringLiteral("stop")))) {
        qCInfo(lcUi) << "ENDURANCE stop";
        m_timer.stop();
        QCoreApplication::exit(0);
        return;
    }
    if (m_second == 15) {
        m_streaming.setStreamKey(QLatin1String(kStreamKey));
    }
    if (m_second == 18) {
        m_recording.start();
        m_streaming.start();
    }
    static constexpr std::array others{"Clip2", "PiP", "Pattern", "Page", "Document", "Still", "Two", "Replay"};
    const int minute = m_second / 60;
    const int at = m_second % 60;
    if (at == 0) {
        m_switcher.setPreview(idOf("Sync"));
        m_switcher.autoTransition();
    }
    if (at == 30) {
        m_switcher.setPreview(idOf(others[static_cast<std::size_t>(minute) % others.size()]));
    }
    if (at == 35) {
        if (minute % 2) {
            m_switcher.cut();
        } else {
            m_switcher.autoTransition();
        }
    }
    if (at == 10 && minute % 3 == 1) {
        m_switcher.toggleLayer(1, idOf("Ticker"));
    }
    if (at == 20 && minute % 4 == 1) {
        m_switcher.toggleLayer(2, idOf("Clock"));
    }
    // Freeze on air: Program holds the clip's picture for ten seconds.
    if (minute % 7 == 3 && (at == 5 || at == 15)) {
        m_switcher.setHeld(idOf("Sync"), at == 5);
    }
    if (at == 25 && minute % 10 == 5) {
        m_replay.instantReplay();
    }
    if (at == 50 && minute % 5 == 2) {
        if (const auto* ticker = m_projects.findInput(idOf("Ticker"))) {
            auto changed = *ticker;
            changed.settings.insert(text::kText, QStringLiteral("Berita menit %1\nBerita kedua").arg(minute));
            changed.settings.insert(text::kPosition, QStringLiteral("custom"));
            changed.settings.insert(text::kPosY, 1000 + minute * 37 % 8000);
            (void)m_projects.updateInput(changed);
        }
        if (const auto* document = m_projects.findInput(idOf("Document"))) {
            auto changed = *document;
            changed.settings.insert(keys::kPage, 1 + minute % 3);
            (void)m_projects.updateInput(changed);
        }
    }
    // An input is taken down and built again.
    if (at == 55 && minute % 30 == 29) {
        if (const auto* pattern = m_projects.findInput(idOf("Pattern"))) {
            auto changed = *pattern;
            changed.settings.insert(keys::kPattern, minute % 60 == 29 ? QStringLiteral("smpte") : QStringLiteral("ball"));
            (void)m_projects.updateInput(changed);
        }
    }
    if (at == 40) {
        const auto& recording = m_recording.status();
        const auto& stream = m_streaming.status();
        qCInfo(lcUi).noquote() << "ENDURANCE min" << minute << "rec" << static_cast<int>(recording.state)
                               << recording.durationMs << recording.fileBytes << "dropped" << recording.droppedFrames
                               << recording.error << "stream" << static_cast<int>(stream.state) << "reconnects"
                               << stream.reconnects << "dropped" << stream.droppedFrames << "replays"
                               << m_replay.events().size();
    }
}

} // namespace fusion::ui
