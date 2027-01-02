#include "application/input_definition.h"
#include "audio/mix_state.h"
#include "gstreamer/audio_thread_priority.h"
#include "gstreamer/device_monitor.h"
#include "gstreamer/gst_audio_engine.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/sample_hub.h"
#include "inputs/input_source.h"

#include <QElapsedTimer>
#include <QJsonObject>
#include <QStringList>
#include <QTest>

#include <gst/audio/audio.h>
#include <gst/base/gstbasesink.h>
#include <gst/gst.h>

#include <gtest/gtest.h>

#include <iostream>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace fusion;
using application::InputType;
using audio::AudioStatus;
using audio::ChannelMix;
using audio::Latency;
using audio::MixState;
namespace keys = application::input_settings;

namespace {

constexpr int kTimeoutMs = 10000;
constexpr int kSampleRate = 48000;
constexpr double kAudible = -40.0; // dBFS: the test tone is at about −18 dBFS
constexpr double kSilent = -70.0;

double loudest(const audio::Level& level)
{
    return std::max(level.peak[0], level.peak[1]);
}

// Largest absolute sample value of an F32 sample.
float samplePeak(GstSample* sample)
{
    GstBuffer* buffer = gst_sample_get_buffer(sample);
    GstMapInfo map;
    if (!buffer || !gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        return 0.0F;
    }
    const auto* values = reinterpret_cast<const float*>(map.data);
    float peak = 0.0F;
    for (gsize i = 0; i < map.size / sizeof(float); ++i) {
        peak = std::max(peak, std::abs(values[i]));
    }
    gst_buffer_unmap(buffer, &map);
    return peak;
}

// An output device made for the tests: a device provider that lists nothing until the test
// adds its device (as the device list comes after the outputs were opened at the start).
// makeFakeOutput() returns a floating reference, as every new GstObject.
constexpr auto kFakeOutputName = "Fusion Fake Output";

GType fakeOutputDeviceType()
{
    static GType type = 0;
    if (!type) {
        type = g_type_register_static_simple(
            GST_TYPE_DEVICE, "FusionFakeOutputDevice", sizeof(GstDeviceClass),
            [](gpointer klass, gpointer) {
                GST_DEVICE_CLASS(klass)->create_element = [](GstDevice*, const gchar* name) {
                    return gst_element_factory_make("fakesink", name);
                };
            },
            sizeof(GstDevice), nullptr, GTypeFlags(0));
    }
    return type;
}

GType fakeOutputProviderType()
{
    static GType type = 0;
    if (!type) {
        type = g_type_register_static_simple(
            GST_TYPE_DEVICE_PROVIDER, "FusionFakeOutputProvider", sizeof(GstDeviceProviderClass),
            [](gpointer klass, gpointer) {
                auto* provider = GST_DEVICE_PROVIDER_CLASS(klass);
                provider->probe = [](GstDeviceProvider*) -> GList* { return nullptr; };
                gst_device_provider_class_set_static_metadata(provider, "Fake output", "Sink/Audio",
                                                              "An output device for the tests", "Fusion Live Studio");
            },
            sizeof(GstDeviceProvider), nullptr, GTypeFlags(0));
    }
    return type;
}

gboolean registerFakeOutput(GstPlugin* plugin)
{
    return gst_device_provider_register(plugin, "fusionfakeoutputprovider", GST_RANK_PRIMARY,
                                        fakeOutputProviderType());
}

GstDevice* makeFakeOutput()
{
    GstCaps* caps = gst_caps_from_string("audio/x-raw");
    GstStructure* properties =
        gst_structure_new("fake-proplist", "device.path", G_TYPE_STRING, "fusion-fake-output-1", nullptr);
    auto* device = GST_DEVICE(g_object_new(fakeOutputDeviceType(), "display-name", kFakeOutputName,
                                           "device-class", "Audio/Sink", "caps", caps, "properties",
                                           properties, nullptr));
    gst_caps_unref(caps);
    gst_structure_free(properties);
    return device;
}

// 10 ms of F32 stereo at a constant value. Caller unrefs.
GstSample* makeBlock(float value)
{
    constexpr int kFrames = kSampleRate / 100;
    GstBuffer* buffer = gst_buffer_new_allocate(nullptr, kFrames * 2 * sizeof(float), nullptr);
    GstMapInfo map;
    gst_buffer_map(buffer, &map, GST_MAP_WRITE);
    auto* values = reinterpret_cast<float*>(map.data);
    for (int i = 0; i < kFrames * 2; ++i) {
        values[i] = value;
    }
    gst_buffer_unmap(buffer, &map);
    GstCaps* caps = gst_caps_new_simple("audio/x-raw", "format", G_TYPE_STRING, GST_AUDIO_NE(F32),
                                        "layout", G_TYPE_STRING, "interleaved", "channels",
                                        G_TYPE_INT, 2, "rate", G_TYPE_INT, kSampleRate, nullptr);
    GstSample* sample = gst_sample_new(buffer, caps, nullptr, nullptr);
    gst_buffer_unref(buffer);
    gst_caps_unref(caps);
    return sample;
}

class AudioEngineTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        auto initialized = media::initializeGStreamer();
        ASSERT_TRUE(initialized) << initialized.error().toString().toStdString();
        m_engine = std::make_unique<media::GstAudioEngine>(m_factory.audioHub(), nullptr,
                                                           QStringLiteral("fakesink"));
        m_masterConsumer = m_factory.audioHub().addConsumer([this](const QUuid& id, GstSample* sample) {
            if (id == media::GstAudioEngine::masterBusId()) {
                m_masterBlocks.fetch_add(1);
                // Continuity: a pause between blocks, or a time stamp that starts again.
                const qint64 nowMs = m_clock.elapsed();
                const qint64 lastMs = m_lastMasterMs.exchange(nowMs);
                if (lastMs >= 0) {
                    qint64 gap = m_masterMaxGapMs.load();
                    while (nowMs - lastMs > gap && !m_masterMaxGapMs.compare_exchange_weak(gap, nowMs - lastMs)) {
                    }
                }
                if (GstBuffer* buffer = gst_sample_get_buffer(sample)) {
                    const GstClockTime pts = GST_BUFFER_PTS(buffer);
                    const GstClockTime last = m_lastMasterPts.exchange(pts);
                    if (GST_CLOCK_TIME_IS_VALID(pts) && GST_CLOCK_TIME_IS_VALID(last) && pts < last) {
                        m_masterRestarts.fetch_add(1);
                    }
                }
                const float peak = samplePeak(sample);
                if (peak > 0.1F && m_firstLoudMs.load() < 0) {
                    m_firstLoudMs.store(m_clock.elapsed());
                }
                float previous = m_masterMaxPeak.load();
                while (peak > previous && !m_masterMaxPeak.compare_exchange_weak(previous, peak)) {
                }
            } else if (id == application::audioBusHubId(application::AudioBus::A)) {
                m_busABlocks.fetch_add(1);
            }
        });
        m_clock.start();
    }

    void TearDown() override
    {
        m_factory.audioHub().removeConsumer(m_masterConsumer);
        m_engine->stopBlocking();
        for (auto& source : m_sources) {
            source->stopBlocking();
        }
    }

    // Starts a black test pattern with its 1 kHz tone.
    QUuid addTone()
    {
        auto definition = application::makeInputDefinition(
            InputType::TestPattern, QStringLiteral("tone"),
            QJsonObject{{QLatin1String(keys::kPattern), QStringLiteral("black")},
                        {QLatin1String(keys::kTone), true}});
        auto source = m_factory.create(definition, {320, 180, {30, 1}});
        source->start();
        m_sources.push_back(std::move(source));
        return definition.id;
    }

    static MixState stateFor(const QUuid& id, ChannelMix channel = {}, bool onAir = true)
    {
        MixState state;
        channel.id = id;
        state.channels.push_back(channel);
        if (onAir) {
            state.onAir.push_back(id);
        }
        return state;
    }

    // Feeds `steady` and `breaking` the same uneven pattern until `breaking` reports a break:
    // every burstMs, burstMs / 10 blocks of 10 ms at once (the last of them burstMs - 10 ms
    // early). Blocks of `steady` carry tagMs (withSoundJitter) where it is above 0.
    struct UnevenFeed {
        bool broke = false;      // `breaking` reported a break (every 10 s per input)
        QStringList steadyLines; // the log lines about breaks or stalls of `steady`
        QStringList steadyTiming; // the log lines about how much later `steady` is played
        qint64 longestGapMs = 0; // the longest time between two bursts, as the feeder kept it
    };
    UnevenFeed feedUnevenly(const MixState& state, const QUuid& steady, int tagMs, const QUuid& breaking,
                            int burstMs)
    {
        static std::mutex mutex;
        static QStringList messages;
        {
            std::lock_guard lock(mutex);
            messages.clear();
        }
        const QtMessageHandler previous =
            qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString& text) {
                std::lock_guard lock(mutex);
                messages.append(text);
            });
        const auto lines = [](const QUuid& id) {
            std::lock_guard lock(mutex);
            QStringList found;
            for (const QString& text : messages) {
                if (text.contains(id.toString(QUuid::WithoutBraces))) {
                    found.append(text);
                }
            }
            return found;
        };

        UnevenFeed feed;
        m_engine->start(kSampleRate);
        m_engine->setState(state);
        if (!QTest::qWaitFor([&]() { return m_engine->status() == AudioStatus::Running; }, kTimeoutMs)) {
            qInstallMessageHandler(previous);
            return feed;
        }
        std::atomic<bool> running{true};
        // A busy machine (the macOS runners) oversleeps; then the sound really stops for
        // longer than the pattern says.
        std::atomic<qint64> longestGapMs{0};
        std::thread feeder([&]() {
            auto next = std::chrono::steady_clock::now();
            auto lastBurst = next;
            while (running.load()) {
                next += std::chrono::milliseconds(burstMs);
                std::this_thread::sleep_until(next);
                const auto now = std::chrono::steady_clock::now();
                const qint64 gap = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastBurst).count();
                lastBurst = now;
                if (gap > longestGapMs.load()) {
                    longestGapMs.store(gap);
                }
                for (int i = 0; i < burstMs / 10; ++i) {
                    for (const QUuid& id : {steady, breaking}) {
                        GstSample* block = makeBlock(0.25F);
                        if (id == steady && tagMs > 0) {
                            GstSample* tagged = media::withSoundJitter(block, tagMs);
                            gst_sample_unref(block);
                            block = tagged;
                        }
                        m_factory.audioHub().publish(id, block);
                        gst_sample_unref(block);
                    }
                }
            }
        });
        feed.broke = QTest::qWaitFor(
            [&]() {
                for (const QString& line : lines(breaking)) {
                    if (line.contains(QLatin1String(" broke "))) {
                        return true;
                    }
                }
                return false;
            },
            20'000);
        QTest::qWait(1000);
        running.store(false);
        feeder.join();
        qInstallMessageHandler(previous);
        for (const QString& line : lines(steady)) {
            if (line.contains(QLatin1String(" broke ")) || line.contains(QLatin1String("stopped coming"))) {
                feed.steadyLines.append(line);
            } else if (line.contains(QLatin1String(" is played "))) {
                feed.steadyTiming.append(line);
            }
        }
        feed.longestGapMs = longestGapMs.load();
        return feed;
    }

    bool waitForMaster(double minimumDb)
    {
        return QTest::qWaitFor(
            [&]() { return loudest(m_engine->levels().master) > minimumDb; }, kTimeoutMs);
    }

    // True when the master stays below the level for the given time (after it settled).
    bool masterStaysBelow(double maximumDb, int milliseconds)
    {
        QTest::qWait(300); // previous gains and meter interval settle
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < milliseconds) {
            if (loudest(m_engine->levels().master) > maximumDb) {
                return false;
            }
            QTest::qWait(20);
        }
        return true;
    }

    media::GstInputSourceFactory m_factory{nullptr};
    std::unique_ptr<media::GstAudioEngine> m_engine;
    std::vector<std::unique_ptr<inputs::InputSource>> m_sources;
    // Publishes silence, then loud blocks (value 0.5 × gain) of a synthetic input to the
    // hub like an input pipeline does; returns the time until loud audio leaves the master.
    qint64 loudLatencyMs(const QUuid& input, float loudValue = 0.5F)
    {
        std::atomic<bool> loud{false};
        std::atomic<bool> running{true};
        std::atomic<qint64> loudSentMs{-1};
        m_firstLoudMs.store(-1);
        std::thread feeder([&]() {
            auto next = std::chrono::steady_clock::now();
            while (running.load()) {
                const bool isLoud = loud.load();
                if (isLoud && loudSentMs.load() < 0) {
                    loudSentMs.store(m_clock.elapsed());
                }
                GstSample* block = makeBlock(isLoud ? loudValue : 0.0F);
                m_factory.audioHub().publish(input, block);
                gst_sample_unref(block);
                next += std::chrono::milliseconds(10);
                std::this_thread::sleep_until(next);
            }
        });
        QTest::qWait(500);
        loud.store(true);
        const bool arrived = QTest::qWaitFor([&]() { return m_firstLoudMs.load() >= 0; }, kTimeoutMs);
        QTest::qWait(300); // keep feeding a little (limiter test reads the peak)
        running.store(false);
        feeder.join();
        return arrived ? m_firstLoudMs.load() - loudSentMs.load() : -1;
    }

    media::SampleHub::ConsumerId m_masterConsumer = 0;
    std::atomic<int> m_masterBlocks{0};
    std::atomic<int> m_busABlocks{0};
    std::atomic<float> m_masterMaxPeak{0.0F};
    std::atomic<qint64> m_firstLoudMs{-1};
    std::atomic<qint64> m_lastMasterMs{-1};
    std::atomic<qint64> m_masterMaxGapMs{0};
    std::atomic<GstClockTime> m_lastMasterPts{GST_CLOCK_TIME_NONE};
    std::atomic<int> m_masterRestarts{0};
    QElapsedTimer m_clock;
};

