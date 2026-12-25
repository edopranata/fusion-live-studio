#include "midi/midi_controller.h"
#include "midi/midi_mapping.h"
#include "midi/midi_message.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonObject>

#include <gtest/gtest.h>

#include <memory>
#include <thread>

using namespace fusion::midi;

namespace {

QByteArray bytes(std::initializer_list<int> values)
{
    QByteArray result;
    for (const int value : values) {
        result.append(static_cast<char>(value));
    }
    return result;
}

// Ports of a pretend system; the test plays the controller.
class FakeMidiInput final : public MidiInputSystem {
public:
    struct State {
        QStringList sources{QStringLiteral("Pad")};
        QString opened;
        Receiver receiver;
        SourcesChanged sourcesChanged;
    };

    explicit FakeMidiInput(std::shared_ptr<State> state) : m_state(std::move(state)) {}

    [[nodiscard]] bool available() const override { return true; }
    [[nodiscard]] QStringList sources() override { return m_state->sources; }
    fusion::core::Result<void> open(const QString& source, Receiver receiver) override
    {
        m_state->opened = source;
        m_state->receiver = std::move(receiver);
        return {};
    }
    void close() override
    {
        m_state->opened.clear();
        m_state->receiver = {};
    }
    void setSourcesChanged(SourcesChanged callback) override { m_state->sourcesChanged = std::move(callback); }

private:
    std::shared_ptr<State> m_state;
};

void processEvents()
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 50) {
        QCoreApplication::processEvents();
    }
}

} // namespace

TEST(MidiMessage, NotesControlsAndRunningStatus)
{
    // Note on, then two more with running status (the last with velocity 0: a note off).
    const QList<MidiMessage> messages = parseMessages(bytes({0x91, 36, 100, 38, 90, 36, 0}));
    ASSERT_EQ(messages.size(), 3);
    EXPECT_EQ(messages.at(0), (MidiMessage{MessageKind::NoteOn, 1, 36, 100}));
    EXPECT_EQ(messages.at(1), (MidiMessage{MessageKind::NoteOn, 1, 38, 90}));
    EXPECT_EQ(messages.at(2), (MidiMessage{MessageKind::NoteOff, 1, 36, 0}));

    const QList<MidiMessage> controls = parseMessages(bytes({0xB0, 7, 64, 0x80, 40, 0}));
    ASSERT_EQ(controls.size(), 2);
    EXPECT_EQ(controls.at(0), (MidiMessage{MessageKind::ControlChange, 0, 7, 64}));
    EXPECT_EQ(controls.at(1), (MidiMessage{MessageKind::NoteOff, 0, 40, 0}));
}

TEST(MidiMessage, OtherMessagesAreSkipped)
{
    // Clock in the middle of a message, a program change, system exclusive, a pitch bend.
    const QList<MidiMessage> messages =
        parseMessages(bytes({0x90, 0xF8, 60, 127, 0xC0, 5, 0xF0, 1, 2, 3, 0xF7, 0xE0, 0, 64, 0xB2, 1, 10}));
    ASSERT_EQ(messages.size(), 2);
    EXPECT_EQ(messages.at(0), (MidiMessage{MessageKind::NoteOn, 0, 60, 127}));
    EXPECT_EQ(messages.at(1), (MidiMessage{MessageKind::ControlChange, 2, 1, 10}));
    EXPECT_TRUE(parseMessages(bytes({0x90, 60})).isEmpty()) << "an unfinished message";
    EXPECT_TRUE(parseMessages(bytes({60, 100})).isEmpty()) << "data without a status";
}

TEST(MidiMapping, SavedAndLoaded)
{
    const QList<MidiMapping> mappings{
        {MidiAction::Cut, 0, {false, 0, 36}},
        {MidiAction::Preview, 3, {false, 9, 40}},
        {MidiAction::ChannelVolume, 8, {true, 15, 7}},
    };
    EXPECT_EQ(mappingsFromJson(mappingsToJson(mappings)), mappings);
    EXPECT_EQ(mappingsToJson(mappings).at(1).toObject().value(QStringLiteral("channel")).toInt(), 10)
        << "channels are written as 1–16";
}

