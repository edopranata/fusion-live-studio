#pragma once

#include <QString>
#include <QUuid>

namespace fusion::application {
class ProjectManager;
struct InputDefinition;
}
namespace fusion::inputs {
class InputManager;
class InputSource;
}

// Clip (video file) and document actions shared by the Inputs panel and the bars under the
// monitors.
namespace fusion::ui::clip {

// Sets a boolean clip option (input_settings::kLoop, kAutoPlay, kAutoPause) without
// restarting the clip. Returns an error message, or an empty string.
[[nodiscard]] QString setOption(application::ProjectManager& projectManager, const QUuid& inputId,
                                const char* key, bool value);

// Mutes or unmutes the input's audio channel (the M button of the Audio Mixer).
[[nodiscard]] QString setAudioMuted(application::ProjectManager& projectManager,
                                    const QUuid& inputId, bool muted);

// Audio follows video on or off (the AFV button of the Audio Mixer).
[[nodiscard]] QString setFollowsVideo(application::ProjectManager& projectManager,
                                      const QUuid& inputId, bool followsVideo);

// Credits roll: faster (positive steps) or slower, kCreditsSpeedStep pixels a second each,
// within the limits; applies while it rolls. Returns an error message, or an empty string.
inline constexpr int kCreditsSpeedStep = 10;
[[nodiscard]] QString changeCreditsSpeed(application::ProjectManager& projectManager, const QUuid& inputId, int steps);

// Play/pause; Play after the end starts again from the beginning.
void togglePlay(inputs::InputSource* source);
// Back to the first frame: a playing clip plays on from there, a stopped one stays stopped.
void restart(inputs::InputSource* source);

// Shows a page (from 1) of a document input, without a restart; beyond the ends the nearest
// one. Returns an error message, or an empty string.
[[nodiscard]] QString showPage(application::ProjectManager& projectManager, const inputs::InputManager& inputManager,
                               const QUuid& inputId, int page);
// The page a document input shows: its setting, within the document once its length is known.
[[nodiscard]] int shownPage(const application::InputDefinition& input, const inputs::InputSource* source);

} // namespace fusion::ui::clip
