#pragma once

#include <QQuickImageProvider>

namespace fusion::ui {

// Icons of the interface (Lucide, ISC license; resources/icons/lucide) in any colour and
// size: "image://icon/<name>/<rrggbb or aarrggbb>". The SVG's currentColor becomes the
// colour, so one file serves every state of a control.
class IconProvider : public QQuickImageProvider {
public:
    static constexpr const char* kName = "icon";

    IconProvider();

    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;
};

} // namespace fusion::ui
