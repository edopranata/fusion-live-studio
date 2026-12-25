#include "single_instance.h"

#include <QCoreApplication>
#include <QSignalSpy>
#include <QTest>
#include <QUuid>

#include <atomic>
#include <thread>

#include <gtest/gtest.h>

using fusion::ui::SingleInstance;

namespace {

QString uniqueName()
{
    return SingleInstance::nameFor(QStringLiteral("test-") + QUuid::createUuid().toString(QUuid::WithoutBraces));
}

} // namespace

TEST(SingleInstance, SecondStartHandsItsProjectToTheRunningOne)
{
    const QString name = uniqueName();
    SingleInstance running(name);
    ASSERT_TRUE(running.listen()) << running.errorString().toStdString();
    QSignalSpy activated(&running, &SingleInstance::activationRequested);

    // The second start waits for the reply, which the running one sends from its event loop:
    // here the same thread, so it runs on another one.
    std::atomic<int> handed{-1};
    std::thread second([&]() {
        SingleInstance start(name);
        handed = start.handOver(QStringLiteral("/shows/Sunday Service.flsproj")) ? 1 : 0;
    });
    EXPECT_TRUE(QTest::qWaitFor([&]() { return handed.load() >= 0; }, 5000));
    second.join();
    EXPECT_EQ(handed.load(), 1) << "the second start ends";
    ASSERT_TRUE(activated.count() == 1 || activated.wait(2000));
    EXPECT_EQ(activated.first().first().toString(), QStringLiteral("/shows/Sunday Service.flsproj"));
}

TEST(SingleInstance, PlainSecondStartOnlyBringsTheWindowToTheFront)
{
    const QString name = uniqueName();
    SingleInstance running(name);
    ASSERT_TRUE(running.listen());
    QSignalSpy activated(&running, &SingleInstance::activationRequested);
    std::thread second([&]() {
        SingleInstance start(name);
        EXPECT_TRUE(start.handOver(QString()));
    });
    ASSERT_TRUE(activated.wait(5000));
    second.join();
    EXPECT_TRUE(activated.first().first().toString().isEmpty());
}

TEST(SingleInstance, FirstStartFindsNobodyAndOtherFoldersAreOtherApplications)
{
    const QString name = uniqueName();
    SingleInstance first(name);
    EXPECT_FALSE(first.handOver(QString(), 300)) << "nobody runs yet";
    ASSERT_TRUE(first.listen());

    SingleInstance elsewhere(uniqueName()); // e.g. a test run with its own data folder
    EXPECT_FALSE(elsewhere.handOver(QString(), 300));
    EXPECT_NE(SingleInstance::nameFor(QStringLiteral("/a")), SingleInstance::nameFor(QStringLiteral("/b")));
    EXPECT_EQ(SingleInstance::nameFor(QStringLiteral("/a")), SingleInstance::nameFor(QStringLiteral("/a")));
}

TEST(SingleInstance, NameLeftByACrashedApplicationIsTakenOver)
{
    const QString name = uniqueName();
    {
        SingleInstance crashed(name);
        ASSERT_TRUE(crashed.listen());
    } // closed normally here; a crash leaves the socket file on macOS and Linux, which listen() removes
    SingleInstance next(name);
    EXPECT_TRUE(next.listen()) << next.errorString().toStdString();
}
