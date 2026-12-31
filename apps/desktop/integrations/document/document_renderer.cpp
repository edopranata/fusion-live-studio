#include "document/document_renderer.h"

#include "document/pdf_file.h"
#include "document/presentation_converter.h"

#include <QCache>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QPainter>
#include <QPdfDocument>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <mutex>

namespace fusion::document {

namespace {

constexpr int kRepeatMs = 500; // a still picture, like the other still inputs
constexpr int kRetryMs = 5000;
constexpr int kKeptPages = 5;
constexpr int kMaxFrameSide = 4096;

int wantedPage(const application::InputDefinition& input)
{
    return application::documentPage(input);
}

} // namespace

// Between the renderer (UI thread) and its worker (documents' thread).
struct DocumentRenderer::Shared {
    std::mutex mutex;                  // held while the worker emits a signal of the owner
    DocumentRenderer* owner = nullptr; // null once stopped
    std::atomic<int> page{1};
    std::shared_ptr<const std::atomic<int>> fadeMs; // may be null: no fade
    int fps = 30;
};

class DocumentRenderer::Worker : public QObject {
public:
    Worker(std::shared_ptr<Shared> shared, PresentationConverter* converter, QString path, QSize box)
        : m_shared(std::move(shared)), m_converter(converter), m_path(std::move(path)), m_box(box)
    {
        m_pages.setMaxCost(kKeptPages);
        if (m_converter && application::isPresentationFile(m_path)) {
            connect(m_converter, &PresentationConverter::converted, this,
                    [this](const QString& presentation, const QString& error) {
                        if (presentation == m_path && m_converting) {
                            m_converting = false;
                            error.isEmpty() ? open() : notConverted(error);
                        }
                    });
        }
    }

    // reloading: asked for by the user; a presentation with a notice (fonts that were missing)
    // is converted again, as the reason may be gone.
    void open(bool reloading = false)
    {
        m_notice.clear();
        if (!application::isPresentationFile(m_path) || !QFileInfo(m_path).isFile()) {
            load(m_path);
            return;
        }
        if (!m_converter) {
            notConverted(tr("This build cannot show presentations. Save the presentation as PDF and add that."));
            return;
        }
        const QString pdf = m_converter->pdfFor(m_path);
        const QString notice = pdf.isEmpty() ? QString() : PresentationConverter::noticeFor(pdf);
        const bool again = reloading && !notice.isEmpty();
        if (!pdf.isEmpty() && !again) {
            m_notice = notice;
            m_converter->setShown(m_path, pdf);
            load(pdf);
            return;
        }
        m_retry.reset();
        m_converting = true;
        notConverted(m_converter->waitingMessage(m_path));
        m_converter->convert(m_path, again);
    }

    void load(const QString& file)
    {
        m_retry.reset();
        m_repeat.reset();
        m_document.reset(); // before its data
        m_data = std::make_unique<QBuffer>();
        m_document = std::make_unique<QPdfDocument>();
        m_pages.clear();
        m_shown = 0;
        const QPdfDocument::Error error = loadPdf(*m_document, *m_data, file);
        if (error != QPdfDocument::Error::None || m_document->pageCount() < 1) {
            m_document.reset();
            const QString message = errorText(error);
            notify([&](DocumentRenderer& owner) { emit owner.failed(message); });
            m_retry = std::make_unique<QTimer>();
            m_retry->setSingleShot(true);
            connect(m_retry.get(), &QTimer::timeout, this, [this]() { open(); });
            m_retry->start(kRetryMs);
            return;
        }
        const int count = m_document->pageCount();
        notify([count](DocumentRenderer& owner) {
            emit owner.loaded();
            emit owner.pageCountChanged(count);
        });
        m_repeat = std::make_unique<QTimer>();
        connect(m_repeat.get(), &QTimer::timeout, this, [this]() { send(); });
        m_repeat->start(kRepeatMs);
        show();
    }

