#include "midi/midi_controller.h"

#include "core/logging.h"

#include <QMetaObject>

#include <utility>

namespace fusion::midi {

MidiController::MidiController(std::unique_ptr<MidiInputSystem> system, QObject* parent)
    : QObject(parent), m_system(std::move(system)), m_bridge(std::make_shared<Bridge>())
{
    m_bridge->owner = this;
    if (m_system) {
        m_system->setSourcesChanged([this]() { refreshSources(); });
    }
    m_poll.setInterval(2000);
    connect(&m_poll, &QTimer::timeout, this, &MidiController::refreshSources);
    refreshSources();
}

MidiController::~MidiController()
{
    {
        std::lock_guard lock(m_bridge->mutex);
        m_bridge->owner = nullptr;
    }
    if (m_system) {
        m_system->setSourcesChanged({});
        m_system->close();
    }
}

bool MidiController::available() const
{
    return m_system && m_system->available();
}

void MidiController::refreshSources()
{
    const QStringList sources = available() ? m_system->sources() : QStringList{};
    if (sources != m_sources) {
        m_sources = sources;
        emit sourcesChanged();
    }
    // The chosen port came back, or went away.
    if (!m_port.isEmpty() && m_open != m_sources.contains(m_port)) {
        if (m_open) {
            qCWarning(lcMidi) << "MIDI port" << m_port << "is gone; it is opened again when it comes back";
            closePort();
        } else {
            openChosenPort();
        }
        emit portChanged();
    }
}

core::Result<void> MidiController::setPort(const QString& name)
{
    if (name == m_port && (m_open || name.isEmpty())) {
        return {};
    }
    closePort();
    m_port = name;
    core::Result<void> result;
    if (!m_port.isEmpty() && available()) {
        m_sources = m_system->sources();
        if (m_sources.contains(m_port)) {
            result = m_system->open(m_port, [bridge = m_bridge](const QByteArray& bytes) {
                std::lock_guard lock(bridge->mutex);
                if (bridge->owner) {
                    QMetaObject::invokeMethod(
                        bridge->owner, [owner = bridge->owner, bytes]() { owner->handleBytes(bytes); },
                        Qt::QueuedConnection);
                }
            });
            m_open = result.hasValue();
            if (m_open) {
                qCInfo(lcMidi) << "MIDI port opened:" << m_port;
            } else {
                qCWarning(lcMidi) << "MIDI port" << m_port << "could not be opened:" << result.error().description;
            }
        } else {
            qCInfo(lcMidi) << "MIDI port" << m_port << "is not plugged in; it is opened when it comes";
        }
    }
    if (m_port.isEmpty() || !available()) {
        m_poll.stop();
    } else {
        m_poll.start();
    }
    emit portChanged();
    return result;
}

void MidiController::openChosenPort()
{
    const QString port = m_port;
    m_port.clear();
    (void)setPort(port); // logged there
}

void MidiController::closePort()
{
    if (m_open && m_system) {
        m_system->close();
        qCInfo(lcMidi) << "MIDI port closed:" << m_port;
    }
    m_open = false;
}

void MidiController::setMappings(QList<MidiMapping> mappings)
{
    m_mapper.setMappings(std::move(mappings));
    emit mappingsChanged();
}

std::optional<MidiTrigger> MidiController::triggerOf(MidiAction action, int slot) const
{
    return m_mapper.triggerOf(action, slot);
}

void MidiController::clearMapping(MidiAction action, int slot)
{
    if (m_mapper.clear(action, slot)) {
        emit mappingsChanged();
    }
}

void MidiController::clearMappings()
{
    if (!m_mapper.mappings().isEmpty()) {
        m_mapper.setMappings({});
        emit mappingsChanged();
    }
}

void MidiController::learn(MidiAction action, int slot)
{
    m_learning = Learning{action, slot};
    emit learningChanged();
}

void MidiController::cancelLearn()
{
    if (m_learning) {
        m_learning.reset();
        emit learningChanged();
    }
}

void MidiController::handleBytes(const QByteArray& bytes)
{
    for (const MidiMessage& message : parseMessages(bytes)) {
        handleMessage(message);
    }
}

void MidiController::handleMessage(const MidiMessage& message)
{
    m_lastMessage = describeMessage(message);
    emit messageReceived();
    if (m_learning) {
        if (const std::optional<MidiTrigger> trigger = MidiMapper::learnTrigger(m_learning->action, message)) {
            m_mapper.assign(m_learning->action, m_learning->slot, *trigger);
            qCInfo(lcMidi).noquote() << "MIDI" << describeTrigger(*trigger) << "mapped to"
                                     << actionName(m_learning->action) << m_learning->slot;
            m_learning.reset();
            emit mappingsChanged();
            emit learningChanged();
        }
        return;
    }
    if (const std::optional<MidiCommand> command = m_mapper.commandFor(message)) {
        emit commandTriggered(*command);
    }
}

} // namespace fusion::midi
