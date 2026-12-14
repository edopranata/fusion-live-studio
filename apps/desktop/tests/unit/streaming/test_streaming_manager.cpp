#include "../output/fake_output_sink.h"

#include "application/project_manager.h"
#include "core/secret_store.h"
#include "streaming/streaming_manager.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <gtest/gtest.h>

using namespace fusion;
using output::Container;
using streaming::StreamingManager;
using streaming::StreamState;

namespace {

// Captures every log message while alive.
class LogCapture {
public:
    LogCapture() { s_messages.clear(); m_previous = qInstallMessageHandler(&LogCapture::handler); }
    ~LogCapture() { qInstallMessageHandler(m_previous); }
    [[nodiscard]] static const QStringList& messages() { return s_messages; }

private:
    static void handler(QtMsgType, const QMessageLogContext&, const QString& message)
    {
        s_messages.append(message);
    }
    static inline QStringList s_messages;
    QtMessageHandler m_previous = nullptr;
};

class StreamingManagerTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        application::ProjectSettings settings;
        settings.name = QStringLiteral("Show");
        ASSERT_TRUE(m_projects.createProject(m_dir.filePath(QStringLiteral("show.flsproj")), settings));
        auto outputs = m_projects.currentProject()->outputs;
        outputs.stream.serverUrl = QStringLiteral("rtmp://live.example.com/app");
        ASSERT_TRUE(m_projects.updateOutputSettings(outputs));
        m_manager = std::make_unique<StreamingManager>(m_projects, m_sinks, m_secrets);
    }

    void TearDown() override { m_manager.reset(); }

    // Starts and brings the stream live.
    fakes::FakeOutputSink* goLive()
    {
        m_manager->start();
        auto* sink = m_sinks.last();
        EXPECT_NE(sink, nullptr);
        if (sink) {
            sink->run();
        }
        return sink;
    }

    QTemporaryDir m_dir;
    application::ProjectManager m_projects;
    fakes::FakeOutputSinkFactory m_sinks;
    core::MemorySecretStore m_secrets;
    std::unique_ptr<StreamingManager> m_manager;
};

} // namespace

TEST_F(StreamingManagerTest, StartsWithKeyFromSecretStore)
{
    m_manager->setStreamKey(QStringLiteral("  abc-123 "));
    EXPECT_TRUE(m_manager->hasStreamKey());
    m_manager->start();
    EXPECT_EQ(m_manager->status().state, StreamState::Connecting);
    auto* sink = m_sinks.last();
    ASSERT_NE(sink, nullptr);
    EXPECT_EQ(sink->config.target, QStringLiteral("rtmp://live.example.com/app/abc-123"));
    EXPECT_EQ(sink->config.displayTarget, QStringLiteral("rtmp://live.example.com/app"));
    EXPECT_EQ(sink->config.container, Container::Flv);
    EXPECT_EQ(sink->config.videoBitrateKbps, 6000);
    sink->run();
    EXPECT_EQ(m_manager->status().state, StreamState::Live);
    EXPECT_TRUE(m_manager->isActive());
}

TEST_F(StreamingManagerTest, StreamsTheChosenAudioBus)
{
    auto outputs = m_projects.currentProject()->outputs;
    outputs.stream.audioBus = application::AudioBus::A;
    ASSERT_TRUE(m_projects.updateOutputSettings(outputs));
    m_manager->setStreamKey(QStringLiteral("abc"));
    m_manager->start();
    ASSERT_NE(m_sinks.last(), nullptr);
    EXPECT_EQ(m_sinks.last()->config.audioSourceId,
              application::audioBusHubId(application::AudioBus::A));
}

TEST_F(StreamingManagerTest, KeyIsStoredPerProjectAndNotInTheProject)
{
    m_manager->setStreamKey(QStringLiteral("abc"));
    const QUuid id = m_projects.currentProject()->id;
    QString stored;
    m_secrets.readSecret(StreamingManager::keyAccount(id), [&](core::Result<QString> key) { stored = key.value(); });
    EXPECT_EQ(stored, QStringLiteral("abc"));
    EXPECT_FALSE(m_projects.currentProject()->outputs.stream.serverUrl.contains(QStringLiteral("abc")));
    m_manager->setStreamKey({});
    EXPECT_FALSE(m_manager->hasStreamKey());
}

