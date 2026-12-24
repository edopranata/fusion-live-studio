#pragma once

#include "application/project_manager.h"
#include "replay/replay_manager.h"
#include "switcher/switcher.h"

#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>
#include <QVariantList>

namespace fusion::ui {

// Instant replay panel: buffer status, IN/OUT marks, the cut replays and the speed.
class ReplayViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("ReplayViewModel is provided by the application.")
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString bufferedText READ bufferedText NOTIFY clockChanged)
    Q_PROPERTY(bool hasMarkIn READ hasMarkIn NOTIFY changed)
    Q_PROPERTY(QString markInText READ markInText NOTIFY clockChanged)
    Q_PROPERTY(bool cutting READ cutting NOTIFY changed)
    Q_PROPERTY(double speed READ speed NOTIFY changed)
    Q_PROPERTY(QVariantList events READ events NOTIFY changed)
    Q_PROPERTY(int currentEvent READ currentEvent NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int replaySeconds READ replaySeconds NOTIFY changed)
    Q_PROPERTY(int bufferSeconds READ bufferSeconds NOTIFY changed)
    Q_PROPERTY(bool returnAfterReplay READ returnAfterReplay NOTIFY changed)
    Q_PROPERTY(int minReplaySeconds READ minReplaySeconds CONSTANT)
    Q_PROPERTY(int maxReplaySeconds READ maxReplaySeconds CONSTANT)
    Q_PROPERTY(int minBufferSeconds READ minBufferSeconds CONSTANT)
    Q_PROPERTY(int maxBufferSeconds READ maxBufferSeconds CONSTANT)

public:
    ReplayViewModel(application::ProjectManager& projectManager, replay::ReplayManager& replay,
                    switcher::Switcher& switcher, QObject* parent = nullptr);

    [[nodiscard]] bool available() const;
    [[nodiscard]] QString state() const;
    [[nodiscard]] QString bufferedText() const;
    [[nodiscard]] bool hasMarkIn() const { return m_replay.hasMarkIn(); }
    [[nodiscard]] QString markInText() const;
    [[nodiscard]] bool cutting() const { return m_replay.isCutting(); }
    [[nodiscard]] double speed() const { return m_replay.speed(); }
    [[nodiscard]] QVariantList events() const;
    [[nodiscard]] int currentEvent() const { return m_replay.currentEvent(); }
    [[nodiscard]] QString error() const;
    [[nodiscard]] int replaySeconds() const;
    [[nodiscard]] int bufferSeconds() const;
    // Program goes back to the source before the replay when the replay ends.
    [[nodiscard]] bool returnAfterReplay() const;
    [[nodiscard]] int minReplaySeconds() const { return application::kMinReplaySeconds; }
    [[nodiscard]] int maxReplaySeconds() const { return application::kMaxReplaySeconds; }
    [[nodiscard]] int minBufferSeconds() const { return application::kMinReplayBufferSeconds; }
    [[nodiscard]] int maxBufferSeconds() const { return application::kMaxReplayBufferSeconds; }

    Q_INVOKABLE void markIn();
    Q_INVOKABLE void markOut();
    Q_INVOKABLE void instantReplay();
    Q_INVOKABLE void loadEvent(int number);
    Q_INVOKABLE void setSpeed(double speed);
    // Puts the replay input on Preview, or takes it to Program with the project transition.
    Q_INVOKABLE void preview();
    Q_INVOKABLE void takeToProgram();
    Q_INVOKABLE void setReplaySeconds(int seconds);
    Q_INVOKABLE void setBufferSeconds(int seconds);
    Q_INVOKABLE void setReturnAfterReplay(bool enabled);

signals:
    void changed();
    void clockChanged();
    void errorOccurred(const QString& message);

private:
    [[nodiscard]] const application::InputDefinition* replayInput() const;
    void setInputOption(const char* key, int value);
    void setInputOption(const char* key, bool value);

    application::ProjectManager& m_projectManager;
    replay::ReplayManager& m_replay;
    switcher::Switcher& m_switcher;
    QTimer m_clock;
};

} // namespace fusion::ui