// An output device that stops taking sound, as wasapi2sink reports it on Windows: the same
// error twice (AUDCLNT_E_DEVICE_INVALIDATED). Takes the sink (owned).
void failDevice(GstElement* sink)
{
    for (int k = 0; k < 2; ++k) {
        gst_element_post_message(sink, gst_message_new_error(GST_OBJECT(sink),
                                                             g_error_new_literal(GST_RESOURCE_ERROR,
                                                                                 GST_RESOURCE_ERROR_WRITE,
                                                                                 "Failed to write to device"),
                                                             "test: device invalidated"));
    }
    gst_object_unref(sink);
}

} // namespace

TEST_F(AudioEngineTest, RunsAndPublishesSilentMasterWithoutChannels)
{
    m_engine->start(kSampleRate);
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_engine->status() == AudioStatus::Running; },
                                kTimeoutMs))
        << m_engine->statusMessage().toStdString();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_masterBlocks.load() >= 20; }, kTimeoutMs));
    EXPECT_LT(loudest(m_engine->levels().master), kSilent);
    EXPECT_LT(m_firstLoudMs.load(), 0);
}

// The mixing threads run with a raised priority while the mix runs and give it back when
// it stops (the task pool runs other pipelines on the same threads).
TEST_F(AudioEngineTest, MixingThreadsHaveAudioPriorityWhileTheMixRuns)
{
    m_engine->start(kSampleRate);
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_engine->status() == AudioStatus::Running; },
                                kTimeoutMs))
        << m_engine->statusMessage().toStdString();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_masterBlocks.load() >= 20; }, kTimeoutMs));
#ifdef _WIN32
    std::cout << "  audio threads with a raised priority: " << media::raisedAudioThreads() << "\n";
    EXPECT_GT(media::raisedAudioThreads(), 0);
#endif
    m_engine->stopBlocking();
    EXPECT_EQ(media::raisedAudioThreads(), 0);
}

// An input with sound and pictures (a test pattern with its tone) runs its threads with a
// raised priority, and gives it back when it stops.
TEST_F(AudioEngineTest, InputWithSoundHasMediaPriorityWhileItRuns)
{
    addTone();
    ASSERT_TRUE(QTest::qWaitFor(
        [&]() { return m_sources.back()->status() == inputs::InputStatus::Running; }, kTimeoutMs));
#ifdef _WIN32
    std::cout << "  input threads with a raised priority: " << media::raisedAudioThreads() << "\n";
    EXPECT_GT(media::raisedAudioThreads(), 0);
#endif
    m_sources.back()->stopBlocking();
    EXPECT_EQ(media::raisedAudioThreads(), 0);
}

// A raised thread can make threads: GLib gives a new thread its creator's priority and
// aborts the application if Windows refuses it (it did with MMCSS, 2026-12-30: a clip's
// decoder made a thread from an input's streaming thread).
TEST(AudioThreadPriority, ARaisedThreadCanMakeThreads)
{
    ASSERT_TRUE(media::initializeGStreamer().hasValue());
    GstElement* owner = gst_element_factory_make("fakesrc", nullptr);
    ASSERT_NE(owner, nullptr);
    bool made = false;
    std::thread streaming([&]() {
        GstMessage* enter = gst_message_new_stream_status(GST_OBJECT(owner),
                                                          GST_STREAM_STATUS_TYPE_ENTER, owner);
        media::applyAudioThreadPriority(enter);
#ifdef _WIN32
        EXPECT_EQ(media::raisedAudioThreads(), 1);
#endif
        GThread* child = g_thread_new("child", [](gpointer) -> gpointer { return nullptr; },
                                      nullptr);
        g_thread_join(child);
        made = true;
        GstMessage* leave = gst_message_new_stream_status(GST_OBJECT(owner),
                                                          GST_STREAM_STATUS_TYPE_LEAVE, owner);
        media::applyAudioThreadPriority(leave);
        gst_message_unref(enter);
        gst_message_unref(leave);
    });
    streaming.join();
    EXPECT_TRUE(made);
    EXPECT_EQ(media::raisedAudioThreads(), 0);
    gst_object_unref(owner);
}

TEST_F(AudioEngineTest, ToneOnAirReachesMasterAndChannelMeter)
{
    const QUuid tone = addTone();
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone));
    ASSERT_TRUE(waitForMaster(kAudible)) << "master level "
                                         << loudest(m_engine->levels().master);
    EXPECT_TRUE(m_engine->levels().channels.contains(tone));
    // Channel and master meters report independently (every 50 ms).
    EXPECT_TRUE(QTest::qWaitFor(
        [&]() { return loudest(m_engine->levels().channels.value(tone)) > kAudible; }, kTimeoutMs));
    EXPECT_GE(m_firstLoudMs.load(), 0);
}

