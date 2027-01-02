#include "switcher/switcher.h"

#include <utility>

#include <iterator>

#include <algorithm>
#include <cmath>

#include "application/project_manager.h"
#include "core/logging.h"
#include "switcher/program_output.h"

namespace fusion::switcher {

namespace {

QString idText(const QUuid& id)
{
    return id.isNull() ? QStringLiteral("black") : id.toString(QUuid::WithoutBraces);
}

} // namespace

Switcher::Switcher(application::ProjectManager& projectManager, ProgramOutput& output,
                   QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_output(output),
      m_now([]() { return Clock::now(); })
{
    m_transitionTimer.setSingleShot(true);
    m_transitionTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_transitionTimer, &QTimer::timeout, this, &Switcher::onTransitionTimer);
    connect(&m_projectManager, &application::ProjectManager::projectOpened, this, &Switcher::reset);
    connect(&m_projectManager, &application::ProjectManager::projectChanged, this,
            &Switcher::onProjectChanged);
    connect(&m_projectManager, &application::ProjectManager::inputsChanged, this,
            &Switcher::onInputsChanged);
    connect(&m_projectManager, &application::ProjectManager::scenesChanged, this,
            &Switcher::onInputsChanged);
    // Whether Restore Layers would change anything follows the kept arrangement, the
    // layers on air and Program.
    connect(&m_projectManager, &application::ProjectManager::programLayersChanged, this,
            &Switcher::savedLayersChanged);
    connect(this, &Switcher::layersChanged, this, &Switcher::savedLayersChanged);
    connect(this, &Switcher::programChanged, this, &Switcher::savedLayersChanged);
    onProjectChanged();
    onInputsChanged();
}

Switcher::~Switcher() = default;

double Switcher::transitionProgress() const
{
    return m_transition ? switcher::transitionProgress(*m_transition, m_now()) : 0.0;
}

ProgramState Switcher::state() const
{
    ProgramState state{m_program, m_transition};
    for (std::size_t i = 0; i < m_layers.size(); ++i) {
        if (const auto* input = m_projectManager.findInput(m_layers[i])) {
            state.layers[i] = {input->id, application::layerPosition(*input), application::picturePlacement(*input)};
        }
    }
    const auto place = [&](const QUuid& id) {
        const auto* input = m_projectManager.findInput(id);
        const bool known = std::any_of(state.placed.begin(), state.placed.end(),
                                       [&](const PlacedInput& placed) { return placed.input == id; });
        if (!input || known) {
            return;
        }
        if (const auto placement = application::picturePlacement(*input); !placement.isDefault()) {
            state.placed.push_back({id, placement});
        }
    };
    place(m_program);
    if (m_transition) {
        place(m_transition->from);
        place(m_transition->to);
    }
    state.held = m_held;
    return state;
}

bool Switcher::isOnAir(const QUuid& inputId) const
{
    if (inputId.isNull()) {
        return false;
    }
    return inputId == m_program || layerOf(inputId) > 0 ||
           (m_transition && (m_transition->from == inputId || m_transition->to == inputId));
}

bool Switcher::isHeld(const QUuid& inputId) const
{
    return std::find(m_held.begin(), m_held.end(), inputId) != m_held.end();
}

bool Switcher::setHeld(const QUuid& inputId, bool held)
{
    if (held == isHeld(inputId)) {
        return true;
    }
    if (held) {
        if (!isOnAir(inputId)) {
            return false;
        }
        m_held.push_back(inputId);
    } else {
        std::erase(m_held, inputId);
    }
    publish();
    emit heldChanged();
    return true;
}

bool Switcher::toggleLayer(int layer, const QUuid& inputId)
{
    const application::InputDefinition* input = m_projectManager.findInput(inputId);
    if (layer < 1 || layer > kLayerCount || !input || !application::hasVideo(*input)) {
        return false;
    }
    const int current = layerOf(inputId);
    if (current > 0) {
        m_layers[static_cast<std::size_t>(current - 1)] = QUuid();
    }
    if (current != layer) {
        m_layers[static_cast<std::size_t>(layer - 1)] = inputId;
    }
    qCInfo(lcSwitcher).noquote() << "Layer" << layer << (current == layer ? "off:" : "on:") << input->name;
    publish();
    emit layersChanged();
    keepLayers();
    return true;
}

void Switcher::keepLayers()
{
    std::vector<application::SavedLayer> saved;
    for (int i = 0; i < kLayerCount; ++i) {
        if (!m_layers[static_cast<std::size_t>(i)].isNull()) {
            saved.push_back({i + 1, m_layers[static_cast<std::size_t>(i)]});
        }
    }
    if (auto kept = m_projectManager.setProgramLayers(std::move(saved)); !kept) {
        qCWarning(lcSwitcher).noquote() << "Cannot keep the layers:" << kept.error().description;
    }
}

std::array<QUuid, kLayerCount> Switcher::layersToRestore() const
{
    std::array<QUuid, kLayerCount> layers{};
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        return layers;
    }
    for (const application::SavedLayer& saved : project->programLayers) {
        const bool onProgram = saved.inputId == m_program || (m_transition && m_transition->to == saved.inputId);
        if (!onProgram && saved.layer >= 1 && saved.layer <= kLayerCount) {
            layers[static_cast<std::size_t>(saved.layer - 1)] = saved.inputId;
        }
    }
    return layers;
}

