#pragma once

#include <QObject>
#include <QUuid>

#include <vector>

namespace fusion::application {
class ProjectManager;
}
namespace fusion::inputs {
class InputManager;
}
namespace fusion::switcher {
class Switcher;
}

namespace fusion::playback {

// Starts and stops clips (video files) as they go on and off air, like vMix's AutoPlay:
//
// - A clip goes on air when it is on Program, directly or as a visible layer of the
//   Program scene, and during an AUTO transition when it is in the incoming source.
//   With auto play (default) it starts playing then.
// - When it goes off air (after the transition has finished), with auto pause (default)
//   it pauses and returns to its first frame, ready for the next time.
// - A clip that is not on air stays where the operator left it: Preview and the tiles
//   show its frame, and Play on the Preview controls rehearses it.
// - A replay that has played to its end on Program returns Program to the source it came
//   from (with the project's transition), unless the replay input's option is off. The
//   replay buffer records Program: a finished replay held on Program would otherwise be
//   the picture of the next replay. Nothing happens when the operator switched before the
//   end, when the replay did not play (auto play off), or when that source is gone.
//
// Cameras and other live sources are not affected. Use from the UI thread.
class PlaybackDirector : public QObject {
    Q_OBJECT

public:
    PlaybackDirector(application::ProjectManager& projectManager, switcher::Switcher& switcher,
                     inputs::InputManager& inputManager, QObject* parent = nullptr);
    ~PlaybackDirector() override;

    // Inputs currently on air (Program, plus both sides of a running transition).
    [[nodiscard]] const std::vector<QUuid>& onAir() const { return m_onAir; }
    [[nodiscard]] bool isOnAir(const QUuid& inputId) const;

private:
    void update();
    void onSourceReplaced(const QUuid& inputId);
    void onProgramChanged();
    void onPlaybackChanged(const QUuid& inputId);
    [[nodiscard]] bool isReplay(const QUuid& sourceId) const;

    application::ProjectManager& m_projectManager;
    switcher::Switcher& m_switcher;
    inputs::InputManager& m_inputManager;
    std::vector<QUuid> m_onAir;
    QUuid m_program;        // Program as last seen
    QUuid m_returnTo;       // source before the replay now on Program, or null
    bool m_replayPlayed = false; // the replay on Program has played since it went there
};

} // namespace fusion::playback
