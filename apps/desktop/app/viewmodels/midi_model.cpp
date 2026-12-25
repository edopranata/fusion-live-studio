#include "viewmodels/midi_model.h"

#include "core/app_settings.h"
#include "core/logging.h"
#include "midi/midi_controller.h"

#include <QVariantMap>

namespace fusion::ui {

using midi::MidiAction;

MidiModel::MidiModel(midi::MidiController& controller, core::AppSettings& settings, QObject* parent)
    : QObject(parent), m_controller(controller), m_settings(settings)
{
    m_rows.append({MidiAction::Cut, 0});
    m_rows.append({MidiAction::Auto, 0});
    for (int slot = 1; slot <= midi::kPreviewSlots; ++slot) {
        m_rows.append({MidiAction::Preview, slot});
    }
    m_rows.append({MidiAction::MasterVolume, 0});
    m_rows.append({MidiAction::MasterMute, 0});
    for (int slot = 1; slot <= midi::kChannelSlots; ++slot) {
        m_rows.append({MidiAction::ChannelVolume, slot});
        m_rows.append({MidiAction::ChannelMute, slot});
    }

    connect(&m_controller, &midi::MidiController::sourcesChanged, this, &MidiModel::portsChanged);
    connect(&m_controller, &midi::MidiController::portChanged, this, &MidiModel::portChanged);
    connect(&m_controller, &midi::MidiController::messageReceived, this, &MidiModel::lastMessageChanged);
    connect(&m_controller, &midi::MidiController::learningChanged, this, &MidiModel::rowsChanged);
    connect(&m_controller, &midi::MidiController::mappingsChanged, this, [this]() {
        saveMappings();
        emit rowsChanged();
    });
}

bool MidiModel::available() const
{
    return m_controller.available();
}

QStringList MidiModel::ports() const
{
    QStringList ports = m_controller.sources();
    // The chosen controller stays in the list while it is not plugged in.
    if (!m_controller.port().isEmpty() && !ports.contains(m_controller.port())) {
        ports.append(m_controller.port());
    }
    return ports;
}

QString MidiModel::port() const
{
    return m_controller.port();
}

bool MidiModel::portOpen() const
{
    return m_controller.isOpen();
}

QString MidiModel::lastMessage() const
{
    return m_controller.lastMessage();
}

QVariantList MidiModel::rows() const
{
    QVariantList rows;
    for (const Row& row : m_rows) {
        QString group;
        QString label;
        switch (row.action) {
        case MidiAction::Cut:
            group = tr("Switcher");
            label = tr("CUT");
            break;
        case MidiAction::Auto:
            group = tr("Switcher");
            label = tr("AUTO");
            break;
        case MidiAction::Preview:
            group = tr("Preview");
            label = tr("Input %1 on Preview").arg(row.slot);
            break;
        case MidiAction::MasterVolume:
            group = tr("Master");
            label = tr("Master fader");
            break;
        case MidiAction::MasterMute:
            group = tr("Master");
            label = tr("Master mute");
            break;
        case MidiAction::ChannelVolume:
            group = tr("Audio channels");
            label = tr("Channel %1 fader").arg(row.slot);
            break;
        case MidiAction::ChannelMute:
            group = tr("Audio channels");
            label = tr("Channel %1 mute").arg(row.slot);
            break;
        }
        const std::optional<midi::MidiTrigger> trigger = m_controller.triggerOf(row.action, row.slot);
        const bool learning = m_controller.isLearning() && m_controller.learningAction() == row.action &&
                              m_controller.learningSlot() == row.slot;
        rows.append(QVariantMap{{QStringLiteral("group"), group},
                                {QStringLiteral("label"), label},
                                {QStringLiteral("trigger"), trigger ? midi::describeTrigger(*trigger) : QString()},
                                {QStringLiteral("learning"), learning},
                                {QStringLiteral("continuous"), midi::isContinuous(row.action)}});
    }
    return rows;
}

int MidiModel::learningRow() const
{
    if (!m_controller.isLearning()) {
        return -1;
    }
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).action == m_controller.learningAction() && m_rows.at(i).slot == m_controller.learningSlot()) {
            return i;
        }
    }
    return -1;
}

int MidiModel::mappedCount() const
{
    return static_cast<int>(m_controller.mappings().size());
}

void MidiModel::refreshPorts()
{
    m_controller.refreshSources();
}

void MidiModel::choosePort(const QString& name)
{
    const auto chosen = m_controller.setPort(name);
    m_settings.setMidiPort(name);
    save();
    if (!chosen) {
        emit errorOccurred(chosen.error().userMessage());
    }
}

void MidiModel::learn(int row)
{
    if (row >= 0 && row < m_rows.size()) {
        m_controller.learn(m_rows.at(row).action, m_rows.at(row).slot);
    }
}

void MidiModel::cancelLearn()
{
    m_controller.cancelLearn();
}

void MidiModel::clear(int row)
{
    if (row >= 0 && row < m_rows.size()) {
        m_controller.clearMapping(m_rows.at(row).action, m_rows.at(row).slot);
    }
}

void MidiModel::clearAll()
{
    m_controller.cancelLearn();
    m_controller.clearMappings();
}

void MidiModel::saveMappings()
{
    m_settings.setMidiMappings(midi::mappingsToJson(m_controller.mappings()));
    save();
}

void MidiModel::save()
{
    if (auto saved = m_settings.save(); !saved) {
        qCWarning(lcUi) << "MIDI settings could not be saved:" << saved.error().description;
        emit errorOccurred(saved.error().userMessage());
    }
}

} // namespace fusion::ui