bool Switcher::canRestoreLayers() const
{
    const auto layers = layersToRestore();
    return layers != std::array<QUuid, kLayerCount>{} && layers != m_layers;
}

int Switcher::savedLayerCount() const
{
    const auto& project = m_projectManager.currentProject();
    return project ? static_cast<int>(project->programLayers.size()) : 0;
}

bool Switcher::restoreLayers()
{
    if (!canRestoreLayers()) {
        return false;
    }
    m_layers = layersToRestore();
    qCInfo(lcSwitcher) << "Layers restored:" << layerInputs().size() << "input(s)";
    publish();
    emit layersChanged();
    return true;
}

void Switcher::clearLayers()
{
    if (std::all_of(m_layers.begin(), m_layers.end(), [](const QUuid& id) { return id.isNull(); })) {
        return;
    }
    m_layers = {};
    qCInfo(lcSwitcher) << "All layers off";
    publish();
    emit layersChanged();
}

int Switcher::layerOf(const QUuid& inputId) const
{
    const auto it = std::find(m_layers.begin(), m_layers.end(), inputId);
    return inputId.isNull() || it == m_layers.end() ? 0 : static_cast<int>(it - m_layers.begin()) + 1;
}

std::vector<QUuid> Switcher::layerInputs() const
{
    std::vector<QUuid> inputs;
    std::copy_if(m_layers.begin(), m_layers.end(), std::back_inserter(inputs),
                 [](const QUuid& id) { return !id.isNull(); });
    return inputs;
}

bool Switcher::setPreview(const QUuid& inputId)
{
    if (!inputId.isNull() && !inputExists(inputId)) {
        return false;
    }
    if (inputId != m_preview) {
        m_preview = inputId;
        emit previewChanged();
    }
    return true;
}

void Switcher::cut()
{
    if (m_transition) {
        finishTransition();
        return;
    }
    if (m_preview.isNull() || m_preview == m_program) {
        return;
    }
    qCInfo(lcSwitcher).noquote() << "Cut" << idText(m_program) << "->" << idText(m_preview);
    swapTo(m_preview, m_program);
    publish();
}

