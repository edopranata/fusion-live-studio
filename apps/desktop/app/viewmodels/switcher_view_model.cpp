#include "switcher_view_model.h"

#include "application/project_manager.h"
#include "core/logging.h"
#include "inputs/input_manager.h"
#include "inputs/input_source.h"
#include "scenes/scene_manager.h"
#include "scenes/scene_source.h"
#include "switcher/program_output.h"
#include "switcher/switcher.h"

#include <algorithm>

namespace fusion::ui {

using application::TransitionType;

namespace {

// Refresh rate of the transition progress indicator.
constexpr int kProgressIntervalMs = 33;

QString idText(const QUuid& id)
{
    return id.isNull() ? QString() : id.toString(QUuid::WithoutBraces);
}

} // namespace

SwitcherViewModel::SwitcherViewModel(application::ProjectManager& projectManager,
                                     inputs::InputManager& inputManager,
                                     scenes::SceneManager& sceneManager,
                                     switcher::Switcher& switcher, switcher::ProgramOutput& output,
                                     QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_inputManager(inputManager),
      m_sceneManager(sceneManager), m_switcher(switcher), m_output(output)
{
    m_progressTimer.setInterval(kProgressIntervalMs);
    connect(&m_progressTimer, &QTimer::timeout, this, &SwitcherViewModel::transitionProgressChanged);

    connect(&m_switcher, &switcher::Switcher::previewChanged, this,
            &SwitcherViewModel::onPreviewChanged);
    connect(&m_switcher, &switcher::Switcher::programChanged, this, [this]() {
        emit programChanged();
        emit canSwitchChanged();
    });
    connect(&m_switcher, &switcher::Switcher::transitionChanged, this,
            &SwitcherViewModel::onTransitionChanged);
    // The T-bar moved, or AUTO took over its transition.
    connect(&m_switcher, &switcher::Switcher::manualPositionChanged, this,
            &SwitcherViewModel::onTransitionChanged);
    connect(&m_projectManager, &application::ProjectManager::transitionChanged, this,
            &SwitcherViewModel::transitionSettingsChanged);
    // Input and scene names may change.
    const auto namesChanged = [this]() {
        emit previewChanged();
        emit programChanged();
    };
    connect(&m_projectManager, &application::ProjectManager::inputsChanged, this, namesChanged);
    connect(&m_projectManager, &application::ProjectManager::scenesChanged, this, namesChanged);
    connect(&m_inputManager, &inputs::InputManager::sourceReplaced, this,
            &SwitcherViewModel::onSourceReplaced);
    connect(&m_sceneManager, &scenes::SceneManager::sourceReplaced, this,
            &SwitcherViewModel::onSourceReplaced);
    connect(&m_output, &switcher::ProgramOutput::statusChanged, this,
            &SwitcherViewModel::outputStatusChanged);
    // What is seen on the monitors, and how its inputs are doing.
    for (const auto signal : {&switcher::Switcher::previewChanged, &switcher::Switcher::programChanged,
                              &switcher::Switcher::layersChanged}) {
        connect(&m_switcher, signal, this, &SwitcherViewModel::problemsChanged);
    }
    connect(&m_projectManager, &application::ProjectManager::inputsChanged, this, &SwitcherViewModel::problemsChanged);
    connect(&m_projectManager, &application::ProjectManager::scenesChanged, this, &SwitcherViewModel::problemsChanged);
    connect(&m_inputManager, &inputs::InputManager::sourceStatusChanged, this, &SwitcherViewModel::problemsChanged);
    connect(&m_output, &switcher::ProgramOutput::statsChanged, this,
            &SwitcherViewModel::outputStatsChanged);
}

QString SwitcherViewModel::previewInputId() const
{
    return idText(m_switcher.preview());
}

QString SwitcherViewModel::previewInputName() const
{
    return sourceName(m_switcher.preview());
}

QString SwitcherViewModel::problemOf(std::vector<QUuid> inputs) const
{
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        return {};
    }
    QStringList problems;
    for (const QUuid& id : inputs) {
        const inputs::InputSource* source = m_inputManager.source(id);
        const application::InputDefinition* input = m_projectManager.findInput(id);
        if (!source || !input || !input->enabled) {
            continue;
        }
        const inputs::InputStatus status = source->status();
        if (status != inputs::InputStatus::Disconnected && status != inputs::InputStatus::Error) {
            continue;
        }
        const QString why = source->statusMessage().isEmpty()
                                ? (status == inputs::InputStatus::Error ? tr("failed") : tr("disconnected"))
                                : source->statusMessage().section(QLatin1Char('\n'), 0, 0); // without the advice
        problems.append(QStringLiteral("%1: %2").arg(input->name, why));
    }
    return problems.join(QStringLiteral("\n"));
}

QString SwitcherViewModel::previewProblem() const
{
    const auto& project = m_projectManager.currentProject();
    return project ? problemOf(application::onAirInputs(*project, m_switcher.preview())) : QString();
}

QString SwitcherViewModel::programProblem() const
{
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        return {};
    }
    std::vector<QUuid> inputs = application::onAirInputs(*project, m_switcher.program());
    for (const QUuid& id : m_switcher.layerInputs()) {
        if (std::find(inputs.begin(), inputs.end(), id) == inputs.end()) {
            inputs.push_back(id);
        }
    }
    return problemOf(std::move(inputs));
}

