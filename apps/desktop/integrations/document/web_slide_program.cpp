#include "document/web_slide_program.h"

#include "core/logging.h"
#include "document/open_fonts.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPageLayout>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineSettings>
#include <QWebEngineUrlRequestInterceptor>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <utility>

namespace fusion::document {

using core::ErrorCode;
using core::makeError;

namespace {

const QString kModule = QStringLiteral("document");
constexpr qsizetype kPartBytes = 3 * 1024 * 1024; // a multiple of 3: parts of base64 stand alone
constexpr int kTimeoutMs = 5 * 60 * 1000;

QString tr(const char* text)
{
    return QCoreApplication::translate("fusion::document::WebSlideProgram", text);
}

// What the waiting thread and the UI thread share.
struct Outcome {
    std::mutex mutex;
    std::condition_variable changed;
    std::optional<QString> error; // set when done; empty: the PDF is written
    QString notice;               // for the user

    void finish(const QString& text)
    {
        {
            std::lock_guard lock(mutex);
            if (!error) {
                error = text;
            }
        }
        changed.notify_all();
    }
};

// Presentations come from others: nothing in them may load something from outside.
class OwnFilesOnly final : public QWebEngineUrlRequestInterceptor {
public:
    using QWebEngineUrlRequestInterceptor::QWebEngineUrlRequestInterceptor;
    void interceptRequest(QWebEngineUrlRequestInfo& info) override
    {
        const QString scheme = info.requestUrl().scheme();
        if (scheme != QStringLiteral("qrc") && scheme != QStringLiteral("blob") && scheme != QStringLiteral("data")) {
            info.block(true);
        }
    }
};

class Page final : public QWebEnginePage {
public:
    using QWebEnginePage::QWebEnginePage;

protected:
    void javaScriptConsoleMessage(JavaScriptConsoleMessageLevel level, const QString& message, int, const QString&) override
    {
        if (level != InfoMessageLevel) {
            qCWarning(lcMedia).noquote() << "Slides page:" << message.left(300);
        }
    }
};

} // namespace

class WebSlideProgram::Job {
public:
    Job(OpenFonts& fonts, std::shared_ptr<Outcome> outcome, QByteArray data, QString pdf)
        : m_fonts(fonts), m_outcome(std::move(outcome)), m_data(std::move(data)), m_pdf(std::move(pdf)),
          m_page(&m_profile)
    {
        m_profile.setUrlRequestInterceptor(&m_filter);
        QObject::connect(&m_page, &QWebEnginePage::loadFinished, &m_page, [this](bool ok) {
            ok ? send() : m_outcome->finish(QStringLiteral("the page was not loaded"));
        });
        QObject::connect(&m_page, &QWebEnginePage::titleChanged, &m_page, [this](const QString& title) { told(title); });
        QObject::connect(&m_page, &QWebEnginePage::renderProcessTerminated, &m_page,
                         [this]() { m_outcome->finish(QStringLiteral("the web engine stopped")); });
        QObject::connect(&m_page, &QWebEnginePage::pdfPrintingFinished, &m_page, [this](const QString&, bool ok) {
            m_outcome->finish(ok ? QString() : QStringLiteral("the PDF was not written"));
        });
        m_page.load(QUrl(QStringLiteral("qrc:/fusion/document/slides_page.html")));
    }

private:
    void send()
    {
        for (qsizetype at = 0; at < m_data.size(); at += kPartBytes) {
            m_page.runJavaScript(QStringLiteral("part('%1')").arg(
                QString::fromLatin1(QByteArrayView(m_data).sliced(at, std::min(kPartBytes, m_data.size() - at))
                                        .toByteArray().toBase64())));
        }
        m_data.clear();
        m_page.runJavaScript(QStringLiteral("draw(); 0"));
    }

    void told(const QString& title)
    {
        if (title.startsWith(QStringLiteral("fonts "))) {
            QStringList names;
            for (const QJsonValue& name : QJsonDocument::fromJson(title.mid(6).toUtf8()).array()) {
                names << name.toString().left(60);
            }
            m_fonts.find(names, &m_page, [this](const OpenFonts::Found& found) { give(found); });
            return;
        }
        if (title.startsWith(QStringLiteral("failed "))) {
            m_outcome->finish(title.mid(7).left(300));
            return;
        }
        const QStringList words = title.split(u' ');
        if (words.size() != 4 || words.first() != QStringLiteral("ready") || m_printing) {
            return;
        }
        m_printing = true;
        // CSS pixels are 1/96 inch, points 1/72. QPageSize keeps portrait sizes as they are given.
        const QSizeF points(words.at(2).toInt() * 0.75, words.at(3).toInt() * 0.75);
        const QPageSize size(points, QPageSize::Point, {}, QPageSize::ExactMatch);
        m_page.printToPdf(m_pdf, QPageLayout(size, QPageLayout::Portrait, QMarginsF()));
    }

