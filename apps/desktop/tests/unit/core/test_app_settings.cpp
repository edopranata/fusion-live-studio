#include "core/app_settings.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace fusion::core;

namespace {

class AppSettingsTest : public ::testing::Test {
protected:
    QString settingsPath() const { return m_dir.filePath(QStringLiteral("config/settings.json")); }
    QString projectPath(int index) const
    {
        return m_dir.filePath(QStringLiteral("show-%1.flsproj").arg(index));
    }

    QTemporaryDir m_dir;
};

} // namespace

TEST_F(AppSettingsTest, MissingFileYieldsDefaults)
{
    AppSettings settings(settingsPath());
    ASSERT_TRUE(settings.load());
    EXPECT_EQ(settings.data(), AppSettingsData{});
}

TEST_F(AppSettingsTest, UnknownWindowModeFallsBackToFullscreen)
{
    AppSettings settings(settingsPath());
    EXPECT_EQ(settings.data().windowMode, QStringLiteral("fullscreen"));
    settings.setWindowMode(QStringLiteral("windowed"));
    EXPECT_EQ(settings.data().windowMode, QStringLiteral("windowed"));
    settings.setWindowMode(QStringLiteral("sideways"));
    EXPECT_EQ(settings.data().windowMode, QStringLiteral("fullscreen"));
}

