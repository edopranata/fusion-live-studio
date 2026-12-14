#pragma once

#include <QQuickAsyncImageProvider>
#include <QThread>

namespace fusion::document {

class PresentationConverter;

// Small pictures of document pages for QML: image://document/<key>, see
// application::documentPageKey. Drawn on the documents' thread.
class DocumentThumbnailProvider final : public QQuickAsyncImageProvider {
public:
    // Name under which the provider is added to the QML engine.
    static constexpr auto kName = "document";

    // Both must outlive the QML engine this provider is added to. converter: knows the PDFs of
    // presentations.
    explicit DocumentThumbnailProvider(QThread& thread, PresentationConverter* converter = nullptr);
    ~DocumentThumbnailProvider() override;

    QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requestedSize) override;

private:
    class Worker;
    Worker* m_worker; // lives on the documents' thread
};

} // namespace fusion::document