TEST_F(StreamingManagerTest, NeverLogsTheStreamKey)
{
    LogCapture logs;
    m_manager->setStreamKey(QStringLiteral("very-secret-key"));
    auto* sink = goLive();
    ASSERT_NE(sink, nullptr);
    sink->fail(QStringLiteral("Connection reset"));
    m_manager->stop();
    for (const QString& message : LogCapture::messages()) {
        EXPECT_FALSE(message.contains(QStringLiteral("very-secret-key"))) << message.toStdString();
    }
    EXPECT_FALSE(LogCapture::messages().isEmpty());
}

TEST_F(StreamingManagerTest, SrtUsesMpegTsAndStreamId)
{
    auto outputs = m_projects.currentProject()->outputs;
    outputs.stream.protocol = application::StreamProtocol::Srt;
    outputs.stream.serverUrl = QStringLiteral("srt://ingest.example.com:9000");
    ASSERT_TRUE(m_projects.updateOutputSettings(outputs));
    m_manager->setStreamKey(QStringLiteral("k1"));
    m_manager->start();
    ASSERT_NE(m_sinks.last(), nullptr);
    EXPECT_EQ(m_sinks.last()->config.container, Container::MpegTs);
    EXPECT_EQ(m_sinks.last()->config.target, QStringLiteral("srt://ingest.example.com:9000?streamid=k1"));
}

TEST_F(StreamingManagerTest, MissingServerIsAnError)
{
    auto outputs = m_projects.currentProject()->outputs;
    outputs.stream.serverUrl.clear();
    ASSERT_TRUE(m_projects.updateOutputSettings(outputs));
    QSignalSpy errors(m_manager.get(), &StreamingManager::errorOccurred);
    m_manager->start();
    EXPECT_EQ(m_manager->status().state, StreamState::Error);
    EXPECT_EQ(errors.count(), 1);
    EXPECT_TRUE(m_sinks.created.empty());
}

TEST_F(StreamingManagerTest, FailureBeforeLiveIsAnErrorWithoutRetry)
{
    m_manager->start();
    ASSERT_NE(m_sinks.last(), nullptr);
    m_sinks.last()->fail(QStringLiteral("Connection refused"));
    EXPECT_EQ(m_manager->status().state, StreamState::Error);
    EXPECT_EQ(m_manager->status().error, QStringLiteral("Connection refused"));
    QTest::qWait(50);
    EXPECT_EQ(m_sinks.created.size(), 1u);
}

TEST_F(StreamingManagerTest, ReconnectsAfterConnectionLossWhileLive)
{
    auto* sink = goLive();
    ASSERT_NE(sink, nullptr);
    sink->fail(QStringLiteral("Connection reset"));
    EXPECT_EQ(m_manager->status().state, StreamState::Reconnecting);
    EXPECT_EQ(m_manager->status().reconnects, 1);
    EXPECT_EQ(m_manager->status().retryInSec, 2);
    // The retry starts a new sink after the delay.
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_sinks.created.size() == 2; }, 4000));
    m_sinks.last()->run();
    EXPECT_EQ(m_manager->status().state, StreamState::Live);
    EXPECT_EQ(m_manager->status().reconnects, 1);
}

TEST_F(StreamingManagerTest, StopDuringReconnectCancelsTheRetry)
{
    auto* sink = goLive();
    ASSERT_NE(sink, nullptr);
    sink->fail(QStringLiteral("Connection reset"));
    m_manager->stop();
    EXPECT_EQ(m_manager->status().state, StreamState::Offline);
    QTest::qWait(2500);
    EXPECT_EQ(m_sinks.created.size(), 1u);
}

