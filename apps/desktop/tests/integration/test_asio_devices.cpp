#include "gstreamer/asio_devices.h"
#include "gstreamer/device_monitor.h"
#include "gstreamer/gst_runtime.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QTest>

#include <gst/gst.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <string_view>

using namespace fusion;

TEST(AsioDevices, RealtekAsioIsLeftOut)
{
    EXPECT_TRUE(media::isHiddenAsioDriver(QStringLiteral("Realtek ASIO")));
    EXPECT_TRUE(media::isHiddenAsioDriver(QStringLiteral("realtek asio ")));
    EXPECT_FALSE(media::isHiddenAsioDriver(QStringLiteral("Maono ASIO")));
    EXPECT_FALSE(media::isHiddenAsioDriver(QStringLiteral("Focusrite USB ASIO")));
}

// GStreamer's ASIO provider loads every ASIO driver to list it, which took a USB sound card
// from Fusion's own inputs and outputs each time (2026-12-29). The device lists use Fusion's
// provider, which reads the registry; a driver is loaded only by an element that opens it.
// A driver whose COM class is not registered (only its name is left in HKLM\SOFTWARE\ASIO)
// cannot be opened, so it is not listed.
TEST(AsioDevices, OnlyInstalledDriversCount)
{
    EXPECT_FALSE(media::asioDriverInstalled(QString()));
    EXPECT_FALSE(media::asioDriverInstalled(QStringLiteral("not a clsid")));
    // A valid CLSID that no one registers.
    EXPECT_FALSE(media::asioDriverInstalled(QStringLiteral("{6F1C2D3E-4B5A-4C7D-8E9F-0A1B2C3D4E5F}")));
#ifdef _WIN32
    // The Shell's link class, registered with an InprocServer32 on every Windows.
    EXPECT_TRUE(media::asioDriverInstalled(QStringLiteral("{00021401-0000-0000-C000-000000000046}")));
#endif
    for (const media::AsioDriverEntry& driver : media::listedAsioDrivers()) {
        EXPECT_TRUE(media::asioDriverInstalled(driver.clsid)) << driver.name.toStdString();
    }
}

TEST(AsioDevices, DeviceListsDoNotLoadTheDrivers)
{
    ASSERT_TRUE(media::initializeGStreamer());
    GstElementFactory* asioSource = gst_element_factory_find("asiosrc");
    if (!asioSource) {
        GTEST_SKIP() << "no ASIO plugin in this GStreamer";
    }
    gst_object_unref(asioSource);

    GstDeviceMonitor* monitor = gst_device_monitor_new();
    gst_device_monitor_add_filter(monitor, "Audio/Source", nullptr);
    gst_device_monitor_add_filter(monitor, "Audio/Sink", nullptr);
    bool gstreamers = false;
    bool fusions = false;
    gchar** providers = gst_device_monitor_get_providers(monitor);
    for (gchar** name = providers; name && *name; ++name) {
        gstreamers = gstreamers || std::string_view(*name) == "asiodeviceprovider";
        fusions = fusions || std::string_view(*name) == "fusionasiodeviceprovider";
    }
    g_strfreev(providers);
    EXPECT_FALSE(gstreamers) << "GStreamer's ASIO provider loads every driver";
    EXPECT_TRUE(fusions);

    // The drivers of this computer, if any: never Realtek's, and an element for the first
    // two channels of the driver (made, not opened: the driver is not loaded here).
    ASSERT_TRUE(gst_device_monitor_start(monitor));
    GList* devices = gst_device_monitor_get_devices(monitor);
    for (GList* item = devices; item; item = item->next) {
        auto* device = GST_DEVICE(item->data);
        GstStructure* properties = gst_device_get_properties(device);
        const gchar* api = properties ? gst_structure_get_string(properties, "device.api") : nullptr;
        if (api && std::string_view(api) == "asio") {
            gchar* name = gst_device_get_display_name(device);
            EXPECT_FALSE(media::isHiddenAsioDriver(QString::fromUtf8(name))) << name;
            const bool source = gst_device_has_classes(device, "Audio/Source");
            GstElement* element = gst_device_create_element(device, nullptr);
            ASSERT_NE(element, nullptr) << name;
            gchar* clsid = nullptr;
            gchar* channels = nullptr;
            g_object_get(element, "device-clsid", &clsid, source ? "input-channels" : "output-channels", &channels,
                         nullptr);
            EXPECT_TRUE(clsid && *clsid) << name;
            EXPECT_STREQ(channels, "0,1") << name;
            g_free(clsid);
            g_free(channels);
            gst_object_unref(gst_object_ref_sink(element));
            g_free(name);
        }
        if (properties) {
            gst_structure_free(properties);
        }
    }
    g_list_free_full(devices, gst_object_unref);
    gst_device_monitor_stop(monitor);
    gst_object_unref(monitor);
}

