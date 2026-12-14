#pragma once

#include "document/presentation_converter.h"

#include <QObject>

namespace fusion::document {

class OpenFonts;

// Fusion's own converter: draws the slides with pptx-renderer (third_party) in a page of Qt
// WebEngine that is never shown, and prints it to a PDF. Needs no other application and no
// network; the page cannot reach files or addresses. PPTX only.
//
// Create and destroy on the UI thread, where Qt WebEngine lives; convert is called on the
// converter's thread and waits for the UI thread, which is never blocked.
//
// Fonts the presentation names and this computer does not have come from OpenFonts.
class WebSlideProgram final : public SlideProgram {
public:
    // fonts: on the UI thread; must outlive this object.
    explicit WebSlideProgram(OpenFonts& fonts);
    ~WebSlideProgram() override;

    [[nodiscard]] QString id() const override { return QStringLiteral("builtin"); }
    [[nodiscard]] QString waitingMessage(const QString& name) const override;
    core::Result<QString> convert(const QString& presentation, const QString& pdf,
                               const std::atomic<bool>& cancelled) override;

private:
    class Job;

    OpenFonts& m_fonts;
    QObject* m_ui;                // on the UI thread; runs what must happen there
    std::unique_ptr<Job> m_job;   // UI thread only
};

} // namespace fusion::document
