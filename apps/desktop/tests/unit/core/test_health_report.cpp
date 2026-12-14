#include "core/health_report.h"

#include <gtest/gtest.h>

using namespace fusion::core;

TEST(HealthReport, FormatsProcessProgramUiAndSources)
{
    HealthReport report;
    report.cpuPercent = 45.4;
    report.residentBytes = 410ull * 1024 * 1024 + 123;
    report.programFps = 59.94;
    report.programTargetFps = 60.0;
    report.uiFps = 60.0;
    report.sources = {{QStringLiteral("Camera"), 30.0, 29.5}, {QStringLiteral("Scene 1"), 60.0, std::nullopt}};

    EXPECT_EQ(formatHealthReport(report),
              QStringLiteral("Health: CPU 45%, RAM 410 MB; Program 59.9/60 fps; UI 60 fps; "
                             "sources (pipeline/display fps): Camera 30/29.5, Scene 1 60"));
}

TEST(HealthReport, LeavesOutUnknownUiAndEmptySources)
{
    HealthReport report;
    report.programFps = 5.5;
    report.programTargetFps = 60.0;
    EXPECT_EQ(formatHealthReport(report), QStringLiteral("Health: CPU 0%, RAM 0 MB; Program 5.5/60 fps"));
}

TEST(HealthReport, ShortensLongSourceNames)
{
    HealthReport report;
    report.sources = {{QStringLiteral("Bangun Pemudi Pemuda - Lirik Lagu Nasional Indonesia [Swrb82LhGjQ]"), 60.0, 12.0}};
    const QString line = formatHealthReport(report);
    const QString expectedName = QStringLiteral("Bangun Pemudi Pemuda - L") .left(kHealthNameLength - 1) + QChar(0x2026);
    EXPECT_TRUE(line.endsWith(expectedName + QStringLiteral(" 60/12"))) << line.toStdString();
}