TEST_F(AppSettingsTest, PersistsAcrossInstances)
{
    {
        AppSettings settings(settingsPath());
        settings.addRecentProject(projectPath(1));
        settings.setLastProjectDirectory(m_dir.path());
        settings.setDefaultVideoFormat(3840, 2160, 60);
        settings.setMonitor(false, QStringLiteral("headphones-1"), 0.5);
        settings.setDisplayOutput(QStringLiteral("DELL U2720Q"), QStringLiteral("multiview"),
                                  QStringLiteral("grid"));
        settings.setOutputOnTop(false);
        settings.setWindowMode(QStringLiteral("maximized"));
        settings.setOpenLastProject(true);
        EXPECT_EQ(settings.data().uiScale, 100);
        settings.setUiScale(125);
        EXPECT_TRUE(settings.data().outputFolder.isEmpty());
        EXPECT_EQ(settings.effectiveOutputFolder(), AppSettings::defaultOutputFolder());
        EXPECT_TRUE(AppSettings::defaultOutputFolder().endsWith(QStringLiteral("/Fusion Live Studio")));
        settings.setOutputFolder(QStringLiteral(" /Volumes/Show/Out/ "));
        EXPECT_FALSE(settings.data().countdownTarget.isValid());
        settings.setCountdownTarget(QDateTime(QDate(2026, 12, 14), QTime(19, 30), QTimeZone::UTC));
        EXPECT_TRUE(settings.data().autosave);
        EXPECT_EQ(settings.data().autosaveSeconds, 30);
        settings.setAutosave(false);
        settings.setAutosaveSeconds(120);
        EXPECT_EQ(settings.data().switcherKeys, QStringLiteral("plain"));
        settings.setSwitcherKeys(QStringLiteral("shift"));
        EXPECT_EQ(settings.data().tileFps, 15);
        settings.setTileFps(5);
        EXPECT_TRUE(settings.data().preflightOnStream);
        settings.setPreflightOnStream(false);
        EXPECT_EQ(settings.data().loudnessTarget, -14);
        settings.setLoudnessTarget(-23);
        EXPECT_EQ(settings.data().audioLatency, QStringLiteral("normal"));
        settings.setAudioLatency(QStringLiteral("low"));
        EXPECT_EQ(settings.data().slideConverter, QStringLiteral("builtin"));
        settings.setSlideConverter(QStringLiteral("powerpoint"));
        EXPECT_TRUE(settings.data().downloadFonts);
        settings.setDownloadFonts(false);
        EXPECT_EQ(settings.data().ptzPadStyle, QStringLiteral("buttons"));
        settings.setPtzPadStyle(QStringLiteral("joystick"));
        settings.setKeepDisplayAwake(false);
        settings.setMonitorSource(QStringLiteral("bus_b"));
        settings.setNdiOutputName(QStringLiteral("  Studio   A "));
        ASSERT_TRUE(settings.save());
    }

    AppSettings reloaded(settingsPath());
    ASSERT_TRUE(reloaded.load());
    EXPECT_EQ(reloaded.data().recentProjects, QStringList{projectPath(1)});
    EXPECT_EQ(reloaded.data().lastProjectDirectory, m_dir.path());
    EXPECT_EQ(reloaded.data().defaultVideoWidth, 3840);
    EXPECT_EQ(reloaded.data().defaultVideoHeight, 2160);
    EXPECT_EQ(reloaded.data().defaultFrameRate, 60);
    EXPECT_FALSE(reloaded.data().monitorEnabled);
    EXPECT_EQ(reloaded.data().monitorDeviceId, QStringLiteral("headphones-1"));
    EXPECT_DOUBLE_EQ(reloaded.data().monitorVolume, 0.5);
    EXPECT_EQ(reloaded.data().displayScreen, QStringLiteral("DELL U2720Q"));
    EXPECT_EQ(reloaded.data().displayContent, QStringLiteral("multiview"));
    EXPECT_EQ(reloaded.data().multiviewLayout, QStringLiteral("grid"));
    EXPECT_FALSE(reloaded.data().keepDisplayAwake);
    EXPECT_EQ(reloaded.data().windowMode, QStringLiteral("maximized"));
    EXPECT_TRUE(reloaded.data().openLastProject);
    EXPECT_EQ(reloaded.data().uiScale, 125);
    EXPECT_EQ(reloaded.effectiveOutputFolder(), QStringLiteral("/Volumes/Show/Out"));
    reloaded.setOutputFolder(AppSettings::defaultOutputFolder());
    EXPECT_TRUE(reloaded.data().outputFolder.isEmpty()) << "the default is not stored";
    reloaded.setUiScale(130);
    EXPECT_EQ(reloaded.data().uiScale, 100);
    EXPECT_EQ(reloaded.data().countdownTarget,
              QDateTime(QDate(2026, 12, 14), QTime(19, 30), QTimeZone::UTC));
    EXPECT_FALSE(reloaded.data().autosave);
    EXPECT_EQ(reloaded.data().autosaveSeconds, 120);
    reloaded.setAutosaveSeconds(45);
    EXPECT_EQ(reloaded.data().autosaveSeconds, 30);
    EXPECT_EQ(reloaded.data().switcherKeys, QStringLiteral("shift"));
    reloaded.setSwitcherKeys(QStringLiteral("ctrl"));
    EXPECT_EQ(reloaded.data().switcherKeys, QStringLiteral("plain"));
    reloaded.setSwitcherKeys(QStringLiteral("off"));
    EXPECT_EQ(reloaded.data().switcherKeys, QStringLiteral("off"));
    EXPECT_EQ(reloaded.data().tileFps, 5);
    EXPECT_FALSE(reloaded.data().preflightOnStream);
    EXPECT_EQ(reloaded.data().loudnessTarget, -23);
    reloaded.setLoudnessTarget(-20);
    EXPECT_EQ(reloaded.data().loudnessTarget, -14);
    reloaded.setLoudnessTarget(-16);
    EXPECT_EQ(reloaded.data().loudnessTarget, -16);
    EXPECT_EQ(reloaded.data().audioLatency, QStringLiteral("low"));
    reloaded.setAudioLatency(QStringLiteral("lowest"));
    EXPECT_EQ(reloaded.data().audioLatency, QStringLiteral("lowest"));
    reloaded.setAudioLatency(QStringLiteral("fastest"));
    EXPECT_EQ(reloaded.data().audioLatency, QStringLiteral("normal"));
    reloaded.setTileFps(8);
    EXPECT_EQ(reloaded.data().tileFps, 15);
    EXPECT_EQ(reloaded.data().slideConverter, QStringLiteral("powerpoint"));
    EXPECT_FALSE(reloaded.data().downloadFonts);
    EXPECT_EQ(reloaded.data().ptzPadStyle, QStringLiteral("joystick"));
    reloaded.setPtzPadStyle(QStringLiteral("dial"));
    EXPECT_EQ(reloaded.data().ptzPadStyle, QStringLiteral("buttons"));
    reloaded.setSlideConverter(QStringLiteral("something"));
    EXPECT_EQ(reloaded.data().slideConverter, QStringLiteral("builtin"));
    EXPECT_FALSE(reloaded.data().outputOnTop);
    EXPECT_EQ(reloaded.data().monitorSource, QStringLiteral("bus_b"));
    EXPECT_EQ(reloaded.data().ndiOutputName, QStringLiteral("Studio A"));
}

