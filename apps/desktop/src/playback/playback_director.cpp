#include "playback/playback_director.h"

#include "application/project_manager.h"
#include "core/logging.h"
#include "inputs/input_manager.h"
#include "inputs/input_source.h"
#include "switcher/switcher.h"

#include <algorithm>
#include <utility>

namespace fusion::playback {

namespace {

bool contains(const std::vector<QUuid>& ids, const QUuid& id)
{
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

} // namespace

PlaybackDirector::PlaybackDirector(application::ProjectManager& projectManager,
                                   switcher::Switcher& switcher, inputs::InputManager& inputManager,
                                   QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_switcher(switcher),
      m_inputManager(inputManager)
{
    using application::ProjectManager;
    // Before update(): a replay that starts playing on Program knows where to return.
    connect(&m_switcher, &switcher::Switcher::programChanged, this, &PlaybackDirector::onProgramChanged);
    connect(&m_switcher, &switcher::Switcher::programChanged, this, &PlaybackDirector::update);
    connect(&m_inputManager, &inputs::InputManager::sourcePlaybackChanged, this,
            &PlaybackDirector::onPlaybackChanged);
    connect(&m_switcher, &switcher::Switcher::transitionChanged, this, &PlaybackDirector::update);
    connect(&m_switcher, &switcher::Switcher::layersChanged, this, &PlaybackDirector::update);
    connect(&m_projectManager, &ProjectManager::scenesChanged, this, &PlaybackDirector::update);
    connect(&m_projectManager, &ProjectManager::inputsChanged, this, &PlaybackDirector::update);
    connect(&m_projectManager, &ProjectManager::projectChanged, this, &PlaybackDirector::update);
    connect(&m_inputManager, &inputs::InputManager::sourceReplaced, this,
            &PlaybackDirector::onSourceReplaced);
    // A restarted clip (reconnect, re-enable) begins paused again.
    connect(&m_inputManager, &inputs::InputManager::sourceStatusChanged, this,
            [this](const QUuid& inputId) {
                inputs::InputSource* source = m_inputManager.source(inputId);
                if (source && source->status() == inputs::InputStatus::Starting) {
                    onSourceReplaced(inputId);
                }
            });
    update();
    m_program = m_switcher.program();
}

PlaybackDirector::~PlaybackDirector() = default;

bool PlaybackDirector::isOnAir(const QUuid& inputId) const
{
    return contains(m_onAir, inputId);
}

void PlaybackDirector::update()
{
    std::vector<QUuid> next;
    if (const auto& project = m_projectManager.currentProject()) {
        const auto add = [&next](const std::vector<QUuid>& ids) {
            for (const QUuid& id : ids) {
                if (!contains(next, id)) {
                    next.push_back(id);
                }
            }
        };
        if (const auto& transition = m_switcher.transition()) {
            add(application::onAirInputs(*project, transition->from));
            add(application::onAirInputs(*project, transition->to));
        } else {
            add(application::onAirInputs(*project, m_switcher.program()));
        }
        add(m_switcher.layerInputs());
    }
    const std::vector<QUuid> previous = std::exchange(m_onAir, next);

    for (const QUuid& id : m_onAir) {
        if (contains(previous, id)) {
            continue;
        }
        const application::InputDefinition* input = m_projectManager.findInput(id);
        inputs::InputSource* source = m_inputManager.source(id);
        if (source) {
            source->setOnAir(true);
        }
        if (input && source && application::autoPlays(*input)) {
            qCInfo(lcInputs).noquote() << "Auto play" << input->name;
            source->play();
        }
    }
    for (const QUuid& id : previous) {
        if (contains(m_onAir, id)) {
            continue;
        }
        const application::InputDefinition* input = m_projectManager.findInput(id);
        inputs::InputSource* source = m_inputManager.source(id);
        if (source) {
            source->setOnAir(false);
        }
        if (input && source && application::autoPauses(*input)) {
            qCInfo(lcInputs).noquote() << "Auto pause" << input->name;
            source->rewind();
        }
    }
}

void PlaybackDirector::onSourceReplaced(const QUuid& inputId)
{
    // A recreated clip (new file) starts paused: play it if on air.
    if (!isOnAir(inputId)) {
        return;
    }
    const application::InputDefinition* input = m_projectManager.findInput(inputId);
    inputs::InputSource* source = m_inputManager.source(inputId);
    if (source) {
        source->setOnAir(true); // a new source starts off air
    }
    if (input && source && application::autoPlays(*input)) {
        source->play();
    }
}

bool PlaybackDirector::isReplay(const QUuid& sourceId) const
{
    const application::InputDefinition* input = m_projectManager.findInput(sourceId);
    return input && input->type == application::InputType::Replay;
}

void PlaybackDirector::onProgramChanged()
{
    const QUuid program = m_switcher.program();
    if (program == m_program) {
        return;
    }
    const QUuid previous = std::exchange(m_program, program);
    m_returnTo = isReplay(program) && !previous.isNull() && !isReplay(previous) ? previous : QUuid();
    // With AUTO the replay already plays during the transition.
    inputs::InputSource* source = m_returnTo.isNull() ? nullptr : m_inputManager.source(program);
    m_replayPlayed = source && source->playback().playing;
}

void PlaybackDirector::onPlaybackChanged(const QUuid& inputId)
{
    if (m_returnTo.isNull() || inputId != m_switcher.program() || m_switcher.isTransitioning()) {
        return;
    }
    const application::InputDefinition* input = m_projectManager.findInput(inputId);
    inputs::InputSource* source = m_inputManager.source(inputId);
    if (!input || !source || input->type != application::InputType::Replay) {
        return;
    }
    const inputs::PlaybackState& playback = source->playback();
    if (playback.playing) {
        m_replayPlayed = true;
        return;
    }
    if (!playback.ended || !m_replayPlayed) {
        return;
    }
    const QUuid target = std::exchange(m_returnTo, QUuid());
    m_replayPlayed = false;
    if (!application::returnsAfterReplay(*input)) {
        return;
    }
    if (!m_switcher.setPreview(target)) {
        qCInfo(lcInputs) << "Replay ended; the source before it is gone, Program stays";
        return;
    }
    qCInfo(lcInputs) << "Replay ended; Program goes back to the source before it";
    m_switcher.autoTransition();
}

} // namespace fusion::playback
