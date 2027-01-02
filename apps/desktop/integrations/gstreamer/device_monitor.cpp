#include "gstreamer/device_monitor.h"

#include "core/logging.h"
#include "gstreamer/asio_devices.h"
#include "gstreamer/gst_ndi.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/gst_utils.h"

#include <QMetaObject>
#include <QThreadPool>
#include <QTimer>

#include <gst/gst.h>

#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

namespace fusion::media {

namespace {

// Property keys that carry a stable device id, per platform/provider.
constexpr const char* kIdProperties[] = {
    "avf.unique_id",           // macOS AVFoundation (cameras)
    "unique-id",               // macOS Core Audio (osxaudio)
    "node.name",               // Linux PipeWire
    "device.name",             // Linux PulseAudio / ALSA
    "api.v4l2.path",           // Linux V4L2
    "device.path",             // Linux / Windows
    "device.strmif.device-path", // Windows DirectShow (legacy)
};

QString deviceId(GstDevice* device)
{
    GstStructure* properties = gst_device_get_properties(device);
    QString id;
    if (properties) {
        for (const char* key : kIdProperties) {
            if (const gchar* value = gst_structure_get_string(properties, key)) {
                id = QString::fromUtf8(value);
                break;
            }
        }
        gst_structure_free(properties);
    }
    if (id.isEmpty()) {
        gchar* name = gst_device_get_display_name(device);
        id = QString::fromUtf8(name);
        g_free(name);
    }
    return id;
}

// Whether the system uses the device by default: macOS (osxaudio) "is-default", Windows
// (wasapi2) "device.default".
bool isSystemDefault(GstDevice* device)
{
    GstStructure* properties = gst_device_get_properties(device);
    if (!properties) {
        return false;
    }
    gboolean isDefault = FALSE;
    const bool found = gst_structure_get_boolean(properties, "is-default", &isDefault) ||
                       gst_structure_get_boolean(properties, "device.default", &isDefault);
    gst_structure_free(properties);
    return found && isDefault;
}

MediaDevice describe(GstDevice* device)
{
    gchar* name = gst_device_get_display_name(device);
    MediaDevice info{deviceId(device), QString::fromUtf8(name)};
    g_free(name);
    if (GstStructure* properties = gst_device_get_properties(device)) {
        gchar* deviceClass = gst_device_get_device_class(device);
        info.exclusiveCapable = g_strcmp0(gst_structure_get_string(properties, "device.api"), "wasapi2") == 0 &&
                                deviceClass && g_str_has_prefix(deviceClass, "Audio/Sink");
        g_free(deviceClass);
        gst_structure_free(properties);
    }
    return info;
}

// Windows lists one camera several times under the same name and id: Media Foundation
// (also through DirectShow) and Kernel Streaming. Lower is preferred: Media Foundation,
// the way GStreamer recommends on Windows.
int preference(GstDevice* device)
{
    return std::string_view(G_OBJECT_TYPE_NAME(device)) == "GstKsDevice" ? 1 : 0;
}

} // namespace

bool DeviceMonitor::isOwnVirtualCamera(const QString& displayName)
{
    const QString name = QStringLiteral("Fusion Live Studio");
    return displayName == name || displayName.startsWith(name + QStringLiteral(" ("));
}

// One entry per device: a device listed again (another provider) replaces the first one
// only when it is preferred.
void DeviceMonitor::addOnce(std::vector<Entry>& entries, Entry entry)
{
    for (Entry& listed : entries) {
        if (listed.info == entry.info) {
            if (preference(entry.device) < preference(listed.device)) {
                std::swap(listed.device, entry.device);
            }
            gst_object_unref(entry.device);
            return;
        }
    }
    entries.push_back(entry);
}

namespace {

// Providers that never report a device plugged in or out (GStreamer 1.28 on macOS: they
// list the devices once; on Windows the WASAPI provider was seen not to report a USB
// microphone plugged in). They are asked again from time to time; a provider asked
// directly lists the devices present at that moment.
constexpr const char* kPolledProviders[] = {"avfdeviceprovider", "osxaudiodeviceprovider", "wasapi2deviceprovider"};
// Properties of the ids these providers give their devices.
constexpr const char* kPolledIdProperties[] = {"avf.unique_id", "unique-id"};
// Or their device.api.
constexpr const char* kPolledApis[] = {"wasapi2"};
// Polled providers that, once started, only give the list they keep (GStreamer has one
// shared instance per provider, and the monitor starts it): asked through an instance of
// their own that is never started, so each listing asks the system (WASAPI enumerates the
// endpoints on every probe).
constexpr const char* kOwnInstanceProviders[] = {"wasapi2deviceprovider"};

// The devices a polled provider has now (owned list, as gst_device_provider_get_devices).
GList* devicesNow(const char* providerName)
{
    const bool own = std::any_of(std::begin(kOwnInstanceProviders), std::end(kOwnInstanceProviders),
                                 [&](const char* name) { return g_strcmp0(name, providerName) == 0; });
    GstDeviceProvider* shared = gst_device_provider_factory_get_by_name(providerName);
    if (!shared) {
        return nullptr;
    }
    if (!own) {
        GList* list = gst_device_provider_get_devices(shared);
        gst_object_unref(shared);
        return list;
    }
    // Kept for the whole run; one listing at a time (also between the monitors).
    static std::mutex mutex;
    static std::map<std::string, GstDeviceProvider*> instances;
    std::lock_guard lock(mutex);
    GstDeviceProvider*& instance = instances[providerName];
    if (!instance) {
        instance = GST_DEVICE_PROVIDER(g_object_new(G_OBJECT_TYPE(shared), nullptr));
        gst_object_ref_sink(instance);
    }
    gst_object_unref(shared);
    return gst_device_provider_get_devices(instance);
}
constexpr int kCameraPollMs = 2000;
constexpr int kAudioPollMs = 5000; // listing audio devices takes about 0.1 s

bool fromPolledProvider(GstDevice* device)
{
    GstStructure* properties = gst_device_get_properties(device);
    if (!properties) {
        return false;
    }
    const gchar* api = gst_structure_get_string(properties, "device.api");
    const bool polled =
        std::any_of(std::begin(kPolledIdProperties), std::end(kPolledIdProperties),
                    [&](const char* key) { return gst_structure_has_field(properties, key); }) ||
        std::any_of(std::begin(kPolledApis), std::end(kPolledApis),
                    [&](const char* polledApi) { return g_strcmp0(api, polledApi) == 0; });
    gst_structure_free(properties);
    return polled;
}

// A device whose element opens it by a stable id (device.api wasapi2: the endpoint id), not
// by its place in the provider's list.
bool addressedById(GstDevice* device)
{
    GstStructure* properties = gst_device_get_properties(device);
    if (!properties) {
        return false;
    }
    const bool byId = g_strcmp0(gst_structure_get_string(properties, "device.api"), "wasapi2") == 0;
    gst_structure_free(properties);
    return byId;
}

const char* deviceClassOf(DeviceMonitor::Kind kind)
{
    switch (kind) {
    case DeviceMonitor::Kind::Camera:
        return "Video/Source";
    case DeviceMonitor::Kind::AudioInput:
        return "Audio/Source";
    case DeviceMonitor::Kind::AudioOutput:
        return "Audio/Sink";
    case DeviceMonitor::Kind::NdiSource:
        break;
    }
    return "Video/Source";
}

const char* kindLabel(DeviceMonitor::Kind kind)
{
    switch (kind) {
    case DeviceMonitor::Kind::Camera:
        return "Camera";
    case DeviceMonitor::Kind::AudioInput:
        return "Audio input";
    case DeviceMonitor::Kind::AudioOutput:
        return "Audio output";
    case DeviceMonitor::Kind::NdiSource:
        return "NDI source";
    }
    return "Device";
}

} // namespace

// Shared with GStreamer threads; owner is cleared under the mutex on destruction.
struct DeviceMonitor::Bridge {
    std::mutex mutex;
    DeviceMonitor* owner = nullptr;
    // Serializes listing the monitor's devices with restarting it (see poll()).
    std::mutex probeMutex;
    std::atomic<bool> polling{false};
    // What the polled providers listed last time (only used by poll tasks, one at a time).
    QStringList lastPresent;
    bool polledOnce = false;
    // The polled providers' devices as asked last (owned references, under mutex). They are
    // listed in place of the monitor's own: on Windows the monitor kept an old list of the
    // WASAPI provider even when started again.
    std::vector<GstDevice*> fresh;
    bool haveFresh = false;

