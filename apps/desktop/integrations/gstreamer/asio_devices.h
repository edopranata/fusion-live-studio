#pragma once

#include "core/result.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <vector>

namespace fusion::media {

// ASIO drivers (Windows) in the device lists without loading them.
//
// GStreamer's ASIO device provider loads every ASIO driver of the computer to list it, at
// the start and again after every USB device plugged in or out. Loading a driver can take
// the sound card from the programs that use it: with a Maono P2, its microphone input and
// headphone output in Fusion broke off ("device invalidated") each time a device list was
// made (2026-12-29); "Realtek ASIO" took the laptop's speakers and once crashed Fusion.
// Fusion's own provider lists the drivers registered in HKLM\SOFTWARE\ASIO instead (the
// driver is loaded only when an input or output opens it) and leaves out the drivers in
// isHiddenAsioDriver, and those whose sound card is not plugged in (a device of the
// driver's brand known to Windows, none plugged in: audio::asioDevicePresence). Their
// sources and sinks take the first two channels ("1/2").
//
// Call once after gst_init (initializeGStreamer does). Nothing on other systems.
void replaceAsioDeviceProvider();

// The channel names of an ASIO driver (readAsioChannels).
struct AsioChannelNames {
    QStringList inputs;
    QStringList outputs;
};

// An ASIO driver Fusion lists (registered, installed, not hidden, its sound card not unplugged).
struct AsioDriverEntry {
    QString name;
    QString clsid;
};

// The ASIO drivers Fusion lists; none on other systems.
[[nodiscard]] std::vector<AsioDriverEntry> listedAsioDrivers();

// The channel names known of the drivers (core::AppSettingsData::asioChannels): a driver
// with names is listed once per pair of its channels ("Maono ASIO · Playback 1/2"), one
// without as before (its first two channels). Its first pair keeps the driver's name as its
// id, so inputs and outputs chosen before stay as they were. Set before the device monitors
// start, or rescan them after. Any thread.
void setKnownAsioChannels(const QJsonObject& channels);

// Lists the ASIO drivers again when the set to list has changed: a driver whose sound card
// was plugged in or out (audio::asioDevicePresence). Cheap when nothing changed (the
// devices Windows knows are read, no driver is loaded); the device monitors call it when
// their own devices change. Any thread; nothing on other systems.
void refreshAsioDevices();

// Whether an input or output of Fusion uses the driver now.
[[nodiscard]] bool asioDriverInUse(const QString& clsid);

// Loads the driver on a thread of its own, reads the names of its channels and lets it go.
// Loading a driver takes the sound card from the programs that use it for a moment (its
// Windows inputs and outputs break off), and a driver in use must not be loaded twice:
// refused while asioDriverInUse. Blocks until done; not on the UI thread. Windows only.
[[nodiscard]] core::Result<AsioChannelNames> readAsioChannels(const QString& clsid);

// Drivers left out of the lists: "Realtek ASIO", a layer over the computer's own sound chip
// (not a sound card's driver) that holds the speakers exclusively while it is loaded. Tried
// again on an Asus laptop with Realtek's driver 6.0.9478.1 (2027-01-01, GStreamer's ASIO
// log): each open offers a fixed buffer of 1024 frames that it then refuses ("Failed to
// create buffers"), the next one a fixed 720; while it plays its clock does not keep 48 kHz,
// so the sink corrected it by about 20 ms up to 21 times a second (heard as a droning loop),
// and with the corrections off (slave-method none) the sound broke up and then stopped.
[[nodiscard]] bool isHiddenAsioDriver(const QString& driverName);

// Whether the driver with this CLSID is installed: its COM class is registered
// (HKEY_CLASSES_ROOT\CLSID\<clsid>\InprocServer32). GStreamer's ASIO elements open only
// such drivers ("Failed to find matching device"). A driver update can leave a name in
// HKLM\SOFTWARE\ASIO without its class (user's laptop, 2027-01-01: "Realtek ASIO" after
// Windows installed a new Realtek driver): it is left out of the lists. Always false on
// other systems.
[[nodiscard]] bool asioDriverInstalled(const QString& clsid);

} // namespace fusion::media