TEST_F(AppSettingsTest, EmptyNdiNameFallsBackToTheDefault)
{
    AppSettings settings(settingsPath());
    EXPECT_EQ(settings.data().ndiOutputName, QStringLiteral("Fusion Live Studio"));
    settings.setNdiOutputName(QStringLiteral("Cam Feed"));
    settings.setNdiOutputName(QStringLiteral("   "));
    EXPECT_EQ(settings.data().ndiOutputName, QStringLiteral("Fusion Live Studio"));
}

TEST_F(AppSettingsTest, UnknownMonitorSourceFallsBackToMaster)
{
    AppSettings settings(settingsPath());
    settings.setMonitorSource(QStringLiteral("bus_z"));
    EXPECT_EQ(settings.data().monitorSource, QStringLiteral("master"));
}

TEST_F(AppSettingsTest, UnknownDisplayOutputValuesFallBackToDefaults)
{
    AppSettings settings(settingsPath());
    settings.setDisplayOutput(QStringLiteral("HDMI"), QStringLiteral("everything"), QStringLiteral("spiral"));
    EXPECT_EQ(settings.data().displayContent, QStringLiteral("program"));
    EXPECT_EQ(settings.data().multiviewLayout, QStringLiteral("standard"));
}

TEST_F(AppSettingsTest, MonitoringIsOnByDefaultAndVolumeIsClamped)
{
    AppSettings settings(settingsPath());
    EXPECT_TRUE(settings.data().monitorEnabled);
    EXPECT_TRUE(settings.data().monitorDeviceId.isEmpty()) << "system default output";
    settings.setMonitor(true, {}, 4.0);
    EXPECT_DOUBLE_EQ(settings.data().monitorVolume, 1.0);
    settings.setMonitor(false, {}, -1.0);
    EXPECT_DOUBLE_EQ(settings.data().monitorVolume, 0.0);
}

// The master on an output of this computer (the venue's sound system): off until switched
// on, kept per computer like the monitor.
TEST_F(AppSettingsTest, MasterOutputIsOffByDefaultAndKept)
{
    {
        AppSettings settings(settingsPath());
        EXPECT_FALSE(settings.data().masterOutEnabled);
        EXPECT_TRUE(settings.data().masterOutDeviceId.isEmpty()) << "system default output";
        settings.setMasterOutput(true, QStringLiteral("scarlett-2i2"), 7.0);
        EXPECT_DOUBLE_EQ(settings.data().masterOutVolume, 1.0);
        settings.setMasterOutput(true, QStringLiteral("scarlett-2i2"), 0.6);
        ASSERT_TRUE(settings.save());
    }
    AppSettings reloaded(settingsPath());
    ASSERT_TRUE(reloaded.load());
    EXPECT_TRUE(reloaded.data().masterOutEnabled);
    EXPECT_EQ(reloaded.data().masterOutDeviceId, QStringLiteral("scarlett-2i2"));
    EXPECT_DOUBLE_EQ(reloaded.data().masterOutVolume, 0.6);
}

// Windows' exclusive mode of the outputs' devices: off until chosen, kept per output.
TEST_F(AppSettingsTest, ExclusiveOutputsAreOffByDefaultAndKept)
{
    {
        AppSettings settings(settingsPath());
        EXPECT_FALSE(settings.data().masterOutExclusive);
        EXPECT_FALSE(settings.data().monitorExclusive);
        EXPECT_TRUE(settings.data().exclusiveRefusedDevices.isEmpty());
        settings.setMasterOutExclusive(true);
        settings.setExclusiveRefusedDevices({QStringLiteral("speakers")});
        ASSERT_TRUE(settings.save());
    }
    AppSettings reloaded(settingsPath());
    ASSERT_TRUE(reloaded.load());
    EXPECT_TRUE(reloaded.data().masterOutExclusive);
    EXPECT_FALSE(reloaded.data().monitorExclusive);
    EXPECT_EQ(reloaded.data().exclusiveRefusedDevices, QStringList{QStringLiteral("speakers")});
}