    void give(const OpenFonts::Found& found)
    {
        QStringList notice;
        if (!found.missing.isEmpty()) {
            notice << tr("Fonts not available, replaced by others: %1.").arg(found.missing.join(QStringLiteral(", ")));
        }
        if (!found.unreachable.isEmpty()) {
            notice << (m_fonts.downloads()
                           ? tr("Fonts not downloaded, replaced by others: %1. Check the internet connection, then "
                                "choose Reload Document.")
                           : tr("Fonts not on this computer, replaced by others: %1. Downloading is switched off in "
                                "Application Settings."))
                          .arg(found.unreachable.join(QStringLiteral(", ")));
        }
        {
            std::lock_guard lock(m_outcome->mutex);
            m_outcome->notice = notice.join(u'\n');
        }
        QJsonArray list;
        for (const FontFile& font : found.files) {
            list.append(QJsonObject{{QStringLiteral("name"), font.name},
                                    {QStringLiteral("bold"), font.bold},
                                    {QStringLiteral("italic"), font.italic},
                                    {QStringLiteral("data"), QString::fromLatin1(font.data.toBase64())}});
        }
        m_page.runJavaScript(QStringLiteral("fonts(%1); 0").arg(
            QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact))));
    }

    OpenFonts& m_fonts;
    std::shared_ptr<Outcome> m_outcome;
    QByteArray m_data;
    QString m_pdf;
    bool m_printing = false;
    OwnFilesOnly m_filter;
    QWebEngineProfile m_profile; // off the record; must outlive the page
    Page m_page;
};

WebSlideProgram::WebSlideProgram(OpenFonts& fonts) : m_fonts(fonts), m_ui(new QObject) {}

WebSlideProgram::~WebSlideProgram()
{
    m_job.reset();
    delete m_ui; // drops what was posted to it
}

QString WebSlideProgram::waitingMessage(const QString& name) const
{
    return tr("Converting '%1'… Large files take up to a minute.").arg(name);
}

core::Result<QString> WebSlideProgram::convert(const QString& presentation, const QString& pdf,
                                               const std::atomic<bool>& cancelled)
{
    if (!presentation.endsWith(QStringLiteral(".pptx"), Qt::CaseInsensitive)) {
        return makeError(ErrorCode::InvalidArgument, kModule, tr("Old PowerPoint files (.ppt) cannot be converted."),
                         tr("Save the presentation as .pptx, or choose Microsoft PowerPoint in Application Settings."));
    }
    QFile file(presentation);
    if (!file.open(QIODevice::ReadOnly)) {
        return makeError(ErrorCode::IoError, kModule, tr("The presentation cannot be read."));
    }
    const auto outcome = std::make_shared<Outcome>();
    QMetaObject::invokeMethod(m_ui, [this, outcome, data = file.readAll(), pdf]() {
        m_job = std::make_unique<Job>(m_fonts, outcome, data, pdf);
    }, Qt::QueuedConnection);

    QElapsedTimer time;
    time.start();
    std::optional<QString> error;
    while (!error && !cancelled && time.elapsed() < kTimeoutMs) {
        std::unique_lock lock(outcome->mutex);
        outcome->changed.wait_for(lock, std::chrono::milliseconds(100), [&]() { return outcome->error.has_value(); });
        error = outcome->error;
    }
    if (cancelled) { // the UI thread may be waiting for this one; the destructor ends the job
        return makeError(ErrorCode::IoError, kModule, tr("The conversion was cancelled."));
    }
    QMetaObject::invokeMethod(m_ui, [this]() { m_job.reset(); }, Qt::QueuedConnection);
    if (error && error->isEmpty()) {
        std::lock_guard lock(outcome->mutex);
        return outcome->notice;
    }
    qCWarning(lcMedia).noquote() << "Presentation not converted:" << error.value_or(QStringLiteral("no answer in time"));
    return makeError(ErrorCode::InvalidData, kModule, tr("The presentation could not be converted."),
                     tr("Choose Microsoft PowerPoint in Application Settings, or save it as PDF and add that."));
}

} // namespace fusion::document
