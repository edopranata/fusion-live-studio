#include "gstreamer/asio_devices.h"

#include "audio/asio_channel_pairs.h"
#include "audio/asio_driver_presence.h"
#include "core/logging.h"

#include <gst/gst.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <objbase.h>
#include <windows.h>
// After windows.h.
#include <setupapi.h>

#include <QHash>
#include <QJsonArray>

#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <iterator>
#include <mutex>
#include <optional>
#include <thread>
#endif

namespace fusion::media {

bool isHiddenAsioDriver(const QString& driverName)
{
    return driverName.trimmed().startsWith(QStringLiteral("Realtek"), Qt::CaseInsensitive);
}

#ifdef _WIN32

namespace {

constexpr auto kModule = "media.asio";
constexpr auto kProviderName = "fusionasiodeviceprovider";
constexpr auto kClsidProperty = "device.clsid";
// The channels of a device ("2,3"); the first two ("0,1") when it has none.
constexpr auto kChannelsProperty = "fusion.asio-channels";
// The device's id (DeviceMonitor takes it from "device.path").
constexpr auto kIdProperty = "device.path";
// The first two channels of the sound card ("In 1/2", "Out 1/2"), as a stereo pair.
constexpr auto kFirstPair = "0,1";

using AsioDriver = AsioDriverEntry; // name: the registry key's name, as audio programs show it

// The channel names known (setKnownAsioChannels), by CLSID.
std::mutex g_knownMutex;
QJsonObject g_known;

// Fusion's ASIO elements alive, by CLSID (asioDriverInUse).
std::mutex g_inUseMutex;
QHash<QString, int> g_inUse;

void elementGone(gpointer data, GObject*)
{
    auto* clsid = static_cast<QString*>(data);
    {
        std::lock_guard lock(g_inUseMutex);
        if (--g_inUse[*clsid] <= 0) {
            g_inUse.remove(*clsid);
        }
    }
    delete clsid;
}

// The COM interface of an ASIO driver (Steinberg's IASIO; a driver's CLSID is also the id of
// its interface), as far as Fusion calls it: the methods in their order, up to
// getChannelInfo. Calls a driver offers on Windows x64.
struct AsioChannelInfo {
    std::int32_t channel = 0;
    std::int32_t isInput = 0;
    std::int32_t isActive = 0;
    std::int32_t channelGroup = 0;
    std::int32_t type = 0;
    char name[32] = {};
};

struct AsioDriverInterface : public IUnknown {
    virtual std::int32_t init(void* systemHandle) = 0;
    virtual void getDriverName(char* name) = 0;
    virtual std::int32_t getDriverVersion() = 0;
    virtual void getErrorMessage(char* text) = 0;
    virtual std::int32_t start() = 0;
    virtual std::int32_t stop() = 0;
    virtual std::int32_t getChannels(std::int32_t* inputs, std::int32_t* outputs) = 0;
    virtual std::int32_t getLatencies(std::int32_t* input, std::int32_t* output) = 0;
    virtual std::int32_t getBufferSize(std::int32_t* minimum, std::int32_t* maximum, std::int32_t* preferred,
                                       std::int32_t* granularity) = 0;
    virtual std::int32_t canSampleRate(double rate) = 0;
    virtual std::int32_t getSampleRate(double* rate) = 0;
    virtual std::int32_t setSampleRate(double rate) = 0;
    virtual std::int32_t getClockSources(void* clocks, std::int32_t* count) = 0;
    virtual std::int32_t setClockSource(std::int32_t reference) = 0;
    virtual std::int32_t getSamplePosition(void* position, void* timeStamp) = 0;
    virtual std::int32_t getChannelInfo(AsioChannelInfo* info) = 0;
};
constexpr std::int32_t kAsioOk = 0;

// On the calling thread, which must be in a single-threaded apartment.
core::Result<AsioChannelNames> readChannelsHere(const QString& clsidText)
{
    CLSID clsid{};
    const std::wstring text = clsidText.toStdWString();
    if (FAILED(CLSIDFromString(text.c_str(), &clsid))) {
        return core::makeError(core::ErrorCode::InvalidArgument, kModule,
                               QStringLiteral("The ASIO driver's id '%1' is not valid.").arg(clsidText));
    }
    AsioDriverInterface* driver = nullptr;
    const HRESULT created = CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, clsid,
                                             reinterpret_cast<void**>(&driver));
    if (FAILED(created) || !driver) {
        return core::makeError(core::ErrorCode::NotFound, kModule,
                               QStringLiteral("The ASIO driver could not be loaded (0x%1).")
                                   .arg(static_cast<quint32>(created), 8, 16, QLatin1Char('0')),
                               QStringLiteral("Install the sound card's driver again, or plug the sound card in."));
    }
    AsioChannelNames names;
    std::optional<core::Error> failure;
    if (!driver->init(GetDesktopWindow())) {
        char message[128] = {};
        driver->getErrorMessage(message);
        failure = core::makeError(core::ErrorCode::IoError, kModule,
                                  QStringLiteral("The ASIO driver did not start: %1")
                                      .arg(QString::fromLocal8Bit(message).trimmed()),
                                  QStringLiteral("Plug the sound card in, close other programs that use its "
                                                 "ASIO driver, then try again."));
    } else {
        std::int32_t inputs = 0;
        std::int32_t outputs = 0;
        if (driver->getChannels(&inputs, &outputs) != kAsioOk) {
            failure = core::makeError(core::ErrorCode::IoError, kModule,
                                      QStringLiteral("The ASIO driver did not give its channels."),
                                      QStringLiteral("Plug the sound card in, then try again."));
        } else {
            for (int input = 0; input < 2; ++input) {
                const std::int32_t count = input ? inputs : outputs;
                QStringList& list = input ? names.inputs : names.outputs;
                for (std::int32_t index = 0; index < count && index < 256; ++index) {
                    AsioChannelInfo info;
                    info.channel = index;
                    info.isInput = input;
                    info.name[0] = '\0';
                    if (driver->getChannelInfo(&info) == kAsioOk) {
                        info.name[sizeof(info.name) - 1] = '\0';
                        list.append(QString::fromLocal8Bit(info.name).trimmed());
                    } else {
                        list.append(QString());
                    }
                }
            }
        }
    }
    driver->Release();
    if (failure) {
        return *failure;
    }
    return names;
}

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
// ASIO SDK's host code finds them, installed or not (asioDriverInstalled). Nothing is loaded.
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

// The devices Windows knows on a hardware bus (USB, PCI, HD Audio, Bluetooth), each as its
// maker and names in one text: all of them, or those plugged in now. Devices a driver
// package makes up are left out: Focusrite's software installs "Focusrite USB Audio Root"
// (ROOT\FOCUSRITEUSBNEW) and its children, present with no sound card plugged in.
QStringList hardwareDevices(bool pluggedIn)
{
    QStringList texts;
    const DWORD flags = DIGCF_ALLCLASSES | (pluggedIn ? DIGCF_PRESENT : 0);
    HDEVINFO set = SetupDiGetClassDevsW(nullptr, nullptr, nullptr, flags);
    if (set == INVALID_HANDLE_VALUE) {
        return texts;
    }
    static constexpr const wchar_t* kHardwareBuses[] = {L"USB\\", L"PCI\\", L"HDAUDIO\\", L"BTHENUM\\", L"BTHLE"};
    SP_DEVINFO_DATA info{};
    info.cbSize = sizeof(info);
    for (DWORD index = 0; SetupDiEnumDeviceInfo(set, index, &info); ++index) {
        wchar_t id[512] = {};
        if (!SetupDiGetDeviceInstanceIdW(set, &info, id, 511, nullptr)) {
            continue;
        }
        const bool hardware = std::any_of(std::begin(kHardwareBuses), std::end(kHardwareBuses), [&](const wchar_t* bus) {
            return _wcsnicmp(id, bus, wcslen(bus)) == 0;
        });
        if (!hardware) {
            continue;
        }
        QString text;
        for (const DWORD property : {SPDRP_MFG, SPDRP_FRIENDLYNAME, SPDRP_DEVICEDESC}) {
            wchar_t value[256] = {};
            DWORD type = 0;
            if (SetupDiGetDeviceRegistryPropertyW(set, &info, property, &type, reinterpret_cast<PBYTE>(value),
                                                  sizeof(value) - sizeof(wchar_t), nullptr) &&
                type == REG_SZ) {
                text += QString::fromWCharArray(value) + QLatin1Char(' ');
            }
        }
        if (!text.isEmpty()) {
            texts.append(text.trimmed());
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    return texts;
}

// The drivers to list: registered, installed, not hidden, and without a sound card known
// to be unplugged (audio::asioDevicePresence), in use or not. The others by name, for the log.
struct DriverSelection {
    std::vector<AsioDriver> listed;
    QStringList hidden;
    QStringList missing;
    QStringList unplugged;
};

DriverSelection selectDrivers()
{
    DriverSelection selection;
    const QStringList pluggedIn = hardwareDevices(true);
    const QStringList known = hardwareDevices(false);
    for (const AsioDriver& driver : registeredDrivers()) {
        if (isHiddenAsioDriver(driver.name)) {
            selection.hidden.append(driver.name);
        } else if (!asioDriverInstalled(driver.clsid)) {
            selection.missing.append(driver.name);
        } else if (audio::asioDevicePresence(driver.name, pluggedIn, known) == audio::AsioDevicePresence::Unplugged) {
            // Also when an output uses it: the output lets the driver go when its device
            // leaves the list (GstAudioEngine). A Focusrite Scarlett unplugged and plugged in
            // again while its driver stayed open crashed Windows in Focusrite's kernel driver
            // about 25 s later (FocusriteUsbSwRoot, bugcheck 0x50; user's laptop 2027-01-02).
            selection.unplugged.append(driver.name);
        } else {
            selection.listed.push_back(driver);
        }
    }
    return selection;
}

// The names of the drivers listed last (refreshAsioDevices).
std::mutex g_listedMutex;
QStringList g_listed;

GstElement* createAsioElement(GstDevice* device, const gchar* name)
{
    const bool source = gst_device_has_classes(device, "Audio/Source");
    GstElement* element = gst_element_factory_make(source ? "asiosrc" : "asiosink", name);
    if (!element) {
        return nullptr;
    }
    const gchar* channels = kFirstPair;
    QByteArray channelText;
    if (GstStructure* properties = gst_device_get_properties(device)) {
        if (const gchar* clsid = gst_structure_get_string(properties, kClsidProperty)) {
            g_object_set(element, "device-clsid", clsid, nullptr);
            auto* id = new QString(QString::fromUtf8(clsid));
            {
                std::lock_guard lock(g_inUseMutex);
                ++g_inUse[*id];
            }
            g_object_weak_ref(G_OBJECT(element), elementGone, id);
        }
        if (const gchar* list = gst_structure_get_string(properties, kChannelsProperty)) {
            channelText = list;
            channels = channelText.constData();
        }
        gst_structure_free(properties);
    }
    const char* property = source ? "input-channels" : "output-channels";
    g_object_set(element, property, channels, nullptr);
    // The driver's channels the element uses, counted from 0 as the driver counts them, read
    // back from the element: which output of a sound card the sound goes to is not otherwise seen.
    gchar* used = nullptr;
    g_object_get(element, property, &used, nullptr);
    gchar* deviceName = gst_device_get_display_name(device);
    qCInfo(lcMedia).noquote() << "ASIO" << (source ? "input" : "output") << deviceName << "uses the driver's"
                              << (source ? "input" : "output") << "channels" << (used ? used : channels);
    g_free(deviceName);
    g_free(used);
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

// A device of the driver: its first two channels (`pair` null, as before the channels were
// known), or one pair of its channels.
GstDevice* makeDevice(const AsioDriver& driver, bool source, const audio::AsioChannelPair* pair = nullptr)
{
    const int channelCount = pair ? pair->count : 2;
    GstCaps* caps = gst_caps_new_simple("audio/x-raw", "channels", G_TYPE_INT, channelCount, "layout", G_TYPE_STRING,
                                        "interleaved", nullptr);
    const QByteArray clsid = driver.clsid.toUtf8();
    // The first pair keeps the driver's name as its id: what was chosen before is found.
    const QByteArray id =
        (pair && pair->first > 0 ? QStringLiteral("%1#%2").arg(driver.name).arg(pair->first) : driver.name).toUtf8();
    const QByteArray channels = (pair ? audio::asioChannelList(*pair) : QString::fromLatin1(kFirstPair)).toUtf8();
    GstStructure* properties = gst_structure_new(
        "asio-proplist", "device.api", G_TYPE_STRING, "asio", kClsidProperty, G_TYPE_STRING, clsid.constData(),
        kIdProperty, G_TYPE_STRING, id.constData(), kChannelsProperty, G_TYPE_STRING, channels.constData(), nullptr);
    const QByteArray name =
        (pair ? QStringLiteral("%1 \u00B7 %2").arg(driver.name, pair->label) : driver.name).toUtf8();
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
    const DriverSelection selection = selectDrivers();
    QStringList listed;
    for (const AsioDriver& driver : selection.listed) {
        listed.append(driver.name);
        QJsonObject known;
        {
            std::lock_guard lock(g_knownMutex);
            known = g_known.value(driver.clsid).toObject();
        }
        for (const bool source : {true, false}) {
            QStringList names;
            for (const QJsonValue& name : known.value(source ? QStringLiteral("inputs") : QStringLiteral("outputs"))
                                              .toArray()) {
                names.append(name.toString());
            }
            const std::vector<audio::AsioChannelPair> pairs = audio::asioChannelPairs(names);
            if (pairs.empty()) {
                devices = g_list_append(devices, makeDevice(driver, source));
            }
            for (const audio::AsioChannelPair& pair : pairs) {
                devices = g_list_append(devices, makeDevice(driver, source, &pair));
            }
        }
    }
    {
        std::lock_guard lock(g_listedMutex);
        g_listed = listed;
    }
    const QStringList& hidden = selection.hidden;
    const QStringList& missing = selection.missing;
    const QStringList& unplugged = selection.unplugged;
    if (!listed.isEmpty() || !hidden.isEmpty() || !missing.isEmpty() || !unplugged.isEmpty()) {
        qCInfo(lcMedia).noquote() << "ASIO drivers listed (loaded only when used):"
                                  << (listed.isEmpty() ? QStringLiteral("none") : listed.join(QStringLiteral(", ")))
                                  << (hidden.isEmpty() ? QString()
                                                       : QStringLiteral("; left out: ") + hidden.join(QStringLiteral(", ")))
                                  << (missing.isEmpty() ? QString()
                                                        : QStringLiteral("; not installed (only its name is registered): ") +
                                                              missing.join(QStringLiteral(", ")))
                                  << (unplugged.isEmpty() ? QString()
                                                          : QStringLiteral("; sound card not plugged in: ") +
                                                                unplugged.join(QStringLiteral(", ")));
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

// Replaces the provider's devices with the drivers listed now.
void listAsioDevicesAgain()
{
    // The provider is shared by the device monitors and probes only when the first of them
    // starts it: a monitor started again keeps its old list while another one runs (user's
    // check 2026-12-31: the channels were read, the lists stayed as they were). Its devices
    // are replaced here; the monitors follow the device messages.
    if (!gst_is_initialized()) {
        return;
    }
    GstDeviceProvider* provider = gst_device_provider_factory_get_by_name(kProviderName);
    if (!provider) {
        return;
    }
    if (gst_device_provider_is_started(provider)) {
        GList* fresh = probeAsioDrivers(provider);
        GList* old = gst_device_provider_get_devices(provider);
        for (GList* item = old; item; item = item->next) {
            gst_device_provider_device_remove(provider, GST_DEVICE(item->data));
        }
        g_list_free_full(old, gst_object_unref);
        for (GList* item = fresh; item; item = item->next) {
            gst_device_provider_device_add(provider, GST_DEVICE(item->data)); // takes the floating ref
        }
        g_list_free(fresh);
    }
    gst_object_unref(provider);
}

} // namespace

std::vector<AsioDriverEntry> listedAsioDrivers()
{
    return selectDrivers().listed;
}

bool asioDriverInstalled(const QString& clsid)
{
    CLSID id{};
    const std::wstring text = clsid.trimmed().toStdWString();
    if (text.empty() || FAILED(CLSIDFromString(text.c_str(), &id))) {
        return false;
    }
    const std::wstring path = L"CLSID\\" + text + L"\\InprocServer32";
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, path.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS) {
        return false;
    }
    RegCloseKey(key);
    return true;
}

void setKnownAsioChannels(const QJsonObject& channels)
{
    {
        std::lock_guard lock(g_knownMutex);
        g_known = channels;
    }
    listAsioDevicesAgain();
}

void refreshAsioDevices()
{
    static std::mutex refreshMutex; // the input and the output monitor poll on their own threads
    std::lock_guard refreshLock(refreshMutex);
    QStringList now;
    for (const AsioDriver& driver : selectDrivers().listed) {
        now.append(driver.name);
    }
    {
        std::lock_guard lock(g_listedMutex);
        if (now == g_listed) {
            return;
        }
        g_listed = now; // once, also before the provider has started
    }
    qCInfo(lcMedia).noquote() << "ASIO drivers to list changed (a sound card plugged in or out):"
                              << (now.isEmpty() ? QStringLiteral("none") : now.join(QStringLiteral(", ")));
    listAsioDevicesAgain();
}

bool asioDriverInUse(const QString& clsid)
{
    std::lock_guard lock(g_inUseMutex);
    return g_inUse.value(clsid) > 0;
}

core::Result<AsioChannelNames> readAsioChannels(const QString& clsid)
{
    if (asioDriverInUse(clsid)) {
        return core::makeError(core::ErrorCode::AlreadyExists, kModule,
                               QStringLiteral("The ASIO driver is in use by an input or output of Fusion."),
                               QStringLiteral("Switch its inputs and outputs off (or remove them), then read its "
                                              "channels."));
    }
    // ASIO drivers expect a single-threaded apartment: a thread of its own.
    std::optional<core::Result<AsioChannelNames>> result;
    std::thread reader([&]() {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        result = readChannelsHere(clsid);
        if (SUCCEEDED(com)) {
            CoUninitialize();
        }
    });
    reader.join();
    if (result->hasValue()) {
        qCInfo(lcMedia).noquote() << "ASIO driver" << clsid << "has" << result->value().inputs.size() << "inputs and"
                                  << result->value().outputs.size() << "outputs";
    }
    return *result;
}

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

std::vector<AsioDriverEntry> listedAsioDrivers()
{
    return {};
}

void setKnownAsioChannels(const QJsonObject& channels)
{
    Q_UNUSED(channels);
}

void refreshAsioDevices() {}

bool asioDriverInUse(const QString& clsid)
{
    Q_UNUSED(clsid);
    return false;
}

bool asioDriverInstalled(const QString& clsid)
{
    Q_UNUSED(clsid);
    return false;
}

core::Result<AsioChannelNames> readAsioChannels(const QString& clsid)
{
    Q_UNUSED(clsid);
    return core::makeError(core::ErrorCode::NotFound, "media.asio",
                           QStringLiteral("ASIO drivers are only used on Windows."));
}

#endif

} // namespace fusion::media
