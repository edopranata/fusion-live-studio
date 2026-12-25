#pragma once

#include "core/result.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <functional>

namespace fusion::midi {

// MIDI input ports of the system (CoreMIDI on macOS, the Windows multimedia API on
// Windows), one open at a time. Implemented in integrations/midi.
class MidiInputSystem {
public:
    // Bytes of MIDI messages; called on a thread of the system's MIDI service.
    using Receiver = std::function<void(const QByteArray&)>;
    // The list of ports changed (a controller plugged in or out); called on the UI thread.
    using SourcesChanged = std::function<void()>;

    virtual ~MidiInputSystem() = default;

    // False where MIDI is not supported (yet): no ports are listed.
    [[nodiscard]] virtual bool available() const = 0;
    // Names of the input ports.
    [[nodiscard]] virtual QStringList sources() = 0;
    // Opens the port by name (closing the one open); its messages go to the receiver.
    virtual core::Result<void> open(const QString& source, Receiver receiver) = 0;
    // No receiver call runs after this returns.
    virtual void close() = 0;
    virtual void setSourcesChanged(SourcesChanged callback) = 0;
};

} // namespace fusion::midi