    // Shows the page wanted now, if it is not shown yet.
    void show()
    {
        if (!m_document) {
            return;
        }
        const int page = wanted();
        if (page == m_shown) {
            return;
        }
        const QImage* image = pageImage(page);
        if (page != wanted()) {
            return; // another page was chosen meanwhile; its show() is waiting
        }
        m_shown = page;
        const QString problem = image ? m_notice : tr("Page %1 cannot be shown.").arg(page);
        notify([&](DocumentRenderer& owner) { emit owner.problem(problem); });
        if (image) {
            const int fade = m_shared->fadeMs ? m_shared->fadeMs->load() : 0;
            if (fade > 0 && !m_current.isNull()) {
                fadeTo(*image, fade);
            } else {
                m_fade.reset();
                m_current = *image;
                send();
                m_repeat->start(kRepeatMs);
            }
        }
        for (const int near : {page + 1, page - 1}) {
            // One by one, so a newly chosen page does not wait for both.
            QMetaObject::invokeMethod(this, [this, page, near]() {
                if (m_document && wanted() == page && near >= 1 && near <= m_document->pageCount()) {
                    pageImage(near);
                }
            }, Qt::QueuedConnection);
        }
    }

private:
    // From what is shown now to the page: a frame for each step until it is over.
    void fadeTo(const QImage& page, int ms)
    {
        m_from = m_current;
        m_to = page;
        m_fadeMs = ms;
        m_fadeClock.start();
        if (!m_fade) {
            m_fade = std::make_unique<QTimer>();
            connect(m_fade.get(), &QTimer::timeout, this, [this]() { fadeStep(); });
        }
        m_repeat->stop();
        m_fade->start(std::max(10, 1000 / std::max(1, m_shared->fps)));
        fadeStep();
    }

    void fadeStep()
    {
        const double t = std::min(1.0, m_fadeClock.elapsed() / double(m_fadeMs));
        if (t >= 1.0) {
            m_fade->stop();
            m_current = m_to;
            m_from = m_to = QImage();
            send();
            m_repeat->start(kRepeatMs);
            return;
        }
        // The new page at its size, the old one over it, fitted, fading out.
        QImage frame = m_to.copy();
        QPainter painter(&frame);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.setOpacity(1.0 - t);
        const QSize fitted = m_from.size().scaled(frame.size(), Qt::KeepAspectRatio);
        painter.drawImage(QRect(QPoint((frame.width() - fitted.width()) / 2, (frame.height() - fitted.height()) / 2), fitted),
                          m_from);
        painter.end();
        m_current = frame;
        send();
    }

    // The pages shown before stay, with the message.
    void notConverted(const QString& message)
    {
        const bool shown = m_document != nullptr;
        notify([&](DocumentRenderer& owner) { shown ? emit owner.problem(message) : emit owner.failed(message); });
    }

    static QString tr(const char* text) { return DocumentRenderer::tr(text); }

    QString errorText(QPdfDocument::Error error) const
    {
        const QString name = QFileInfo(m_path).fileName();
        if (!QFileInfo(m_path).isFile()) {
            return tr("The document '%1' was not found.").arg(name);
        }
        switch (error) {
        case QPdfDocument::Error::IncorrectPassword:
        case QPdfDocument::Error::UnsupportedSecurityScheme:
            return tr("The document '%1' is protected by a password. Save a copy without one.").arg(name);
        default:
            return tr("The document '%1' cannot be read.").arg(name);
        }
    }

    int wanted() const { return std::clamp(m_shared->page.load(), 1, m_document->pageCount()); }

    // The page drawn on white, from the pages kept or drawn now; null if it cannot be drawn.
    const QImage* pageImage(int page)
    {
        if (const QImage* kept = m_pages.object(page)) {
            return kept;
        }
        const QSizeF points = m_document->pagePointSize(page - 1);
        if (points.width() <= 0 || points.height() <= 0) {
            return nullptr;
        }
        const double scale = std::min({m_box.width() / points.width(), 2.0 * m_box.height() / points.height(),
                                       kMaxFrameSide / points.width(), kMaxFrameSide / points.height()});
        // Even sizes: the frames become NV12.
        const auto even = [scale](double length) { return std::max(2, qRound(length * scale / 2) * 2); };
        const QSize size(even(points.width()), even(points.height()));
        const QImage drawn = m_document->render(page - 1, size);
        if (drawn.isNull()) {
            return nullptr;
        }
        auto* image = new QImage(size, QImage::Format_ARGB32);
        image->fill(Qt::white);
        QPainter painter(image);
        painter.drawImage(QRect(QPoint(), size), drawn);
        painter.end();
        m_pages.insert(page, image);
        return image;
    }