void Switcher::autoTransition()
{
    if (isManualTransition()) {
        // AUTO takes over the T-bar's transition and runs the rest of it in time.
        const double done = *m_transition->position;
        const auto remaining = std::chrono::milliseconds(
            std::lround((1.0 - done) * static_cast<double>(m_transition->duration.count())));
        m_transition->position.reset();
        m_transition->start = m_now() - std::chrono::duration_cast<Clock::duration>(
                                            m_transition->duration - remaining);
        qCInfo(lcSwitcher) << "Auto finishes the T-bar transition in" << remaining.count() << "ms";
        if (remaining.count() <= 0) {
            finishTransition();
            return;
        }
        m_transitionTimer.start(static_cast<int>(remaining.count()));
        publish();
        emit manualPositionChanged();
        return;
    }
    if (m_transition || m_preview.isNull() || m_preview == m_program) {
        return;
    }
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        return;
    }
    const application::TransitionSettings settings = project->transition;
    if (settings.type == application::TransitionType::Cut) {
        cut();
        return;
    }

    m_transition = ActiveTransition{m_program, m_preview, settings.type, m_now(),
                                    std::chrono::milliseconds(settings.durationMs)};
    qCInfo(lcSwitcher).noquote() << "Auto" << application::transitionTypeName(settings.type)
                                 << idText(m_program) << "->" << idText(m_preview) << "in"
                                 << settings.durationMs << "ms";
    m_transitionTimer.start(settings.durationMs);
    publish();
    emit transitionChanged();
}

bool Switcher::moveTransition(double progress)
{
    progress = std::clamp(progress, 0.0, 1.0);
    if (m_transition && !isManualTransition()) {
        return false; // AUTO runs
    }
    if (!m_transition) {
        const auto& project = m_projectManager.currentProject();
        if (progress <= 0.0 || !project || m_preview.isNull() || m_preview == m_program) {
            return false;
        }
        // The T-bar moves the chosen transition by hand; with Cut chosen, a fade.
        const bool cut = project->transition.type == application::TransitionType::Cut;
        const auto duration = std::chrono::milliseconds(
            cut ? application::kDefaultTransitionDurationMs : project->transition.durationMs);
        m_transition = ActiveTransition{m_program, m_preview,
                                        cut ? application::TransitionType::Fade : project->transition.type,
                                        m_now(), duration, progress};
        qCInfo(lcSwitcher).noquote() << "T-bar" << idText(m_program) << "->" << idText(m_preview);
        if (progress >= 1.0) {
            finishTransition();
            return true;
        }
        publish();
        emit transitionChanged();
        return true;
    }
    if (progress >= 1.0) {
        finishTransition();
        return true;
    }
    if (progress <= 0.0) {
        // Back to the start: Program stays as it was.
        m_transition.reset();
        qCInfo(lcSwitcher) << "T-bar back: no switch";
        publish();
        emit transitionChanged();
        return true;
    }
    if (*m_transition->position == progress) {
        return false;
    }
    m_transition->position = progress;
    publish();
    emit manualPositionChanged();
    return true;
}

// Timers can fire a little early (Windows: by up to a timer tick, about 15 ms): the
// transition then waits for the rest of its time, so its last frames are not skipped.
void Switcher::onTransitionTimer()
{
    if (!m_transition) {
        return;
    }
    constexpr auto kMaxEarly = std::chrono::milliseconds(50);
    const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(
        m_transition->start + m_transition->duration - m_now());
    if (remaining.count() > 0 && remaining <= kMaxEarly) {
        m_transitionTimer.start(static_cast<int>(remaining.count()));
        return;
    }
    finishTransition();
}

void Switcher::finishTransition()
{
    if (!m_transition) {
        return;
    }
    m_transitionTimer.stop();
    const ActiveTransition finished = *std::exchange(m_transition, std::nullopt);
    swapTo(finished.to, finished.from);
    publish();
    emit transitionChanged();
}