TEST_F(AudioEngineTest, MutedChannelIsSilentOnMasterAndMeter)
{
    const QUuid tone = addTone();
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone));
    ASSERT_TRUE(waitForMaster(kAudible));

    ChannelMix muted;
    muted.gain = 0.0;
    m_engine->setState(stateFor(tone, muted)); // gain-only change: no rebuild
    EXPECT_TRUE(masterStaysBelow(kSilent, 500));
    EXPECT_LT(loudest(m_engine->levels().channels.value(tone)), kSilent);
}

TEST_F(AudioEngineTest, AfvChannelIsHeardOnlyOnAir)
{
    const QUuid tone = addTone();
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone, {}, false));
    EXPECT_TRUE(masterStaysBelow(kSilent, 500));
    // Off air the post-fader meter still shows the channel (pre-AFV).
    EXPECT_TRUE(QTest::qWaitFor(
        [&]() { return loudest(m_engine->levels().channels.value(tone)) > kAudible; }, kTimeoutMs));

    m_engine->setState(stateFor(tone, {}, true));
    EXPECT_TRUE(waitForMaster(kAudible));

    ChannelMix alwaysOn;
    alwaysOn.followsVideo = false;
    m_engine->setState(stateFor(tone, alwaysOn, false));
    QTest::qWait(300);
    EXPECT_GT(loudest(m_engine->levels().master), kAudible);
}

TEST_F(AudioEngineTest, AfvFadeOutFollowsTransitionTiming)
{
    const QUuid tone = addTone();
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone));
    ASSERT_TRUE(waitForMaster(kAudible));

    MixState fading = stateFor(tone, {}, false);
    fading.fade = audio::AfvFade{{tone}, {}, audio::Clock::now(), std::chrono::milliseconds(1000)};
    m_engine->setState(fading);
    QTest::qWait(300);
    EXPECT_GT(loudest(m_engine->levels().master), kAudible) << "faded out too early";
    QTest::qWait(1000);
    EXPECT_TRUE(masterStaysBelow(kSilent, 300));
}

TEST_F(AudioEngineTest, MasterFaderScalesMix)
{
    const QUuid tone = addTone();
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone));
    ASSERT_TRUE(waitForMaster(kAudible));
    QTest::qWait(200);
    const double full = loudest(m_engine->levels().master);

    MixState lower = stateFor(tone);
    lower.busGains[0] = 0.1; // −20 dB
    m_engine->setState(lower);
    QTest::qWait(400);
    EXPECT_NEAR(loudest(m_engine->levels().master), full - 20.0, 2.0);
}

TEST_F(AudioEngineTest, MonitorBranchRunsWithFakeSinkAndKeepsMaster)
{
    const QUuid tone = addTone();
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone));
    m_engine->setMonitor({true, {}, 0.5});
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_engine->monitorActive(); }, kTimeoutMs));
    ASSERT_TRUE(waitForMaster(kAudible));
    EXPECT_EQ(m_engine->status(), AudioStatus::Running) << m_engine->statusMessage().toStdString();

    m_engine->setMonitor({false, {}, 0.5});
    EXPECT_TRUE(QTest::qWaitFor([&]() { return !m_engine->monitorActive(); }, kTimeoutMs));
    EXPECT_TRUE(waitForMaster(kAudible));
}

namespace {

// Log lines of the engine while a test runs (the "is played … after it arrives" lines).
struct LogCapture {
    static std::mutex& mutex()
    {
        static std::mutex m;
        return m;
    }
    static QStringList& lines()
    {
        static QStringList l;
        return l;
    }
    QtMessageHandler previous = nullptr;

    LogCapture()
    {
        {
            std::lock_guard lock(mutex());
            lines().clear();
        }
        previous = qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString& text) {
            std::lock_guard lock(mutex());
            lines().append(text);
        });
    }
    ~LogCapture() { qInstallMessageHandler(previous); }
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;

    [[nodiscard]] static bool has(const QUuid& id, const QString& part)
    {
        std::lock_guard lock(mutex());
        for (const QString& text : std::as_const(lines())) {
            if (text.contains(id.toString(QUuid::WithoutBraces)) && text.contains(part)) {
                return true;
            }
        }
        return false;
    }
};

GstClockTime sinkLatency(GstElement* sink)
{
    return sink && GST_IS_BASE_SINK(sink) ? gst_base_sink_get_latency(GST_BASE_SINK(sink)) : GST_CLOCK_TIME_NONE;
}

} // namespace

// Audio latency (Settings › Application › Sound, 2027-01-01): the outputs are given 15 ms on
// Lowest, 35 ms on Low, 55 ms on Normal, and sound from the network keeps the normal
// allowance for late blocks (played 25 ms later); local sound is played at once, except on
// Lowest where blocks longer than 5 ms (these are 10 ms, as from Windows' shared sound) are
// played their length later. Each change builds the engine again.
// An output opened exclusively is opened shared when its device's clock does not keep the
// rate (a laptop's Realtek chip: 2 % slow, later about half): a sound card's few ppm pass.
TEST(ExclusiveOutput, DeviceClockThatDoesNotKeepItsRateIsRefused)
{
    using media::GstAudioEngine;
    constexpr qint64 window = qint64{GstAudioEngine::kRateWindowMs} * 1000000;
    EXPECT_DOUBLE_EQ(GstAudioEngine::rateDrift(window, window), 0.0);
    EXPECT_DOUBLE_EQ(GstAudioEngine::rateDrift(5, 0), 0.0) << "no time elapsed";
    const double soundCard = GstAudioEngine::rateDrift(window + window / 10000, window); // 100 ppm
    EXPECT_LE(std::abs(soundCard), GstAudioEngine::kMaxExclusiveDrift);
    // A period of 5 ms more or less in the window (when the device's position is read) passes.
    EXPECT_LE(std::abs(GstAudioEngine::rateDrift(window - 5000000, window)), GstAudioEngine::kMaxExclusiveDrift);
    const double realtek = GstAudioEngine::rateDrift(window - window / 50, window); // 2 % slow
    EXPECT_NEAR(realtek, -0.02, 1e-9);
    EXPECT_GT(std::abs(realtek), GstAudioEngine::kMaxExclusiveDrift);
    EXPECT_GT(std::abs(GstAudioEngine::rateDrift(window / 2, window)), GstAudioEngine::kMaxExclusiveDrift);
}

TEST_F(AudioEngineTest, LowLatencyPlaysTheMixSoonerAndKeepsTheNetworksAllowance)
{
    LogCapture log;
    const QUuid local = QUuid::createUuid();
    const QUuid network = QUuid::createUuid();
    MixState state = stateFor(local);
    ChannelMix remote;
    remote.id = network;
    remote.networkSound = true;
    state.channels.push_back(remote);
    state.onAir.push_back(network);

    const auto feed = [&](int blocks) {
        for (int i = 0; i < blocks; ++i) {
            for (const QUuid& id : {local, network}) {
                GstSample* block = makeBlock(0.25F);
                m_factory.audioHub().publish(id, block);
                gst_sample_unref(block);
            }
            QTest::qWait(10);
        }
    };
    // The monitor's latency once it has settled: the same for 300 ms. Right after a rebuild
    // the pipeline works its latency out again as the inputs' branches join; the first value
    // given was read as the answer (CI on Linux, 2027-01-02: 34 ms on Lowest, where 15 are
    // given, though the same code passed in other runs). Every value read is printed, so a
    // failure shows whether the latency moved or stayed.
    const auto monitorLatency = [&]() {
        constexpr int kStepMs = 50;
        constexpr int kSettledReadings = 300 / kStepMs;
        GstClockTime latency = GST_CLOCK_TIME_NONE;
        int same = 0;
        std::string readings;
        QElapsedTimer waited;
        waited.start();
        while (waited.elapsed() < kTimeoutMs && same < kSettledReadings) {
            GstElement* sink = m_engine->monitorSinkForTests();
            const GstClockTime now = sinkLatency(sink);
            if (sink) {
                gst_object_unref(sink);
            }
            if (GST_CLOCK_TIME_IS_VALID(now) && now > 0) {
                if (now != latency) {
                    readings += (readings.empty() ? "" : ", ") +
                                std::to_string(static_cast<double>(now) / GST_MSECOND) + " ms";
                }
                same = now == latency ? same + 1 : 0;
                latency = now;
            }
            feed(kStepMs / 10); // the inputs keep sending, as during the readings before
        }
        std::cout << "  monitor latency readings: " << (readings.empty() ? "none" : readings) << '\n';
        return same >= kSettledReadings ? latency : GST_CLOCK_TIME_NONE;
    };

    m_engine->setLatency(Latency::Low);
    m_engine->setMonitor({true, {}, 0.5});
    m_engine->start(kSampleRate);
    m_engine->setState(state);
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_engine->status() == AudioStatus::Running; }, kTimeoutMs));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_engine->monitorActive(); }, kTimeoutMs));
    feed(50);
    const GstClockTime low = monitorLatency();
    std::cout << "Monitor latency, low: " << static_cast<double>(low) / GST_MSECOND << " ms\n";
    EXPECT_LE(low, 40 * GST_MSECOND);
    EXPECT_TRUE(LogCapture::has(network, QStringLiteral("is played 25 ms after it arrives (delay 0 ms, jitter allowance 25 ms)")))
        << "sound from the network keeps its allowance";
    EXPECT_TRUE(LogCapture::has(local, QStringLiteral("is played 0 ms after it arrives")));

    const auto rebuiltLatency = [&](Latency latency) {
        m_engine->setLatency(latency);
        EXPECT_TRUE(QTest::qWaitFor([&]() { return m_engine->status() == AudioStatus::Running; }, kTimeoutMs));
        EXPECT_TRUE(QTest::qWaitFor([&]() { return m_engine->monitorActive(); }, kTimeoutMs));
        feed(50);
        return monitorLatency();
    };
    const GstClockTime lowest = rebuiltLatency(Latency::Lowest);
    std::cout << "Monitor latency, lowest: " << static_cast<double>(lowest) / GST_MSECOND << " ms\n";
    EXPECT_LE(lowest, 20 * GST_MSECOND);
    EXPECT_LE(lowest + 15 * GST_MSECOND, low);
    EXPECT_TRUE(LogCapture::has(local, QStringLiteral("is played 10 ms after it arrives (delay 0 ms, jitter allowance 10 ms)")))
        << "an input in 10 ms blocks is played its blocks' length later on Lowest";

    const GstClockTime normal = rebuiltLatency(Latency::Normal);
    std::cout << "Monitor latency, normal: " << static_cast<double>(normal) / GST_MSECOND << " ms\n";
    EXPECT_GE(normal, 50 * GST_MSECOND);
    EXPECT_GE(normal, low + 15 * GST_MSECOND);
}

