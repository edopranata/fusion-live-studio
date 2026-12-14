#include "../output/fake_output_sink.h"

#include "application/project_manager.h"
#include "streaming/ndi_output.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <gtest/gtest.h>

using namespace fusion;
using streaming::NdiOutput;
using streaming::NdiOutputState;

namespace {

class NdiOutputTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        application::ProjectSettings settings;
        settings.name = QStringLiteral("Show");
        ASSERT_TRUE(m_projects.createProject(m_dir.filePath(QStringLiteral("show.flsproj")), settings));
        m_output = std::make_unique<NdiOutput>(m_projects, m_sinks);
    }

    void TearDown() override { m_output.reset(); }

    QTemporaryDir m_dir;
    application::ProjectManager m_projects;
    fakes::FakeOutputSinkFactory m_sinks;
    std::unique_ptr<NdiOutput> m_output;
};

} // namespace

TEST(NdiOutputName, IsTrimmedAndLimited)
{
    EXPECT_EQ(streaming::normalizedNdiName(QStringLiteral("  Main   Program ")), QStringLiteral("Main Program"));
    EXPECT_FALSE(streaming::normalizedNdiName(QStringLiteral("   ")).has_value());
    EXPECT_TRUE(streaming::normalizedNdiName(QString(streaming::kMaxNdiNameLength, QLatin1Char('a'))).has_value());
    EXPECT_FALSE(streaming::normalizedNdiName(QString(streaming::kMaxNdiNameLength + 1, QLatin1Char('a'))).has_value());
}

TEST_F(NdiOutputTest, SendsTheProgramUncompressedUnderItsName)
{
    QSignalSpy changed(m_output.get(), &NdiOutput::stateChanged);
    m_output->start(QStringLiteral(" Program "));
    EXPECT_EQ(m_output->state(), NdiOutputState::Starting);
    auto* sink = m_sinks.last();
    ASSERT_NE(sink, nullptr);
    EXPECT_EQ(sink->config.container, output::Container::Ndi);
    EXPECT_EQ(sink->config.target, QStringLiteral("Program"));
    EXPECT_EQ(sink->config.video, m_projects.currentProject()->settings.video);
    EXPECT_TRUE(sink->config.videoSourceId.isNull()); // the program output
    EXPECT_FALSE(sink->config.audioSourceId.has_value()); // the master mix

    sink->run();
    EXPECT_EQ(m_output->state(), NdiOutputState::On);
    EXPECT_TRUE(m_output->isActive());
    EXPECT_GE(changed.count(), 2);

    m_output->start(QStringLiteral("Program")); // already on under that name
    EXPECT_EQ(m_sinks.created.size(), 1u);

    m_output->stop();
    EXPECT_EQ(m_output->state(), NdiOutputState::Off);
    EXPECT_EQ(sink->stops, 1);
}

TEST_F(NdiOutputTest, RenamingRestartsUnderTheNewName)
{
    m_output->start(QStringLiteral("A"));
    m_sinks.last()->run();
    m_output->start(QStringLiteral("B"));
    ASSERT_EQ(m_sinks.created.size(), 2u);
    EXPECT_EQ(m_sinks.last()->config.target, QStringLiteral("B"));
    EXPECT_EQ(m_output->name(), QStringLiteral("B"));
}

TEST_F(NdiOutputTest, RefusesAnInvalidNameOrNoProject)
{
    QSignalSpy errors(m_output.get(), &NdiOutput::errorOccurred);
    m_output->start(QStringLiteral("  "));
    EXPECT_EQ(m_output->state(), NdiOutputState::Error);
    EXPECT_TRUE(m_sinks.created.empty());

    m_projects.closeProject();
    m_output->start(QStringLiteral("Program"));
    EXPECT_EQ(m_output->state(), NdiOutputState::Error);
    EXPECT_TRUE(m_sinks.created.empty());
    EXPECT_EQ(errors.count(), 2);
}

TEST_F(NdiOutputTest, FailureIsReportedAsAnError)
{
    QSignalSpy errors(m_output.get(), &NdiOutput::errorOccurred);
    m_output->start(QStringLiteral("Program"));
    m_sinks.last()->fail(QStringLiteral("The NDI runtime is not installed."));
    EXPECT_EQ(m_output->state(), NdiOutputState::Error);
    EXPECT_TRUE(m_output->error().contains(QStringLiteral("NDI runtime")));
    ASSERT_EQ(errors.count(), 1);
    EXPECT_FALSE(m_output->isActive());
}

TEST_F(NdiOutputTest, ClosingTheProjectStopsAndAFormatChangeRestarts)
{
    m_output->start(QStringLiteral("Program"));
    m_sinks.last()->run();

    application::ProjectSettings settings = m_projects.currentProject()->settings;
    settings.video.width = 1280;
    settings.video.height = 720;
    ASSERT_TRUE(m_projects.updateSettings(settings));
    ASSERT_EQ(m_sinks.created.size(), 2u);
    EXPECT_EQ(m_sinks.last()->config.video.width, 1280);
    EXPECT_EQ(m_output->state(), NdiOutputState::Starting);
    m_sinks.last()->run();

    m_projects.closeProject();
    EXPECT_EQ(m_output->state(), NdiOutputState::Off);
}

TEST_F(NdiOutputTest, ShutdownWaitsForThePipeline)
{
    m_output->start(QStringLiteral("Program"));
    m_sinks.last()->run();
    m_output->shutdown(1000);
    EXPECT_EQ(m_sinks.blockingStops, 1);
    EXPECT_EQ(m_output->state(), NdiOutputState::Off);
}
