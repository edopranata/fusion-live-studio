#include "clip_controls.h"

#include "application/project_manager.h"
#include "application/text_input.h"
#include "inputs/input_manager.h"
#include "inputs/input_source.h"

#include <algorithm>

namespace fusion::ui::clip {

QString setOption(application::ProjectManager& projectManager, const QUuid& inputId,
                  const char* key, bool value)
{
    const application::InputDefinition* input = projectManager.findInput(inputId);
    if (!input || !application::hasPlayback(*input)) {
        return QObject::tr("The clip no longer exists.");
    }
    if (input->settings.value(QLatin1String(key)).toBool(true) == value &&
        input->settings.contains(QLatin1String(key))) {
        return {};
    }
    application::InputDefinition changed = *input;
    changed.settings.insert(QLatin1String(key), value);
    const auto result = projectManager.updateInput(changed);
    return result ? QString() : result.error().userMessage();
}

QString setAudioMuted(application::ProjectManager& projectManager, const QUuid& inputId, bool muted)
{
    const application::InputDefinition* input = projectManager.findInput(inputId);
    if (!input) {
        return QObject::tr("The input no longer exists.");
    }
    application::ChannelAudio audio = input->audio;
    audio.muted = muted;
    const auto result = projectManager.updateInputAudio(inputId, audio);
    return result ? QString() : result.error().userMessage();
}

QString setFollowsVideo(application::ProjectManager& projectManager, const QUuid& inputId,
                        bool followsVideo)
{
    const application::InputDefinition* input = projectManager.findInput(inputId);
    if (!input) {
        return QObject::tr("The input no longer exists.");
    }
    application::ChannelAudio audio = input->audio;
    audio.followsVideo = followsVideo;
    const auto result = projectManager.updateInputAudio(inputId, audio);
    return result ? QString() : result.error().userMessage();
}

QString changeCreditsSpeed(application::ProjectManager& projectManager, const QUuid& inputId, int steps)
{
    const application::InputDefinition* input = projectManager.findInput(inputId);
    if (!input || !application::isCredits(*input)) {
        return QObject::tr("The credits no longer exist.");
    }
    const auto key = QLatin1String(application::text_settings::kSpeed);
    application::InputDefinition changed = *input;
    const int speed = application::textSettings(*input).value(key).toInt();
    changed.settings.insert(key, speed + steps * kCreditsSpeedStep);
    changed.settings.insert(key, application::textSettings(changed).value(key)); // within the limits
    if (changed == *input) {
        return {};
    }
    const auto result = projectManager.updateInput(changed);
    return result ? QString() : result.error().userMessage();
}

void togglePlay(inputs::InputSource* source)
{
    if (!source || !source->hasPlayback()) {
        return;
    }
    if (source->playback().playing) {
        source->pause();
    } else {
        source->play();
    }
}

void restart(inputs::InputSource* source)
{
    if (!source || !source->hasPlayback()) {
        return;
    }
    source->seek(0); // keeps playing, or stays paused
}

QString showPage(application::ProjectManager& projectManager, const inputs::InputManager& inputManager,
                 const QUuid& inputId, int page)
{
    const application::InputDefinition* input = projectManager.findInput(inputId);
    if (!input || input->type != application::InputType::Document) {
        return QObject::tr("The document no longer exists.");
    }
    application::InputDefinition changed = *input;
    changed.settings.insert(QLatin1String(application::input_settings::kPage), std::max(1, page));
    const int target = shownPage(changed, inputManager.source(inputId));
    if (target == application::documentPage(*input)) {
        return {};
    }
    changed.settings.insert(QLatin1String(application::input_settings::kPage), target);
    const auto result = projectManager.updateInput(changed);
    return result ? QString() : result.error().userMessage();
}

int shownPage(const application::InputDefinition& input, const inputs::InputSource* source)
{
    const int count = source ? source->playback().pageCount : 0;
    const int page = application::documentPage(input);
    return count > 0 ? std::min(page, count) : page;
}

} // namespace fusion::ui::clip
