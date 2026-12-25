#pragma once

#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QString>
#include <QUuid>

namespace fusion::application {
class ProjectManager;
}
namespace fusion::inputs {
class InputManager;
class InputSource;
} // namespace fusion::inputs
namespace fusion::playback {
class PlaybackDirector;
}
namespace fusion::switcher {
class Switcher;
}

namespace fusion::ui {

// Transport controls of the clip on Preview or on Program (shown under that monitor):
// play/pause, restart, seek, remaining time, audio mute, loop, auto play and auto pause;
// for a credits roll also its speed, for a slideshow the picture shown, for a playlist the
// file playing.
// Inactive when the monitor holds a live input or a scene. When Preview and Program show
// the same clip, both models control the same source and show the same state.
class PlaybackControlModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("PlaybackControlModel is provided by the application.")

    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString inputId READ inputId NOTIFY changed)
    Q_PROPERTY(bool playing READ playing NOTIFY changed)
    Q_PROPERTY(bool ended READ ended NOTIFY changed)
    Q_PROPERTY(double positionMs READ positionMs NOTIFY changed)
    Q_PROPERTY(double durationMs READ durationMs NOTIFY changed)
    Q_PROPERTY(bool loop READ loop NOTIFY changed)
    Q_PROPERTY(bool autoPlay READ autoPlay NOTIFY changed)
    Q_PROPERTY(bool autoPause READ autoPause NOTIFY changed)
    Q_PROPERTY(bool audioMuted READ audioMuted NOTIFY changed)
    Q_PROPERTY(bool hasAudio READ hasAudio NOTIFY changed)
    // Audio follows video (AFV): heard only while on Program. With AFV off a clip playing
    // on Preview is heard too (a backsound).
    Q_PROPERTY(bool followsVideo READ followsVideo NOTIFY changed)
    Q_PROPERTY(bool onAir READ onAir NOTIFY changed)
    // Credits roll (a text input with a transport): no loop or audio, but a speed in
    // pixels a second on a 1080-line picture.
    Q_PROPERTY(bool credits READ credits NOTIFY changed)
    Q_PROPERTY(int speed READ speed NOTIFY changed)
    // Slideshow: the picture shown (from 1) of how many; previous and next picture.
    // Playlist: the same for its files, with the name of the file playing.
    Q_PROPERTY(bool slideshow READ slideshow NOTIFY changed)
    Q_PROPERTY(bool playlist READ playlist NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(int page READ page NOTIFY changed)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY changed)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

public:
    enum class Monitor { Preview, Program };

    PlaybackControlModel(application::ProjectManager& projectManager,
                         inputs::InputManager& inputManager, switcher::Switcher& switcher,
                         playback::PlaybackDirector& director, Monitor monitor = Monitor::Preview,
                         QObject* parent = nullptr);

    [[nodiscard]] bool available() const;
    [[nodiscard]] QString inputId() const;
    [[nodiscard]] bool playing() const;
    [[nodiscard]] bool ended() const;
    [[nodiscard]] double positionMs() const;
    [[nodiscard]] double durationMs() const;
    [[nodiscard]] bool loop() const;
    [[nodiscard]] bool autoPlay() const;
    [[nodiscard]] bool autoPause() const;
    [[nodiscard]] bool audioMuted() const;
    [[nodiscard]] bool hasAudio() const;
    [[nodiscard]] bool followsVideo() const;
    [[nodiscard]] bool onAir() const;
    [[nodiscard]] bool credits() const;
    [[nodiscard]] int speed() const;
    [[nodiscard]] bool slideshow() const;
    [[nodiscard]] bool playlist() const;
    [[nodiscard]] QString title() const;
    [[nodiscard]] int page() const;
    [[nodiscard]] int pageCount() const;
    [[nodiscard]] const QString& lastError() const { return m_lastError; }

    Q_INVOKABLE void togglePlay();
    Q_INVOKABLE void restart();
    Q_INVOKABLE void seek(double positionMs);
    Q_INVOKABLE void setLoop(bool loop);
    Q_INVOKABLE void setAutoPlay(bool autoPlay);
    Q_INVOKABLE void setAutoPause(bool autoPause);
    Q_INVOKABLE void setAudioMuted(bool muted);
    Q_INVOKABLE void setFollowsVideo(bool followsVideo);
    // Credits: faster (positive) or slower by this many steps; applies while rolling.
    Q_INVOKABLE void changeSpeed(int steps);
    Q_INVOKABLE void previousPicture();
    Q_INVOKABLE void nextPicture();

signals:
    void changed();
    void lastErrorChanged();

private:
    void follow();
    [[nodiscard]] inputs::InputSource* source() const;
    void report(const QString& error);

    application::ProjectManager& m_projectManager;
    inputs::InputManager& m_inputManager;
    switcher::Switcher& m_switcher;
    playback::PlaybackDirector& m_director;
    Monitor m_monitor;
    QUuid m_inputId; // clip on the monitor, or null
    QPointer<inputs::InputSource> m_source;
    QString m_lastError;
};

} // namespace fusion::ui
