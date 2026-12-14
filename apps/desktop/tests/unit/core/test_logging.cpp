#include "core/logging.h"

#include <QFile>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace fusion;
using fusion::core::logging::redactSecrets;

TEST(Logging, RedactsKeyValueSecrets)
{
    EXPECT_EQ(redactSecrets(QStringLiteral("stream_key=abc123 bitrate=6000")),
              QStringLiteral("stream_key=<redacted> bitrate=6000"));
    EXPECT_EQ(redactSecrets(QStringLiteral("Stream Key: \"live_9x\"")),
              QStringLiteral("Stream Key: <redacted>"));
    EXPECT_EQ(redactSecrets(QStringLiteral("password=hunter2, user=bob")),
              QStringLiteral("password=<redacted>, user=bob"));
    EXPECT_EQ(redactSecrets(QStringLiteral("token: t0k3n")), QStringLiteral("token: <redacted>"));
}

TEST(Logging, RedactsRtmpStreamKeyInUrl)
{
    EXPECT_EQ(redactSecrets(QStringLiteral("connecting to rtmp://live.example.com/app/sk-SECRET")),
              QStringLiteral("connecting to rtmp://live.example.com/app/<redacted>"));
    EXPECT_EQ(redactSecrets(QStringLiteral("rtmps://a.example.com:443/live2/KEY?x=1 done")),
              QStringLiteral("rtmps://a.example.com:443/live2/<redacted> done"));
}

TEST(Logging, LeavesOrdinaryMessagesUntouched)
{
    const QString message = QStringLiteral("Opened project /tmp/show.flsproj at 1920x1080");
    EXPECT_EQ(redactSecrets(message), message);
}

TEST(Logging, WritesRedactedMessagesToFile)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    auto initialized = core::logging::initialize({dir.path(), false, 5});
    ASSERT_TRUE(initialized) << initialized.error().toString().toStdString();
    const QString logPath = core::logging::currentLogFilePath();
    ASSERT_FALSE(logPath.isEmpty());

    qCWarning(lcCore) << "stream_key=SECRET123";
    core::logging::shutdown();

    QFile file(logPath);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QString contents = QString::fromUtf8(file.readAll());
    EXPECT_TRUE(contents.contains(QStringLiteral("[warning] fusion.core")));
    EXPECT_TRUE(contents.contains(QStringLiteral("<redacted>")));
    EXPECT_FALSE(contents.contains(QStringLiteral("SECRET123")));
}