    ~Bridge()
    {
        for (GstDevice* device : fresh) {
            gst_object_unref(device);
        }
    }
    QString defaultId; // as the polled providers report it (under mutex)

    void notifyOwner()
    {
        std::lock_guard lock(mutex);
        if (owner) {
            QMetaObject::invokeMethod(owner, &DeviceMonitor::refresh, Qt::QueuedConnection);
        }
    }
};

DeviceMonitor::DeviceMonitor(Kind kind, QObject* parent)
    : QObject(parent), m_kind(kind), m_bridge(std::make_shared<Bridge>())
{
    m_bridge->owner = this;
}

DeviceMonitor::~DeviceMonitor()
{
    {
        std::lock_guard lock(m_bridge->mutex);
        m_bridge->owner = nullptr;
    }
    if (m_monitor) {
        std::lock_guard probeLock(m_bridge->probeMutex); // not while a poll restarts it
        gst_device_monitor_stop(m_monitor);
        gst_object_unref(m_monitor);
    }
    if (m_provider) {
        gst_device_provider_stop(m_provider);
        gst_object_unref(m_provider);
    }
    for (Entry& entry : m_entries) {
        gst_object_unref(entry.device);
    }
}

core::Result<void> DeviceMonitor::start()
{
    if (isStarted()) {
        return {};
    }
    if (auto initialized = initializeGStreamer(); !initialized) {
        return initialized;
    }
    if (m_kind == Kind::NdiSource) {
        return startNdi();
    }

    m_monitor = gst_device_monitor_new();
    const bool video = m_kind == Kind::Camera;
    GstCaps* caps = gst_caps_new_empty_simple(video ? "video/x-raw" : "audio/x-raw");
    gst_device_monitor_add_filter(m_monitor, deviceClassOf(m_kind), caps);
    gst_caps_unref(caps);

    GstBus* bus = gst_device_monitor_get_bus(m_monitor);
    gst_bus_set_sync_handler(
        bus,
        [](GstBus*, GstMessage* message, gpointer data) -> GstBusSyncReply {
            const GstMessageType type = GST_MESSAGE_TYPE(message);
            if (type == GST_MESSAGE_DEVICE_ADDED || type == GST_MESSAGE_DEVICE_REMOVED ||
                type == GST_MESSAGE_DEVICE_CHANGED) {
                (*static_cast<std::shared_ptr<Bridge>*>(data))->notifyOwner();
            }
            return dropBusMessage(message);
        },
        new std::shared_ptr<Bridge>(m_bridge),
        [](gpointer data) { delete static_cast<std::shared_ptr<Bridge>*>(data); });
    gst_object_unref(bus);

    // Probing can take a noticeable time (and may wait for OS permission), so it never
    // runs on the UI thread.
    GstDeviceMonitor* monitor = GST_DEVICE_MONITOR(gst_object_ref(m_monitor));
    std::shared_ptr<Bridge> bridge = m_bridge;
    const char* label = kindLabel(m_kind);
    QThreadPool::globalInstance()->start([monitor, bridge, label]() {
        {
            std::lock_guard probeLock(bridge->probeMutex);
            if (!gst_device_monitor_start(monitor)) {
                qCWarning(lcMedia) << label << "device monitor could not start; no devices will be listed";
            }
        }
        gst_object_unref(monitor);
        bridge->notifyOwner();
    });
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] { poll(); });
    timer->start(video ? kCameraPollMs : kAudioPollMs);
    return {};
}