TEST_F(StreamingManagerTest, StopFinishesTheSink)
{
    auto* sink = goLive();
    ASSERT_NE(sink, nullptr);
    m_manager->stop();
    EXPECT_EQ(m_manager->status().state, StreamState::Stopping);
    EXPECT_EQ(sink->stops, 1);
    sink->finish();
    EXPECT_EQ(m_manager->status().state, StreamState::Offline);
    EXPECT_FALSE(m_manager->isActive());
}

TEST_F(StreamingManagerTest, RetryDelaysGrowToThirtySeconds)
{
    EXPECT_EQ(StreamingManager::retryDelaySec(1), 2);
    EXPECT_EQ(StreamingManager::retryDelaySec(2), 4);
    EXPECT_EQ(StreamingManager::retryDelaySec(3), 8);
    EXPECT_EQ(StreamingManager::retryDelaySec(4), 16);
    EXPECT_EQ(StreamingManager::retryDelaySec(5), 30);
    EXPECT_EQ(StreamingManager::retryDelaySec(50), 30);
}

TEST_F(StreamingManagerTest, ReportsBitrateFromSinkStats)
{
    auto* sink = goLive();
    ASSERT_NE(sink, nullptr);
    sink->currentStats.bytesWritten = 750'000; // 6 Mbit in about one second
    sink->currentStats.droppedFrames = 3;
    QSignalSpy status(m_manager.get(), &StreamingManager::statusChanged);
    ASSERT_TRUE(status.wait(2000));
    EXPECT_GT(m_manager->status().bitrateKbps, 3000.0);
    EXPECT_EQ(m_manager->status().droppedFrames, 3u);
}

TEST_F(StreamingManagerTest, ClosingTheProjectStopsTheStream)
{
    auto* sink = goLive();
    ASSERT_NE(sink, nullptr);
    m_projects.closeProject();
    EXPECT_EQ(sink->stops, 1);
}

TEST_F(StreamingManagerTest, ShutdownWaitsForTheSink)
{
    auto* sink = goLive();
    ASSERT_NE(sink, nullptr);
    m_manager->shutdown(1000);
    EXPECT_EQ(m_sinks.blockingStops, 1);
    EXPECT_FALSE(m_manager->isActive());
}

namespace {

application::StreamDestination destination(const QString& name, const QString& server, bool enabled = true)
{
    application::StreamDestination d;
    d.id = QUuid::createUuid();
    d.name = name;
    d.enabled = enabled;
    d.settings.serverUrl = server;
    d.settings.protocol = server.startsWith(QStringLiteral("rtmps")) ? application::StreamProtocol::Rtmps
                                                                     : application::StreamProtocol::Rtmp;
    return d;
}

} // namespace

class MultiStreamTest : public StreamingManagerTest {
protected:
    void SetUp() override
    {
        StreamingManagerTest::SetUp();
        auto outputs = m_projects.currentProject()->outputs;
        m_facebook = destination(QStringLiteral("Facebook"), QStringLiteral("rtmps://live-api-s.facebook.com:443/rtmp"));
        m_twitch = destination(QStringLiteral("Twitch"), QStringLiteral("rtmp://live.twitch.tv/app"), false);
        outputs.extraStreams = {m_facebook, m_twitch};
        ASSERT_TRUE(m_projects.updateOutputSettings(outputs));
    }

    // Status of a destination by name.
    streaming::DestinationStatus status(const QString& name) const
    {
        for (const auto& d : m_manager->destinations()) {
            if (d.name == name) {
                return d;
            }
        }
        return {};
    }

    application::StreamDestination m_facebook;
    application::StreamDestination m_twitch;
};