bool SwitcherViewModel::previewIsScene() const
{
    return m_projectManager.findScene(m_switcher.preview()) != nullptr;
}

QString SwitcherViewModel::programInputId() const
{
    return idText(m_switcher.program());
}

QString SwitcherViewModel::programInputName() const
{
    return sourceName(m_switcher.program());
}

inputs::InputSource* SwitcherViewModel::sourceOf(const QUuid& id) const
{
    if (inputs::InputSource* input = m_inputManager.source(id)) {
        return input;
    }
    return m_sceneManager.source(id);
}

QString SwitcherViewModel::sourceName(const QUuid& id) const
{
    if (const auto* input = m_projectManager.findInput(id)) {
        return input->name;
    }
    const auto* scene = m_projectManager.findScene(id);
    return scene ? scene->name : QString();
}

bool SwitcherViewModel::canSwitch() const
{
    return !m_switcher.preview().isNull() && m_switcher.preview() != m_switcher.program();
}

bool SwitcherViewModel::inTransition() const
{
    return m_switcher.isTransitioning();
}

double SwitcherViewModel::transitionProgress() const
{
    return m_switcher.transitionProgress();
}

bool SwitcherViewModel::manualTransition() const
{
    return m_switcher.isManualTransition();
}

QString SwitcherViewModel::transitionType() const
{
    const auto& project = m_projectManager.currentProject();
    return application::transitionTypeName(project ? project->transition.type
                                                   : application::TransitionSettings{}.type);
}

int SwitcherViewModel::transitionDurationMs() const
{
    const auto& project = m_projectManager.currentProject();
    return project ? project->transition.durationMs : application::kDefaultTransitionDurationMs;
}

int SwitcherViewModel::minTransitionDurationMs() const
{
    return application::kMinTransitionDurationMs;
}

int SwitcherViewModel::maxTransitionDurationMs() const
{
    return application::kMaxTransitionDurationMs;
}

QString SwitcherViewModel::outputStatus() const
{
    return switcher::outputStatusName(m_output.status());
}

QString SwitcherViewModel::outputMessage() const
{
    return m_output.statusMessage();
}

double SwitcherViewModel::outputFrameRate() const
{
    return m_output.measuredFrameRate();
}

double SwitcherViewModel::targetFrameRate() const
{
    return m_output.targetFrameRate();
}

bool SwitcherViewModel::outputHealthy() const
{
    return m_output.isFrameRateHealthy();
}

void SwitcherViewModel::cut()
{
    m_switcher.cut();
}

void SwitcherViewModel::autoTransition()
{
    m_switcher.autoTransition();
}

void SwitcherViewModel::moveTBar(double value)
{
    value = std::clamp(value, 0.0, 1.0);
    const double progress = m_tBarFlipped ? 1.0 - value : value;
    m_tBarMoving = true;
    const bool moved = m_switcher.moveTransition(progress);
    m_tBarMoving = false;
    if (m_switcher.isManualTransition()) {
        setTBarValue(value);
        return;
    }
    if (moved && !m_switcher.isTransitioning() && progress >= 1.0) {
        // Done with the T-bar: the handle stays at this end, the next transition starts here.
        m_tBarFlipped = !m_tBarFlipped;
    }
    // No transition (back at the start, refused, AUTO running): the handle rests.
    setTBarValue(tBarRest());
}

void SwitcherViewModel::setTBarValue(double value)
{
    if (value == m_tBarValue) {
        return;
    }
    m_tBarValue = value;
    emit tBarChanged();
}

void SwitcherViewModel::setTransitionType(const QString& type)
{
    const auto parsed = application::transitionTypeFromName(type);
    if (!parsed) {
        qCWarning(lcUi) << "Unknown transition type" << type;
        return;
    }
    updateTransitionSettings(static_cast<int>(*parsed), transitionDurationMs());
}

