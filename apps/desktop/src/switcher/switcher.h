#pragma once

#include "switcher/program_state.h"

#include <QObject>
#include <QTimer>
#include <QUuid>

#include <array>
#include <functional>
#include <vector>
#include <optional>

namespace fusion::application {
class ProjectManager;
}

namespace fusion::switcher {

class ProgramOutput;

// Live switcher: owns the Preview and Program selection and runs transitions.
//
// Sources are inputs and scenes (Milestone 4); both are identified by their id.
//
// Preview and Program are separate states: selecting an input only changes Preview;
// Program changes only through cut() or autoTransition(). After a switch, Preview holds
// the previous Program input (as on hardware switchers), so pressing CUT again returns.
//
// The switcher tells the ProgramOutput what to render; it starts the output when a
// project is open (at the project's format) and stops it when the project closes.
// Use from the UI thread.
class Switcher : public QObject {
    Q_OBJECT

public:
    using TimeSource = std::function<Clock::time_point()>;

    Switcher(application::ProjectManager& projectManager, ProgramOutput& output,
             QObject* parent = nullptr);
    ~Switcher() override;

    [[nodiscard]] const QUuid& preview() const { return m_preview; }
    [[nodiscard]] const QUuid& program() const { return m_program; }
    [[nodiscard]] bool isTransitioning() const { return m_transition.has_value(); }
    [[nodiscard]] const std::optional<ActiveTransition>& transition() const { return m_transition; }
    // Progress of the running transition (0–1), or 0 when none is running.
    [[nodiscard]] double transitionProgress() const;
    [[nodiscard]] ProgramState state() const;

    // Puts a source (an input or a scene) of the open project on Preview; a null id clears
    // Preview. Returns false if the source does not exist.
    bool setPreview(const QUuid& inputId);
    // Switches Preview to Program instantly. Completes a running transition first.
    void cut();
    // Runs the project's transition (fade or cut) from Program to Preview. Ignored while
    // a transition is running, except one moved by hand: AUTO finishes it from where it is.
    void autoTransition();

    // T-bar: moves a transition from Program to Preview by hand. Above 0 starts it (a fade,
    // also when the project's transition is Cut), 1 finishes it like AUTO, 0 takes it back
    // with Program unchanged. Ignored while AUTO runs. Returns false when nothing moved.
    bool moveTransition(double progress);
    // True while the running transition is moved by hand.
    [[nodiscard]] bool isManualTransition() const { return m_transition && m_transition->position.has_value(); }

    // Program layers 1 to kLayerCount. An input is on one layer at most; a layer takes one
    // input (with video). toggleLayer puts the input there, or takes it off if it is there.
    // Layers are live state like Program: not saved, empty in an opened project. An input
    // that goes to Program leaves its layer (with AUTO when the transition ends).
    bool toggleLayer(int layer, const QUuid& inputId);
    void clearLayers();
    // The project keeps the arrangement the operator made with toggleLayer (not with
    // clearLayers, nor an input that left its layer for Program), so that restoreLayers
    // shows it again, also after the project is opened. Inputs on Program stay off their
    // layer. Returns false when there is nothing to restore.
    bool restoreLayers();
    // True when restoreLayers would change the layers.
    [[nodiscard]] bool canRestoreLayers() const;
    // Inputs in the kept arrangement.
    [[nodiscard]] int savedLayerCount() const;
    // Layer of an input, 0 if it is on none.
    [[nodiscard]] int layerOf(const QUuid& inputId) const;
    // Inputs on layers: on air whatever Program shows.
    [[nodiscard]] std::vector<QUuid> layerInputs() const;

    // Freeze on air: Program keeps the input's last picture while the input itself goes on
    // (its tile and Preview stay live, e.g. to log in to a page or find a document's page).
    // Only for an input on air (Program, a running transition, a layer); it ends by itself
    // when the input goes off air. Live state, not saved. Returns false if not on air.
    bool setHeld(const QUuid& inputId, bool held);
    [[nodiscard]] bool isHeld(const QUuid& inputId) const;
    [[nodiscard]] bool isOnAir(const QUuid& inputId) const;

    // Stops the program output synchronously (application shutdown).
    void shutdown();

    // Replaces the clock (tests).
    void setTimeSource(TimeSource timeSource);

signals:
    void previewChanged();
    void programChanged();
    // A transition started or finished.
    void transitionChanged();
    // The T-bar moved the running transition (not emitted when it starts or ends).
    void manualPositionChanged();
    // An input went on or off a layer.
    void layersChanged();
    // The kept arrangement changed (or whether it differs from the layers on air).
    void savedLayersChanged();
    // An input was frozen on air or is no longer.
    void heldChanged();

private:
    void onProjectChanged();
    void reset();
    void onInputsChanged();
    // The layers restoreLayers would show.
    [[nodiscard]] std::array<QUuid, kLayerCount> layersToRestore() const;
    void keepLayers();
    void onTransitionTimer();
    void finishTransition();
    void swapTo(QUuid newProgram, QUuid previousProgram); // by value: callers pass members
    void publish();
    // True for an input or a scene of the open project.
    [[nodiscard]] bool inputExists(const QUuid& inputId) const;
    [[nodiscard]] QUuid firstInput() const;

    application::ProjectManager& m_projectManager;
    ProgramOutput& m_output;
    TimeSource m_now;
    QTimer m_transitionTimer;
    QUuid m_preview;
    QUuid m_program;
    std::optional<ActiveTransition> m_transition;
    std::array<QUuid, kLayerCount> m_layers;
    std::vector<QUuid> m_held;
    ProgramState m_published;
    bool m_shutDown = false;
};

} // namespace fusion::switcher
