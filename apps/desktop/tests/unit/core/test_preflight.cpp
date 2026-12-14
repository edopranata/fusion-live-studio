#include "core/preflight.h"

#include <gtest/gtest.h>

#include <QStringList>

#include <limits>

using namespace fusion::core;

namespace {

// Everything ready: one working camera, a picture on Program, sound, one destination with
// a key whose server answers, room for hours of recording, a quiet computer.
PreflightFacts readyFacts()
{
    PreflightFacts facts;
    facts.inputs = {{QStringLiteral("Camera"), PreflightInput::State::Running, {}}};
    facts.programFps = 60.0;
    facts.programTargetFps = 60.0;
    facts.masterPeakDb = -12.0;
    PreflightDestination main;
    main.name = QStringLiteral("Main");
    main.configured = true;
    main.hasKey = true;
    main.bitrateKbps = 6160;
    main.reachable = true;
    facts.destinations = {main};
    facts.recordingDirectory = QStringLiteral("/recordings");
    facts.recordingFreeBytes = 200ULL * 1024 * 1024 * 1024;
    facts.recordingBitrateKbps = 20192;
    facts.cpuPercent = 120.0;
    facts.cpuCores = 8;
    return facts;
}

const CheckItem* find(const std::vector<CheckItem>& items, const QString& area, CheckLevel level)
{
    for (const CheckItem& item : items) {
        if (item.area == area && item.level == level) {
            return &item;
        }
    }
    return nullptr;
}

} // namespace

TEST(Preflight, ReadyShowIsAllOkInAFixedOrder)
{
    const auto items = evaluatePreflight(readyFacts());
    EXPECT_EQ(worstLevel(items), CheckLevel::Ok);
    ASSERT_EQ(items.size(), 7u);
    QStringList areas;
    for (const CheckItem& item : items) {
        areas << item.area;
        EXPECT_TRUE(item.fix.isEmpty()) << item.area.toStdString();
    }
    EXPECT_EQ(areas, (QStringList{"Inputs", "Program", "Sound", "Stream: Main", "Stream", "Recording", "Computer"}));
    EXPECT_EQ(items[4].text, QStringLiteral("Needs about 6.2 Mbit/s upload for 1 destination(s); keep half of the upload speed free"));
    EXPECT_EQ(items[5].text, QStringLiteral("200.0 GB free, about 24 h of recording"));
    EXPECT_EQ(items[6].text, QStringLiteral("CPU 120% (of 8 cores: 15% busy)"));
}

TEST(Preflight, InputsThatDoNotWorkAreProblemsAndConnectingOnesWarnings)
{
    PreflightFacts facts = readyFacts();
    facts.inputs.push_back({QStringLiteral("IP Cam"), PreflightInput::State::Problem, QStringLiteral("timeout")});
    facts.inputs.push_back({QStringLiteral("Browser"), PreflightInput::State::Starting, {}});
    facts.inputs.push_back({QStringLiteral("Off"), PreflightInput::State::Stopped, {}});
    const auto items = evaluatePreflight(facts);
    const CheckItem* problem = find(items, QStringLiteral("Inputs"), CheckLevel::Problem);
    ASSERT_NE(problem, nullptr);
    EXPECT_EQ(problem->text, QStringLiteral("Not working: IP Cam (timeout)"));
    EXPECT_FALSE(problem->fix.isEmpty());
    const CheckItem* warning = find(items, QStringLiteral("Inputs"), CheckLevel::Warning);
    ASSERT_NE(warning, nullptr);
    EXPECT_EQ(warning->text, QStringLiteral("Still connecting: Browser"));
    EXPECT_EQ(find(items, QStringLiteral("Inputs"), CheckLevel::Ok), nullptr);
    EXPECT_EQ(worstLevel(items), CheckLevel::Problem);

    facts.inputs.clear();
    EXPECT_NE(find(evaluatePreflight(facts), QStringLiteral("Inputs"), CheckLevel::Warning), nullptr);
}

