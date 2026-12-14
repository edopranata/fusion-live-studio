#pragma once

#include "gstreamer/device_monitor.h"

#include <QList>
#include <optional>

namespace fusion::media {

// The audio input that belongs to a camera: capture devices (Elgato Cam Link, HDMI capture
// sticks with a MacroSilicon chip) and webcams with a microphone are listed twice by the
// system, once as a camera and once as an audio input. Matched by
// - the same name ("Cam Link 4K" and "Cam Link 4K"), or
// - on macOS, the audio input's id "AppleUSBAudioEngine:<maker>:<product>:<location or
//   serial>:<n>": its product is the camera's name ("usb video" for "usb audio"), or its
//   location is the USB location in the camera's id (upper 32 bits of "0x…").
// None when nothing matches: the camera gives video only.
[[nodiscard]] std::optional<MediaDevice> audioOfCamera(const MediaDevice& camera,
                                                       const QList<MediaDevice>& audioInputs);

} // namespace fusion::media
