#include "midi/system_midi_input.h"

#include "core/error.h"

#include <QCoreApplication>

#include <memory>
#include <mutex>

// clang-format off
#include <windows.h>
#include <mmsystem.h>
// clang-format on

namespace fusion::midi {

namespace {

const QString kModule = QStringLiteral("midi");

struct Shared {
    std::mutex mutex;
    MidiInputSystem::Receiver receiver;
};

QString nameOf(UINT device)
{
    MIDIINCAPSW caps{};
    if (midiInGetDevCapsW(device, &caps, sizeof(caps)) != MMSYSERR_NOERROR) {
        return {};
    }
    return QString::fromWCharArray(caps.szPname);
}

// Called by winmm on its own thread for each short message.
void CALLBACK onMidiIn(HMIDIIN, UINT message, DWORD_PTR instance, DWORD_PTR param1, DWORD_PTR)
{
    if (message != MIM_DATA) {
        return;
    }
    auto* shared = reinterpret_cast<Shared*>(instance);
    const auto data = static_cast<quint32>(param1);
    const auto status = static_cast<char>(data & 0xFF);
    QByteArray bytes;
    bytes.append(status);
    bytes.append(static_cast<char>((data >> 8) & 0x7F));
    const int kind = static_cast<unsigned char>(status) & 0xF0;
    if (kind != 0xC0 && kind != 0xD0) {
        bytes.append(static_cast<char>((data >> 16) & 0x7F));
    }
    std::lock_guard lock(shared->mutex);
    if (shared->receiver) {
        shared->receiver(bytes);
    }
}

class WinMmMidiInput final : public MidiInputSystem {
public:
    WinMmMidiInput() : m_shared(std::make_shared<Shared>()) {}
    ~WinMmMidiInput() override { close(); }

    [[nodiscard]] bool available() const override { return true; }

    // Names as winmm lists them; a second device of the same name is left out.
    [[nodiscard]] QStringList sources() override
    {
        QStringList names;
        const UINT count = midiInGetNumDevs();
        for (UINT i = 0; i < count; ++i) {
            const QString name = nameOf(i);
            if (!name.isEmpty() && !names.contains(name)) {
                names.append(name);
            }
        }
        return names;
    }

    core::Result<void> open(const QString& source, Receiver receiver) override
    {
        close();
        UINT device = 0;
        bool found = false;
        const UINT count = midiInGetNumDevs();
        for (UINT i = 0; i < count && !found; ++i) {
            if (nameOf(i) == source) {
                device = i;
                found = true;
            }
        }
        if (!found) {
            return core::makeError(core::ErrorCode::NotFound, kModule,
                                   QCoreApplication::translate("MidiInput", "The MIDI port \"%1\" is not there.").arg(source),
                                   QCoreApplication::translate("MidiInput", "Plug in the controller, or choose another port."));
        }
        {
            std::lock_guard lock(m_shared->mutex);
            m_shared->receiver = std::move(receiver);
        }
        HMIDIIN handle = nullptr;
        MMRESULT result = midiInOpen(&handle, device, reinterpret_cast<DWORD_PTR>(&onMidiIn),
                                     reinterpret_cast<DWORD_PTR>(m_shared.get()), CALLBACK_FUNCTION);
        if (result == MMSYSERR_NOERROR) {
            result = midiInStart(handle);
            if (result != MMSYSERR_NOERROR) {
                midiInClose(handle);
            }
        }
        if (result != MMSYSERR_NOERROR) {
            std::lock_guard lock(m_shared->mutex);
            m_shared->receiver = {};
            return core::makeError(core::ErrorCode::IoError, kModule,
                                   QCoreApplication::translate("MidiInput", "The MIDI port \"%1\" could not be opened (%2).")
                                       .arg(source)
                                       .arg(result),
                                   QCoreApplication::translate("MidiInput", "Close other programs that use the controller."));
        }
        m_handle = handle;
        return {};
    }

    void close() override
    {
        {
            std::lock_guard lock(m_shared->mutex); // waits for a message being handed on
            m_shared->receiver = {};
        }
        if (m_handle) {
            midiInStop(m_handle);
            midiInReset(m_handle);
            midiInClose(m_handle);
            m_handle = nullptr;
        }
    }

    // winmm does not tell when devices come and go: the controller asks again from time to time.
    void setSourcesChanged(SourcesChanged) override {}

private:
    std::shared_ptr<Shared> m_shared;
    HMIDIIN m_handle = nullptr;
};

} // namespace

std::unique_ptr<MidiInputSystem> makeSystemMidiInput()
{
    return std::make_unique<WinMmMidiInput>();
}

} // namespace fusion::midi
