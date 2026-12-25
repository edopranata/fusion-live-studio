#include "midi/midi_message.h"

#include <QCoreApplication>

namespace fusion::midi {

namespace {

// Data bytes that follow a status byte (0x80–0xEF), by its high nibble.
int dataBytesOf(int status)
{
    switch (status & 0xF0) {
    case 0xC0: // program change
    case 0xD0: // channel pressure
        return 1;
    default:
        return 2;
    }
}

} // namespace

QList<MidiMessage> parseMessages(const QByteArray& bytes)
{
    QList<MidiMessage> messages;
    int status = 0; // running status: 0 while none
    int index = 0;
    const int size = static_cast<int>(bytes.size());
    while (index < size) {
        const int byte = static_cast<unsigned char>(bytes.at(index));
        if (byte >= 0xF8) { // real-time messages may come between any bytes
            ++index;
            continue;
        }
        if (byte >= 0xF0) { // system common and exclusive: skipped to the next status byte
            status = 0;
            ++index;
            while (index < size && static_cast<unsigned char>(bytes.at(index)) < 0x80) {
                ++index;
            }
            continue;
        }
        if (byte >= 0x80) {
            status = byte;
            ++index;
        } else if (status == 0) { // a data byte without a status
            ++index;
            continue;
        }
        // The data bytes; real-time bytes between them are skipped, another status byte
        // ends a broken message (and is read again as the next one).
        const int count = dataBytesOf(status);
        int data[2] = {0, 0};
        int taken = 0;
        while (taken < count && index < size) {
            const int next = static_cast<unsigned char>(bytes.at(index));
            if (next >= 0xF8) {
                ++index;
                continue;
            }
            if (next >= 0x80) {
                break;
            }
            data[taken++] = next;
            ++index;
        }
        if (taken < count) {
            continue;
        }
        const int first = data[0];
        const int second = data[1];
        MidiMessage message;
        message.channel = status & 0x0F;
        message.number = first;
        message.value = second;
        switch (status & 0xF0) {
        case 0x90:
            message.kind = second > 0 ? MessageKind::NoteOn : MessageKind::NoteOff;
            break;
        case 0x80:
            message.kind = MessageKind::NoteOff;
            break;
        case 0xB0:
            message.kind = MessageKind::ControlChange;
            break;
        default:
            continue;
        }
        messages.append(message);
    }
    return messages;
}

QString describeMessage(const MidiMessage& message)
{
    const int channel = message.channel + 1;
    switch (message.kind) {
    case MessageKind::NoteOn:
        return QCoreApplication::translate("MidiMessage", "Note %1, channel %2").arg(message.number).arg(channel);
    case MessageKind::NoteOff:
        return QCoreApplication::translate("MidiMessage", "Note %1 off, channel %2").arg(message.number).arg(channel);
    case MessageKind::ControlChange:
        return QCoreApplication::translate("MidiMessage", "Control %1 = %2, channel %3")
            .arg(message.number)
            .arg(message.value)
            .arg(channel);
    }
    return {};
}

} // namespace fusion::midi
