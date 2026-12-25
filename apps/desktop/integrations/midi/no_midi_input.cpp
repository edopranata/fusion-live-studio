#include "midi/system_midi_input.h"

#include "core/error.h"

#include <QCoreApplication>

namespace fusion::midi {

namespace {

class NoMidiInput final : public MidiInputSystem {
public:
    [[nodiscard]] bool available() const override { return false; }
    [[nodiscard]] QStringList sources() override { return {}; }
    core::Result<void> open(const QString&, Receiver) override
    {
        return core::makeError(core::ErrorCode::NotFound, QStringLiteral("midi"),
                               QCoreApplication::translate("MidiInput", "MIDI controllers are not supported on this system yet."));
    }
    void close() override {}
    void setSourcesChanged(SourcesChanged) override {}
};

} // namespace

std::unique_ptr<MidiInputSystem> makeSystemMidiInput()
{
    return std::make_unique<NoMidiInput>();
}

} // namespace fusion::midi
