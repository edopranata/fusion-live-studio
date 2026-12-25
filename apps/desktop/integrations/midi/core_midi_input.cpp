#include "midi/system_midi_input.h"

#include "core/error.h"
#include "core/logging.h"

#include <QCoreApplication>
#include <QMetaObject>

#include <CoreMIDI/CoreMIDI.h>

#include <mutex>

namespace fusion::midi {

namespace {

const QString kModule = QStringLiteral("midi");

QString nameOf(MIDIObjectRef object)
{
    CFStringRef name = nullptr;
    if (MIDIObjectGetStringProperty(object, kMIDIPropertyDisplayName, &name) != noErr || !name) {
        return {};
    }
    const QString text = QString::fromCFString(name);
    CFRelease(name);
    return text;
}

// MIDI 1.0 channel messages of a universal MIDI packet list (message type 2) as bytes.
QByteArray bytesOf(const MIDIEventList* list)
{
    QByteArray bytes;
    const MIDIEventPacket* packet = &list->packet[0];
    for (UInt32 i = 0; i < list->numPackets; ++i) {
        for (UInt32 w = 0; w < packet->wordCount; ++w) {
            const UInt32 word = packet->words[w];
            if (word >> 28 != 0x2) {
                continue;
            }
            const auto status = static_cast<char>((word >> 16) & 0xFF);
            bytes.append(status);
            bytes.append(static_cast<char>((word >> 8) & 0x7F));
            const int kind = static_cast<unsigned char>(status) & 0xF0;
            if (kind != 0xC0 && kind != 0xD0) { // program change and channel pressure: one data byte
                bytes.append(static_cast<char>(word & 0x7F));
            }
        }
        packet = MIDIEventPacketNext(packet);
    }
    return bytes;
}

// Shared with CoreMIDI's callbacks, which may outlive a close by a moment.
struct Shared {
    std::mutex mutex;
    MidiInputSystem::Receiver receiver;
    MidiInputSystem::SourcesChanged sourcesChanged;
};

class CoreMidiInput final : public MidiInputSystem {
public:
    CoreMidiInput() : m_shared(std::make_shared<Shared>())
    {
        std::shared_ptr<Shared> shared = m_shared;
        OSStatus status = MIDIClientCreateWithBlock(CFSTR("Fusion Live Studio"), &m_client, ^(const MIDINotification* note) {
          if (note->messageID != kMIDIMsgSetupChanged || !QCoreApplication::instance()) {
              return;
          }
          // To the UI thread, where the callback is set and cleared.
          QMetaObject::invokeMethod(
              QCoreApplication::instance(),
              [shared]() {
                  MidiInputSystem::SourcesChanged callback;
                  {
                      std::lock_guard lock(shared->mutex);
                      callback = shared->sourcesChanged;
                  }
                  if (callback) {
                      callback();
                  }
              },
              Qt::QueuedConnection);
        });
        if (status != noErr) {
            qCWarning(lcMidi) << "CoreMIDI is not available (MIDIClientCreate:" << status << ")";
            m_client = 0;
            return;
        }
        status = MIDIInputPortCreateWithProtocol(m_client, CFSTR("Fusion Live Studio input"), kMIDIProtocol_1_0, &m_port,
                                                 ^(const MIDIEventList* list, void*) {
                                                   const QByteArray bytes = bytesOf(list);
                                                   if (bytes.isEmpty()) {
                                                       return;
                                                   }
                                                   std::lock_guard lock(shared->mutex);
                                                   if (shared->receiver) {
                                                       shared->receiver(bytes);
                                                   }
                                                 });
        if (status != noErr) {
            qCWarning(lcMidi) << "CoreMIDI input port could not be made:" << status;
            m_port = 0;
        }
    }

    ~CoreMidiInput() override
    {
        close();
        if (m_port) {
            MIDIPortDispose(m_port);
        }
        if (m_client) {
            MIDIClientDispose(m_client);
        }
    }

    [[nodiscard]] bool available() const override { return m_client != 0 && m_port != 0; }

    [[nodiscard]] QStringList sources() override
    {
        QStringList names;
        const ItemCount count = MIDIGetNumberOfSources();
        for (ItemCount i = 0; i < count; ++i) {
            const QString name = nameOf(MIDIGetSource(i));
            if (!name.isEmpty() && !names.contains(name)) {
                names.append(name);
            }
        }
        return names;
    }

    core::Result<void> open(const QString& source, Receiver receiver) override
    {
        close();
        if (!available()) {
            return core::makeError(core::ErrorCode::NotFound, kModule,
                                   QCoreApplication::translate("MidiInput", "MIDI is not available on this Mac."));
        }
        MIDIEndpointRef endpoint = 0;
        const ItemCount count = MIDIGetNumberOfSources();
        for (ItemCount i = 0; i < count && !endpoint; ++i) {
            if (nameOf(MIDIGetSource(i)) == source) {
                endpoint = MIDIGetSource(i);
            }
        }
        if (!endpoint) {
            return core::makeError(core::ErrorCode::NotFound, kModule,
                                   QCoreApplication::translate("MidiInput", "The MIDI port \"%1\" is not there.").arg(source),
                                   QCoreApplication::translate("MidiInput", "Plug in the controller, or choose another port."));
        }
        {
            std::lock_guard lock(m_shared->mutex);
            m_shared->receiver = std::move(receiver);
        }
        const OSStatus status = MIDIPortConnectSource(m_port, endpoint, nullptr);
        if (status != noErr) {
            std::lock_guard lock(m_shared->mutex);
            m_shared->receiver = {};
            return core::makeError(core::ErrorCode::IoError, kModule,
                                   QCoreApplication::translate("MidiInput", "The MIDI port \"%1\" could not be opened (%2).")
                                       .arg(source)
                                       .arg(status));
        }
        m_connected = endpoint;
        return {};
    }

    void close() override
    {
        {
            std::lock_guard lock(m_shared->mutex); // waits for a message being handed on
            m_shared->receiver = {};
        }
        if (m_connected) {
            MIDIPortDisconnectSource(m_port, m_connected);
            m_connected = 0;
        }
    }

    void setSourcesChanged(SourcesChanged callback) override
    {
        std::lock_guard lock(m_shared->mutex);
        m_shared->sourcesChanged = std::move(callback);
    }

private:
    std::shared_ptr<Shared> m_shared;
    MIDIClientRef m_client = 0;
    MIDIPortRef m_port = 0;
    MIDIEndpointRef m_connected = 0;
};

} // namespace

std::unique_ptr<MidiInputSystem> makeSystemMidiInput()
{
    return std::make_unique<CoreMidiInput>();
}

} // namespace fusion::midi