TEST(Preflight, BlackOrSlowProgram)
{
    PreflightFacts facts = readyFacts();
    facts.programBlack = true;
    auto items = evaluatePreflight(facts);
    EXPECT_NE(find(items, QStringLiteral("Program"), CheckLevel::Warning), nullptr);
    EXPECT_EQ(find(items, QStringLiteral("Program"), CheckLevel::Ok), nullptr);

    facts.programBlack = false;
    facts.programFpsHealthy = false;
    facts.programFps = 41.6;
    items = evaluatePreflight(facts);
    const CheckItem* slow = find(items, QStringLiteral("Program"), CheckLevel::Problem);
    ASSERT_NE(slow, nullptr);
    EXPECT_EQ(slow->text, QStringLiteral("Runs at 42 of 60 frames a second"));
    EXPECT_EQ(find(items, QStringLiteral("Program"), CheckLevel::Ok), nullptr);
}

TEST(Preflight, MutedSilentOrClippingMaster)
{
    PreflightFacts facts = readyFacts();
    facts.masterMuted = true;
    EXPECT_NE(find(evaluatePreflight(facts), QStringLiteral("Sound"), CheckLevel::Problem), nullptr);

    facts.masterMuted = false;
    facts.masterPeakDb = -std::numeric_limits<double>::infinity();
    const auto silent = evaluatePreflight(facts);
    const CheckItem* item = find(silent, QStringLiteral("Sound"), CheckLevel::Warning);
    ASSERT_NE(item, nullptr);
    EXPECT_EQ(item->text, QStringLiteral("No sound on the master"));
    facts.masterPeakDb = kSilentMasterDb;
    EXPECT_NE(find(evaluatePreflight(facts), QStringLiteral("Sound"), CheckLevel::Warning), nullptr);

    facts.masterPeakDb = 0.0;
    item = nullptr;
    const auto loud = evaluatePreflight(facts);
    item = find(loud, QStringLiteral("Sound"), CheckLevel::Warning);
    ASSERT_NE(item, nullptr);
    EXPECT_EQ(item->text, QStringLiteral("Too loud: peaks reach 0 dB"));
}

TEST(Preflight, LoudnessAgainstTheTarget)
{
    PreflightFacts facts = readyFacts();
    facts.masterLoudness = -15.2;
    auto items = evaluatePreflight(facts);
    const CheckItem* ok = find(items, QStringLiteral("Sound"), CheckLevel::Ok);
    ASSERT_NE(ok, nullptr);
    EXPECT_EQ(ok->text, QStringLiteral("Peaks at -12 dB, -15.2 LUFS (target -14)"));

    facts.masterLoudness = -26.0; // 12 LU under −14
    items = evaluatePreflight(facts);
    const CheckItem* quiet = find(items, QStringLiteral("Sound"), CheckLevel::Warning);
    ASSERT_NE(quiet, nullptr);
    EXPECT_EQ(quiet->text, QStringLiteral("Quiet: -26.0 LUFS (target -14)"));

    facts.loudnessTarget = -23; // the same level is fine for broadcast
    EXPECT_NE(find(evaluatePreflight(facts), QStringLiteral("Sound"), CheckLevel::Ok), nullptr);

    facts.masterLoudness = -8.0; // 6 LU over −14
    facts.loudnessTarget = -14;
    items = evaluatePreflight(facts);
    const CheckItem* loud = find(items, QStringLiteral("Sound"), CheckLevel::Warning);
    ASSERT_NE(loud, nullptr);
    EXPECT_EQ(loud->text, QStringLiteral("Loud: -8.0 LUFS (target -14)"));
}

