#pragma once

#include "midi/midi_input.h"

#include <memory>

namespace fusion::midi {

// The MIDI input ports of this system: CoreMIDI on macOS, the Windows multimedia API
// (winmm) on Windows; elsewhere none (available() is false).
[[nodiscard]] std::unique_ptr<MidiInputSystem> makeSystemMidiInput();

} // namespace fusion::midi
