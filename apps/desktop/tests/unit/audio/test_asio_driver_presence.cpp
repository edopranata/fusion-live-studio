#include "audio/asio_driver_presence.h"

#include <gtest/gtest.h>

using namespace fusion::audio;

namespace {

// Devices of a laptop with a Maono P2 and a Focusrite Scarlett 2i2 (2027-01-02), as Windows
// names them: maker, then name.
const QString kP2 = QStringLiteral("Shenzhen Maono Technology Co., Ltd. Maono P2 USB Audio Interface");
const QString kScarlett = QStringLiteral("Focusrite Audio Engineering, Ltd. Scarlett 2i2 4th Gen");
const QString kRealtek = QStringLiteral("Realtek Realtek(R) Audio");

} // namespace

TEST(AsioDriverPresence, TheBrandIsTheFirstWordOfTheDriversName)
{
    EXPECT_EQ(asioDriverBrand(QStringLiteral("Maono ASIO")), QStringLiteral("Maono"));
    EXPECT_EQ(asioDriverBrand(QStringLiteral("Focusrite USB ASIO")), QStringLiteral("Focusrite"));
    EXPECT_EQ(asioDriverBrand(QStringLiteral("ASIO4ALL v2")), QStringLiteral("ASIO4ALL"));
    // Words that name no maker.
    EXPECT_TRUE(asioDriverBrand(QStringLiteral("ASIO Driver")).isEmpty());
    EXPECT_TRUE(asioDriverBrand(QStringLiteral("Generic Low Latency ASIO Driver")).isEmpty());
    EXPECT_TRUE(asioDriverBrand(QStringLiteral("MX ASIO")).isEmpty());
    EXPECT_TRUE(asioDriverBrand(QString()).isEmpty());
}

// The P2 unplugged and the Scarlett plugged in: Maono's driver is left out, Focusrite's
// drivers stay, as on the user's laptop.
TEST(AsioDriverPresence, ADriverWhoseSoundCardIsUnpluggedIsLeftOut)
{
    const QStringList pluggedIn{kScarlett, kRealtek};
    const QStringList known{kScarlett, kRealtek, kP2};
    EXPECT_EQ(asioDevicePresence(QStringLiteral("Maono ASIO"), pluggedIn, known), AsioDevicePresence::Unplugged);
    EXPECT_EQ(asioDevicePresence(QStringLiteral("Focusrite USB ASIO"), pluggedIn, known),
              AsioDevicePresence::Connected);
    EXPECT_EQ(asioDevicePresence(QStringLiteral("Focusrite Thunderbolt ASIO"), pluggedIn, known),
              AsioDevicePresence::Connected);

    // Both plugged in again.
    EXPECT_EQ(asioDevicePresence(QStringLiteral("Maono ASIO"), known, known), AsioDevicePresence::Connected);
}

// A driver whose brand no device of the computer has (a driver for any sound card, or a
// maker that names its devices otherwise) stays listed: it is not known to be unplugged.
TEST(AsioDriverPresence, ADriverOfAnUnknownBrandStaysListed)
{
    const QStringList devices{kScarlett, kRealtek};
    EXPECT_EQ(asioDevicePresence(QStringLiteral("ASIO4ALL v2"), devices, devices), AsioDevicePresence::Unknown);
    EXPECT_EQ(asioDevicePresence(QStringLiteral("Generic Low Latency ASIO Driver"), {}, devices),
              AsioDevicePresence::Unknown);
    EXPECT_EQ(asioDevicePresence(QStringLiteral("Maono ASIO"), {}, {}), AsioDevicePresence::Unknown);
}

// The brand is a word of its own, in any case: "Maono" is not found in "Maonoxyz".
TEST(AsioDriverPresence, TheBrandIsMatchedAsAWholeWord)
{
    const QStringList other{QStringLiteral("Maonoxyz Corp. Speaker")};
    EXPECT_EQ(asioDevicePresence(QStringLiteral("Maono ASIO"), other, other), AsioDevicePresence::Unknown);
    const QStringList lower{QStringLiteral("maono p2")};
    EXPECT_EQ(asioDevicePresence(QStringLiteral("Maono ASIO"), lower, lower), AsioDevicePresence::Connected);
}