// A sound device that stops taking sound (an ASIO driver whose input was removed, 2027-01-01)
// holds the output's streaming thread in its sink. Taking that output away must not wait for
// the thread: stopping the queue first waited for it forever, and the engine and the app's
// shutdown hung ("Shutdown hung in step audio mixer").
TEST_F(AudioEngineTest, OutputWhoseDeviceStoppedTakingSoundIsTakenAway)
{
    const QUuid tone = addTone();
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone));
    m_engine->setMonitor({true, {}, 0.5});
    ASSERT_TRUE(waitForMaster(kAudible));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_engine->monitorActive(); }, kTimeoutMs));

    GstElement* sink = m_engine->monitorSinkForTests();
    ASSERT_NE(sink, nullptr);
    // The device takes no more sound: the sink waits an hour before its next block, in the
    // branch's streaming thread, as a sound card's sink waits for room that never comes.
    g_object_set(sink, "sync", TRUE, "ts-offset", static_cast<gint64>(3600 * GST_SECOND), nullptr);
    QTest::qWait(300);

    m_engine->setMonitor({false, {}, 0.5});
    const bool removed = QTest::qWaitFor(
        [&]() {
            GstElement* still = m_engine->monitorSinkForTests();
            if (still) {
                gst_object_unref(still);
            }
            return still == nullptr;
        },
        3000);
    EXPECT_TRUE(removed) << "the monitor's branch was taken away";
    if (!removed) {
        // Lets the hung branch go, so that the test ends.
        gst_element_set_state(sink, GST_STATE_NULL);
    }
    gst_object_unref(sink);
    EXPECT_TRUE(waitForMaster(kAudible)) << "the mix keeps going";

    // The engine still answers: a new monitor opens.
    m_engine->setMonitor({true, {}, 0.5});
    EXPECT_TRUE(QTest::qWaitFor(
        [&]() {
            GstElement* again = m_engine->monitorSinkForTests();
            if (again) {
                gst_object_unref(again);
            }
            return again != nullptr;
        },
        kTimeoutMs));
}

// Windows ends the monitor's sink when the default output changes (a USB device plugged in
// or out: AUDCLNT_E_DEVICE_INVALIDATED); the monitor stayed off until a restart (user's log,
// 2026-12-16). It is tried again, and the mix goes on meanwhile.
TEST_F(AudioEngineTest, MonitorComesBackAfterItsDeviceFailed)
{
    const QUuid tone = addTone();
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone));
    m_engine->setMonitor({true, {}, 0.5});
    ASSERT_TRUE(waitForMaster(kAudible));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_engine->monitorActive(); }, kTimeoutMs));

    GstElement* sink = m_engine->monitorSinkForTests();
    ASSERT_NE(sink, nullptr);
    failDevice(sink);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return !m_engine->monitorActive(); }, 2000)) << "goes on without it";
    EXPECT_TRUE(waitForMaster(kAudible)) << "the mix keeps going";
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_engine->monitorActive(); }, 4000)) << "tried again by itself";
    EXPECT_TRUE(waitForMaster(kAudible));
    EXPECT_EQ(m_engine->status(), AudioStatus::Running) << m_engine->statusMessage().toStdString();
}

// The master played on an output device (the venue's sound system), next to the monitor
// (the operator's headphones); the master to the encoders keeps going.
TEST_F(AudioEngineTest, MasterOutputRunsNextToTheMonitorAndKeepsTheMaster)
{
    const QUuid tone = addTone();
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone));
    m_engine->setMonitor({true, {}, 0.5});
    m_engine->setMasterOutput({true, {}, 0.8});
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_engine->masterOutputActive(); }, kTimeoutMs));
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_engine->monitorActive(); }, kTimeoutMs));
    ASSERT_TRUE(waitForMaster(kAudible));
    EXPECT_EQ(m_engine->status(), AudioStatus::Running) << m_engine->statusMessage().toStdString();

    m_engine->setMasterOutput({true, {}, 0.3}); // volume only: no rebuild
    EXPECT_TRUE(m_engine->masterOutputActive());
    m_engine->setMasterOutput({false, {}, 0.3});
    EXPECT_TRUE(QTest::qWaitFor([&]() { return !m_engine->masterOutputActive(); }, kTimeoutMs));
    EXPECT_TRUE(m_engine->monitorActive());
    EXPECT_TRUE(waitForMaster(kAudible));
}

TEST_F(AudioEngineTest, MasterOutputComesBackAfterItsDeviceFailed)
{
    const QUuid tone = addTone();
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone));
    m_engine->setMasterOutput({true, {}, 1.0});
    ASSERT_TRUE(waitForMaster(kAudible));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_engine->masterOutputActive(); }, kTimeoutMs));
    GstElement* sink = m_engine->masterOutputSinkForTests();
    ASSERT_NE(sink, nullptr);
    failDevice(sink);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return !m_engine->masterOutputActive(); }, 2000)) << "goes on without it";
    EXPECT_TRUE(waitForMaster(kAudible)) << "the stream's master keeps going";
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_engine->masterOutputActive(); }, 4000)) << "tried again by itself";
    EXPECT_TRUE(waitForMaster(kAudible));
    EXPECT_EQ(m_engine->status(), AudioStatus::Running) << m_engine->statusMessage().toStdString();
}

// How long after its running time each block reaches the monitor's sink, which plays it then
// (its handoff comes after the sink waited for the clock); ms of the blocks seen in `ms`.
struct RenderLag {
    std::mutex mutex;
    std::vector<double> ms;
};

void onMonitorHandoff(GstElement* sink, GstBuffer* buffer, GstPad* pad, gpointer data)
{
    auto* lag = static_cast<RenderLag*>(data);
    GstEvent* event = gst_pad_get_sticky_event(pad, GST_EVENT_SEGMENT, 0);
    GstClock* clock = gst_element_get_clock(sink);
    if (event && clock && GST_BUFFER_PTS_IS_VALID(buffer)) {
        const GstSegment* segment = nullptr;
        gst_event_parse_segment(event, &segment);
        const GstClockTime runningTime = gst_segment_to_running_time(segment, GST_FORMAT_TIME, GST_BUFFER_PTS(buffer));
        const GstClockTime now = gst_clock_get_time(clock) - gst_element_get_base_time(sink);
        if (GST_CLOCK_TIME_IS_VALID(runningTime)) {
            std::lock_guard lock(lag->mutex);
            lag->ms.push_back((static_cast<double>(now) - static_cast<double>(runningTime)) / GST_MSECOND);
        }
    }
    if (event) {
        gst_event_unref(event);
    }
    if (clock) {
        gst_object_unref(clock);
    }
}

// A monitor switched on (or to another device) while the mix runs joins a running pipeline,
// whose sinks got its latency when it started. Without it, the new sink played each block at
// its running time, with no room for the mix's own time: a device clock a little ahead then put
// the sound behind what the device had played, and the sink wrote silence from then on
// (user's log 2026-12-29: the laptop's speakers silent as the monitor until a restart).
TEST_F(AudioEngineTest, MonitorSwitchedOnWhileTheMixRunsPlaysWithThePipelinesLatency)
{
    const QUuid tone = addTone();
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone));
    ASSERT_TRUE(waitForMaster(kAudible));

    m_engine->setMonitor({true, {}, 0.5});
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_engine->monitorActive(); }, kTimeoutMs));
    GstElement* sink = m_engine->monitorSinkForTests();
    ASSERT_NE(sink, nullptr);
    GstObject* pipeline = gst_element_get_parent(sink);
    ASSERT_NE(pipeline, nullptr);
    GstQuery* query = gst_query_new_latency();
    ASSERT_TRUE(gst_element_query(GST_ELEMENT(pipeline), query));
    gboolean live = FALSE;
    GstClockTime latency = 0;
    gst_query_parse_latency(query, &live, &latency, nullptr);
    gst_query_unref(query);
    gst_object_unref(pipeline);
    ASSERT_TRUE(live);
    const double latencyMs = static_cast<double>(latency) / GST_MSECOND;
    ASSERT_GE(latencyMs, 10.0) << "the mix has a latency to keep";

    RenderLag lag;
    g_object_set(sink, "signal-handoffs", TRUE, nullptr);
    const gulong handler = g_signal_connect(sink, "handoff", G_CALLBACK(onMonitorHandoff), &lag);
    QTest::qWait(1000);
    g_signal_handler_disconnect(sink, handler);
    gst_object_unref(sink);

    std::vector<double> ms;
    {
        std::lock_guard lock(lag.mutex);
        ms = lag.ms;
    }
    ASSERT_GE(ms.size(), 20U);
    std::sort(ms.begin(), ms.end());
    const double median = ms[ms.size() / 2];
    EXPECT_GE(median, latencyMs - 5.0) << "pipeline latency " << latencyMs << " ms";
    EXPECT_LE(median, latencyMs + 30.0) << "pipeline latency " << latencyMs << " ms";
}