TEST(MidiMapping, BrokenEntriesAreSkipped)
{
    QJsonArray array;
    array.append(QJsonObject{{"action", "jump"}, {"type", "note"}, {"channel", 1}, {"number", 1}});
    array.append(QJsonObject{{"action", "preview"}, {"slot", 10}, {"type", "note"}, {"channel", 1}, {"number", 2}});
    array.append(QJsonObject{{"action", "cut"}, {"type", "note"}, {"channel", 17}, {"number", 3}});
    array.append(QJsonObject{{"action", "master_volume"}, {"type", "note"}, {"channel", 1}, {"number", 4}});
    array.append(QJsonObject{{"action", "auto"}, {"type", "control"}, {"channel", 1}, {"number", 5}});
    array.append(QJsonObject{{"action", "cut"}, {"type", "control"}, {"channel", 1}, {"number", 5}});
    const QList<MidiMapping> mappings = mappingsFromJson(array);
    ASSERT_EQ(mappings.size(), 1) << "unknown action, slot out of range, channel 17, fader on a note, "
                                     "and a trigger kept once";
    EXPECT_EQ(mappings.at(0).action, MidiAction::Auto);
}

TEST(MidiMapper, ButtonsActOncePerPress)
{
    MidiMapper mapper;
    mapper.setMappings({{MidiAction::Cut, 0, {false, 0, 36}}, {MidiAction::Auto, 0, {true, 0, 20}}});
    EXPECT_EQ(mapper.commandFor({MessageKind::NoteOn, 0, 36, 100}), (MidiCommand{MidiAction::Cut, 0, 1.0}));
    EXPECT_FALSE(mapper.commandFor({MessageKind::NoteOff, 0, 36, 0})) << "let go";
    EXPECT_FALSE(mapper.commandFor({MessageKind::NoteOn, 1, 36, 100})) << "another channel";

    // A button that sends a control: 127 down, 0 up; acts once per press.
    EXPECT_TRUE(mapper.commandFor({MessageKind::ControlChange, 0, 20, 127}));
    EXPECT_FALSE(mapper.commandFor({MessageKind::ControlChange, 0, 20, 127}));
    EXPECT_FALSE(mapper.commandFor({MessageKind::ControlChange, 0, 20, 0}));
    EXPECT_TRUE(mapper.commandFor({MessageKind::ControlChange, 0, 20, 127}));
}

TEST(MidiMapper, FadersFollowTheirControl)
{
    MidiMapper mapper;
    mapper.setMappings({{MidiAction::ChannelVolume, 2, {true, 0, 7}}});
    EXPECT_EQ(mapper.commandFor({MessageKind::ControlChange, 0, 7, 127}),
              (MidiCommand{MidiAction::ChannelVolume, 2, 1.0}));
    EXPECT_EQ(mapper.commandFor({MessageKind::ControlChange, 0, 7, 0}),
              (MidiCommand{MidiAction::ChannelVolume, 2, 0.0}));
    const std::optional<MidiCommand> half = mapper.commandFor({MessageKind::ControlChange, 0, 7, 64});
    ASSERT_TRUE(half);
    EXPECT_NEAR(half->value, 64 / 127.0, 1e-9);
}

TEST(MidiMapper, LearnTakesASuitableMessage)
{
    EXPECT_FALSE(MidiMapper::learnTrigger(MidiAction::MasterVolume, {MessageKind::NoteOn, 0, 36, 100}))
        << "a fader needs a control";
    EXPECT_EQ(MidiMapper::learnTrigger(MidiAction::MasterVolume, {MessageKind::ControlChange, 0, 7, 0}),
              (MidiTrigger{true, 0, 7}));
    EXPECT_FALSE(MidiMapper::learnTrigger(MidiAction::Cut, {MessageKind::NoteOff, 0, 36, 0}));
    EXPECT_FALSE(MidiMapper::learnTrigger(MidiAction::Cut, {MessageKind::ControlChange, 0, 20, 0}))
        << "a button let go";
    EXPECT_EQ(MidiMapper::learnTrigger(MidiAction::Cut, {MessageKind::ControlChange, 0, 20, 127}),
              (MidiTrigger{true, 0, 20}));

    MidiMapper mapper;
    mapper.assign(MidiAction::Cut, 0, {false, 0, 36});
    mapper.assign(MidiAction::Auto, 0, {false, 0, 36}); // the same pad: taken from CUT
    mapper.assign(MidiAction::Auto, 0, {false, 0, 37}); // AUTO learned again
    ASSERT_EQ(mapper.mappings().size(), 1);
    EXPECT_EQ(mapper.mappings().at(0), (MidiMapping{MidiAction::Auto, 0, {false, 0, 37}}));
    EXPECT_TRUE(mapper.clear(MidiAction::Auto, 0));
    EXPECT_FALSE(mapper.clear(MidiAction::Auto, 0));
}

