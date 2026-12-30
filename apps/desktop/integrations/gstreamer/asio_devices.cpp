#include "gstreamer/asio_devices.h"

#include "core/logging.h"

#include <gst/gst.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <QStringList>

#include <vector>
#endif

namespace fusion::media {

bool isHiddenAsioDriver(const QString& driverName)
{
    return driverName.trimmed().startsWith(QStringLiteral("Realtek"), Qt::CaseInsensitive);
}

#ifdef _WIN32

namespace {

constexpr auto kProviderName = "fusionasiodeviceprovider";
constexpr auto kClsidProperty = "device.clsid";
// The first two channels of the sound card ("In 1/2", "Out 1/2"), as a stereo pair.
constexpr auto kFirstPair = "0,1";

struct AsioDriver {
    QString name; // the registry key's name, as audio programs show it
    QString clsid;
};

// A string value of an open registry key, or empty.
QString registryString(HKEY key, const wchar_t* value)
{
    wchar_t buffer[256] = {};
    DWORD size = sizeof(buffer) - sizeof(wchar_t);
    DWORD type = 0;
    if (RegQueryValueExW(key, value, nullptr, &type, reinterpret_cast<LPBYTE>(buffer), &size) != ERROR_SUCCESS ||
        type != REG_SZ) {
        return {};
    }
    return QString::fromWCharArray(buffer).trimmed();
}

// The ASIO drivers registered on this computer (HKLM\SOFTWARE\ASIO\<name>: CLSID), as the
// ASIO SDK's host code finds them. Nothing is loaded.
std::vector<AsioDriver> registeredDrivers()
{
    std::vector<AsioDriver> drivers;
    HKEY root = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO", 0, KEY_READ, &root) != ERROR_SUCCESS) {
        return drivers;
    }
    for (DWORD index = 0;; ++index) {
        wchar_t name[256] = {};
        DWORD length = 255;
        if (RegEnumKeyExW(root, index, name, &length, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
            break;
        }
        HKEY driverKey = nullptr;
        if (RegOpenKeyExW(root, name, 0, KEY_READ, &driverKey) != ERROR_SUCCESS) {
            continue;
        }
        AsioDriver driver{QString::fromWCharArray(name).trimmed(), registryString(driverKey, L"CLSID")};
        RegCloseKey(driverKey);
        if (!driver.name.isEmpty() && !driver.clsid.isEmpty()) {
            drivers.push_back(driver);
        }
    }
    RegCloseKey(root);
    return drivers;
}

GstElement* createAsioElement(GstDevice* device, const gchar* name)
{
    const bool source = gst_device_has_classes(device, "Audio/Source");
    GstElement* element = gst_element_factory_make(source ? "asiosrc" : "asiosink", name);
    if (!element) {
        return nullptr;
    }
    if (GstStructure* properties = gst_device_get_properties(device)) {
        if (const gchar* clsid = gst_structure_get_string(properties, kClsidProperty)) {
            g_object_set(element, "device-clsid", clsid, nullptr);
        }
        gst_structure_free(properties);
    }
    g_object_set(element, source ? "input-channels" : "output-channels", kFirstPair, nullptr);
    return element;
}

GType asioDeviceType()
{
    static GType type = 0;
    if (!type) {
        type = g_type_register_static_simple(
            GST_TYPE_DEVICE, "FusionAsioDevice", sizeof(GstDeviceClass),
            [](gpointer klass, gpointer) { GST_DEVICE_CLASS(klass)->create_element = createAsioElement; },
            sizeof(GstDevice), nullptr, GTypeFlags(0));
    }
    return type;
}

GstDevice* makeDevice(const AsioDriver& driver, bool source)
{
    GstCaps* caps = gst_caps_from_string("audio/x-raw, channels=(int)2, layout=(string)interleaved");
    const QByteArray clsid = driver.clsid.toUtf8();
    GstStructure* properties = gst_structure_new("asio-proplist", "device.api", G_TYPE_STRING, "asio",
                                                 kClsidProperty, G_TYPE_STRING, clsid.constData(), nullptr);
    const QByteArray name = driver.name.toUtf8();
    auto* device = GST_DEVICE(g_object_new(asioDeviceType(), "display-name", name.constData(), "device-class",
                                           source ? "Audio/Source" : "Audio/Sink", "caps", caps, "properties",
                                           properties, nullptr));
    gst_caps_unref(caps);
    gst_structure_free(properties);
    return device;
}

GList* probeAsioDrivers(GstDeviceProvider*)
{
    GList* devices = nullptr;
    QStringList listed;
    QStringList hidden;
    for (const AsioDriver& driver : registeredDrivers()) {
        if (isHiddenAsioDriver(driver.name)) {
            hidden.append(driver.name);
            continue;
        }
        listed.append(driver.name);
        devices = g_list_append(devices, makeDevice(driver, true));
        devices = g_list_append(devices, makeDevice(driver, false));
    }
    if (!listed.isEmpty() || !hidden.isEmpty()) {
        qCInfo(lcMedia).noquote() << "ASIO drivers listed (loaded only when used):"
                                  << (listed.isEmpty() ? QStringLiteral("none") : listed.join(QStringLiteral(", ")))
                                  << (hidden.isEmpty() ? QString()
                                                       : QStringLiteral("; left out: ") + hidden.join(QStringLiteral(", ")));
    }
    return devices;
}

GType asioProviderType()
{
    static GType type = 0;
    if (!type) {
        type = g_type_register_static_simple(
            GST_TYPE_DEVICE_PROVIDER, "FusionAsioDeviceProvider", sizeof(GstDeviceProviderClass),
            [](gpointer klass, gpointer) {
                auto* provider = GST_DEVICE_PROVIDER_CLASS(klass);
                provider->probe = probeAsioDrivers;
                gst_device_provider_class_set_static_metadata(provider, "ASIO drivers", "Source/Sink/Audio",
                                                              "ASIO drivers of this computer, not loaded to list them",
                                                              "Fusion Live Studio");
            },
            sizeof(GstDeviceProvider), nullptr, GTypeFlags(0));
    }
    return type;
}

gboolean registerAsioProvider(GstPlugin* plugin)
{
    return gst_device_provider_register(plugin, kProviderName, GST_RANK_SECONDARY, asioProviderType());
}

} // namespace

void replaceAsioDeviceProvider()
{
    GstPluginFeature* gstreamers = gst_registry_lookup_feature(gst_registry_get(), "asiodeviceprovider");
    GstElementFactory* source = gst_element_factory_find("asiosrc");
    if (!gstreamers && !source) {
        return; // no ASIO plugin: nothing to list
    }
    if (gstreamers) {
        // GstDeviceMonitor only uses providers with a rank above GST_RANK_NONE.
        gst_plugin_feature_set_rank(gstreamers, GST_RANK_NONE);
        gst_object_unref(gstreamers);
    }
    if (source) {
        gst_object_unref(source);
        gst_plugin_register_static(GST_VERSION_MAJOR, GST_VERSION_MINOR, "fusionasio",
                                   "ASIO drivers listed without loading them", registerAsioProvider, "1.0",
                                   "GPL", "fusion", "Fusion Live Studio", "https://github.com/");
    }
}

#else

void replaceAsioDeviceProvider() {}

#endif

} // namespace fusion::media
