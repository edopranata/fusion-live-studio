#include "gstreamer/asio_devices.h"
#include "gstreamer/gst_runtime.h"

#include <gst/gst.h>

#include <gtest/gtest.h>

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