TEST(MidiController, MessagesFromThePortBecomeCommands)
{
    auto state = std::make_shared<FakeMidiInput::State>();
    MidiController controller(std::make_unique<FakeMidiInput>(state));
    controller.setMappings({{MidiAction::Preview, 2, {false, 0, 40}}});
    ASSERT_TRUE(controller.setPort(QStringLiteral("Pad")));
    EXPECT_TRUE(controller.isOpen());
    EXPECT_EQ(state->opened, QStringLiteral("Pad"));

    QList<MidiCommand> commands;
    QObject::connect(&controller, &MidiController::commandTriggered,
                     [&](const MidiCommand& command) { commands.append(command); });
    // From the MIDI service's thread.
    std::thread service([&]() { state->receiver(bytes({0x90, 40, 100})); });
    service.join();
    processEvents();
    ASSERT_EQ(commands.size(), 1);
    EXPECT_EQ(commands.at(0), (MidiCommand{MidiAction::Preview, 2, 1.0}));
    EXPECT_EQ(controller.lastMessage(), QStringLiteral("Note 40, channel 1"));
}

TEST(MidiController, LearnMapsTheNextButton)
{
    auto state = std::make_shared<FakeMidiInput::State>();
    MidiController controller(std::make_unique<FakeMidiInput>(state));
    ASSERT_TRUE(controller.setPort(QStringLiteral("Pad")));
    QList<MidiCommand> commands;
    QObject::connect(&controller, &MidiController::commandTriggered,
                     [&](const MidiCommand& command) { commands.append(command); });

    controller.learn(MidiAction::Cut, 0);
    EXPECT_TRUE(controller.isLearning());
    controller.handleBytes(bytes({0x90, 36, 0})); // a release is not taken
    EXPECT_TRUE(controller.isLearning());
    controller.handleBytes(bytes({0x90, 36, 100}));
    EXPECT_FALSE(controller.isLearning());
    EXPECT_TRUE(commands.isEmpty()) << "the press that is learned does not cut";
    EXPECT_EQ(controller.triggerOf(MidiAction::Cut, 0), (MidiTrigger{false, 0, 36}));

    controller.handleBytes(bytes({0x90, 36, 100}));
    ASSERT_EQ(commands.size(), 1);
    EXPECT_EQ(commands.at(0).action, MidiAction::Cut);
}

TEST(MidiController, ChosenPortIsOpenedWhenItComesBack)
{
    auto state = std::make_shared<FakeMidiInput::State>();
    state->sources.clear();
    MidiController controller(std::make_unique<FakeMidiInput>(state));
    ASSERT_TRUE(controller.setPort(QStringLiteral("Pad")));
    EXPECT_FALSE(controller.isOpen()) << "not plugged in";
    EXPECT_EQ(controller.port(), QStringLiteral("Pad"));

    state->sources = {QStringLiteral("Pad")};
    state->sourcesChanged();
    EXPECT_TRUE(controller.isOpen());
    EXPECT_EQ(state->opened, QStringLiteral("Pad"));

    state->sources.clear();
    state->sourcesChanged();
    EXPECT_FALSE(controller.isOpen());
    EXPECT_TRUE(state->opened.isEmpty());
    EXPECT_EQ(controller.port(), QStringLiteral("Pad")) << "still chosen";

    ASSERT_TRUE(controller.setPort(QString()));
    EXPECT_TRUE(controller.port().isEmpty());
}