// "Default output" follows the system's choice while running (a sound card chosen in the
// system's sound settings); an output set to a device stays there.
TEST_F(AudioEngineTest, OutputsOnTheDefaultFollowANewSystemDefault)
{
    media::DeviceMonitor outputs(media::DeviceMonitor::Kind::AudioOutput); // not started: no devices
    media::GstAudioEngine engine(m_factory.audioHub(), &outputs, QStringLiteral("fakesink"));
    const QUuid tone = addTone();
    engine.start(kSampleRate);
    engine.setState(stateFor(tone));
    engine.setMonitor({true, {}, 1.0});
    ASSERT_TRUE(QTest::qWaitFor([&]() { return engine.status() == AudioStatus::Running; }, 5000));
    GstElement* before = engine.monitorSinkForTests();
    ASSERT_NE(before, nullptr);

    const auto sinkOtherThan = [&engine](GstElement* old) {
        GstElement* now = nullptr;
        // Checked by the caller (now differs from old).
        static_cast<void>(QTest::qWaitFor(
            [&]() {
                if (now) {
                    gst_object_unref(now);
                }
                now = engine.monitorSinkForTests();
                return now && now != old;
            },
            kTimeoutMs));
        return now;
    };
    emit outputs.defaultDeviceChanged();
    GstElement* after = sinkOtherThan(before);
    EXPECT_NE(after, before) << "the monitor on the default output was opened again";
    gst_object_unref(before);

    engine.setMonitor({true, QStringLiteral("some-device"), 1.0}); // a chosen device
    GstElement* chosen = sinkOtherThan(after);
    emit outputs.defaultDeviceChanged();
    QTest::qWait(300);
    GstElement* still = engine.monitorSinkForTests();
    EXPECT_EQ(still, chosen) << "a chosen device does not follow the default";
    for (GstElement* e : {after, chosen, still}) {
        if (e) {
            gst_object_unref(e);
        }
    }
    engine.stopBlocking();
}

namespace {

bool registerFakeOutputPlugin()
{
    static const bool registered = gst_plugin_register_static(
        GST_VERSION_MAJOR, GST_VERSION_MINOR, "fusionfakeoutput", "An output device for the tests",
        registerFakeOutput, "1.0", "LGPL", "fusion", "fusion", "https://example.invalid");
    return registered;
}

} // namespace

TEST_F(AudioEngineTest, ChosenOutputListedAfterTheStartIsOpened)
{
    ASSERT_TRUE(registerFakeOutputPlugin());
    media::DeviceMonitor outputs(media::DeviceMonitor::Kind::AudioOutput);
    ASSERT_TRUE(outputs.start());
    const QString chosen = QString::fromLatin1(kFakeOutputName);

    // The saved monitor and master output devices are not listed yet: both play on the default.
    media::GstAudioEngine engine(m_factory.audioHub(), &outputs, QStringLiteral("fakesink"));
    const QUuid tone = addTone();
    engine.setMonitor({true, chosen, 1.0});
    engine.setMasterOutput({true, chosen, 1.0});
    engine.start(kSampleRate);
    engine.setState(stateFor(tone));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return engine.status() == AudioStatus::Running; }, kTimeoutMs));
    GstElement* before = engine.monitorSinkForTests();
    ASSERT_NE(before, nullptr);

    GstDeviceProvider* provider = gst_device_provider_factory_get_by_name("fusionfakeoutputprovider");
    ASSERT_NE(provider, nullptr);
    // The test keeps its own reference: the provider drops its reference when the device
    // is removed, and the device must outlive that for the unref at the end.
    GstDevice* device = GST_DEVICE(gst_object_ref_sink(makeFakeOutput()));
    gst_device_provider_device_add(provider, device);

    GstElement* after = nullptr;
    const bool reopened = QTest::qWaitFor(
        [&]() {
            if (after) {
                gst_object_unref(after);
            }
            after = engine.monitorSinkForTests();
            return after && after != before;
        },
        kTimeoutMs);
    EXPECT_TRUE(reopened) << "the outputs were opened again once the chosen device was listed";
    ASSERT_TRUE(QTest::qWaitFor([&]() { return engine.masterOutputActive(); }, kTimeoutMs));
    GstElement* master = engine.masterOutputSinkForTests();
    EXPECT_NE(master, nullptr) << "the master output runs";

    // Listed changes after that open nothing again.
    emit outputs.devicesChanged();
    QTest::qWait(300);
    GstElement* still = engine.monitorSinkForTests();
    EXPECT_EQ(still, after);

    for (GstElement* e : {before, after, master, still}) {
        if (e) {
            gst_object_unref(e);
        }
    }
    engine.stopBlocking();
    gst_device_provider_device_remove(provider, device);
    gst_object_unref(device);
    gst_object_unref(provider);
}

TEST_F(AudioEngineTest, ChosenOutputUnpluggedAndPluggedInAgainIsOpenedAgain)
{
    ASSERT_TRUE(registerFakeOutputPlugin());
    GstDeviceProvider* provider = gst_device_provider_factory_get_by_name("fusionfakeoutputprovider");
    ASSERT_NE(provider, nullptr);
    GstDevice* device = GST_DEVICE(gst_object_ref_sink(makeFakeOutput()));
    gst_device_provider_device_add(provider, device);
    media::DeviceMonitor outputs(media::DeviceMonitor::Kind::AudioOutput);
    ASSERT_TRUE(outputs.start());
    const QString chosen = QString::fromLatin1(kFakeOutputName);
    // Listed before the engine starts (on the Linux CI runner the list came after the start:
    // the outputs opened on the default and again on the device while the test looked).
    ASSERT_TRUE(QTest::qWaitFor([&]() { return outputs.find(chosen, chosen).has_value(); }, kTimeoutMs));

    // Both outputs open on the chosen device, which is listed.
    media::GstAudioEngine engine(m_factory.audioHub(), &outputs, QStringLiteral("fakesink"));
    const QUuid tone = addTone();
    engine.setMonitor({true, chosen, 1.0});
    engine.setMasterOutput({true, chosen, 1.0});
    engine.start(kSampleRate);
    engine.setState(stateFor(tone));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return engine.status() == AudioStatus::Running; }, kTimeoutMs));
    GstElement* before = engine.monitorSinkForTests();
    ASSERT_NE(before, nullptr);

    // Unplugged: the list loses the device. The outputs were opened again already (Windows
    // plays them on the default device); nothing is opened again now.
    gst_device_provider_device_remove(provider, device);
    ASSERT_TRUE(QTest::qWaitFor([&]() { return !outputs.find(chosen, chosen); }, kTimeoutMs));
    emit outputs.devicesChanged();
    QTest::qWait(300);
    GstElement* unplugged = engine.monitorSinkForTests();
    EXPECT_EQ(unplugged, before);

    // Plugged in again: the outputs go back to it.
    gst_device_provider_device_add(provider, device);
    GstElement* after = nullptr;
    const bool reopened = QTest::qWaitFor(
        [&]() {
            if (after) {
                gst_object_unref(after);
            }
            after = engine.monitorSinkForTests();
            return after && after != before;
        },
        kTimeoutMs);
    EXPECT_TRUE(reopened) << "the outputs were opened again on the device that came back";
    // The master output is opened again right after the monitor: wait for it too.
    GstElement* master = nullptr;
    EXPECT_TRUE(QTest::qWaitFor(
        [&]() {
            if (master) {
                gst_object_unref(master);
            }
            master = engine.masterOutputSinkForTests();
            return master != nullptr;
        },
        kTimeoutMs));

    for (GstElement* e : {before, unplugged, after, master}) {
        if (e) {
            gst_object_unref(e);
        }
    }
    engine.stopBlocking();
    gst_device_provider_device_remove(provider, device);
    gst_object_unref(device);
    gst_object_unref(provider);
}

TEST_F(AudioEngineTest, MasterKeepsRunningWhileUiThreadIsBlocked)
{
    const QUuid tone = addTone();
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone));
    ASSERT_TRUE(waitForMaster(kAudible));

    const int before = m_masterBlocks.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(500)); // UI thread busy
    const int during = m_masterBlocks.load() - before;
    // 10 ms blocks: about 50 in 500 ms.
    EXPECT_GE(during, 35) << "master stalled while the UI thread was blocked";
}

