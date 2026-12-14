#pragma once

#include "gstreamer/page_renderer.h"

#include <QSize>
#include <QThread>

#include <memory>

namespace fusion::document {

class PresentationConverter;

// Renders the chosen page of a PDF for a document input (GstInputSource), with Qt PDF.
//
// Reading and drawing pages takes time (tens of milliseconds, seconds for a heavy page), so
// it happens on the documents' thread, never on the UI thread. frameReady is emitted there.
// - The frame has the shape of the page and fits the project's size; a page in portrait is
//   drawn up to twice as high, so it stays sharp when the picture is enlarged.
// - After a page has been shown, the next and the previous one are drawn ahead, so turning
//   the page is immediate. When pages are chosen faster than they are drawn, only the last
//   choice is shown.
// - A file that is missing or cannot be read is tried again every 5 seconds.
// - A presentation (PPTX) is converted to a PDF first; see PresentationConverter. That is not
//   tried again by itself, only by reload(); until then the pages shown before stay.
// The page is the setting `page` (from 1); a number beyond the end shows the last page.
class DocumentRenderer final : public media::PageRenderer {
    Q_OBJECT

public:
    // thread: the documents' thread; both must outlive this object. Without a converter only
    // PDFs can be shown.
    DocumentRenderer(QThread& thread, PresentationConverter* converter, const application::InputDefinition& input, QSize box,
                     QObject* parent = nullptr);
    ~DocumentRenderer() override;

    void start() override;
    void stop() override;
    void reload() override;
    void updateInput(const application::InputDefinition& input) override;
    // A page of a document cannot be operated.
    void interact(QEvent&) override {}
    void pageCommand(inputs::InputSource::PageCommand) override {}
    void textCommand(inputs::InputSource::TextCommand) override {}

private:
    class Worker;
    struct Shared;

    QThread& m_thread;
    PresentationConverter* m_converter;
    QString m_path;
    QSize m_box;
    std::shared_ptr<Shared> m_shared;
    Worker* m_worker = nullptr; // lives on m_thread while running
};

// Creates DocumentRenderers; owns the thread on which all documents are read and drawn.
class DocumentRendererFactory {
public:
    // converter: must outlive this object.
    explicit DocumentRendererFactory(PresentationConverter* converter = nullptr);
    ~DocumentRendererFactory(); // waits for a page that is being drawn

    [[nodiscard]] media::PageRendererFactory function();
    [[nodiscard]] QThread& thread() { return m_thread; }

private:
    PresentationConverter* m_converter;
    QThread m_thread;
};

} // namespace fusion::document