TEST(Preflight, DestinationsNeedAKeyAndAServerThatAnswers)
{
    PreflightFacts facts = readyFacts();
    PreflightDestination youtube;
    youtube.name = QStringLiteral("YouTube");
    youtube.configured = true;
    youtube.hasKey = false;
    youtube.bitrateKbps = 4000;
    PreflightDestination srt;
    srt.name = QStringLiteral("Venue");
    srt.configured = true;
    srt.needsKey = false;
    srt.bitrateKbps = 3000;
    PreflightDestination disabled;
    disabled.name = QStringLiteral("Spare");
    disabled.configured = true;
    disabled.enabled = false;
    facts.destinations[0].reachable = false;
    facts.destinations[0].reachError = QStringLiteral("host not found");
    facts.destinations.push_back(youtube);
    facts.destinations.push_back(srt);
    facts.destinations.push_back(disabled);

    const auto items = evaluatePreflight(facts);
    const CheckItem* main = find(items, QStringLiteral("Stream: Main"), CheckLevel::Problem);
    ASSERT_NE(main, nullptr);
    EXPECT_EQ(main->text, QStringLiteral("Server does not answer: host not found"));
    const CheckItem* noKey = find(items, QStringLiteral("Stream: YouTube"), CheckLevel::Problem);
    ASSERT_NE(noKey, nullptr);
    EXPECT_EQ(noKey->text, QStringLiteral("No stream key"));
    EXPECT_NE(find(items, QStringLiteral("Stream: Venue"), CheckLevel::Ok), nullptr) << "SRT: not tested here";
    for (const CheckItem& item : items) {
        EXPECT_NE(item.area, QStringLiteral("Stream: Spare")) << "not going live";
    }
    const CheckItem* total = find(items, QStringLiteral("Stream"), CheckLevel::Ok);
    ASSERT_NE(total, nullptr);
    EXPECT_TRUE(total->text.startsWith(QStringLiteral("Needs about 13.2 Mbit/s upload for 3 destination(s)")));

    facts.destinations.clear();
    EXPECT_NE(find(evaluatePreflight(facts), QStringLiteral("Stream"), CheckLevel::Warning), nullptr);
}

TEST(Preflight, RecordingFolderAndFreeSpace)
{
    PreflightFacts facts = readyFacts();
    facts.recordingFreeBytes = 5ULL * 1024 * 1024 * 1024; // 5 GB at 20 Mbit/s: about 0.6 h
    auto items = evaluatePreflight(facts);
    const CheckItem* shortItem = find(items, QStringLiteral("Recording"), CheckLevel::Warning);
    ASSERT_NE(shortItem, nullptr);
    EXPECT_EQ(shortItem->text, QStringLiteral("5.0 GB free, about 0.6 h of recording"));

    facts.recordingFreeBytes = 512ULL * 1024 * 1024;
    items = evaluatePreflight(facts);
    shortItem = find(items, QStringLiteral("Recording"), CheckLevel::Warning);
    ASSERT_NE(shortItem, nullptr);
    EXPECT_EQ(shortItem->text, QStringLiteral("Only 0.5 GB free"));

    facts.recordingDirectoryWritable = false;
    items = evaluatePreflight(facts);
    shortItem = find(items, QStringLiteral("Recording"), CheckLevel::Warning);
    ASSERT_NE(shortItem, nullptr);
    EXPECT_EQ(shortItem->text, QStringLiteral("Folder cannot be written: /recordings"));
}

TEST(Preflight, BusyComputerAndLostFrames)
{
    PreflightFacts facts = readyFacts();
    facts.cpuPercent = 600.0; // 75 % of 8 cores
    auto items = evaluatePreflight(facts);
    EXPECT_NE(find(items, QStringLiteral("Computer"), CheckLevel::Warning), nullptr);
    facts.cpuPercent = 760.0;
    items = evaluatePreflight(facts);
    EXPECT_NE(find(items, QStringLiteral("Computer"), CheckLevel::Problem), nullptr);

    facts.cpuPercent = 100.0;
    facts.framesDropping = true;
    items = evaluatePreflight(facts);
    const CheckItem* lost = find(items, QStringLiteral("Computer"), CheckLevel::Problem);
    ASSERT_NE(lost, nullptr);
    EXPECT_EQ(lost->text, QStringLiteral("Outputs lose frames"));
    EXPECT_EQ(find(items, QStringLiteral("Computer"), CheckLevel::Ok), nullptr);
    EXPECT_EQ(checkLevelName(worstLevel(items)), QStringLiteral("problem"));
}