void DeviceMonitor::rescan()
{
    if (m_kind == Kind::NdiSource) {
        refresh();
        return;
    }
    // The monitor's own list now: a provider that changed its devices without the monitor
    // passing it on is listed (user's check 2026-12-31: the ASIO channels were read, the
    // output list showed their pairs, the input list stayed as it was). The poll may also be
    // running already, and then does not list again.
    refresh();
    poll(true);
}

void DeviceMonitor::poll(bool force)
{
    if (!m_monitor || m_bridge->polling.exchange(true)) {
        return;
    }
    GstDeviceMonitor* monitor = GST_DEVICE_MONITOR(gst_object_ref(m_monitor));
    std::shared_ptr<Bridge> bridge = m_bridge;
    const char* deviceClass = deviceClassOf(m_kind);
    const char* label = kindLabel(m_kind);
    const bool audio = m_kind != Kind::Camera;
    QThreadPool::globalInstance()->start([monitor, bridge, deviceClass, label, force, audio]() {
        // The devices of the polled providers now, and as the monitor lists them.
        QStringList present;
        std::vector<GstDevice*> freshNow;
        QString defaultNow;
        gchar** providers = gst_device_monitor_get_providers(monitor);
        for (gchar** name = providers; name && *name; ++name) {
            if (std::none_of(std::begin(kPolledProviders), std::end(kPolledProviders),
                             [&](const char* polled) { return g_strcmp0(*name, polled) == 0; })) {
                continue;
            }
            GList* list = devicesNow(*name);
            for (GList* item = list; item; item = item->next) {
                auto* device = GST_DEVICE(item->data);
                if (gst_device_has_classes(device, deviceClass)) {
                    present.append(deviceId(device));
                    freshNow.push_back(GST_DEVICE(gst_object_ref(device)));
                    if (isSystemDefault(device)) {
                        defaultNow = deviceId(device);
                    }
                }
            }
            g_list_free_full(list, gst_object_unref);
        }
        const bool anyPolled = providers && *providers;
        g_strfreev(providers);
        {
            std::lock_guard lock(bridge->mutex);
            std::swap(bridge->fresh, freshNow);
            bridge->haveFresh = true;
        }
        for (GstDevice* device : freshNow) { // the previous list
            gst_object_unref(device);
        }

        bool changed = false;
        bool news = false;
        if (anyPolled) {
            std::lock_guard probeLock(bridge->probeMutex);
            QStringList listed;
            GList* list = gst_device_monitor_get_devices(monitor);
            for (GList* item = list; item; item = item->next) {
                if (fromPolledProvider(GST_DEVICE(item->data))) {
                    listed.append(deviceId(GST_DEVICE(item->data)));
                }
            }
            g_list_free_full(list, gst_object_unref);
            present.sort();
            listed.sort();
            bool alive = false;
            {
                std::lock_guard lock(bridge->mutex);
                alive = bridge->owner != nullptr;
            }
            // Only after a change of the providers' own list: a device the monitor filters
            // out would otherwise restart it on every poll.
            bool newDefault = false;
            {
                std::lock_guard lock(bridge->mutex);
                newDefault = defaultNow != std::exchange(bridge->defaultId, defaultNow);
            }
            news = !bridge->polledOnce || present != bridge->lastPresent || newDefault;
            bridge->lastPresent = present;
            bridge->polledOnce = true;
            changed = alive && (force || (news && present != listed));
            if (changed) {
                // The monitor keeps its first list: started again, it lists them anew.
                qCInfo(lcMedia) << label << "devices plugged in or out; listing them again";
                gst_device_monitor_stop(monitor);
                gst_device_monitor_start(monitor);
            }
        }
        gst_object_unref(monitor);
        if (audio && (news || force)) {
            // A sound card plugged in or out: its ASIO driver is listed, or no more.
            refreshAsioDevices();
        }
        bridge->polling = false;
        if (changed || force || news) {
            bridge->notifyOwner();
        }
    });
}

