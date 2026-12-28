#include "viewmodels/qr_code_item.h"

#include <QPainter>
#include <QQuickWindow>

#include <algorithm>
#include <cmath>

namespace fusion::ui {

namespace {
constexpr int kQuietZone = 4; // modules of white around the code, as the standard asks
}

QrCodeItem::QrCodeItem(QQuickItem* parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(false);
}

void QrCodeItem::setText(const QString& text)
{
    if (text == m_text) {
        return;
    }
    m_text = text;
    m_modules = guest::guestLinkQr(text);
    emit textChanged();
    update();
}

void QrCodeItem::paint(QPainter* painter)
{
    const qreal side = std::min(width(), height());
    painter->fillRect(QRectF(0, 0, width(), height()), Qt::white);
    if (m_modules.size == 0 || side <= 0) {
        return;
    }
    const int total = m_modules.size + 2 * kQuietZone;
    // Whole device pixels per module: no blurred edges between modules.
    const qreal ratio = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    const qreal module = std::max(1.0, std::floor(side * ratio / total)) / ratio;
    const qreal left = std::round((width() - module * total) / 2 * ratio) / ratio + kQuietZone * module;
    const qreal top = std::round((height() - module * total) / 2 * ratio) / ratio + kQuietZone * module;
    painter->setPen(Qt::NoPen);
    painter->setBrush(Qt::black);
    for (int y = 0; y < m_modules.size; ++y) {
        for (int x = 0; x < m_modules.size; ++x) {
            if (m_modules.isDark(x, y)) {
                painter->drawRect(QRectF(left + x * module, top + y * module, module, module));
            }
        }
    }
}

} // namespace fusion::ui
