#include "midi/midi_controller.h"
#include "midi/system_midi_input.h"

#include <QTest>

#include <gtest/gtest.h>

#if defined(Q_OS_MACOS)
#include <CoreMIDI/CoreMIDI.h>
#endif

using namespace fusion::midi;

namespace {

constexpr int kTimeoutMs = 5000;

} // namespace

// The system's ports can be listed (none needed); opening a port that is not there fails.
TEST(MidiInputTest, PortsAreListedAndAMissingPortIsReported)
{
    const std::unique_ptr<MidiInputSystem> system = makeSystemMidiInput();
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    if (!system->available()) {
        GTEST_SKIP() << "MIDI is not available on this machine";
    }
#else
    EXPECT_FALSE(system->available()) << "no MIDI on this system yet";
#endif
    (void)system->sources();
    EXPECT_FALSE(system->open(QStringLiteral("No such MIDI port 4711"), [](const QByteArray&) {}));
    system->close();
}

#if defined(Q_OS_MACOS)
// A virtual source of the test (like the IAC Driver or another app's port): its messages
// reach the controller through CoreMIDI, and a mapped pad cuts.
TEST(MidiInputTest, MessagesOfAVirtualSourceReachTheController)
{
    MIDIClientRef client = 0;
    if (MIDIClientCreate(CFSTR("Fusion MIDI test"), nullptr, nullptr, &client) != noErr) {
        GTEST_SKIP() << "CoreMIDI is not available";
    }
    MIDIEndpointRef source = 0;
    const QString name = QStringLiteral("Fusion test pad %1").arg(QCoreApplication::applicationPid());
    CFStringRef cfName = name.toCFString();
    ASSERT_EQ(MIDISourceCreateWithProtocol(client, cfName, kMIDIProtocol_1_0, &source), noErr);
    CFRelease(cfName);

    MidiController controller(makeSystemMidiInput());
    ASSERT_TRUE(controller.available());
    ASSERT_TRUE(QTest::qWaitFor([&]() {
        controller.refreshSources();
        return controller.sources().contains(name);
    }, kTimeoutMs));
    controller.setMappings({{MidiAction::Cut, 0, {false, 0, 36}}, {MidiAction::MasterVolume, 0, {true, 0, 7}}});
    ASSERT_TRUE(controller.setPort(name));
    EXPECT_TRUE(controller.isOpen());

    QList<MidiCommand> commands;
    QObject::connect(&controller, &MidiController::commandTriggered,
                     [&](const MidiCommand& command) { commands.append(command); });
    const auto send = [&](UInt32 word) {
        MIDIEventList list;
        MIDIEventPacket* packet = MIDIEventListInit(&list, kMIDIProtocol_1_0);
        packet = MIDIEventListAdd(&list, sizeof(list), packet, 0, 1, &word);
        ASSERT_NE(packet, nullptr);
        ASSERT_EQ(MIDIReceivedEventList(source, &list), noErr);
    };
    send(0x20902464); // note on, channel 1, note 36 (0x24), velocity 100 (0x64)
    send(0x20B00740); // control 7 = 64 (0x40)
    ASSERT_TRUE(QTest::qWaitFor([&]() { return commands.size() >= 2; }, kTimeoutMs));
    EXPECT_EQ(commands.at(0), (MidiCommand{MidiAction::Cut, 0, 1.0}));
    EXPECT_EQ(commands.at(1).action, MidiAction::MasterVolume);
    EXPECT_NEAR(commands.at(1).value, 64 / 127.0, 1e-9);

    // The port goes away (a controller unplugged) and comes back.
    MIDIEndpointDispose(source);
    ASSERT_TRUE(QTest::qWaitFor([&]() {
        controller.refreshSources();
        return !controller.isOpen();
    }, kTimeoutMs));
    EXPECT_EQ(controller.port(), name) << "still chosen";
    cfName = name.toCFString();
    ASSERT_EQ(MIDISourceCreateWithProtocol(client, cfName, kMIDIProtocol_1_0, &source), noErr);
    CFRelease(cfName);
    ASSERT_TRUE(QTest::qWaitFor([&]() {
        controller.refreshSources();
        return controller.isOpen();
    }, kTimeoutMs));
    send(0x20902464);
    ASSERT_TRUE(QTest::qWaitFor([&]() { return commands.size() >= 3; }, kTimeoutMs));

    (void)controller.setPort(QString());
    MIDIEndpointDispose(source);
    MIDIClientDispose(client);
}
#endif
