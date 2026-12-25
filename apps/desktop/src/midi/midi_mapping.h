#pragma once

#include "midi/midi_message.h"

#include <QHash>
#include <QJsonArray>
#include <QList>
#include <QString>

#include <optional>

namespace fusion::midi {

// What a button or fader of a MIDI controller does. Preview and the channel actions take a
// slot: Preview 1–9 like keys 1–9 (the inputs in the Inputs panel's order), channels 1–8 the
// audio mixer's channels from the left.
enum class MidiAction { Cut, Auto, Preview, MasterVolume, MasterMute, ChannelVolume, ChannelMute };

inline constexpr int kPreviewSlots = 9;
inline constexpr int kChannelSlots = 8;

// "cut", "auto", "preview", "master_volume", "master_mute", "channel_volume", "channel_mute".
[[nodiscard]] QString actionName(MidiAction action);
[[nodiscard]] std::optional<MidiAction> actionFromName(const QString& name);
// A fader or knob (a control's value, 0–127), not a button.
[[nodiscard]] bool isContinuous(MidiAction action);
// Whether the action takes a slot, and how many.
[[nodiscard]] int slotsOf(MidiAction action);

// The control that triggers an action: a note (button, pad, key) or a controller (fader,
// knob; or a button that sends a control) on a channel.
struct MidiTrigger {
    bool control = false; // false: a note
    int channel = 0;      // 0–15
    int number = 0;       // 0–127

    bool operator==(const MidiTrigger&) const = default;
};

struct MidiMapping {
    MidiAction action = MidiAction::Cut;
    int slot = 0; // 1-based for Preview and the channel actions; 0 for the others
    MidiTrigger trigger;

    bool operator==(const MidiMapping&) const = default;
};

// "Note 36, channel 1" or "Control 7, channel 1".
[[nodiscard]] QString describeTrigger(const MidiTrigger& trigger);

// Kept in the application settings ("midi.mappings"). Unknown actions, slots out of range
// and broken entries are skipped; a trigger is kept once (the first entry wins).
[[nodiscard]] QJsonArray mappingsToJson(const QList<MidiMapping>& mappings);
[[nodiscard]] QList<MidiMapping> mappingsFromJson(const QJsonArray& array);

// An action to carry out. value: 0–1 for faders (control value / 127), 1 for buttons.
struct MidiCommand {
    MidiAction action = MidiAction::Cut;
    int slot = 0;
    double value = 1.0;

    bool operator==(const MidiCommand&) const = default;
};

// Turns messages into commands with the mappings. A button acts once per press: a note on,
// or a control rising to 64 or more (buttons that send controls send 127 down, 0 up). A
// fader acts on every value of its control; a note mapped to a fader does nothing.
class MidiMapper {
public:
    void setMappings(QList<MidiMapping> mappings);
    [[nodiscard]] const QList<MidiMapping>& mappings() const { return m_mappings; }

    [[nodiscard]] std::optional<MidiCommand> commandFor(const MidiMessage& message);

    // The trigger a message gives an action in learn mode; none when the message does not
    // suit it (a fader needs a control; releases and controls going down are ignored).
    [[nodiscard]] static std::optional<MidiTrigger> learnTrigger(MidiAction action, const MidiMessage& message);
    // Maps the action (and slot) to the trigger: an earlier trigger of the action, and the
    // trigger's earlier action, are replaced.
    void assign(MidiAction action, int slot, const MidiTrigger& trigger);
    // Removes the action's mapping (and slot); false when it had none.
    bool clear(MidiAction action, int slot);
    [[nodiscard]] std::optional<MidiTrigger> triggerOf(MidiAction action, int slot) const;

private:
    QList<MidiMapping> m_mappings;
    QHash<quint32, int> m_controlValues; // last value of each control (for button presses)
};

} // namespace fusion::midi