void SwitcherViewModel::setTransitionDuration(int durationMs)
{
    const auto& project = m_projectManager.currentProject();
    const TransitionType type = project ? project->transition.type : TransitionType::Fade;
    updateTransitionSettings(static_cast<int>(type), durationMs);
}

void SwitcherViewModel::updateTransitionSettings(int type, int durationMs)
{
    if (!m_projectManager.hasProject()) {
        return;
    }
    const auto result = m_projectManager.updateTransition(
        {static_cast<TransitionType>(type),
         std::clamp(durationMs, application::kMinTransitionDurationMs,
                    application::kMaxTransitionDurationMs)});
    if (!result) {
        qCWarning(lcUi).noquote() << result.error().toString();
    }
}

QList<QVideoSink*> SwitcherViewModel::previewSinks()
{
    m_extraPreviewSinks.removeAll(QPointer<QVideoSink>());
    QList<QVideoSink*> sinks;
    if (m_previewSink) {
        sinks.append(m_previewSink.data());
    }
    for (const QPointer<QVideoSink>& sink : m_extraPreviewSinks) {
        sinks.append(sink.data());
    }
    return sinks;
}

void SwitcherViewModel::setPreviewSink(QVideoSink* sink)
{
    if (m_previewSink == sink) {
        return;
    }
    if (m_previewSink) {
        if (inputs::InputSource* source = sourceOf(m_previewSourceId)) {
            source->removeVideoSink(m_previewSink);
        }
    }
    m_previewSink = sink;
    if (m_previewSink) {
        if (inputs::InputSource* source = sourceOf(m_previewSourceId)) {
            source->addVideoSink(m_previewSink);
        }
    }
    onPreviewChanged();
}

void SwitcherViewModel::addPreviewSink(QVideoSink* sink)
{
    if (!sink || sink == m_previewSink || m_extraPreviewSinks.contains(sink)) {
        return;
    }
    m_extraPreviewSinks.append(sink);
    if (inputs::InputSource* source = sourceOf(m_previewSourceId)) {
        source->addVideoSink(sink);
    }
}

void SwitcherViewModel::removePreviewSink(QVideoSink* sink)
{
    if (!sink || !m_extraPreviewSinks.removeAll(sink)) {
        return;
    }
    if (inputs::InputSource* source = sourceOf(m_previewSourceId)) {
        source->removeVideoSink(sink);
    }
}

void SwitcherViewModel::setProgramSink(QVideoSink* sink)
{
    if (m_programSink == sink) {
        return;
    }
    if (m_programSink) {
        m_output.removeVideoSink(m_programSink);
    }
    m_programSink = sink;
    if (m_programSink) {
        m_output.addVideoSink(m_programSink);
    }
}

void SwitcherViewModel::addProgramSink(QVideoSink* sink)
{
    if (!sink || sink == m_programSink || m_extraProgramSinks.contains(sink)) {
        return;
    }
    m_extraProgramSinks.removeAll(QPointer<QVideoSink>());
    m_extraProgramSinks.append(sink);
    m_output.addVideoSink(sink);
}

void SwitcherViewModel::removeProgramSink(QVideoSink* sink)
{
    if (sink && m_extraProgramSinks.removeAll(sink)) {
        m_output.removeVideoSink(sink);
    }
}

void SwitcherViewModel::onPreviewChanged()
{
    const QUuid previewId = m_switcher.preview();
    if (previewId != m_previewSourceId) {
        inputs::InputSource* old = sourceOf(m_previewSourceId);
        inputs::InputSource* source = sourceOf(previewId);
        for (QVideoSink* sink : previewSinks()) {
            if (old) {
                old->removeVideoSink(sink);
            }
            sink->setVideoFrame(QVideoFrame());
            if (source) {
                source->addVideoSink(sink);
            }
        }
        m_previewSourceId = previewId;
    }
    emit previewChanged();
    emit canSwitchChanged();
}

void SwitcherViewModel::onSourceReplaced(const QUuid& inputId)
{
    if (inputId != m_previewSourceId) {
        return;
    }
    if (inputs::InputSource* source = sourceOf(inputId)) {
        for (QVideoSink* sink : previewSinks()) {
            source->addVideoSink(sink);
        }
    }
}

void SwitcherViewModel::onTransitionChanged()
{
    if (!m_switcher.isTransitioning() && !m_tBarMoving) {
        // AUTO or CUT ended the transition: the T-bar handle goes back to rest.
        setTBarValue(tBarRest());
    }
    // A T-bar transition moves only with the handle.
    if (m_switcher.isTransitioning() && !m_switcher.isManualTransition()) {
        m_progressTimer.start();
    } else {
        m_progressTimer.stop();
    }
    emit transitionChanged();
    emit transitionProgressChanged();
}

} // namespace fusion::ui