TEST_F(MultiStreamTest, StartsTheMainAndEveryEnabledDestinationWithItsOwnKey)
{
    m_manager->setStreamKey(QStringLiteral("yt-key"));
    m_manager->setDestinationKey(m_facebook.id, QStringLiteral("fb-key"));
    EXPECT_TRUE(m_manager->hasDestinationKey(m_facebook.id));
    EXPECT_FALSE(m_manager->hasDestinationKey(m_twitch.id));

    m_manager->start();
    ASSERT_EQ(m_sinks.created.size(), 2u); // Twitch is disabled
    EXPECT_EQ(m_sinks.created[0]->config.target, QStringLiteral("rtmp://live.example.com/app/yt-key"));
    EXPECT_EQ(m_sinks.created[1]->config.target,
              QStringLiteral("rtmps://live-api-s.facebook.com:443/rtmp/fb-key"));
    EXPECT_EQ(m_sinks.created[1]->config.container, Container::Flv);

    // Keys are separate accounts: the main one keeps its account from before M7f.
    QString main;
    QString facebook;
    m_secrets.readSecret(StreamingManager::keyAccount(m_projects.currentProject()->id),
                         [&](core::Result<QString> key) { main = key.value(); });
    m_secrets.readSecret(application::streamKeyAccount(m_projects.currentProject()->id, m_facebook.id),
                         [&](core::Result<QString> key) { facebook = key.value(); });
    EXPECT_EQ(main, QStringLiteral("yt-key"));
    EXPECT_EQ(facebook, QStringLiteral("fb-key"));

    const auto list = m_manager->destinations();
    ASSERT_EQ(list.size(), 3u);
    EXPECT_TRUE(list[0].id.isNull());
    EXPECT_EQ(list[1].status.state, StreamState::Connecting);
    EXPECT_EQ(list[2].status.state, StreamState::Offline);
    EXPECT_FALSE(list[2].enabled);
}

TEST_F(MultiStreamTest, OneFailingDestinationDoesNotStopTheOthers)
{
    QSignalSpy errors(m_manager.get(), &StreamingManager::errorOccurred);
    m_manager->start();
    ASSERT_EQ(m_sinks.created.size(), 2u);
    m_sinks.created[0]->run();
    m_sinks.created[1]->fail(QStringLiteral("Connection refused"));

    EXPECT_EQ(m_manager->status().state, StreamState::Live);
    EXPECT_TRUE(m_manager->isActive());
    EXPECT_EQ(status(QStringLiteral("Facebook")).status.state, StreamState::Error);
    ASSERT_EQ(errors.count(), 1);
    EXPECT_EQ(errors.front().front().toString(), QStringLiteral("Facebook: Connection refused"));
    EXPECT_EQ(m_manager->status().error, QStringLiteral("Facebook: Connection refused"));

    // It can be started again on its own.
    m_manager->startDestination(m_facebook.id);
    ASSERT_EQ(m_sinks.created.size(), 3u);
    m_sinks.created[2]->run();
    EXPECT_EQ(status(QStringLiteral("Facebook")).status.state, StreamState::Live);
    EXPECT_EQ(m_sinks.created[0]->stops, 0); // the main stream was never touched
}

TEST_F(MultiStreamTest, CombinedStatusAddsUpTheDestinations)
{
    m_manager->start();
    ASSERT_EQ(m_sinks.created.size(), 2u);
    m_sinks.created[0]->run();
    m_sinks.created[1]->run();
    m_sinks.created[0]->currentStats.droppedFrames = 2;
    m_sinks.created[1]->currentStats.droppedFrames = 5;
    // Facebook loses its connection while live: it reconnects, the combined state stays live.
    m_sinks.created[1]->fail(QStringLiteral("Broken pipe"));
    EXPECT_EQ(status(QStringLiteral("Facebook")).status.state, StreamState::Reconnecting);
    EXPECT_EQ(m_manager->status().state, StreamState::Live);
    EXPECT_EQ(m_manager->status().reconnects, 1);
    // Each destination's statistics tick once a second, in no fixed order (Windows timers).
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_manager->status().droppedFrames != 0; }, 3000));
    EXPECT_EQ(m_manager->status().droppedFrames, 2u); // the failed sink is gone
}

TEST_F(MultiStreamTest, StopStopsEveryDestination)
{
    m_manager->start();
    ASSERT_EQ(m_sinks.created.size(), 2u);
    m_sinks.created[0]->run();
    m_sinks.created[1]->run();
    m_manager->stop();
    EXPECT_EQ(m_sinks.created[0]->stops, 1);
    EXPECT_EQ(m_sinks.created[1]->stops, 1);
    m_sinks.created[0]->finish();
    m_sinks.created[1]->finish();
    EXPECT_EQ(m_manager->status().state, StreamState::Offline);
    EXPECT_FALSE(m_manager->isActive());
}