void Switcher::swapTo(QUuid newProgram, QUuid previousProgram)
{
    // Preview takes the previous Program source; after switching from black it keeps the
    // source that just went to Program. Both change before any signal, so observers never
    // see a state in which a source that stays in use is neither on Preview nor on Program.
    m_program = newProgram;
    // An input on a layer that goes to Program leaves its layer: it is on air full screen
    // now, and the layer would only draw it a second time over it. With AUTO this happens
    // at the end of the transition, so the picture does not jump while it runs.
    const int layer = layerOf(newProgram);
    if (layer > 0) {
        m_layers[static_cast<std::size_t>(layer - 1)] = QUuid();
        qCInfo(lcSwitcher).noquote() << "Layer" << layer << "off: on Program now";
    }
    const bool previewMoves =
        !previousProgram.isNull() && inputExists(previousProgram) && m_preview != previousProgram;
    if (previewMoves) {
        m_preview = previousProgram;
    }
    emit programChanged();
    if (previewMoves) {
        emit previewChanged();
    }
    if (layer > 0) {
        emit layersChanged();
    }
}

void Switcher::shutdown()
{
    m_shutDown = true;
    m_transitionTimer.stop();
    m_output.stopBlocking();
}

void Switcher::setTimeSource(TimeSource timeSource)
{
    m_now = std::move(timeSource);
}

// An opened project starts with nothing on Program; onInputsChanged puts the first input
// on Preview.
void Switcher::reset()
{
    m_transitionTimer.stop();
    const bool transitioning = std::exchange(m_transition, std::nullopt).has_value();
    const bool hadProgram = !std::exchange(m_program, QUuid()).isNull();
    const bool hadPreview = !std::exchange(m_preview, QUuid()).isNull();
    const bool hadLayers = std::exchange(m_layers, {}) != std::array<QUuid, kLayerCount>{};
    publish();
    if (hadLayers) {
        emit layersChanged();
    }
    if (transitioning) {
        emit transitionChanged();
    }
    if (hadProgram) {
        emit programChanged();
    }
    if (hadPreview) {
        emit previewChanged();
    }
}

void Switcher::onProjectChanged()
{
    if (m_shutDown) {
        return;
    }
    const auto& project = m_projectManager.currentProject();
    if (project) {
        m_output.start(project->settings.video);
        publish();
    } else {
        m_output.stop();
    }
}

void Switcher::onInputsChanged()
{
    // Inputs and scenes are both sources: a transition involving a removed source ends now, so Program never refers to it.
    if (m_transition && (!inputExists(m_transition->to) ||
                         (!m_transition->from.isNull() && !inputExists(m_transition->from)))) {
        finishTransition();
    }
    bool layerRemoved = false;
    for (QUuid& layer : m_layers) {
        if (!layer.isNull() && !m_projectManager.findInput(layer)) {
            layer = QUuid();
            layerRemoved = true;
        }
    }
    if (state() != m_published) { // also a new place of a layer or picture
        publish();
    }
    if (layerRemoved) {
        emit layersChanged();
    }
    if (!m_program.isNull() && !inputExists(m_program)) {
        m_program = QUuid();
        emit programChanged();
        publish();
    }
    if (!m_preview.isNull() && !inputExists(m_preview)) {
        setPreview({});
    }
    // Keep something on Preview whenever the project has inputs.
    if (m_preview.isNull()) {
        setPreview(firstInput());
    }
}

void Switcher::publish()
{
    // A frozen input that went off air is live again the next time it is on air.
    if (std::erase_if(m_held, [this](const QUuid& id) { return !isOnAir(id); }) > 0) {
        QMetaObject::invokeMethod(this, &Switcher::heldChanged, Qt::QueuedConnection);
    }
    if (!m_shutDown && m_projectManager.hasProject()) {
        m_published = state();
        m_output.setState(m_published);
    }
}

bool Switcher::inputExists(const QUuid& inputId) const
{
    if (inputId.isNull()) {
        return false;
    }
    if (const application::InputDefinition* input = m_projectManager.findInput(inputId)) {
        return application::hasVideo(*input); // audio inputs are mixed, not switched
    }
    return m_projectManager.findScene(inputId) != nullptr;
}

QUuid Switcher::firstInput() const
{
    if (const auto& project = m_projectManager.currentProject()) {
        for (const auto& input : project->inputs) {
            if (application::hasVideo(input)) {
                return input.id;
            }
        }
    }
    return {};
}

} // namespace fusion::switcher
