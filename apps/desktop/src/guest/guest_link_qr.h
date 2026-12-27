#pragma once

#include <QString>

#include <vector>

namespace fusion::guest {

// The modules of a QR code: size × size, row by row, true for dark. Empty when the text
// does not fit (more than a QR code of version 40 holds).
struct QrModules {
    int size = 0;
    std::vector<bool> dark;

    [[nodiscard]] bool isDark(int x, int y) const { return dark[static_cast<std::size_t>(y * size + x)]; }
};

// A guest link as a QR code, for a phone's camera (the browser's, or Fusion Live Camera's
// scanner): error correction level M, the smallest version that holds it. The link is a
// secret: never log it, nor the modules.
[[nodiscard]] QrModules guestLinkQr(const QString& link);

} // namespace fusion::guest