TEST_F(AudioEngineTest, InputAudioReachesMasterWithLowLatency)
{
    // A synthetic input published to the audio hub like an input pipeline does: silence,
    // then a loud block. Measures the time until the loud audio leaves the master mix.
    const QUuid input = QUuid::createUuid();
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(input));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_engine->status() == AudioStatus::Running; },
                                kTimeoutMs));

    std::atomic<bool> loud{false};
    std::atomic<bool> running{true};
    std::atomic<qint64> loudSentMs{-1};
    std::thread feeder([&]() {
        auto next = std::chrono::steady_clock::now();
        while (running.load()) {
            const bool isLoud = loud.load();
            if (isLoud && loudSentMs.load() < 0) {
                loudSentMs.store(m_clock.elapsed());
            }
            GstSample* block = makeBlock(isLoud ? 0.5F : 0.0F);
            m_factory.audioHub().publish(input, block);
            gst_sample_unref(block);
            next += std::chrono::milliseconds(10);
            std::this_thread::sleep_until(next);
        }
    });
    QTest::qWait(500);
    loud.store(true);
    const bool arrived = QTest::qWaitFor([&]() { return m_firstLoudMs.load() >= 0; }, kTimeoutMs);
    running.store(false);
    feeder.join();
    ASSERT_TRUE(arrived);
    const qint64 latency = m_firstLoudMs.load() - loudSentMs.load();
    std::cout << "[audio] input-to-master latency " << latency << " ms\n";
    EXPECT_GE(latency, 0);
    // Mixer latency (40 ms) plus one block and scheduling.
    EXPECT_LT(latency, 120) << "audio latency " << latency << " ms";
}

// An input that delivered sound and then stopped (an NDI source that fails, a remote
// guest's muted microphone) must not hold up the mix: the mixer would wait its whole
// latency for it on every block, and the other inputs reach the master that much later.
TEST_F(AudioEngineTest, InputThatStoppedSendingDoesNotDelayTheMix)
{
    const QUuid stopping = QUuid::createUuid();
    const QUuid speaking = QUuid::createUuid();
    MixState state = stateFor(stopping);
    ChannelMix other;
    other.id = speaking;
    state.channels.push_back(other);
    state.onAir.push_back(speaking);
    m_engine->start(kSampleRate);
    m_engine->setState(state);
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_engine->status() == AudioStatus::Running; },
                                kTimeoutMs));

    std::atomic<bool> stoppingRuns{true};
    std::atomic<bool> loud{false};
    std::atomic<bool> running{true};
    std::atomic<qint64> loudSentMs{-1};
    std::thread feeder([&]() {
        auto next = std::chrono::steady_clock::now();
        while (running.load()) {
            if (stoppingRuns.load()) {
                GstSample* block = makeBlock(0.0F);
                m_factory.audioHub().publish(stopping, block);
                gst_sample_unref(block);
            }
            const bool isLoud = loud.load();
            if (isLoud && loudSentMs.load() < 0) {
                loudSentMs.store(m_clock.elapsed());
            }
            GstSample* block = makeBlock(isLoud ? 0.5F : 0.0F);
            m_factory.audioHub().publish(speaking, block);
            gst_sample_unref(block);
            next += std::chrono::milliseconds(10);
            std::this_thread::sleep_until(next);
        }
    });
    // Time from a loud block of the speaking input to the master, over a few tries.
    const auto worstLatency = [&]() {
        qint64 worst = -1;
        for (int i = 0; i < 5; ++i) {
            loud.store(false);
            QTest::qWait(200);
            m_firstLoudMs.store(-1);
            loudSentMs.store(-1);
            loud.store(true);
            if (!QTest::qWaitFor([&]() { return m_firstLoudMs.load() >= 0; }, kTimeoutMs)) {
                return qint64{-1};
            }
            worst = std::max(worst, m_firstLoudMs.load() - loudSentMs.load());
        }
        return worst;
    };
    QTest::qWait(500);
    const qint64 bothRun = worstLatency();
    stoppingRuns.store(false);
    QTest::qWait(500);
    m_masterMaxGapMs.store(0);
    const qint64 oneStopped = worstLatency();
    // It comes back: its sound joins the mix again without holding it up.
    stoppingRuns.store(true);
    QTest::qWait(500);
    const qint64 backAgain = worstLatency();
    running.store(false);
    feeder.join();

    std::cout << "[audio] latency with both inputs " << bothRun << " ms, after one stopped "
              << oneStopped << " ms, after it came back " << backAgain << " ms\n";
    ASSERT_GE(bothRun, 0);
    ASSERT_GE(oneStopped, 0);
    ASSERT_GE(backAgain, 0);
    // Without the stopped input filled with silence the mixer waits its latency (40 ms)
    // for it on every block.
    EXPECT_LT(oneStopped, bothRun + 25);
    EXPECT_LT(backAgain, bothRun + 25);
    EXPECT_LT(m_masterMaxGapMs.load(), 100);
    EXPECT_EQ(m_masterRestarts.load(), 0) << "the mix started again";
}

// A browser input's page sound arrives unevenly (blocks through the page's console messages,
// on the UI thread): a block or more late, then several at once. With its jitter allowance
// (application::soundJitterMs) the mix continues it without breaks; an input without one
// breaks on the same pattern (each break a click, heard as crackle on 2027-01-01).
TEST_F(AudioEngineTest, UnevenSoundWithJitterAllowanceContinuesWithoutBreaks)
{
    const QUuid page = QUuid::createUuid();
    const QUuid plain = QUuid::createUuid();
    ChannelMix pageChannel;
    pageChannel.jitterMs = application::kPageSoundJitterMs;
    MixState state = stateFor(page, pageChannel);
    ChannelMix plainChannel;
    plainChannel.id = plain;
    state.channels.push_back(plainChannel);
    state.onAir.push_back(plain);

    // Six 10 ms blocks at once every 60 ms.
    const UnevenFeed feed = feedUnevenly(state, page, 0, plain, 60);
    ASSERT_TRUE(feed.broke) << "the feeding pattern is uneven enough to break an input without allowance";
    // The pattern needs bursts at most 60 ms apart; 30 ms more is still well inside the
    // 100 ms allowance. A machine that cannot keep it tests its scheduler, not the mix.
    if (feed.longestGapMs > 90) {
        GTEST_SKIP() << "the feeder could not keep its 60 ms pattern on this machine (a gap of "
                     << feed.longestGapMs << " ms)";
    }
    EXPECT_TRUE(feed.steadyLines.isEmpty()) << feed.steadyLines.join(QLatin1Char('\n')).toStdString();
}

// A page whose sound passes the page's main thread (Windows, PageRenderer::soundJitterChanged)
// has its blocks carry a larger allowance (withSoundJitter, 250 ms); the mix allows it beyond
// the mix state's 100 ms. The same pattern breaks a page's sound without it.
TEST_F(AudioEngineTest, SoundCarryingALargerJitterAllowanceGetsIt)
{
    const QUuid tagged = QUuid::createUuid();
    const QUuid untagged = QUuid::createUuid();
    ChannelMix page;
    page.jitterMs = application::kPageSoundJitterMs;
    MixState state = stateFor(tagged, page);
    page.id = untagged;
    state.channels.push_back(page);
    state.onAir.push_back(untagged);

    // Sixteen 10 ms blocks at once every 160 ms: more uneven than 100 ms allows, not 250 ms.
    const UnevenFeed feed = feedUnevenly(state, tagged, 250, untagged, 160);
    ASSERT_TRUE(feed.broke) << "the feeding pattern is uneven enough to break a page's sound at 100 ms";
    // The real timing is in the log, once: the tag's allowance, no delay set by hand.
    ASSERT_EQ(feed.steadyTiming.size(), 1) << feed.steadyTiming.join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(feed.steadyTiming.front().endsWith(
        QLatin1String("is played 250 ms after it arrives (delay 0 ms, jitter allowance 250 ms)")))
        << feed.steadyTiming.front().toStdString();
    if (feed.longestGapMs > 220) {
        GTEST_SKIP() << "the feeder could not keep its 160 ms pattern on this machine (a gap of "
                     << feed.longestGapMs << " ms)";
    }
    EXPECT_TRUE(feed.steadyLines.isEmpty()) << feed.steadyLines.join(QLatin1Char('\n')).toStdString();
}

// Adding or removing an input with sound while the program runs: its channel joins or
// leaves the running mix. The master goes on without a pause or a new start of its time
// stamps, and the tone stays audible.
TEST_F(AudioEngineTest, ChannelsJoinAndLeaveWithoutInterruptingTheMix)
{
    const QUuid tone = addTone();
    m_engine->setMonitor({true, {}, 0.5});
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone));
    ASSERT_TRUE(waitForMaster(kAudible));
    QTest::qWait(300);
    m_masterMaxGapMs.store(0);

    MixState state = stateFor(tone);
    std::vector<QUuid> others;
    for (int i = 0; i < 4; ++i) {
        ChannelMix other;
        other.id = QUuid::createUuid();
        others.push_back(other.id);
        state.channels.push_back(other);
        m_engine->setState(state);
        QTest::qWait(150);
        EXPECT_GT(loudest(m_engine->levels().master), kAudible) << "after adding channel " << i;
    }
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_engine->levels().channels.contains(others.back()); }, kTimeoutMs));
    while (state.channels.size() > 1) {
        state.channels.pop_back();
        m_engine->setState(state);
        QTest::qWait(150);
        EXPECT_GT(loudest(m_engine->levels().master), kAudible) << "after removing a channel";
    }
    QTest::qWait(300);
    std::cout << "[audio] longest pause of the master while channels changed: "
              << m_masterMaxGapMs.load() << " ms\n";
    EXPECT_EQ(m_masterRestarts.load(), 0) << "the mix started again";
    EXPECT_LT(m_masterMaxGapMs.load(), 100);
    EXPECT_EQ(m_engine->status(), AudioStatus::Running) << m_engine->statusMessage().toStdString();
    EXPECT_TRUE(m_engine->monitorActive());
    EXPECT_EQ(m_engine->levels().channels.size(), 1);
}

