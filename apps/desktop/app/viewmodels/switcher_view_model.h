#pragma once

#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QString>
#include <QTimer>
#include <QUuid>

#include <QVideoSink>

namespace fusion::application {
class ProjectManager;
}
namespace fusion::inputs {
class InputManager;
class InputSource;
} // namespace fusion::inputs
namespace fusion::scenes {
class SceneManager;
}
namespace fusion::switcher {
class ProgramOutput;
class Switcher;
} // namespace fusion::switcher

namespace fusion::ui {

// QML face of the live switcher: Preview/Program selection, CUT/AUTO, transition
// settings, the video routed to the Preview and Program monitors, and output monitoring.
// Preview and Program hold inputs or scenes; "input" in the property names means either.
class SwitcherViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("SwitcherViewModel is provided by the application.")

    Q_PROPERTY(QString previewInputId READ previewInputId NOTIFY previewChanged)
    Q_PROPERTY(QString previewInputName READ previewInputName NOTIFY previewChanged)
    Q_PROPERTY(QString programInputId READ programInputId NOTIFY programChanged)
    Q_PROPERTY(QString programInputName READ programInputName NOTIFY programChanged)
    Q_PROPERTY(bool previewIsScene READ previewIsScene NOTIFY previewChanged)
    // An input seen on Preview / Program (itself, in its scene, or for Program in a layer)
    // that lost its device or failed: "<name>: <status message>"; empty when all run. Shown
    // over the operator's monitor only, never in the output.
    Q_PROPERTY(QString previewProblem READ previewProblem NOTIFY problemsChanged)
    Q_PROPERTY(QString programProblem READ programProblem NOTIFY problemsChanged)
    Q_PROPERTY(bool canSwitch READ canSwitch NOTIFY canSwitchChanged)
    Q_PROPERTY(bool inTransition READ inTransition NOTIFY transitionChanged)
    Q_PROPERTY(double transitionProgress READ transitionProgress NOTIFY transitionProgressChanged)
    // The T-bar moves the transition by hand.
    Q_PROPERTY(bool manualTransition READ manualTransition NOTIFY transitionChanged)
    // Handle position of the T-bar (0–1). It rests at either end: after a transition made
    // with the T-bar, the far end is the start of the next one.
    Q_PROPERTY(double tBarValue READ tBarValue NOTIFY tBarChanged)
    Q_PROPERTY(QString transitionType READ transitionType NOTIFY transitionSettingsChanged)
    Q_PROPERTY(int transitionDurationMs READ transitionDurationMs NOTIFY transitionSettingsChanged)
    Q_PROPERTY(int minTransitionDurationMs READ minTransitionDurationMs CONSTANT)
    Q_PROPERTY(int maxTransitionDurationMs READ maxTransitionDurationMs CONSTANT)
    Q_PROPERTY(QString outputStatus READ outputStatus NOTIFY outputStatusChanged)
    Q_PROPERTY(QString outputMessage READ outputMessage NOTIFY outputStatusChanged)
    Q_PROPERTY(double outputFrameRate READ outputFrameRate NOTIFY outputStatsChanged)
    Q_PROPERTY(double targetFrameRate READ targetFrameRate NOTIFY outputStatsChanged)
    Q_PROPERTY(bool outputHealthy READ outputHealthy NOTIFY outputStatsChanged)

public:
    SwitcherViewModel(application::ProjectManager& projectManager,
                      inputs::InputManager& inputManager, scenes::SceneManager& sceneManager,
                      switcher::Switcher& switcher, switcher::ProgramOutput& output,
                      QObject* parent = nullptr);

    [[nodiscard]] QString previewInputId() const;
    [[nodiscard]] QString previewInputName() const;
    [[nodiscard]] QString programInputId() const;
    [[nodiscard]] QString programInputName() const;
    [[nodiscard]] bool previewIsScene() const;
    [[nodiscard]] QString previewProblem() const;
    [[nodiscard]] QString programProblem() const;
    [[nodiscard]] bool canSwitch() const;
    [[nodiscard]] bool inTransition() const;
    [[nodiscard]] double transitionProgress() const;
    [[nodiscard]] bool manualTransition() const;
    [[nodiscard]] double tBarValue() const { return m_tBarValue; }
    [[nodiscard]] QString transitionType() const;
    [[nodiscard]] int transitionDurationMs() const;
    [[nodiscard]] int minTransitionDurationMs() const;
    [[nodiscard]] int maxTransitionDurationMs() const;
    [[nodiscard]] QString outputStatus() const;
    [[nodiscard]] QString outputMessage() const;
    [[nodiscard]] double outputFrameRate() const;
    [[nodiscard]] double targetFrameRate() const;
    [[nodiscard]] bool outputHealthy() const;

    Q_INVOKABLE void cut();
    Q_INVOKABLE void autoTransition();
    // The T-bar handle moved to value (0–1).
    Q_INVOKABLE void moveTBar(double value);
    // "cut" or "fade".
    Q_INVOKABLE void setTransitionType(const QString& type);
    Q_INVOKABLE void setTransitionDuration(int durationMs);

    // Monitor sinks: Preview follows the preview input, Program shows the program output.
    Q_INVOKABLE void setPreviewSink(QVideoSink* sink);
    Q_INVOKABLE void setProgramSink(QVideoSink* sink);
    // More views of Preview / Program (display output, multiview). A sink may also be
    // destroyed without being removed.
    Q_INVOKABLE void addPreviewSink(QVideoSink* sink);
    Q_INVOKABLE void removePreviewSink(QVideoSink* sink);
    Q_INVOKABLE void addProgramSink(QVideoSink* sink);
    Q_INVOKABLE void removeProgramSink(QVideoSink* sink);

signals:
    void previewChanged();
    void programChanged();
    void canSwitchChanged();
    void transitionChanged();
    void transitionProgressChanged();
    void tBarChanged();
    void transitionSettingsChanged();
    void outputStatusChanged();
    void outputStatsChanged();
    void problemsChanged();

private:
    [[nodiscard]] QString problemOf(std::vector<QUuid> inputs) const;
    void onPreviewChanged();
    void onSourceReplaced(const QUuid& inputId);
    void onTransitionChanged();
    void updateTransitionSettings(int type, int durationMs);
    // Running source of an input or a scene.
    [[nodiscard]] inputs::InputSource* sourceOf(const QUuid& id) const;
    [[nodiscard]] QString sourceName(const QUuid& id) const;

    application::ProjectManager& m_projectManager;
    inputs::InputManager& m_inputManager;
    scenes::SceneManager& m_sceneManager;
    switcher::Switcher& m_switcher;
    switcher::ProgramOutput& m_output;
    QPointer<QVideoSink> m_previewSink;  // the main window's Preview monitor
    QPointer<QVideoSink> m_programSink;  // the main window's Program monitor
    QList<QPointer<QVideoSink>> m_extraPreviewSinks;
    QList<QPointer<QVideoSink>> m_extraProgramSinks;
    [[nodiscard]] QList<QVideoSink*> previewSinks();
    QUuid m_previewSourceId; // input or scene whose source currently feeds the preview sink
    QTimer m_progressTimer;
    // T-bar: the handle, whether its rest end is 1 (after a transition made with it), and
    // whether moveTBar is running (the transition it ends keeps the handle at its end).
    void setTBarValue(double value);
    [[nodiscard]] double tBarRest() const { return m_tBarFlipped ? 1.0 : 0.0; }
    double m_tBarValue = 0.0;
    bool m_tBarFlipped = false;
    bool m_tBarMoving = false;
};

} // namespace fusion::ui