TEST_F(AppSettingsTest, MidiPortAndMappingsAreKept)
{
    const QJsonArray mappings{QJsonObject{{QStringLiteral("action"), QStringLiteral("cut")},
                                          {QStringLiteral("type"), QStringLiteral("note")},
                                          {QStringLiteral("channel"), 1},
                                          {QStringLiteral("number"), 36}}};
    {
        AppSettings settings(settingsPath());
        EXPECT_TRUE(settings.data().midiPort.isEmpty()) << "no controller by default";
        EXPECT_TRUE(settings.data().midiMappings.isEmpty());
        settings.setMidiPort(QStringLiteral("IAC Driver Bus 1"));
        settings.setMidiMappings(mappings);
        ASSERT_TRUE(settings.save());
    }
    AppSettings reloaded(settingsPath());
    ASSERT_TRUE(reloaded.load());
    EXPECT_EQ(reloaded.data().midiPort, QStringLiteral("IAC Driver Bus 1"));
    EXPECT_EQ(reloaded.data().midiMappings, mappings);
}

TEST_F(AppSettingsTest, AsioChannelNamesAreKept)
{
    const QString clsid = QStringLiteral("{00000000-0000-0000-0000-000000000001}");
    {
        AppSettings settings(settingsPath());
        EXPECT_TRUE(settings.data().asioChannels.isEmpty()) << "nothing read by default";
        settings.setAsioChannels(clsid, QStringLiteral("Old name"), {QStringLiteral("In")}, {});
        settings.setAsioChannels(clsid, QStringLiteral("Test ASIO"), {QStringLiteral("In 1"), QStringLiteral("In 2")},
                                 {QStringLiteral("Out 1"), QStringLiteral("Out 2")});
        ASSERT_TRUE(settings.save());
    }
    AppSettings reloaded(settingsPath());
    ASSERT_TRUE(reloaded.load());
    ASSERT_EQ(reloaded.data().asioChannels.size(), 1) << "read again, a driver's names replace the old ones";
    const QJsonObject driver = reloaded.data().asioChannels.value(clsid).toObject();
    EXPECT_EQ(driver.value(QStringLiteral("driver")).toString(), QStringLiteral("Test ASIO"));
    EXPECT_EQ(driver.value(QStringLiteral("inputs")).toArray(),
              (QJsonArray{QStringLiteral("In 1"), QStringLiteral("In 2")}));
    EXPECT_EQ(driver.value(QStringLiteral("outputs")).toArray(),
              (QJsonArray{QStringLiteral("Out 1"), QStringLiteral("Out 2")}));
}

TEST_F(AppSettingsTest, GuestPortIsKeptWithinRange)
{
    {
        AppSettings settings(settingsPath());
        EXPECT_EQ(settings.data().guestPort, 7443);
        settings.setGuestPort(80); // a privileged port: the default stays
        EXPECT_EQ(settings.data().guestPort, 7443);
        settings.setGuestPort(9443);
        ASSERT_TRUE(settings.save());
    }
    AppSettings reloaded(settingsPath());
    ASSERT_TRUE(reloaded.load());
    EXPECT_EQ(reloaded.data().guestPort, 9443);
}

TEST_F(AppSettingsTest, RecentProjectsAreMostRecentFirstAndUnique)
{
    AppSettings settings(settingsPath());
    settings.addRecentProject(projectPath(1));
    settings.addRecentProject(projectPath(2));
    settings.addRecentProject(projectPath(1));
    EXPECT_EQ(settings.data().recentProjects, (QStringList{projectPath(1), projectPath(2)}));

    settings.removeRecentProject(projectPath(1));
    EXPECT_EQ(settings.data().recentProjects, QStringList{projectPath(2)});
}

TEST_F(AppSettingsTest, RecentProjectsAreCapped)
{
    AppSettings settings(settingsPath());
    for (int i = 0; i < AppSettings::kMaxRecentProjects + 5; ++i) {
        settings.addRecentProject(projectPath(i));
    }
    ASSERT_EQ(settings.data().recentProjects.size(), AppSettings::kMaxRecentProjects);
    EXPECT_EQ(settings.data().recentProjects.first(),
              projectPath(AppSettings::kMaxRecentProjects + 4));
}

TEST_F(AppSettingsTest, CorruptFileReportsErrorAndUsesDefaults)
{
    ASSERT_TRUE(QDir().mkpath(QFileInfo(settingsPath()).absolutePath()));
    QFile file(settingsPath());
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("{ not json");
    file.close();

    AppSettings settings(settingsPath());
    const auto result = settings.load();
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::InvalidData);
    EXPECT_EQ(settings.data(), AppSettingsData{});
}