TEST_F(AudioEngineTest, ChangingChannelSetRebuildsAndKeepsRunning)
{
    const QUuid tone = addTone();
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone));
    ASSERT_TRUE(waitForMaster(kAudible));

    MixState both = stateFor(tone);
    ChannelMix other;
    other.id = QUuid::createUuid();
    both.channels.push_back(other);
    m_engine->setState(both);
    EXPECT_TRUE(waitForMaster(kAudible));
    EXPECT_TRUE(m_engine->levels().channels.contains(other.id));

    m_engine->start(44100); // sample rate change
    EXPECT_TRUE(waitForMaster(kAudible));
}

TEST_F(AudioEngineTest, ChannelRoutedToBusAIsHeardThereAndNotOnMaster)
{
    const QUuid tone = addTone();
    ChannelMix channel;
    channel.routes = {false, true, false};
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone, channel));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return loudest(m_engine->levels().busA) > kAudible; },
                                kTimeoutMs));
    EXPECT_TRUE(masterStaysBelow(kSilent, 500));
    EXPECT_LT(loudest(m_engine->levels().busB), kSilent);
    EXPECT_GT(m_busABlocks.load(), 0) << "Bus A is published to the audio hub";

    // Bus fader and mute.
    MixState muted = stateFor(tone, channel);
    muted.busGains[1] = 0.0;
    m_engine->setState(muted);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return loudest(m_engine->levels().busA) < kSilent; },
                                kTimeoutMs));
}

TEST_F(AudioEngineTest, PanToTheLeftSilencesTheRightSide)
{
    const QUuid tone = addTone();
    ChannelMix channel;
    channel.processing.pan = -1.0;
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone, channel));
    ASSERT_TRUE(waitForMaster(kAudible));
    QTest::qWait(300);
    const audio::Level level = m_engine->levels().master;
    EXPECT_GT(level.peak[0], kAudible);
    EXPECT_LT(level.peak[1], kSilent) << "right side " << level.peak[1] << " dB";
}

TEST_F(AudioEngineTest, ChannelDelayPostponesItsAudio)
{
    const QUuid input = QUuid::createUuid();
    ChannelMix channel;
    channel.delayMs = 300;
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(input, channel));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_engine->status() == AudioStatus::Running; },
                                kTimeoutMs));
    const qint64 latency = loudLatencyMs(input);
    std::cout << "[audio] latency with 300 ms delay " << latency << " ms\n";
    EXPECT_GE(latency, 290);
    EXPECT_LT(latency, 300 + 150);
}

TEST_F(AudioEngineTest, LimiterKeepsTheBusBelowTheCeiling)
{
    const QUuid input = QUuid::createUuid();
    ChannelMix channel;
    channel.gain = 3.0; // 0.5 × 3 = 1.5: +3.5 dBFS without the limiter
    MixState state = stateFor(input, channel);
    state.limiters[0] = true;
    m_engine->start(kSampleRate);
    m_engine->setState(state);
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_engine->status() == AudioStatus::Running; },
                                kTimeoutMs));
    ASSERT_GE(loudLatencyMs(input), 0);
    const float ceiling = static_cast<float>(std::pow(10.0, application::kLimiterCeilingDb / 20.0));
    EXPECT_LE(m_masterMaxPeak.load(), ceiling + 1e-4F) << "peak " << m_masterMaxPeak.load();
    EXPECT_GT(m_masterMaxPeak.load(), 0.8F);
}

// The master's loudness meter: a 1 kHz sine in both channels reads its peak level in LUFS
// (EBU Tech 3341); the integrated value survives a rebuild and starts again on reset.
TEST_F(AudioEngineTest, MasterLoudnessOfTheTone)
{
    const QUuid tone = addTone();
    m_engine->start(kSampleRate);
    EXPECT_EQ(m_engine->masterLoudness(), audio::Loudness{});
    m_engine->setState(stateFor(tone));
    ASSERT_TRUE(waitForMaster(kAudible)) << "master level " << loudest(m_engine->levels().master);
    QTest::qWait(3500); // a full short-term window of the tone

    const double peakDb = loudest(m_engine->levels().master);
    const audio::Loudness loudness = m_engine->masterLoudness();
    std::cout << "tone: peak " << peakDb << " dBFS, momentary " << loudness.momentary << ", short-term "
              << loudness.shortTerm << ", integrated " << loudness.integrated << " LUFS" << std::endl;
    EXPECT_NEAR(loudness.momentary, peakDb, 1.0);
    EXPECT_NEAR(loudness.shortTerm, peakDb, 1.0);
    EXPECT_NEAR(loudness.integrated, peakDb, 1.5);

    // A second channel rebuilds the pipeline; the integrated value goes on.
    MixState two = stateFor(tone);
    two.channels.push_back(ChannelMix{QUuid::createUuid()});
    m_engine->setState(two);
    QTest::qWait(500);
    EXPECT_TRUE(std::isfinite(m_engine->masterLoudness().integrated));

    m_engine->resetLoudness();
    EXPECT_FALSE(std::isfinite(m_engine->masterLoudness().integrated));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return std::isfinite(m_engine->masterLoudness().integrated); },
                                kTimeoutMs));
}

TEST_F(AudioEngineTest, RemoteGuestHearsTheMasterWithoutItsOwnSound)
{
    const QUuid guest = addTone();
    const QUuid host = addTone();
    std::atomic<int> minusBlocks{0};
    std::atomic<float> minusPeak{0.0F};
    const auto consumer = m_factory.audioHub().addConsumer([&](const QUuid& id, GstSample* sample) {
        if (id == application::mixMinusHubId(guest)) {
            minusBlocks.fetch_add(1);
            minusPeak.store(samplePeak(sample));
        }
    });
    m_engine->start(kSampleRate);

    // Only the guest on air: the master has its sound, the guest's mix-minus is silent.
    MixState state = stateFor(guest);
    state.mixMinus = {guest};
    m_engine->setState(state);
    ASSERT_TRUE(waitForMaster(kAudible));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return minusBlocks.load() >= 20; }, kTimeoutMs))
        << "the mix-minus is published to the audio hub";
    QTest::qWait(300);
    EXPECT_LT(minusPeak.load(), 0.001F);

    // The host's sound joins: the guest hears it.
    ChannelMix hostChannel;
    hostChannel.id = host;
    state.channels.push_back(hostChannel);
    state.onAir.push_back(host);
    m_engine->setState(state);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return minusPeak.load() > 0.05F; }, kTimeoutMs));

    // The master fader is in the mix-minus too.
    state.busGains[0] = 0.0;
    m_engine->setState(state);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return minusPeak.load() < 0.001F; }, kTimeoutMs));

    // Without guests no mix-minus is made.
    state.busGains[0] = 1.0;
    state.mixMinus.clear();
    m_engine->setState(state);
    ASSERT_TRUE(waitForMaster(kAudible));
    // Blocks already on their way when the mix-minus was removed may still come (seen on
    // the Windows CI runner: one or two): first wait until none came for 200 ms.
    int published = minusBlocks.load();
    EXPECT_TRUE(QTest::qWaitFor(
        [&]() {
            QTest::qWait(200);
            const int now = minusBlocks.load();
            const bool quiet = now == published;
            published = now;
            return quiet;
        },
        kTimeoutMs))
        << "the mix-minus is still published";
    QTest::qWait(300);
    EXPECT_EQ(minusBlocks.load(), published);
    m_factory.audioHub().removeConsumer(consumer);
}

TEST_F(AudioEngineTest, TwoGuestsEachHearTheOtherButNotThemselves)
{
    const QUuid first = addTone();
    const QUuid second = addTone();
    std::atomic<float> firstHears{0.0F};
    std::atomic<float> secondHears{0.0F};
    const auto consumer = m_factory.audioHub().addConsumer([&](const QUuid& id, GstSample* sample) {
        if (id == application::mixMinusHubId(first)) {
            firstHears.store(samplePeak(sample));
        } else if (id == application::mixMinusHubId(second)) {
            secondHears.store(samplePeak(sample));
        }
    });
    m_engine->start(kSampleRate);
    MixState state = stateFor(first);
    ChannelMix other;
    other.id = second;
    state.channels.push_back(other);
    state.onAir.push_back(second);
    state.mixMinus = {first, second};
    std::sort(state.mixMinus.begin(), state.mixMinus.end());
    m_engine->setState(state);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return firstHears.load() > 0.05F && secondHears.load() > 0.05F; },
                                kTimeoutMs));

    // The second guest off air (AFV): the first hears nobody, the second still hears the first.
    state.onAir = {first};
    m_engine->setState(state);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return firstHears.load() < 0.001F; }, kTimeoutMs));
    QTest::qWait(200);
    EXPECT_GT(secondHears.load(), 0.05F);
    m_factory.audioHub().removeConsumer(consumer);
}

