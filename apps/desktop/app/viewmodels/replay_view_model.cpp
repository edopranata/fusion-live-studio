#include "viewmodels/replay_view_model.h"

#include <cmath>

namespace fusion::ui {

namespace keys = application::input_settings;

namespace {

QString seconds(double value)
{
    const int total = static_cast<int>(std::floor(std::max(0.0, value)));
    return QStringLiteral("%1:%2").arg(total / 60).arg(total % 60, 2, 10, QLatin1Char('0'));
}

} // namespace

ReplayViewModel::ReplayViewModel(application::ProjectManager& projectManager,
                                 replay::ReplayManager& replay, switcher::Switcher& switcher,
                                 QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_replay(replay), m_switcher(switcher)
{
    for (auto signal : {&replay::ReplayManager::stateChanged, &replay::ReplayManager::eventsChanged,
                        &replay::ReplayManager::markChanged, &replay::ReplayManager::speedChanged}) {
        connect(&m_replay, signal, this, &ReplayViewModel::changed);
    }
    connect(&m_replay, &replay::ReplayManager::errorOccurred, this, &ReplayViewModel::errorOccurred);
    connect(&m_projectManager, &application::ProjectManager::inputsChanged, this, &ReplayViewModel::changed);
    connect(&m_projectManager, &application::ProjectManager::projectChanged, this, &ReplayViewModel::changed);
    m_clock.setInterval(250);
    connect(&m_clock, &QTimer::timeout, this, &ReplayViewModel::clockChanged);
    m_clock.start();
}

const application::InputDefinition* ReplayViewModel::replayInput() const
{
    return m_projectManager.findInput(m_replay.replayInputId());
}

bool ReplayViewModel::available() const
{
    return replayInput() != nullptr;
}

QString ReplayViewModel::state() const
{
    return replay::bufferStateName(m_replay.state());
}

QString ReplayViewModel::bufferedText() const
{
    return seconds(m_replay.bufferedSeconds());
}

QString ReplayViewModel::markInText() const
{
    const double since = m_replay.secondsSinceMarkIn();
    return since < 0 ? QString() : tr("IN −%1").arg(seconds(since));
}

QVariantList ReplayViewModel::events() const
{
    QVariantList list;
    const auto& events = m_replay.events();
    for (auto it = events.rbegin(); it != events.rend(); ++it) { // newest first
        list.append(QVariantMap{
            {QStringLiteral("number"), it->number},
            {QStringLiteral("duration"), QStringLiteral("%1 s").arg(static_cast<double>(it->durationMs()) / 1000.0, 0, 'f', 1)},
            {QStringLiteral("time"), it->createdAt.toString(QStringLiteral("HH:mm:ss"))},
        });
    }
    return list;
}

QString ReplayViewModel::error() const
{
    return m_replay.error();
}

int ReplayViewModel::replaySeconds() const
{
    const auto* input = replayInput();
    return input ? application::replaySeconds(*input) : application::kDefaultReplaySeconds;
}

int ReplayViewModel::bufferSeconds() const
{
    const auto* input = replayInput();
    return input ? application::replayBufferSeconds(*input) : application::kDefaultReplayBufferSeconds;
}

bool ReplayViewModel::returnAfterReplay() const
{
    const auto* input = replayInput();
    return !input || application::returnsAfterReplay(*input);
}

void ReplayViewModel::markIn()
{
    m_replay.markIn();
}

void ReplayViewModel::markOut()
{
    m_replay.markOut();
}

void ReplayViewModel::instantReplay()
{
    m_replay.instantReplay();
}

void ReplayViewModel::loadEvent(int number)
{
    m_replay.loadEvent(number);
}

void ReplayViewModel::setSpeed(double speed)
{
    m_replay.setSpeed(speed);
}

void ReplayViewModel::preview()
{
    m_switcher.setPreview(m_replay.replayInputId());
}

void ReplayViewModel::takeToProgram()
{
    if (m_switcher.program() == m_replay.replayInputId()) {
        return;
    }
    if (m_switcher.setPreview(m_replay.replayInputId())) {
        m_switcher.autoTransition();
    }
}

void ReplayViewModel::setReplaySeconds(int seconds)
{
    setInputOption(keys::kReplaySeconds,
                   std::clamp(seconds, application::kMinReplaySeconds, application::kMaxReplaySeconds));
}

void ReplayViewModel::setBufferSeconds(int seconds)
{
    setInputOption(keys::kBufferSeconds, std::clamp(seconds, application::kMinReplayBufferSeconds,
                                                    application::kMaxReplayBufferSeconds));
}

void ReplayViewModel::setReturnAfterReplay(bool enabled)
{
    setInputOption(keys::kReturnAfterReplay, enabled);
}

void ReplayViewModel::setInputOption(const char* key, bool value)
{
    const auto* input = replayInput();
    if (!input || input->settings.value(QLatin1String(key)).toBool(!value) == value) {
        return;
    }
    application::InputDefinition changed = *input;
    changed.settings.insert(QLatin1String(key), value);
    if (auto updated = m_projectManager.updateInput(changed); !updated) {
        emit errorOccurred(updated.error().userMessage());
    }
}

void ReplayViewModel::setInputOption(const char* key, int value)
{
    const auto* input = replayInput();
    if (!input || input->settings.value(QLatin1String(key)).toInt(-1) == value) {
        return;
    }
    application::InputDefinition changed = *input;
    changed.settings.insert(QLatin1String(key), value);
    if (auto updated = m_projectManager.updateInput(changed); !updated) {
        emit errorOccurred(updated.error().userMessage());
    }
}

} // namespace fusion::ui
