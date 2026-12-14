#pragma once

#include <QString>

namespace fusion::media {

// Whether another application has the camera with this id (DeviceMonitor id: on macOS the
// AVFoundation unique id) open. Many capture devices (an Elgato Cam Link, for one) give
// their picture to one application only. Only reads the device's state: the camera is not
// opened and macOS does not ask for camera access. False where the platform cannot tell.
[[nodiscard]] bool cameraInUseElsewhere(const QString& deviceId);

// Place of the camera with this id in the list the camera source (GStreamer 1.28
// avfvideosrc, property device-index) opens cameras from, or -1 if the camera is not
// there now. Asked just before the camera is opened: the place changes when a camera is
// plugged in or out (an HDMI capture device without a steady signal drops off and comes
// back), and an old place opens another camera. -1 where the platform has no such list.
[[nodiscard]] int cameraIndex(const QString& deviceId);

} // namespace fusion::media