QList<MediaDevice> DeviceMonitor::devices() const
{
    QList<MediaDevice> result;
    for (const Entry& entry : m_entries) {
        result.append(entry.info);
    }
    return result;
}

std::optional<MediaDevice> DeviceMonitor::find(const QString& id, const QString& name) const
{
    for (const Entry& entry : m_entries) {
        if (!id.isEmpty() && entry.info.id == id) {
            return entry.info;
        }
    }
    for (const Entry& entry : m_entries) {
        if (!name.isEmpty() && entry.info.displayName == name) {
            return entry.info;
        }
    }
    return std::nullopt;
}

GstDevice* DeviceMonitor::findDevice(const MediaDevice& device) const
{
    for (const Entry& entry : m_entries) {
        if (entry.info == device) {
            return entry.device;
        }
    }
    return nullptr;
}

GstDevice* DeviceMonitor::currentDevice(const MediaDevice& device) const
{
    GstDevice* listed = findDevice(device);
    if (!listed) {
        return nullptr;
    }
    // A listed device of a polled provider can be out of date: its element opens the
    // device by its place in the provider's list (avfvideosrc device-index), and that place
    // changes when a device is plugged in or out between two polls (another camera would
    // open). Its capabilities change with the signal of a capture device. The provider asked
    // now gives the device as it is.
    if (fromPolledProvider(listed)) {
        for (const char* providerName : kPolledProviders) {
            GstDevice* found = nullptr;
            GList* list = devicesNow(providerName);
            for (GList* item = list; item && !found; item = item->next) {
                auto* candidate = GST_DEVICE(item->data);
                if (gst_device_has_classes(candidate, deviceClassOf(m_kind)) &&
                    deviceId(candidate) == device.id) {
                    found = GST_DEVICE(gst_object_ref(candidate));
                }
            }
            g_list_free_full(list, gst_object_unref);
            if (found) {
                return found;
            }
        }
        return nullptr; // unplugged since the last poll
    }
    return GST_DEVICE(gst_object_ref(listed));
}

