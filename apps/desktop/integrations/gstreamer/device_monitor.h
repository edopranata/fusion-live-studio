#pragma once

#include "core/result.h"

#include <QList>
#include <QObject>
#include <QString>

#include <memory>
#include <optional>
#include <vector>

typedef struct _GstDevice GstDevice;
typedef struct _GstDeviceMonitor GstDeviceMonitor;
typedef struct _GstDeviceProvider GstDeviceProvider;
typedef struct _GstElement GstElement;
typedef struct _GstBin GstBin;
typedef struct _GstCaps GstCaps;

namespace fusion::media {

struct MediaDevice {
    // Stable platform id (macOS: AVFoundation unique id; Linux: device path), falling back
    // to the display name when the platform provides no id.
    QString id;
    QString displayName;
    // An output that Windows can give one program alone (WASAPI exclusive mode), bypassing
    // Windows' own mixer: audio::OutputSettings::exclusive. Never on other systems.
    bool exclusiveCapable = false;

    bool operator==(const MediaDevice&) const = default;
};

// Discovers capture or output devices of one kind and reports hot-plug events. Providers
// that report none (cameras and audio devices on macOS) are asked every few seconds.
//
// Lives on the UI thread. Device probing runs on a background thread, so start() returns
// immediately; devicesChanged() fires when the first list is available.
class DeviceMonitor : public QObject {
    Q_OBJECT

public:
    enum class Kind {
        Camera,      // Video/Source
        AudioInput,  // Audio/Source: microphones, audio interfaces
        AudioOutput, // Audio/Sink: speakers, headphones (monitoring)
        NdiSource,   // NDI sources on the network (needs the NDI runtime)
    };

    explicit DeviceMonitor(Kind kind = Kind::Camera, QObject* parent = nullptr);
    ~DeviceMonitor() override;

    // The application's own virtual camera ("Fusion Live Studio", Windows lists it as
    // "Fusion Live Studio (Windows Virtual Camera)"): not listed as a camera, since as an
    // input it would show Program inside itself.
    [[nodiscard]] static bool isOwnVirtualCamera(const QString& displayName);

    // NdiSource: fails if NDI is not available (see ndiAvailability()); NDI discovery
    // browses the local network, so start it only when NDI is used.
    core::Result<void> start();
    [[nodiscard]] bool isStarted() const { return m_monitor || m_provider; }

    [[nodiscard]] QList<MediaDevice> devices() const;
    // Matches by id first, then by display name.
    [[nodiscard]] std::optional<MediaDevice> find(const QString& id, const QString& name) const;

    // New source element for the device (caller owns a floating reference), or null.
    [[nodiscard]] GstElement* createElement(const MediaDevice& device) const;
    // Device capabilities (caller owns the reference), or null.
    [[nodiscard]] GstCaps* capabilities(const MediaDevice& device) const;

    // Lists the devices again now (the Refresh button), also those of providers that are
    // asked only every few seconds. devicesChanged() follows on a change.
    void rescan();

    // The device the system uses by default (its id), as the providers that are asked every
    // few seconds report it (macOS, Windows audio); empty while unknown.
    [[nodiscard]] QString defaultDeviceId() const { return m_defaultId; }

signals:
    void devicesChanged();
    // The system's default device changed (not when it first becomes known).
    void defaultDeviceChanged();
    void deviceAdded(const fusion::media::MediaDevice& device);
    void deviceRemoved(const fusion::media::MediaDevice& device);

private:
    struct Bridge;
    struct Entry {
        MediaDevice info;
        GstDevice* device; // owned reference
    };

    void refresh();
    // Appends an entry, or keeps one of two for the same device (takes the reference).
    static void addOnce(std::vector<Entry>& entries, Entry entry);
    // Asks providers that report no plugging whether their devices changed (macOS).
    // force: lists them again even when the providers' own list seems unchanged.
    void poll(bool force = false);
    [[nodiscard]] core::Result<void> startNdi();
    [[nodiscard]] GstDevice* findDevice(const MediaDevice& device) const;
    // The device as its provider lists it now (owned reference), or null if it is gone.
    [[nodiscard]] GstDevice* currentDevice(const MediaDevice& device) const;

    Kind m_kind;
    GstDeviceMonitor* m_monitor = nullptr;
    GstDeviceProvider* m_provider = nullptr; // NdiSource: used directly (see start())
    std::shared_ptr<Bridge> m_bridge;
    std::vector<Entry> m_entries;
    QString m_defaultId;
};

} // namespace fusion::media
