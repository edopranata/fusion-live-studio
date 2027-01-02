#pragma once

#include <QString>
#include <QStringList>

namespace fusion::audio {

// Whether the sound card of an ASIO driver is plugged in, worked out without loading the
// driver (loading it takes the sound card from the programs that use it). A driver is
// installed with its maker's software and stays registered when its sound card is
// unplugged: "Maono ASIO" was listed with five inputs and five outputs while the Maono P2
// was not connected (user's laptop, 2027-01-02). The driver's brand, the first word of its
// name ("Maono", "Focusrite"), is looked for in the devices Windows knows, by their maker
// and name ("Shenzhen Maono Technology Co., Ltd.", "Scarlett 2i2 4th Gen"):
// - Connected: a device of the brand is plugged in;
// - Unplugged: the computer has had a device of the brand, none is plugged in now;
// - Unknown: no device of the brand was ever seen (a driver for several makers' sound
//   cards, as ASIO4ALL, or a maker that names its devices otherwise). It stays listed.
enum class AsioDevicePresence { Connected, Unplugged, Unknown };

// The brand of a driver: the first word of its name, letters and digits only ("Maono ASIO"
// gives "Maono"); empty when that word is too short or says nothing of the maker ("ASIO",
// "Generic").
[[nodiscard]] QString asioDriverBrand(const QString& driverName);

// connectedDevices: the devices plugged in now; knownDevices: every device the computer has
// had, plugged in or not. Each entry a device's maker and name, in one text.
[[nodiscard]] AsioDevicePresence asioDevicePresence(const QString& driverName, const QStringList& connectedDevices,
                                                    const QStringList& knownDevices);

} // namespace fusion::audio
