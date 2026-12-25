#include "midi/midi_mapping.h"

#include <QCoreApplication>
#include <QJsonObject>

#include <algorithm>
#include <array>
#include <utility>

namespace fusion::midi {

namespace {

constexpr std::array<std::pair<MidiAction, const char*>, 7> kActionNames{{
    {MidiAction::Cut, "cut"},
    {MidiAction::Auto, "auto"},
    {MidiAction::Preview, "preview"},
    {MidiAction::MasterVolume, "master_volume"},
    {MidiAction::MasterMute, "master_mute"},
    {MidiAction::ChannelVolume, "channel_volume"},
    {MidiAction::ChannelMute, "channel_mute"},
}};

constexpr int kPressThreshold = 64;

quint32 controlKey(int channel, int number)
{
    return static_cast<quint32>(channel) << 8 | static_cast<quint32>(number);
}

bool matches(const MidiTrigger& trigger, const MidiMessage& message)
{
    const bool control = message.kind == MessageKind::ControlChange;
    return trigger.control == control && trigger.channel == message.channel && trigger.number == message.number;
}

bool validTrigger(const MidiTrigger& trigger)
{
    return trigger.channel >= 0 && trigger.channel <= 15 && trigger.number >= 0 && trigger.number <= 127;
}

bool validSlot(MidiAction action, int slot)
{
    const int count = slotsOf(action);
    return count == 0 ? slot == 0 : slot >= 1 && slot <= count;
}

} // namespace

QString actionName(MidiAction action)
{
    for (const auto& [value, name] : kActionNames) {
        if (value == action) {
            return QString::fromLatin1(name);
        }
    }
    return {};
}

std::optional<MidiAction> actionFromName(const QString& name)
{
    for (const auto& [value, text] : kActionNames) {
        if (name == QLatin1String(text)) {
            return value;
        }
    }
    return std::nullopt;
}

bool isContinuous(MidiAction action)
{
    return action == MidiAction::MasterVolume || action == MidiAction::ChannelVolume;
}

int slotsOf(MidiAction action)
{
    switch (action) {
    case MidiAction::Preview:
        return kPreviewSlots;
    case MidiAction::ChannelVolume:
    case MidiAction::ChannelMute:
        return kChannelSlots;
    default:
        return 0;
    }
}

QString describeTrigger(const MidiTrigger& trigger)
{
    return trigger.control
               ? QCoreApplication::translate("MidiMapping", "Control %1, channel %2")
                     .arg(trigger.number)
                     .arg(trigger.channel + 1)
               : QCoreApplication::translate("MidiMapping", "Note %1, channel %2")
                     .arg(trigger.number)
                     .arg(trigger.channel + 1);
}

QJsonArray mappingsToJson(const QList<MidiMapping>& mappings)
{
    QJsonArray array;
    for (const MidiMapping& mapping : mappings) {
        QJsonObject entry{{QStringLiteral("action"), actionName(mapping.action)},
                          {QStringLiteral("type"), mapping.trigger.control ? QStringLiteral("control") : QStringLiteral("note")},
                          {QStringLiteral("channel"), mapping.trigger.channel + 1},
                          {QStringLiteral("number"), mapping.trigger.number}};
        if (mapping.slot > 0) {
            entry.insert(QStringLiteral("slot"), mapping.slot);
        }
        array.append(entry);
    }
    return array;
}

QList<MidiMapping> mappingsFromJson(const QJsonArray& array)
{
    QList<MidiMapping> mappings;
    for (const QJsonValue& value : array) {
        const QJsonObject entry = value.toObject();
        const std::optional<MidiAction> action = actionFromName(entry.value(QStringLiteral("action")).toString());
        const QString type = entry.value(QStringLiteral("type")).toString();
        if (!action || (type != QLatin1String("note") && type != QLatin1String("control"))) {
            continue;
        }
        MidiMapping mapping;
        mapping.action = *action;
        mapping.slot = entry.value(QStringLiteral("slot")).toInt(0);
        mapping.trigger.control = type == QLatin1String("control");
        mapping.trigger.channel = entry.value(QStringLiteral("channel")).toInt(0) - 1;
        mapping.trigger.number = entry.value(QStringLiteral("number")).toInt(-1);
        if (!validSlot(mapping.action, mapping.slot) || !validTrigger(mapping.trigger) ||
            (isContinuous(mapping.action) && !mapping.trigger.control)) {
            continue;
        }
        const bool taken = std::any_of(mappings.cbegin(), mappings.cend(), [&](const MidiMapping& other) {
            return other.trigger == mapping.trigger || (other.action == mapping.action && other.slot == mapping.slot);
        });
        if (!taken) {
            mappings.append(mapping);
        }
    }
    return mappings;
}

void MidiMapper::setMappings(QList<MidiMapping> mappings)
{
    m_mappings = std::move(mappings);
}

std::optional<MidiCommand> MidiMapper::commandFor(const MidiMessage& message)
{
    int previous = 0;
    if (message.kind == MessageKind::ControlChange) {
        const quint32 key = controlKey(message.channel, message.number);
        previous = m_controlValues.value(key, 0);
        m_controlValues.insert(key, message.value);
    }
    for (const MidiMapping& mapping : std::as_const(m_mappings)) {
        if (!matches(mapping.trigger, message)) {
            continue;
        }
        if (isContinuous(mapping.action)) {
            return MidiCommand{mapping.action, mapping.slot, message.value / 127.0};
        }
        const bool pressed = mapping.trigger.control
                                 ? message.value >= kPressThreshold && previous < kPressThreshold
                                 : message.kind == MessageKind::NoteOn;
        if (!pressed) {
            return std::nullopt;
        }
        return MidiCommand{mapping.action, mapping.slot, 1.0};
    }
    return std::nullopt;
}

std::optional<MidiTrigger> MidiMapper::learnTrigger(MidiAction action, const MidiMessage& message)
{
    if (message.kind == MessageKind::NoteOff) {
        return std::nullopt;
    }
    const bool control = message.kind == MessageKind::ControlChange;
    if (isContinuous(action) && !control) {
        return std::nullopt;
    }
    if (!isContinuous(action) && control && message.value == 0) { // a button let go
        return std::nullopt;
    }
    return MidiTrigger{control, message.channel, message.number};
}

void MidiMapper::assign(MidiAction action, int slot, const MidiTrigger& trigger)
{
    m_mappings.removeIf([&](const MidiMapping& mapping) {
        return mapping.trigger == trigger || (mapping.action == action && mapping.slot == slot);
    });
    m_mappings.append(MidiMapping{action, slot, trigger});
}

bool MidiMapper::clear(MidiAction action, int slot)
{
    return m_mappings.removeIf([&](const MidiMapping& mapping) {
               return mapping.action == action && mapping.slot == slot;
           }) > 0;
}

std::optional<MidiTrigger> MidiMapper::triggerOf(MidiAction action, int slot) const
{
    for (const MidiMapping& mapping : m_mappings) {
        if (mapping.action == action && mapping.slot == slot) {
            return mapping.trigger;
        }
    }
    return std::nullopt;
}

} // namespace fusion::midi
