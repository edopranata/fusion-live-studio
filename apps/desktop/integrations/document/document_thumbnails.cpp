#include "document/document_thumbnails.h"

#include "application/input_definition.h"
#include "document/pdf_file.h"
#include "document/presentation_converter.h"

#include <QPainter>
#include <QPdfDocument>

#include <memory>
#include <utility>

namespace fusion::document {

namespace {

class Response final : public QQuickImageResponse {
public:
    void finish(QImage image)
    {
        m_image = std::move(image);
        emit finished(); // the engine deletes this afterwards
    }
    QQuickTextureFactory* textureFactory() const override
    {
        return QQuickTextureFactory::textureFactoryForImage(m_image);
    }
    QString errorString() const override
    {
        return m_image.isNull() ? QStringLiteral("The page cannot be drawn.") : QString();
    }

private:
    QImage m_image;
};

} // namespace

// Keeps the document used last open: thumbnails are asked for page after page.
class DocumentThumbnailProvider::Worker : public QObject {
public:
    explicit Worker(PresentationConverter* converter) : m_converter(converter) {}

    QImage draw(const QString& file, int page, QSize box)
    {
        const QString path = m_converter && application::isPresentationFile(file) ? m_converter->shown(file) : file;
        if (path != m_path || !m_document) {
            m_path = path;
            m_document.reset(); // before its data
            m_data = std::make_unique<QBuffer>();
            m_document = std::make_unique<QPdfDocument>();
            if (loadPdf(*m_document, *m_data, path) != QPdfDocument::Error::None) {
                m_document.reset();
                return {};
            }
        }
        const QSizeF points = m_document->pagePointSize(page - 1);
        if (page < 1 || page > m_document->pageCount() || points.isEmpty()) {
            return {};
        }
        const QSize size = points.scaled(box, Qt::KeepAspectRatio).toSize().expandedTo({1, 1});
        const QImage drawn = m_document->render(page - 1, size);
        if (drawn.isNull()) {
            return {};
        }
        QImage image(size, QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter(&image).drawImage(QPoint(), drawn);
        return image;
    }

private:
    PresentationConverter* m_converter;
    QString m_path;
    std::unique_ptr<QBuffer> m_data; // the PDF in memory, before m_document (destroyed after it)
    std::unique_ptr<QPdfDocument> m_document;
};

DocumentThumbnailProvider::DocumentThumbnailProvider(QThread& thread, PresentationConverter* converter)
    : m_worker(new Worker(converter))
{
    m_worker->moveToThread(&thread);
}

DocumentThumbnailProvider::~DocumentThumbnailProvider()
{
    m_worker->deleteLater();
}

QQuickImageResponse* DocumentThumbnailProvider::requestImageResponse(const QString& id, const QSize& requestedSize)
{
    auto* response = new Response;
    const std::pair<QString, int> key = application::documentPageFromKey(id);
    const QSize box(requestedSize.width() > 0 ? requestedSize.width() : 320,
                    requestedSize.height() > 0 ? requestedSize.height() : 320);
    QMetaObject::invokeMethod(m_worker, [worker = m_worker, response, key, box]() {
        response->finish(worker->draw(key.first, key.second, box));
    }, Qt::QueuedConnection);
    return response;
}

} // namespace fusion::document
