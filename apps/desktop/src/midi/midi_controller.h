#pragma once

#include "core/result.h"
#include "midi/midi_input.h"
#include "midi/midi_mapping.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <memory>
#include <mutex>
#include <optional>

namespace fusion::midi {

// The MIDI controller of this machine: the chosen input port, the mappings of its buttons and
// faders, and learn mode (the next button pressed or fader moved is mapped to an action).
// Messages arrive on the MIDI service's thread and are handled on the controller's thread.
// The chosen port is opened again when it comes back (a controller plugged in later).
class MidiController : public QObject {
    Q_OBJECT

public:
    explicit MidiController(std::unique_ptr<MidiInputSystem> system, QObject* parent = nullptr);
    ~MidiController() override;

    [[nodiscard]] bool available() const;
    [[nodiscard]] QStringList sources() const { return m_sources; }
    void refreshSources();

    // The chosen port (kept even while it is not plugged in); empty: none.
    [[nodiscard]] QString port() const { return m_port; }
    [[nodiscard]] bool isOpen() const { return m_open; }
    // Chooses the port and opens it when it is there; empty closes it.
    core::Result<void> setPort(const QString& name);

    [[nodiscard]] const QList<MidiMapping>& mappings() const { return m_mapper.mappings(); }
    void setMappings(QList<MidiMapping> mappings);
    [[nodiscard]] std::optional<MidiTrigger> triggerOf(MidiAction action, int slot) const;
    void clearMapping(MidiAction action, int slot);
    void clearMappings();

    // Learn mode: the next suitable message is mapped to the action (and slot).
    void learn(MidiAction action, int slot);
    void cancelLearn();
    [[nodiscard]] bool isLearning() const { return m_learning.has_value(); }
    [[nodiscard]] MidiAction learningAction() const { return m_learning ? m_learning->action : MidiAction::Cut; }
    [[nodiscard]] int learningSlot() const { return m_learning ? m_learning->slot : 0; }

    // The last message received, for the settings page ("Note 36, channel 1").
    [[nodiscard]] QString lastMessage() const { return m_lastMessage; }

    // Handles the bytes of messages as if they came from the port (also used by tests).
    void handleBytes(const QByteArray& bytes);

signals:
    void commandTriggered(const fusion::midi::MidiCommand& command);
    void sourcesChanged();
    void portChanged();
    void mappingsChanged();
    void learningChanged();
    void messageReceived();

private:
    struct Bridge {
        std::mutex mutex;
        MidiController* owner = nullptr;
    };
    struct Learning {
        MidiAction action;
        int slot;
    };

    void openChosenPort();
    void closePort();
    void handleMessage(const MidiMessage& message);

    std::unique_ptr<MidiInputSystem> m_system;
    std::shared_ptr<Bridge> m_bridge;
    QStringList m_sources;
    QString m_port;
    bool m_open = false;
    MidiMapper m_mapper;
    std::optional<Learning> m_learning;
    QString m_lastMessage;
    QTimer m_poll; // while a port is chosen: asks for the ports again (winmm tells nothing)
};

} // namespace fusion::midi