GstElement* DeviceMonitor::createElement(const MediaDevice& device) const
{
    // A Windows sound device (wasapi2) is opened by its endpoint id, which does not change
    // while it is plugged in: the listed device makes its element. Asking WASAPI for the list
    // again probes every endpoint (about 0.8 s with a USB sound card's many endpoints, on the
    // UI thread: the Program view stood still each time an output was opened, 2027-01-01).
    GstDevice* listed = findDevice(device);
    GstDevice* gstDevice = nullptr;
    if (listed && addressedById(listed)) {
        gstDevice = GST_DEVICE(gst_object_ref(listed));
    } else {
        gstDevice = currentDevice(device);
    }
    if (!gstDevice) {
        return nullptr;
    }
    GstElement* element = gst_device_create_element(gstDevice, nullptr);
    gst_object_unref(gstDevice);
    if (element) {
        // Sound devices in their shortest period (WASAPI: 3 ms instead of 10 for most
        // devices): a microphone heard on the monitor comes sooner (2026-12-29: about 110 ms
        // late with a USB sound card on Windows).
        const bool lowLatency = m_kind != Kind::Camera && hasProperty(element, "low-latency");
        if (lowLatency) {
            g_object_set(element, "low-latency", TRUE, nullptr);
        }
        GstElementFactory* factory = gst_element_get_factory(element);
        qCInfo(lcMedia).noquote() << kindLabel(m_kind) << device.displayName << "opened with"
                                  << (factory ? GST_OBJECT_NAME(factory) : "an unknown element")
                                  << (lowLatency ? "(low latency)" : "");
    }
    return element;
}

GstCaps* DeviceMonitor::capabilities(const MediaDevice& device) const
{
    GstDevice* gstDevice = currentDevice(device);
    if (!gstDevice) {
        return nullptr;
    }
    GstCaps* caps = gst_device_get_caps(gstDevice);
    gst_object_unref(gstDevice);
    return caps;
}

core::Result<void> DeviceMonitor::startNdi()
{
    if (auto available = ndiAvailability(); !available) {
        return available;
    }
    // The NDI provider is kept out of the generic device monitors (its devices are also
    // "Video/Source" and "Audio/Source"), so it is used directly here.
    m_provider = gst_device_provider_factory_get_by_name("ndideviceprovider");
    if (!m_provider) {
        return core::makeError(core::ErrorCode::NotFound, "media.ndi",
                               QStringLiteral("The NDI device provider is not available."),
                               QStringLiteral("Install GStreamer with the NDI plugin."));
    }
    GstBus* bus = gst_device_provider_get_bus(m_provider);
    gst_bus_set_sync_handler(
        bus,
        [](GstBus*, GstMessage* message, gpointer data) -> GstBusSyncReply {
            const GstMessageType type = GST_MESSAGE_TYPE(message);
            if (type == GST_MESSAGE_DEVICE_ADDED || type == GST_MESSAGE_DEVICE_REMOVED ||
                type == GST_MESSAGE_DEVICE_CHANGED) {
                (*static_cast<std::shared_ptr<Bridge>*>(data))->notifyOwner();
            }
            return dropBusMessage(message);
        },
        new std::shared_ptr<Bridge>(m_bridge),
        [](gpointer data) { delete static_cast<std::shared_ptr<Bridge>*>(data); });
    gst_object_unref(bus);

    GstDeviceProvider* provider = GST_DEVICE_PROVIDER(gst_object_ref(m_provider));
    std::shared_ptr<Bridge> bridge = m_bridge;
    QThreadPool::globalInstance()->start([provider, bridge]() {
        if (!gst_device_provider_start(provider)) {
            qCWarning(lcMedia) << "NDI discovery could not start; no NDI sources will be listed";
        }
        gst_object_unref(provider);
        bridge->notifyOwner();
    });
    return {};
}