TEST_F(MultiStreamTest, StopDestinationStopsOnlyThatOne)
{
    m_manager->start();
    m_sinks.created[0]->run();
    m_sinks.created[1]->run();
    m_manager->stopDestination(m_facebook.id);
    EXPECT_EQ(m_sinks.created[0]->stops, 0);
    EXPECT_EQ(m_sinks.created[1]->stops, 1);
    m_sinks.created[1]->finish();
    EXPECT_EQ(m_manager->status().state, StreamState::Live);
}

TEST_F(MultiStreamTest, RemovingOrDisablingALiveDestinationStopsIt)
{
    m_manager->start();
    m_sinks.created[0]->run();
    m_sinks.created[1]->run();
    auto outputs = m_projects.currentProject()->outputs;
    outputs.extraStreams[0].enabled = false;
    ASSERT_TRUE(m_projects.updateOutputSettings(outputs));
    EXPECT_EQ(m_sinks.created[1]->stops, 1);
    m_sinks.created[1]->finish();

    m_manager->startDestination(m_facebook.id); // started by hand even though disabled
    ASSERT_EQ(m_sinks.created.size(), 3u);
    m_sinks.created[2]->run();
    outputs.extraStreams.erase(outputs.extraStreams.begin());
    ASSERT_TRUE(m_projects.updateOutputSettings(outputs));
    EXPECT_EQ(m_sinks.created[2]->stops, 1);
    m_sinks.created[2]->finish();
    EXPECT_EQ(m_manager->destinations().size(), 2u);
    EXPECT_EQ(m_sinks.created[0]->stops, 0);
}

TEST_F(MultiStreamTest, AdditionalDestinationAloneCanStream)
{
    auto outputs = m_projects.currentProject()->outputs;
    outputs.stream.serverUrl.clear(); // main not configured
    ASSERT_TRUE(m_projects.updateOutputSettings(outputs));
    m_manager->start();
    ASSERT_EQ(m_sinks.created.size(), 1u);
    EXPECT_TRUE(m_sinks.created[0]->config.target.startsWith(QStringLiteral("rtmps://live-api-s.facebook.com")));
    m_sinks.created[0]->run();
    EXPECT_EQ(m_manager->status().state, StreamState::Live);
    EXPECT_FALSE(status(QStringLiteral("Main")).configured);
}

TEST_F(MultiStreamTest, NoKeyOrServerIsLogged)
{
    LogCapture capture;
    m_manager->setDestinationKey(m_facebook.id, QStringLiteral("fb-secret-key"));
    m_manager->start();
    for (const QString& message : LogCapture::messages()) {
        EXPECT_FALSE(message.contains(QStringLiteral("fb-secret-key"))) << message.toStdString();
    }
}

TEST_F(MultiStreamTest, RemovedDestinationKeepsItsKeyUntilTheRemovalIsUndone)
{
    m_manager->setDestinationKey(m_facebook.id, QStringLiteral("fb-key"));
    auto outputs = m_projects.currentProject()->outputs;
    const auto before = outputs;
    outputs.extraStreams.erase(outputs.extraStreams.begin()); // Facebook
    ASSERT_TRUE(m_projects.updateOutputSettings(outputs));
    EXPECT_EQ(m_manager->destinations().size(), 2u);

    // Undone (e.g. the project is reopened without saving): the key is still there.
    ASSERT_TRUE(m_projects.updateOutputSettings(before));
    EXPECT_TRUE(m_manager->hasDestinationKey(m_facebook.id));
    m_manager->start();
    ASSERT_EQ(m_sinks.created.size(), 2u);
    EXPECT_EQ(m_sinks.created[1]->config.target,
              QStringLiteral("rtmps://live-api-s.facebook.com:443/rtmp/fb-key"));
}