// Read ASIO channels: both lists show the driver's pairs at once, the inputs too (user's
// check 2026-12-31: only the outputs did, the inputs until the next start). The names are
// given here; no driver is loaded.
TEST(AsioDevices, KnownChannelsReachBothDeviceLists)
{
    ASSERT_TRUE(media::initializeGStreamer());
    const std::vector<media::AsioDriverEntry> drivers = media::listedAsioDrivers();
    if (drivers.empty()) {
        GTEST_SKIP() << "no ASIO driver on this computer";
    }
    const media::AsioDriverEntry& driver = drivers.front();
    media::DeviceMonitor inputs(media::DeviceMonitor::Kind::AudioInput);
    media::DeviceMonitor outputs(media::DeviceMonitor::Kind::AudioOutput);
    ASSERT_TRUE(inputs.start());
    ASSERT_TRUE(outputs.start());
    QTest::qWait(1500); // the first lists

    const auto named = [](const media::DeviceMonitor& monitor, const QString& name) {
        const QList<media::MediaDevice> devices = monitor.devices();
        return std::any_of(devices.begin(), devices.end(),
                           [&](const media::MediaDevice& device) { return device.displayName == name; });
    };
    QJsonObject known;
    known.insert(driver.clsid,
                 QJsonObject{{QStringLiteral("driver"), driver.name},
                             {QStringLiteral("inputs"), QJsonArray{QStringLiteral("In 1"), QStringLiteral("In 2")}},
                             {QStringLiteral("outputs"), QJsonArray{QStringLiteral("Out 1"), QStringLiteral("Out 2"),
                                                                    QStringLiteral("Out 3"), QStringLiteral("Out 4")}}});
    media::setKnownAsioChannels(known);
    inputs.rescan();
    outputs.rescan();
    QTest::qWait(500);
    EXPECT_TRUE(named(inputs, driver.name + QStringLiteral(" \u00B7 In 1/2")));
    EXPECT_TRUE(named(outputs, driver.name + QStringLiteral(" \u00B7 Out 1/2")));
    EXPECT_TRUE(named(outputs, driver.name + QStringLiteral(" \u00B7 Out 3/4")));

    media::setKnownAsioChannels({}); // as before: the driver's first two channels
    inputs.rescan();
    outputs.rescan();
    QTest::qWait(500);
    EXPECT_TRUE(named(inputs, driver.name));
    EXPECT_TRUE(named(outputs, driver.name));
}

// Exclusive mode (audio::OutputSettings::exclusive) is offered for Windows' own outputs only:
// not for ASIO drivers' outputs, not for inputs, never on other systems.
TEST(AsioDevices, OnlyWindowsOwnOutputsCanBeExclusive)
{
    ASSERT_TRUE(media::initializeGStreamer());
    media::DeviceMonitor inputs(media::DeviceMonitor::Kind::AudioInput);
    media::DeviceMonitor outputs(media::DeviceMonitor::Kind::AudioOutput);
    ASSERT_TRUE(inputs.start());
    ASSERT_TRUE(outputs.start());
    QTest::qWait(1500); // the first lists

    for (const media::MediaDevice& device : inputs.devices()) {
        EXPECT_FALSE(device.exclusiveCapable) << device.displayName.toStdString();
    }
#ifdef _WIN32
    const std::vector<media::AsioDriverEntry> drivers = media::listedAsioDrivers();
#endif
    for (const media::MediaDevice& device : outputs.devices()) {
#ifdef _WIN32
        const bool asio = std::any_of(drivers.begin(), drivers.end(), [&](const media::AsioDriverEntry& driver) {
            return device.displayName.startsWith(driver.name);
        });
        if (asio) {
            EXPECT_FALSE(device.exclusiveCapable) << device.displayName.toStdString();
        }
#else
        EXPECT_FALSE(device.exclusiveCapable) << device.displayName.toStdString();
#endif
    }
}
