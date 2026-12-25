#include "core/build_info.h"

#include <QSysInfo>

#include <gtest/gtest.h>

using namespace fusion::core;

TEST(BuildInfo, NamesVersionBuildNumberCommitAndType)
{
    EXPECT_EQ(describeBuild({QStringLiteral("0.3.0"), 46, QStringLiteral("8449a80"), false, QStringLiteral("Release")}),
              QStringLiteral("Fusion Live Studio 0.3.0 build 46 (8449a80, Release)"));
}

TEST(BuildInfo, MarksLocalChanges)
{
    EXPECT_EQ(describeBuild({QStringLiteral("0.3.0"), 46, QStringLiteral("8449a80"), true, QStringLiteral("Debug")}),
              QStringLiteral("Fusion Live Studio 0.3.0 build 46 (8449a80 with local changes, Debug)"));
}

TEST(BuildInfo, LeavesOutWhatIsUnknown)
{
    // A shallow clone (CI checks): no build number.
    EXPECT_EQ(describeBuild({QStringLiteral("0.3.0"), 0, QStringLiteral("8449a80"), false, QStringLiteral("Debug")}),
              QStringLiteral("Fusion Live Studio 0.3.0 (8449a80, Debug)"));
    // Sources without git.
    EXPECT_EQ(describeBuild({QStringLiteral("0.3.0"), 0, QString(), false, QStringLiteral("Release")}),
              QStringLiteral("Fusion Live Studio 0.3.0 (Release)"));
    EXPECT_EQ(describeBuild({QStringLiteral("0.3.0"), 0, QString(), false, QString()}),
              QStringLiteral("Fusion Live Studio 0.3.0"));
}

TEST(BuildInfo, RuntimeNamesQtSystemAndArchitecture)
{
    const QString runtime = describeRuntime();
    EXPECT_TRUE(runtime.startsWith(QStringLiteral("Qt ") + QString::fromLatin1(qVersion()) + QStringLiteral(" (built with ")))
        << runtime.toStdString();
    EXPECT_TRUE(runtime.contains(QSysInfo::prettyProductName())) << runtime.toStdString();
    EXPECT_TRUE(runtime.endsWith(QSysInfo::currentCpuArchitecture())) << runtime.toStdString();
}
