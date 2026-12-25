#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

namespace fusion::midi {

// The MIDI 1.0 channel messages a controller sends for its buttons, pads, knobs and faders.
enum class MessageKind { NoteOn, NoteOff, ControlChange };

struct MidiMessage {
    MessageKind kind = MessageKind::NoteOn;
    int channel = 0; // 0–15 (shown as 1–16)
    int number = 0;  // note or controller number, 0–127
    int value = 0;   // velocity or controller value, 0–127

    bool operator==(const MidiMessage&) const = default;
};

// The note and control messages in bytes from a MIDI port (several messages, running
// status). A note on with velocity 0 is a note off. Other messages (clock, program change,
// system exclusive…) are skipped.
[[nodiscard]] QList<MidiMessage> parseMessages(const QByteArray& bytes);

// "Note 36, channel 1", "Control 7 = 100, channel 2": for the log and the settings page.
[[nodiscard]] QString describeMessage(const MidiMessage& message);

} // namespace fusion::midi