void DeviceMonitor::refresh()
{
    if (!isStarted()) {
        return;
    }
    std::vector<Entry> current;
    GList* list = nullptr;
    {
        std::lock_guard probeLock(m_bridge->probeMutex);
        list = m_provider ? gst_device_provider_get_devices(m_provider) : gst_device_monitor_get_devices(m_monitor);
    }
    // Devices of the polled providers as they were asked last, in place of the monitor's.
    std::vector<GstDevice*> fresh;
    bool haveFresh = false;
    {
        std::lock_guard lock(m_bridge->mutex);
        haveFresh = m_bridge->haveFresh && !m_provider;
        if (haveFresh) {
            for (GstDevice* device : m_bridge->fresh) {
                fresh.push_back(GST_DEVICE(gst_object_ref(device)));
            }
        }
    }
    const auto add = [this, &current](GstDevice* device) {
        Entry entry{describe(device), device};
        if (m_kind == Kind::Camera && isOwnVirtualCamera(entry.info.displayName)) {
            gst_object_unref(device);
            return;
        }
        addOnce(current, std::move(entry));
    };
    for (GList* item = list; item; item = item->next) {
        auto* device = GST_DEVICE(item->data); // reference transferred to us
        if (haveFresh && fromPolledProvider(device)) {
            gst_object_unref(device);
            continue;
        }
        add(device);
    }
    g_list_free(list);
    for (GstDevice* device : fresh) {
        add(device);
    }

    const auto contains = [](const std::vector<Entry>& entries, const MediaDevice& info) {
        for (const Entry& entry : entries) {
            if (entry.info == info) {
                return true;
            }
        }
        return false;
    };

    // The devices that stay keep their places, new ones come last: the system and the polled
    // providers list them in another order now and then, and a list shown in a menu stays as
    // it is when nothing came or went (no devicesChanged). A menu item picked by its index
    // then named another device (user's check 2026-12-29: the monitor went to a sound card's
    // playback channel instead of the ASIO driver clicked).
    {
        std::vector<Entry> ordered;
        ordered.reserve(current.size());
        std::vector<bool> taken(current.size(), false);
        for (const Entry& old : m_entries) {
            for (std::size_t i = 0; i < current.size(); ++i) {
                if (!taken[i] && current[i].info == old.info) {
                    taken[i] = true;
                    ordered.push_back(std::move(current[i]));
                    break;
                }
            }
        }
        for (std::size_t i = 0; i < current.size(); ++i) {
            if (!taken[i]) {
                ordered.push_back(std::move(current[i]));
            }
        }
        current = std::move(ordered);
    }

    QList<MediaDevice> added;
    QList<MediaDevice> removed;
    for (const Entry& entry : current) {
        if (!contains(m_entries, entry.info)) {
            added.append(entry.info);
        }
    }
    for (const Entry& entry : m_entries) {
        if (!contains(current, entry.info)) {
            removed.append(entry.info);
        }
    }

    for (Entry& entry : m_entries) {
        gst_object_unref(entry.device);
    }
    m_entries = std::move(current);

    for (const MediaDevice& device : std::as_const(removed)) {
        qCInfo(lcMedia) << kindLabel(m_kind) << "removed:" << device.displayName;
        emit deviceRemoved(device);
    }
    for (const MediaDevice& device : std::as_const(added)) {
        qCInfo(lcMedia) << kindLabel(m_kind) << "available:" << device.displayName << device.id;
        emit deviceAdded(device);
    }
    QString defaultId;
    {
        std::lock_guard lock(m_bridge->mutex);
        defaultId = m_bridge->defaultId;
    }
    if (defaultId != m_defaultId) {
        const bool known = !m_defaultId.isEmpty();
        m_defaultId = defaultId;
        if (known && !defaultId.isEmpty()) {
            qCInfo(lcMedia) << kindLabel(m_kind) << "default of the system is now" << defaultId;
            emit defaultDeviceChanged();
        }
    }
    if (!added.isEmpty() || !removed.isEmpty()) {
        emit devicesChanged();
    }
}

} // namespace fusion::media