    void send()
    {
        if (!m_current.isNull()) {
            notify([this](DocumentRenderer& owner) { emit owner.frameReady(m_current); });
        }
    }

    template <typename Emit>
    void notify(Emit emitSignal)
    {
        std::lock_guard lock(m_shared->mutex);
        if (m_shared->owner) {
            emitSignal(*m_shared->owner);
        }
    }

    std::shared_ptr<Shared> m_shared;
    PresentationConverter* m_converter;
    bool m_converting = false;
    QString m_notice; // about the whole document
    QString m_path;
    QSize m_box;
    std::unique_ptr<QBuffer> m_data; // the PDF in memory, before m_document (destroyed after it)
    std::unique_ptr<QPdfDocument> m_document;
    std::unique_ptr<QTimer> m_repeat;
    std::unique_ptr<QTimer> m_retry;
    std::unique_ptr<QTimer> m_fade;
    QElapsedTimer m_fadeClock;
    int m_fadeMs = 0;
    QImage m_from;
    QImage m_to;
    QCache<int, QImage> m_pages;
    QImage m_current;
    int m_shown = 0;
};

DocumentRenderer::DocumentRenderer(QThread& thread, PresentationConverter* converter,
                                   const application::InputDefinition& input, QSize box,
                                   std::shared_ptr<const std::atomic<int>> pageFadeMs, int fps, QObject* parent)
    : media::PageRenderer(parent), m_thread(thread), m_converter(converter),
      m_path(input.settings.value(QLatin1String(application::input_settings::kFilePath)).toString()),
      m_box(box), m_shared(std::make_shared<Shared>())
{
    m_shared->page = wantedPage(input);
    m_shared->fadeMs = std::move(pageFadeMs);
    m_shared->fps = std::clamp(fps, 1, 120);
}

DocumentRenderer::~DocumentRenderer()
{
    stop();
}

void DocumentRenderer::start()
{
    if (m_worker) {
        return;
    }
    {
        std::lock_guard lock(m_shared->mutex);
        m_shared->owner = this;
    }
    m_worker = new Worker(m_shared, m_converter, m_path, m_box);
    m_worker->moveToThread(&m_thread);
    QMetaObject::invokeMethod(m_worker, [worker = m_worker]() { worker->open(); }, Qt::QueuedConnection);
}

void DocumentRenderer::stop()
{
    {
        // Waits for a signal being emitted, not for a page being drawn.
        std::lock_guard lock(m_shared->mutex);
        m_shared->owner = nullptr;
    }
    if (m_worker) {
        m_worker->deleteLater();
        m_worker = nullptr;
    }
}

void DocumentRenderer::reload()
{
    if (m_worker) {
        QMetaObject::invokeMethod(m_worker, [worker = m_worker]() { worker->open(true); }, Qt::QueuedConnection);
    }
}

void DocumentRenderer::updateInput(const application::InputDefinition& input)
{
    m_shared->page = wantedPage(input);
    if (m_worker) {
        QMetaObject::invokeMethod(m_worker, [worker = m_worker]() { worker->show(); }, Qt::QueuedConnection);
    }
}

DocumentRendererFactory::DocumentRendererFactory(PresentationConverter* converter) : m_converter(converter)
{
    m_thread.setObjectName(QStringLiteral("fusion-documents"));
    m_thread.start(QThread::LowPriority);
}

DocumentRendererFactory::~DocumentRendererFactory()
{
    m_thread.quit();
    m_thread.wait();
}

media::PageRendererFactory DocumentRendererFactory::function()
{
    return [this](const application::InputDefinition& input, QSize box, int fps) {
        return std::make_unique<DocumentRenderer>(m_thread, m_converter, input, box, m_pageFadeMs, fps);
    };
}

} // namespace fusion::document
