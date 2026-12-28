#include "guest/guest_link_qr.h"

#include <qrcodegen.hpp>

namespace fusion::guest {

QrModules guestLinkQr(const QString& link)
{
    QrModules modules;
    if (link.isEmpty()) {
        return modules;
    }
    try {
        const QByteArray text = link.toUtf8();
        const qrcodegen::QrCode code = qrcodegen::QrCode::encodeText(text.constData(), qrcodegen::QrCode::Ecc::MEDIUM);
        modules.size = code.getSize();
        modules.dark.reserve(static_cast<std::size_t>(modules.size * modules.size));
        for (int y = 0; y < modules.size; ++y) {
            for (int x = 0; x < modules.size; ++x) {
                modules.dark.push_back(code.getModule(x, y));
            }
        }
    } catch (const qrcodegen::data_too_long&) {
        return {};
    }
    return modules;
}

} // namespace fusion::guest