// A remote guest added or removed while the show runs (seen 2026-12-27: every guest input
// added or removed broke the sound for everyone): its mix-minus joins or leaves the running
// mix. The master goes on without a pause, and the new mix-minus comes at the mix's pace.
TEST_F(AudioEngineTest, GuestsJoinAndLeaveTheMixWithoutInterruptingIt)
{
    const QUuid host = addTone();
    const QUuid ann = addTone();
    const QUuid ben = addTone();
    std::atomic<int> annBlocks{0};
    std::atomic<int> benBlocks{0};
    std::atomic<float> annHears{0.0F};
    std::atomic<float> benHears{0.0F};
    std::atomic<float> benLoudest{0.0F}; // the loudest of Ben's blocks since it was last reset
    std::atomic<int> benSilent{0};       // Ben's blocks without sound since then
    const auto consumer = m_factory.audioHub().addConsumer([&](const QUuid& id, GstSample* sample) {
        if (id == application::mixMinusHubId(ann)) {
            annBlocks.fetch_add(1);
            annHears.store(samplePeak(sample));
        } else if (id == application::mixMinusHubId(ben)) {
            benBlocks.fetch_add(1);
            const float peak = samplePeak(sample);
            benHears.store(peak);
            if (peak > benLoudest.load()) {
                benLoudest.store(peak);
            }
            if (peak <= 0.05F) {
                benSilent.fetch_add(1);
            }
        }
    });
    m_engine->setMonitor({true, {}, 0.5});
    m_engine->start(kSampleRate);
    MixState state = stateFor(host);
    m_engine->setState(state);
    ASSERT_TRUE(waitForMaster(kAudible));
    QTest::qWait(300);
    m_masterMaxGapMs.store(0);

    const auto addGuest = [&state](const QUuid& guest) {
        ChannelMix channel;
        channel.id = guest;
        state.channels.push_back(channel);
        state.mixMinus.push_back(guest);
        std::sort(state.mixMinus.begin(), state.mixMinus.end());
    };
    addGuest(ann);
    m_engine->setState(state);
    ASSERT_TRUE(QTest::qWaitFor([&]() { return annHears.load() > 0.05F; }, kTimeoutMs)) << "Ann hears the host";
    // At the mix's pace (10 ms blocks), not a burst of old silence first.
    QTest::qWait(300);
    const int before = annBlocks.load();
    QTest::qWait(1000);
    const int perSecond = annBlocks.load() - before;
    EXPECT_GT(perSecond, 80);
    EXPECT_LT(perSecond, 120);

    addGuest(ben);
    m_engine->setState(state);
    ASSERT_TRUE(QTest::qWaitFor([&]() { return benHears.load() > 0.05F; }, kTimeoutMs)) << "Ben hears the others";

    // Ann leaves: her mix-minus stops, Ben's goes on.
    state.channels.erase(std::find_if(state.channels.begin(), state.channels.end(),
                                      [&](const ChannelMix& channel) { return channel.id == ann; }));
    state.mixMinus.erase(std::find(state.mixMinus.begin(), state.mixMinus.end(), ann));
    m_engine->setState(state);
    QTest::qWait(300);
    const int annLast = annBlocks.load();
    const int benLast = benBlocks.load();
    benLoudest.store(0.0F);
    benSilent.store(0);
    QTest::qWait(500);
    EXPECT_EQ(annBlocks.load(), annLast);
    EXPECT_GT(benBlocks.load(), benLast + 30);
    // Over the half second, not the last block alone: a busy CI runner gave one silent block
    // just then (macOS and Linux, 2026-12-30/31). More than 5 (50 ms) is a break Ben hears.
    EXPECT_GT(benLoudest.load(), 0.05F) << "Ben hears the host";
    EXPECT_LE(benSilent.load(), 5) << "Ben's blocks without sound after Ann left";

    std::cout << "[audio] longest pause of the master while guests came and went: " << m_masterMaxGapMs.load()
              << " ms\n";
    EXPECT_EQ(m_masterRestarts.load(), 0) << "the mix started again";
    EXPECT_LT(m_masterMaxGapMs.load(), 100);
    EXPECT_EQ(m_engine->status(), AudioStatus::Running) << m_engine->statusMessage().toStdString();
    EXPECT_TRUE(m_engine->monitorActive());
    m_factory.audioHub().removeConsumer(consumer);
}

// The monitor and the master output switched on and off while the show runs: the master to
// the stream goes on without a pause (it was built anew each time; user's report, 2026-12-27).
TEST_F(AudioEngineTest, OutputsSwitchedWhileRunningDoNotInterruptTheMaster)
{
    const QUuid tone = addTone();
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone));
    ASSERT_TRUE(waitForMaster(kAudible));
    QTest::qWait(300);
    m_masterMaxGapMs.store(0);

    for (int round = 0; round < 3; ++round) {
        m_engine->setMonitor({true, {}, 0.5});
        ASSERT_TRUE(QTest::qWaitFor([&]() { return m_engine->monitorActive(); }, kTimeoutMs));
        m_engine->setMasterOutput({true, {}, 0.8});
        ASSERT_TRUE(QTest::qWaitFor([&]() { return m_engine->masterOutputActive(); }, kTimeoutMs));
        QTest::qWait(200);
        m_engine->setMonitor({false, {}, 0.5});
        ASSERT_TRUE(QTest::qWaitFor([&]() { return !m_engine->monitorActive(); }, kTimeoutMs));
        m_engine->setMasterOutput({false, {}, 0.8});
        ASSERT_TRUE(QTest::qWaitFor([&]() { return !m_engine->masterOutputActive(); }, kTimeoutMs));
        QTest::qWait(200);
    }
    m_engine->setMonitor({true, {}, 0.5});
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_engine->monitorActive(); }, kTimeoutMs));
    EXPECT_TRUE(waitForMaster(kAudible));
    std::cout << "[audio] longest pause of the master while the outputs were switched: " << m_masterMaxGapMs.load()
              << " ms\n";
    EXPECT_EQ(m_masterRestarts.load(), 0) << "the mix started again";
    EXPECT_LT(m_masterMaxGapMs.load(), 100);
    EXPECT_EQ(m_engine->status(), AudioStatus::Running) << m_engine->statusMessage().toStdString();
}

// A device that stops taking sound (its stream ends with an error, as on Windows when a
// device goes away) must not stop the master through the tee before its branch is taken out.
// A probe on the sinks fails their stream and reports it, as a sink does.
TEST_F(AudioEngineTest, OutputDeviceThatStopsTheStreamDoesNotStopTheMaster)
{
    const QUuid tone = addTone();
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(tone));
    ASSERT_TRUE(waitForMaster(kAudible));
    m_engine->setMonitor({true, {}, 0.5});
    m_engine->setMasterOutput({true, {}, 0.8});
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_engine->monitorActive() && m_engine->masterOutputActive(); },
                                kTimeoutMs));
    QTest::qWait(300);
    m_masterMaxGapMs.store(0);

    const auto failStream = [](GstPad* pad, GstPadProbeInfo* info, gpointer) -> GstPadProbeReturn {
        gst_buffer_unref(GST_PAD_PROBE_INFO_BUFFER(info));
        GST_PAD_PROBE_INFO_FLOW_RETURN(info) = GST_FLOW_ERROR;
        GstElement* sink = gst_pad_get_parent_element(pad);
        gst_element_post_message(sink, gst_message_new_error(GST_OBJECT(sink),
                                                             g_error_new_literal(GST_RESOURCE_ERROR,
                                                                                 GST_RESOURCE_ERROR_WRITE,
                                                                                 "Failed to write to device"),
                                                             "test: device gone"));
        gst_object_unref(sink);
        return GST_PAD_PROBE_HANDLED;
    };
    for (GstElement* sink : {m_engine->monitorSinkForTests(), m_engine->masterOutputSinkForTests()}) {
        ASSERT_NE(sink, nullptr);
        GstPad* pad = gst_element_get_static_pad(sink, "sink");
        gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, failStream, nullptr, nullptr);
        gst_object_unref(pad);
        gst_object_unref(sink);
    }
    ASSERT_TRUE(QTest::qWaitFor([&]() { return !m_engine->statusMessage().isEmpty(); }, kTimeoutMs)) << "reported";
    QTest::qWait(1500); // tried again
    const int before = m_masterBlocks.load();
    QTest::qWait(500);
    EXPECT_GT(m_masterBlocks.load(), before + 30) << "the master goes on";
    std::cout << "[audio] longest pause of the master with outputs that stop: " << m_masterMaxGapMs.load() << " ms\n";
    EXPECT_EQ(m_masterRestarts.load(), 0) << "the mix started again";
    EXPECT_LT(m_masterMaxGapMs.load(), 100);
    EXPECT_EQ(m_engine->status(), AudioStatus::Running) << m_engine->statusMessage().toStdString();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_engine->monitorActive() && m_engine->masterOutputActive(); },
                                kTimeoutMs))
        << "both back";
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_engine->statusMessage().isEmpty(); }, kTimeoutMs))
        << "warning gone: " << m_engine->statusMessage().toStdString();
}

// An input with sound added while the show runs is heard (its channel starts with the mix).
TEST_F(AudioEngineTest, ChannelAddedWhileRunningIsHeard)
{
    const QUuid first = addTone();
    const QUuid added = addTone();
    m_engine->setMonitor({true, {}, 0.5});
    m_engine->start(kSampleRate);
    m_engine->setState(stateFor(first, {}, false)); // off air: the master is silent
    QTest::qWait(500);
    EXPECT_LT(loudest(m_engine->levels().master), kAudible);

    MixState state = stateFor(first, {}, false);
    ChannelMix channel;
    channel.id = added;
    state.channels.push_back(channel);
    state.onAir.push_back(added);
    m_engine->setState(state);
    EXPECT_TRUE(waitForMaster(kAudible)) << "master level " << loudest(m_engine->levels().master);
    EXPECT_EQ(m_masterRestarts.load(), 0) << "the mix started again";
}
