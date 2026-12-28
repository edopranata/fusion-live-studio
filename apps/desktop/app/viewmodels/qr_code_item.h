#pragma once

#include "guest/guest_link_qr.h"

#include <QQmlEngine>
#include <QQuickPaintedItem>

namespace fusion::ui {

// A remote guest's link as a QR code, black on white with a quiet zone of four modules,
// as large as the item allows with whole pixels per module (sharp for a phone's camera).
class QrCodeItem : public QQuickPaintedItem {
    Q_OBJECT
    QML_NAMED_ELEMENT(QrCode)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
    Q_PROPERTY(bool valid READ valid NOTIFY textChanged)

public:
    explicit QrCodeItem(QQuickItem* parent = nullptr);

    [[nodiscard]] QString text() const { return m_text; }
    void setText(const QString& text);
    [[nodiscard]] bool valid() const { return m_modules.size > 0; }

    void paint(QPainter* painter) override;

signals:
    void textChanged();

private:
    QString m_text;
    guest::QrModules m_modules;
};

} // namespace fusion::ui
