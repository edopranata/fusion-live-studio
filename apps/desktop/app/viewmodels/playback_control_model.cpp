#include "playback_control_model.h"

#include "clip_controls.h"

#include "application/project_manager.h"
#include "application/text_input.h"
#include "core/logging.h"
#include "inputs/input_manager.h"
#include "inputs/input_source.h"
#include "playback/playback_director.h"
#include "switcher/switcher.h"

namespace fusion::ui {

namespace keys = application::input_settings;

PlaybackControlModel::PlaybackControlModel(application::ProjectManager& projectManager,
                                           inputs::InputManager& inputManager,
                                           switcher::Switcher& switcher,
                                           playback::PlaybackDirector& director, Monitor monitor,
                                           QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_inputManager(inputManager),
      m_switcher(switcher), m_director(director), m_monitor(monitor)
{
    if (m_monitor == Monitor::Preview) {
        connect(&m_switcher, &switcher::Switcher::previewChanged, this,
                &PlaybackControlModel::follow);
        // On-air state changes with Program and transitions.
        connect(&m_switcher, &switcher::Switcher::programChanged, this,
                &PlaybackControlModel::changed);
    } else {
        connect(&m_switcher, &switcher::Switcher::programChanged, this,
                &PlaybackControlModel::follow);
    }
    connect(&m_switcher, &switcher::Switcher::transitionChanged, this,
            &PlaybackControlModel::changed);
    connect(&m_projectManager, &application::ProjectManager::inputsChanged, this,
            &PlaybackControlModel::follow);
    connect(&m_projectManager, &application::ProjectManager::audioChanged, this,
            &PlaybackControlModel::changed);
    connect(&m_inputManager, &inputs::InputManager::sourceReplaced, this,
            [this](const QUuid& id) {
                if (id == m_inputId) {
                    follow();
                }
            });
    connect(&m_inputManager, &inputs::InputManager::sourcePlaybackChanged, this,
            [this](const QUuid& id) {
                if (id == m_inputId) {
                    emit changed();
                }
            });
    follow();
}

void PlaybackControlModel::follow()
{
    const application::InputDefinition* input = m_projectManager.findInput(
        m_monitor == Monitor::Preview ? m_switcher.preview() : m_switcher.program());
    m_inputId = input && application::hasPlayback(*input) ? input->id : QUuid();
    m_source = m_inputId.isNull() ? nullptr : m_inputManager.source(m_inputId);
    emit changed();
}

inputs::InputSource* PlaybackControlModel::source() const
{
    return m_source.data();
}

bool PlaybackControlModel::available() const
{
    return !m_inputId.isNull() && m_projectManager.findInput(m_inputId) != nullptr;
}

QString PlaybackControlModel::inputId() const
{
    return m_inputId.toString(QUuid::WithoutBraces);
}

bool PlaybackControlModel::playing() const
{
    return source() && source()->playback().playing;
}

bool PlaybackControlModel::ended() const
{
    return source() && source()->playback().ended;
}

double PlaybackControlModel::positionMs() const
{
    return source() ? static_cast<double>(source()->playback().positionMs) : 0.0;
}

double PlaybackControlModel::durationMs() const
{
    return source() ? static_cast<double>(source()->playback().durationMs) : 0.0;
}

bool PlaybackControlModel::loop() const
{
    const auto* input = m_projectManager.findInput(m_inputId);
    return input && application::loops(*input);
}

bool PlaybackControlModel::autoPlay() const
{
    const auto* input = m_projectManager.findInput(m_inputId);
    return input && application::autoPlays(*input);
}

bool PlaybackControlModel::autoPause() const
{
    const auto* input = m_projectManager.findInput(m_inputId);
    return input && application::autoPauses(*input);
}

bool PlaybackControlModel::audioMuted() const
{
    const auto* input = m_projectManager.findInput(m_inputId);
    return input && input->audio.muted;
}

bool PlaybackControlModel::hasAudio() const
{
    const auto* input = m_projectManager.findInput(m_inputId);
    return input && application::hasAudio(*input);
}

bool PlaybackControlModel::followsVideo() const
{
    const auto* input = m_projectManager.findInput(m_inputId);
    return input && input->audio.followsVideo;
}

bool PlaybackControlModel::onAir() const
{
    // The director is connected to the switcher before this model, so it is up to date.
    return !m_inputId.isNull() && m_director.isOnAir(m_inputId);
}

bool PlaybackControlModel::credits() const
{
    const auto* input = m_projectManager.findInput(m_inputId);
    return input && application::isCredits(*input);
}

int PlaybackControlModel::speed() const
{
    const auto* input = m_projectManager.findInput(m_inputId);
    return input && application::isCredits(*input)
               ? application::textSettings(*input).value(QLatin1String(application::text_settings::kSpeed)).toInt()
               : 0;
}

bool PlaybackControlModel::slideshow() const
{
    const auto* input = m_projectManager.findInput(m_inputId);
    return input && input->type == application::InputType::Slideshow;
}

bool PlaybackControlModel::playlist() const
{
    const auto* input = m_projectManager.findInput(m_inputId);
    return input && input->type == application::InputType::Playlist;
}

QString PlaybackControlModel::title() const
{
    return playlist() && source() ? source()->playback().title : QString();
}

int PlaybackControlModel::page() const
{
    return (slideshow() || playlist()) && source() ? source()->playback().page : 0;
}

int PlaybackControlModel::pageCount() const
{
    return (slideshow() || playlist()) && source() ? source()->playback().pageCount : 0;
}

void PlaybackControlModel::previousPicture()
{
    if (inputs::InputSource* s = source(); s && (slideshow() || playlist())) {
        s->pageCommand(inputs::InputSource::PageCommand::Back);
    }
}

void PlaybackControlModel::nextPicture()
{
    if (inputs::InputSource* s = source(); s && (slideshow() || playlist())) {
        s->pageCommand(inputs::InputSource::PageCommand::Forward);
    }
}

void PlaybackControlModel::changeSpeed(int steps)
{
    report(clip::changeCreditsSpeed(m_projectManager, m_inputId, steps));
}

void PlaybackControlModel::togglePlay()
{
    clip::togglePlay(source());
}

void PlaybackControlModel::restart()
{
    clip::restart(source());
}

void PlaybackControlModel::seek(double positionMs)
{
    if (inputs::InputSource* s = source()) {
        s->seek(static_cast<qint64>(positionMs));
    }
}

void PlaybackControlModel::setLoop(bool loop)
{
    report(clip::setOption(m_projectManager, m_inputId, keys::kLoop, loop));
}

void PlaybackControlModel::setAutoPlay(bool autoPlay)
{
    report(clip::setOption(m_projectManager, m_inputId, keys::kAutoPlay, autoPlay));
}

void PlaybackControlModel::setAutoPause(bool autoPause)
{
    report(clip::setOption(m_projectManager, m_inputId, keys::kAutoPause, autoPause));
}

void PlaybackControlModel::setAudioMuted(bool muted)
{
    report(clip::setAudioMuted(m_projectManager, m_inputId, muted));
}

void PlaybackControlModel::setFollowsVideo(bool followsVideo)
{
    report(clip::setFollowsVideo(m_projectManager, m_inputId, followsVideo));
}

void PlaybackControlModel::report(const QString& error)
{
    if (!error.isEmpty()) {
        qCWarning(lcUi).noquote() << "Clip operation failed:" << error;
    }
    if (error != m_lastError) {
        m_lastError = error;
        emit lastErrorChanged();
    }
}

} // namespace fusion::ui
