#include "picture_editor_model.h"

#include "application/project_manager.h"
#include "core/logging.h"
#include "inputs/input_manager.h"
#include "inputs/input_source.h"
#include "switcher/switcher.h"

#include <QVariantMap>

#include <algorithm>
#include <utility>

namespace fusion::ui {

using application::PictureFit;
using application::PicturePlacement;

namespace {

constexpr int kStoreMs = 33;

} // namespace

namespace {

// Sets a timing setting (ms) on the input and on every other input of the same camera:
// inputs of one camera share it (and its pictures) while running, so its timing is the
// camera's, and their pictures and sounds stay together.
void setOnInputsOfTheCamera(application::ProjectManager& projects, const application::InputDefinition& input,
                            const char* key, int ms, int (*current)(const application::InputDefinition&),
                            const char* failure)
{
    std::vector<application::InputDefinition> changed{input};
    if (const auto& project = projects.currentProject()) {
        for (const auto& other : project->inputs) {
            if (other.id != input.id && application::sameCamera(other, input) && current(other) != ms) {
                changed.push_back(other);
            }
        }
    }
    for (auto& changedInput : changed) {
        changedInput.settings.insert(QLatin1String(key), ms);
        if (const auto result = projects.updateInput(changedInput); !result) {
            qCWarning(lcUi).noquote() << failure << result.error().description;
        }
    }
}

} // namespace

PictureEditorModel::PictureEditorModel(application::ProjectManager& projectManager,
                                       inputs::InputManager& inputManager, switcher::Switcher& switcher,
                                       QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_inputManager(inputManager), m_switcher(switcher)
{
    m_storeTimer.setSingleShot(true);
    m_storeTimer.setInterval(kStoreMs);
    connect(&m_storeTimer, &QTimer::timeout, this, &PictureEditorModel::store);
    connect(&m_projectManager, &application::ProjectManager::inputsChanged, this, &PictureEditorModel::refresh);
    connect(&m_projectManager, &application::ProjectManager::projectChanged, this, &PictureEditorModel::refresh);
    connect(&m_switcher, &switcher::Switcher::previewChanged, this, &PictureEditorModel::refresh);
    connect(&m_switcher, &switcher::Switcher::programChanged, this, &PictureEditorModel::changed);
    connect(&m_switcher, &switcher::Switcher::layersChanged, this, &PictureEditorModel::changed);
    connect(&m_switcher, &switcher::Switcher::transitionChanged, this, &PictureEditorModel::changed);
    connect(&m_inputManager, &inputs::InputManager::sourceReplaced, this, [this](const QUuid& id) {
        if (id == m_inputId) {
            attachSource();
        }
    });
    refresh();
}

QString PictureEditorModel::inputName() const
{
    const auto* input = m_projectManager.findInput(m_inputId);
    return input ? input->name : QString();
}

bool PictureEditorModel::onProgram() const
{
    const auto& transition = m_switcher.transition();
    return active() && (m_switcher.program() == m_inputId || m_switcher.layerOf(m_inputId) > 0 ||
                        (transition && (transition->from == m_inputId || transition->to == m_inputId)));
}

int PictureEditorModel::layer() const
{
    return active() ? m_switcher.layerOf(m_inputId) : 0;
}

QString PictureEditorModel::layerPosition() const
{
    const auto* input = m_projectManager.findInput(m_inputId);
    return input ? application::layerPositionName(application::layerPosition(*input)) : QString();
}

bool PictureEditorModel::delayAvailable() const
{
    const auto* input = m_projectManager.findInput(m_inputId);
    return input && application::canDelayPicture(*input);
}

int PictureEditorModel::delayMs() const
{
    const auto* input = m_projectManager.findInput(m_inputId);
    return input ? application::pictureDelayMs(*input) : 0;
}

void PictureEditorModel::setDelayMs(int ms)
{
    const auto* input = m_projectManager.findInput(m_inputId);
    ms = std::clamp(ms, 0, application::kMaxPictureDelayMs);
    if (!input || !application::canDelayPicture(*input) || application::pictureDelayMs(*input) == ms) {
        return;
    }
    setOnInputsOfTheCamera(m_projectManager, *input, application::input_settings::kPictureDelay, ms,
                           application::pictureDelayMs, "Cannot change the delay:");
}

bool PictureEditorModel::soundLateAvailable() const
{
    const auto* input = m_projectManager.findInput(m_inputId);
    return input && application::canSetSoundLate(*input);
}

int PictureEditorModel::soundLateMs() const
{
    const auto* input = m_projectManager.findInput(m_inputId);
    return input ? application::soundLateMs(*input) : 0;
}

void PictureEditorModel::setSoundLateMs(int ms)
{
    const auto* input = m_projectManager.findInput(m_inputId);
    ms = std::clamp(ms, 0, application::kMaxSoundLateMs);
    if (!input || !application::canSetSoundLate(*input) || application::soundLateMs(*input) == ms) {
        return;
    }
    setOnInputsOfTheCamera(m_projectManager, *input, application::input_settings::kSoundLate, ms,
                           application::soundLateMs, "Cannot change how late the sound is:");
}

void PictureEditorModel::useOnLayer()
{
    const auto* input = m_projectManager.findInput(m_inputId);
    if (!input || application::layerPosition(*input) == application::LayerPosition::Auto) {
        return;
    }
    application::InputDefinition changedInput = *input;
    changedInput.settings.insert(QLatin1String(application::input_settings::kLayerPosition),
                                 application::layerPositionName(application::LayerPosition::Auto));
    if (const auto result = m_projectManager.updateInput(changedInput); !result) {
        qCWarning(lcUi).noquote() << result.error().toString();
    }
}

application::PictureGeometry PictureEditorModel::geometry() const
{
    const auto& project = m_projectManager.currentProject();
    if (!project || m_sourceSize.isEmpty() || project->settings.video.height <= 0) {
        return application::pictureGeometry(m_placement, 1.0, 1.0);
    }
    return application::pictureGeometry(
        m_placement, static_cast<double>(m_sourceSize.width()) / m_sourceSize.height(),
        static_cast<double>(project->settings.video.width) / project->settings.video.height);
}

QVariant PictureEditorModel::placement() const
{
    if (!active() || m_placement.isDefault()) {
        return QVariant::fromValue(nullptr);
    }
    const application::PictureGeometry g = geometry();
    return QVariantMap{{QStringLiteral("x"), g.x},
                       {QStringLiteral("y"), g.y},
                       {QStringLiteral("width"), g.width},
                       {QStringLiteral("height"), g.height},
                       {QStringLiteral("sourceX"), g.sourceX},
                       {QStringLiteral("sourceY"), g.sourceY},
                       {QStringLiteral("sourceWidth"), g.sourceWidth},
                       {QStringLiteral("sourceHeight"), g.sourceHeight},
                       {QStringLiteral("borderWidth"), m_placement.style.borderWidth},
                       {QStringLiteral("borderColor"), borderColor()},
                       {QStringLiteral("cornerRadius"), m_placement.style.cornerRadius},
                       {QStringLiteral("opacity"), m_placement.style.opacity},
                       {QStringLiteral("mirror"), m_placement.style.mirror},
                       {QStringLiteral("shadow"), m_placement.style.shadow}};
}

void PictureEditorModel::setAdjusting(bool adjusting)
{
    adjusting = adjusting && active();
    if (adjusting != m_adjusting) {
        m_adjusting = adjusting;
        emit adjustingChanged();
    }
}

void PictureEditorModel::applyPreset(const QString& preset)
{
    PicturePlacement next = m_placement;
    next.x = next.y = 0.0;
    next.width = next.height = 1.0;
    if (preset == QLatin1String("fit")) {
        next.fit = PictureFit::Fit;
    } else if (preset == QLatin1String("fill")) {
        next.fit = PictureFit::Fill;
    } else if (preset == QLatin1String("stretch")) {
        next.fit = PictureFit::Custom;
    } else {
        qCWarning(lcUi) << "Unknown picture preset" << preset;
        return;
    }
    apply(next);
}

void PictureEditorModel::setBox(double x, double y, double width, double height)
{
    PicturePlacement next = m_placement;
    if (next.fit == PictureFit::Fill) {
        // What Fill cut off stays cut off, or the picture would jump.
        const application::PictureGeometry g = geometry();
        next.cropLeft = g.sourceX;
        next.cropTop = g.sourceY;
        next.cropRight = 1.0 - g.sourceX - g.sourceWidth;
        next.cropBottom = 1.0 - g.sourceY - g.sourceHeight;
    }
    next.fit = PictureFit::Custom;
    next.x = x;
    next.y = y;
    next.width = width;
    next.height = height;
    apply(next);
}

void PictureEditorModel::setCrop(const QString& edge, double value)
{
    PicturePlacement next = m_placement;
    // The edge being changed gives way to the opposite one (clampedPlacement).
    const auto limited = [value](double opposite) { return std::clamp(value, 0.0, std::max(0.0, 0.95 - opposite)); };
    if (edge == QLatin1String("left")) {
        next.cropLeft = limited(next.cropRight);
    } else if (edge == QLatin1String("right")) {
        next.cropRight = limited(next.cropLeft);
    } else if (edge == QLatin1String("top")) {
        next.cropTop = limited(next.cropBottom);
    } else if (edge == QLatin1String("bottom")) {
        next.cropBottom = limited(next.cropTop);
    } else {
        qCWarning(lcUi) << "Unknown crop edge" << edge;
        return;
    }
    apply(next);
}

void PictureEditorModel::setStyle(const QString& key, const QVariant& value)
{
    PicturePlacement next = m_placement;
    application::PictureStyle& style = next.style;
    if (key == QLatin1String("borderWidth")) {
        style.borderWidth = value.toInt();
    } else if (key == QLatin1String("borderColor")) {
        const QString text = value.toString();
        bool ok = text.size() == 7 && text.startsWith(QLatin1Char('#'));
        const uint rgb = ok ? text.mid(1).toUInt(&ok, 16) : 0;
        if (!ok) {
            qCWarning(lcUi) << "Not a colour:" << text;
            return;
        }
        style.borderColor = 0xff000000u | rgb;
    } else if (key == QLatin1String("cornerRadius")) {
        style.cornerRadius = value.toInt();
    } else if (key == QLatin1String("opacity")) {
        style.opacity = value.toDouble();
    } else if (key == QLatin1String("mirror")) {
        style.mirror = value.toBool();
    } else if (key == QLatin1String("shadow")) {
        style.shadow = value.toInt();
    } else {
        qCWarning(lcUi) << "Unknown picture style" << key;
        return;
    }
    apply(next);
}

void PictureEditorModel::resetStyle()
{
    PicturePlacement next = m_placement;
    next.style = {};
    apply(next);
}

QString PictureEditorModel::borderColor() const
{
    return QStringLiteral("#%1").arg(m_placement.style.borderColor & 0xffffffu, 6, 16, QLatin1Char('0'));
}

void PictureEditorModel::reset()
{
    PicturePlacement next;
    next.style = m_placement.style;
    apply(next);
}

void PictureEditorModel::refresh()
{
    const auto* input = m_projectManager.findInput(m_switcher.preview());
    const QUuid id = input && application::hasVideo(*input) ? input->id : QUuid();
    if (id != m_inputId) {
        store(); // the last step of a drag belongs to the input that was here
        // store() may have come back here through inputsChanged.
        input = m_projectManager.findInput(m_switcher.preview());
        m_inputId = id;
        m_placement = {};
        m_sourceSize = {};
        setAdjusting(false);
        attachSource();
    }
    if (input && !m_unsaved) {
        m_placement = application::picturePlacement(*input);
    }
    emit changed();
}

void PictureEditorModel::attachSource()
{
    if (m_source) {
        disconnect(m_source, nullptr, this, nullptr);
    }
    m_source = m_inputManager.source(m_inputId);
    if (m_source) {
        connect(m_source, &inputs::InputSource::frameDelivered, this, &PictureEditorModel::onFrame);
        onFrame();
    }
}

void PictureEditorModel::onFrame()
{
    const QSize size = m_source ? m_source->lastFrame().size() : QSize();
    if (size.isValid() && size != m_sourceSize) {
        m_sourceSize = size;
        emit changed();
    }
}

void PictureEditorModel::apply(const PicturePlacement& placement)
{
    const PicturePlacement next = application::clampedPlacement(placement);
    if (!active() || next == m_placement) {
        return;
    }
    m_placement = next;
    m_unsaved = true;
    if (!m_storeTimer.isActive()) {
        m_storeTimer.start();
    }
    emit changed();
}

void PictureEditorModel::store()
{
    m_storeTimer.stop();
    if (!std::exchange(m_unsaved, false)) {
        return;
    }
    const auto* input = m_projectManager.findInput(m_inputId);
    if (!input) {
        return;
    }
    application::InputDefinition edited = *input;
    application::setPicturePlacement(edited, m_placement);
    if (auto stored = m_projectManager.updateInput(edited); !stored) {
        qCWarning(lcUi).noquote() << "Picture placement not stored:" << stored.error().toString();
    }
}

} // namespace fusion::ui
