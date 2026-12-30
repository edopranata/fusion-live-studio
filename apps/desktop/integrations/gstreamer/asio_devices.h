#pragma once

#include <QString>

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
// isHiddenAsioDriver. Their sources and sinks take the first two channels ("1/2").
//
// Call once after gst_init (initializeGStreamer does). Nothing on other systems.
void replaceAsioDeviceProvider();

// Drivers left out of the lists: "Realtek ASIO", a layer over the computer's own sound chip
// (not a sound card's driver) that holds the speakers exclusively while it is loaded.
[[nodiscard]] bool isHiddenAsioDriver(const QString& driverName);

} // namespace fusion::media
