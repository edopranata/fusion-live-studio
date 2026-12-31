#include "document/document_renderer.h"
#include "document/document_thumbnails.h"
#include "document/open_fonts.h"
#include "document/presentation_converter.h"
#if defined(FUSION_HAS_WEBENGINE)
#include "document/web_slide_program.h"
#endif
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_runtime.h"
#include "inputs/input_source.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QPdfDocument>
#include <QPdfWriter>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QVideoFrame>

#include <gtest/gtest.h>

#include <atomic>
#include <mutex>

using namespace fusion;
using application::InputType;
using inputs::InputStatus;
namespace keys = application::input_settings;

namespace {

constexpr int kTimeoutMs = 10000;
const QList<QColor> kPages = {QColor(220, 30, 30), QColor(30, 200, 30), QColor(30, 30, 220), QColor(220, 200, 30)};

// A PDF with one colour per page: 16:9, except the last page, which is A4 in portrait.
void writePdf(const QString& path, const QList<QColor>& pages = kPages)
{
    QPdfWriter writer(path);
    writer.setPageMargins(QMarginsF());
    writer.setPageSize(QPageSize(QSizeF(160, 90), QPageSize::Millimeter));
    QPainter painter;
    for (qsizetype i = 0; i < pages.size(); ++i) {
        if (i == 3) {
            writer.setPageSize(QPageSize(QPageSize::A4));
        }
        if (i == 0) {
            painter.begin(&writer);
        } else {
            writer.newPage();
        }
        painter.fillRect(QRect(0, 0, writer.width(), writer.height()), pages.at(i));
    }
    painter.end();
}

class DocumentInputTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        ASSERT_TRUE(media::initializeGStreamer());
        ASSERT_TRUE(m_dir.isValid());
        m_path = m_dir.filePath(QStringLiteral("slides.pdf"));
        m_factory.setDocumentRendererFactory(m_documents.function());
    }
    void TearDown() override
    {
        if (m_source) {
            m_source->stopBlocking();
        }
    }

    void start(int page = 1)
    {
        m_input = application::makeInputDefinition(InputType::Document, QStringLiteral("Slides"),
                                                   QJsonObject{{QLatin1String(keys::kFilePath), m_path},
                                                               {QLatin1String(keys::kPage), page}});
        m_source = m_factory.create(m_input, {640, 360, {30, 1}});
        m_source->start();
    }
    void showPage(int page)
    {
        m_input.settings.insert(QLatin1String(keys::kPage), page);
        EXPECT_TRUE(m_source->updateDefinition(m_input)) << "changes without a restart";
    }
    QSize size() const { return m_source->lastFrame().size(); }
    bool shows(const QColor& wanted) const
    {
        return QTest::qWaitFor([&]() {
            const QVideoFrame& frame = m_source->lastFrame();
            if (!frame.isValid()) {
                return false;
            }
            const QImage image = frame.toImage();
            const QColor c = image.pixelColor(image.width() / 2, image.height() / 2);
            return std::abs(c.red() - wanted.red()) < 40 && std::abs(c.green() - wanted.green()) < 40 &&
                   std::abs(c.blue() - wanted.blue()) < 40;
        }, kTimeoutMs);
    }

    QTemporaryDir m_dir;
    QString m_path;
    document::DocumentRendererFactory m_documents; // outlives the sources
    media::GstInputSourceFactory m_factory{nullptr};
    application::InputDefinition m_input;
    std::unique_ptr<inputs::InputSource> m_source;
};

} // namespace

// Pages follow the project's transition (user request 2026-12-16): with a fade, the old page
// fades out over the new one; without, the new page replaces it at once.
TEST_F(DocumentInputTest, PagesFadeIntoEachOtherWhenThePageFadeIsSet)
{
    writePdf(m_path);
    m_documents.setPageFade(800);
    start(1);
    ASSERT_TRUE(shows(kPages.at(0)));
    showPage(2); // red to green
    bool between = false;
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < 2000 && !between) {
        QTest::qWait(20);
        const QVideoFrame& frame = m_source->lastFrame();
        if (frame.isValid()) {
            const QColor c = frame.toImage().pixelColor(320, 180);
            between = c.red() > 70 && c.red() < 180 && c.green() > 60 && c.green() < 160;
        }
    }
    EXPECT_TRUE(between) << "a mix of both pages during the fade";
    EXPECT_TRUE(shows(kPages.at(1))) << "the new page at the end";

    m_documents.setPageFade(0);
    showPage(3);
    clock.restart();
    ASSERT_TRUE(shows(kPages.at(2)));
    EXPECT_LT(clock.elapsed(), 400) << "at once without a fade";
}

TEST_F(DocumentInputTest, ShowsTheChosenPageWithoutRestart)
{
    writePdf(m_path);
    start(2);
    ASSERT_TRUE(shows(kPages.at(1)));
    EXPECT_EQ(m_source->status(), InputStatus::Running);
    EXPECT_EQ(m_source->playback().pageCount, 4);
    EXPECT_EQ(size(), QSize(640, 360));

    QSignalSpy status(m_source.get(), &inputs::InputSource::statusChanged);
    showPage(3);
    EXPECT_TRUE(shows(kPages.at(2)));
    showPage(1);
    EXPECT_TRUE(shows(kPages.at(0)));
    showPage(99); // the last page
    EXPECT_TRUE(shows(kPages.at(3)));
    EXPECT_EQ(status.count(), 0) << "the input keeps running";
    // Portrait: the shape of the page, up to twice as high as the project.
    EXPECT_EQ(size().height(), 720);
    EXPECT_NEAR(size().width(), 720 * 210 / 297, 2);
}

TEST_F(DocumentInputTest, OnlyTheLastOfManyChoicesStays)
{
    writePdf(m_path);
    start();
    ASSERT_TRUE(shows(kPages.at(0)));
    for (int i = 0; i < 60; ++i) {
        showPage(1 + i % 4);
    }
    showPage(2);
    EXPECT_TRUE(shows(kPages.at(1)));
    QTest::qWait(700);
    EXPECT_TRUE(shows(kPages.at(1)));
}

TEST_F(DocumentInputTest, MissingFileIsReportedAndShownWhenItAppears)
{
    start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_source->status() == InputStatus::Disconnected; }, kTimeoutMs));
    EXPECT_TRUE(m_source->statusMessage().contains(QStringLiteral("slides.pdf")));
    writePdf(m_path);
    EXPECT_TRUE(shows(kPages.at(0)));
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_source->status() == InputStatus::Running; }, kTimeoutMs));
}

TEST_F(DocumentInputTest, DamagedFileIsReported)
{
    QFile file(m_path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("this is not a PDF");
    file.close();
    start();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_source->status() == InputStatus::Disconnected; }, kTimeoutMs));
    EXPECT_TRUE(m_source->statusMessage().contains(QStringLiteral("cannot be read")));
}

TEST_F(DocumentInputTest, StopsAtAnyMoment)
{
    writePdf(m_path);
    for (int i = 0; i < 25; ++i) {
        start(1 + i % 4);
        QTest::qWait(i * 3);
        showPage(1 + (i + 1) % 4);
        if (i % 2) {
            m_source->stopBlocking();
        }
        m_source.reset();
    }
}

TEST_F(DocumentInputTest, WithoutQtPdfTheInputSaysSo)
{
    m_factory.setDocumentRendererFactory({});
    start();
    EXPECT_EQ(m_source->status(), InputStatus::Error);
    EXPECT_TRUE(m_source->statusMessage().contains(QStringLiteral("Qt PDF")));
}

TEST_F(DocumentInputTest, ThumbnailsOfPages)
{
    writePdf(m_path);
    document::DocumentThumbnailProvider provider(m_documents.thread());
    const auto thumbnail = [&](const QString& key) {
        std::unique_ptr<QQuickImageResponse> response(provider.requestImageResponse(key, QSize(160, 160)));
        QSignalSpy finished(response.get(), &QQuickImageResponse::finished);
        EXPECT_TRUE(finished.count() > 0 || finished.wait(kTimeoutMs));
        std::unique_ptr<QQuickTextureFactory> texture(response->textureFactory());
        return texture ? texture->image() : QImage();
    };
    const QImage image = thumbnail(application::documentPageKey(m_path, 3));
    EXPECT_EQ(image.size(), QSize(160, 90));
    EXPECT_GT(image.pixelColor(80, 45).blue(), 180);
    EXPECT_TRUE(thumbnail(application::documentPageKey(m_path, 9)).isNull());
    EXPECT_TRUE(thumbnail(QStringLiteral("nonsense")).isNull());
}

namespace {

// Stands in for PowerPoint: "converts" to a PDF with the given pages.
struct FakeProgram {
    std::atomic<int> runs{0};
    std::atomic<bool> fails{false};
    std::atomic<bool> hangs{false};
    std::mutex mutex;
    QList<QColor> pages = kPages;
    QString copy;
    QString notice;
};

class FakeSlideProgram final : public document::SlideProgram {
public:
    explicit FakeSlideProgram(FakeProgram& state, QString id) : m_state(state), m_id(std::move(id)) {}
    QString id() const override { return m_id; }
    QString waitingMessage(const QString& name) const override { return name + QStringLiteral(" is being converted"); }
    core::Result<QString> convert(const QString& presentation, const QString& pdf,
                                  const std::atomic<bool>& cancelled) override
    {
        ++m_state.runs;
        while (m_state.hangs && !cancelled) {
            QThread::msleep(5);
        }
        if (cancelled || m_state.fails) {
            return core::makeError(core::ErrorCode::IoError, QStringLiteral("test"), QStringLiteral("No PowerPoint."));
        }
        std::lock_guard lock(m_state.mutex);
        m_state.copy = presentation;
        writePdf(pdf, m_state.pages);
        return m_state.notice;
    }

private:
    FakeProgram& m_state;
    QString m_id;
};

class PresentationInputTest : public DocumentInputTest {
protected:
    void SetUp() override
    {
        DocumentInputTest::SetUp();
        m_path = m_dir.filePath(QStringLiteral("slides.pptx"));
        writeDeck("one");
        m_factory.setDocumentRendererFactory(m_converted.function());
    }
    void TearDown() override
    {
        DocumentInputTest::TearDown();
        m_source.reset();
    }
    void writeDeck(const QByteArray& content)
    {
        QFile file(m_path);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write(content);
    }
    std::unique_ptr<document::PresentationConverter> makeConverter()
    {
        document::SlidePrograms programs;
        programs.push_back(std::make_unique<FakeSlideProgram>(m_program, QStringLiteral("one")));
        programs.push_back(std::make_unique<FakeSlideProgram>(m_other, QStringLiteral("two")));
        return std::make_unique<document::PresentationConverter>(std::move(programs),
                                                                 m_dir.filePath(QStringLiteral("converted")));
    }
    bool message(const QString& text) const
    {
        return QTest::qWaitFor([&]() { return m_source->statusMessage().contains(text); }, kTimeoutMs);
    }

    FakeProgram m_program;
    FakeProgram m_other;
    std::unique_ptr<document::PresentationConverter> m_converter = makeConverter();
    document::DocumentRendererFactory m_converted{m_converter.get()};
};

} // namespace

TEST_F(PresentationInputTest, IsConvertedOnceAndShownLikeAPdf)
{
    start(2);
    EXPECT_TRUE(shows(kPages.at(1)));
    EXPECT_EQ(m_source->playback().pageCount, 4);
    showPage(3);
    EXPECT_TRUE(shows(kPages.at(2)));
    EXPECT_NE(m_program.copy, m_path) << "the program never gets the user's file";
    EXPECT_FALSE(QFile::exists(m_program.copy));
    EXPECT_EQ(m_converter->shown(m_path), m_converter->pdfFor(m_path));

    m_source->stopBlocking();
    start(1);
    EXPECT_TRUE(shows(kPages.at(0)));
    EXPECT_EQ(m_program.runs, 1);
    // Also after the application was started again.
    const auto again = makeConverter();
    EXPECT_FALSE(again->pdfFor(m_path).isEmpty());
}

TEST_F(PresentationInputTest, ReloadShowsAChangedPresentationAndKeepsTheOldMeanwhile)
{
    start(1);
    ASSERT_TRUE(shows(kPages.at(0)));
    writeDeck("changed, longer");
    m_program.hangs = true;
    {
        std::lock_guard lock(m_program.mutex);
        m_program.pages = {kPages.at(2), kPages.at(1)};
    }
    m_source->reload();
    EXPECT_TRUE(message(QStringLiteral("being converted")));
    EXPECT_EQ(m_source->status(), InputStatus::Running);
    showPage(2); // pages of the old version still turn
    EXPECT_TRUE(shows(kPages.at(1)));
    showPage(1);
    EXPECT_TRUE(shows(kPages.at(0)));
    m_program.hangs = false;
    EXPECT_TRUE(shows(kPages.at(2)));
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_source->playback().pageCount == 2; }, kTimeoutMs));
    EXPECT_TRUE(m_source->statusMessage().isEmpty());
}

TEST_F(PresentationInputTest, FailureIsReportedAndTriedAgainOnlyOnReload)
{
    m_program.fails = true;
    start();
    EXPECT_TRUE(message(QStringLiteral("No PowerPoint.")));
    EXPECT_EQ(m_source->status(), InputStatus::Disconnected);
    QTest::qWait(5500);
    EXPECT_EQ(m_program.runs, 1);
    m_program.fails = false;
    m_source->reload();
    EXPECT_TRUE(shows(kPages.at(0)));
}

TEST_F(PresentationInputTest, QuittingDoesNotWaitForTheProgram)
{
    m_program.hangs = true;
    start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_program.runs > 0; }, kTimeoutMs));
    m_source->stopBlocking();
    m_source.reset();
    QElapsedTimer time;
    time.start();
    m_converter.reset();
    EXPECT_LT(time.elapsed(), 2000);
}

TEST_F(PresentationInputTest, TheChosenProgramConverts)
{
    m_other.pages = {kPages.at(3), kPages.at(2)};
    start(1);
    ASSERT_TRUE(shows(kPages.at(0)));
    m_converter->setProgram(QStringLiteral("two"));
    m_source->reload();
    EXPECT_TRUE(shows(kPages.at(3)));
    m_converter->setProgram(QStringLiteral("one")); // its PDF was kept
    m_source->reload();
    EXPECT_TRUE(shows(kPages.at(0)));
    m_converter->setProgram(QStringLiteral("unknown"));
    EXPECT_FALSE(m_converter->pdfFor(m_path).isEmpty());
    EXPECT_EQ(m_program.runs, 1);
    EXPECT_EQ(m_other.runs, 1);
}

TEST_F(PresentationInputTest, ANoticeIsShownAndReloadConvertsAgain)
{
    m_program.notice = QStringLiteral("Fonts not available: Aptos.");
    start(1);
    ASSERT_TRUE(shows(kPages.at(0)));
    EXPECT_TRUE(message(QStringLiteral("Aptos")));
    EXPECT_EQ(m_source->status(), InputStatus::Running);
    showPage(2);
    EXPECT_TRUE(shows(kPages.at(1)));
    EXPECT_TRUE(message(QStringLiteral("Aptos"))) << "on every page";
    m_source->stopBlocking();
    start(1);
    EXPECT_TRUE(message(QStringLiteral("Aptos"))) << "also without converting";
    EXPECT_EQ(m_program.runs, 1);
    {
        std::lock_guard lock(m_program.mutex);
        m_program.notice.clear();
    }
    m_source->reload();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_program.runs == 2 && m_source->statusMessage().isEmpty(); }, kTimeoutMs))
        << "runs " << m_program.runs << ", message: " << m_source->statusMessage().toStdString();
    m_source->reload(); // nothing to improve any more
    QTest::qWait(200);
    EXPECT_EQ(m_program.runs, 2);
}

namespace {

// A font catalog on this computer: family (as asked for) -> style sheet; anything else is 400.
class FakeCatalog {
public:
    FakeCatalog()
    {
        EXPECT_TRUE(m_server.listen(QHostAddress::LocalHost));
        QObject::connect(&m_server, &QTcpServer::newConnection, &m_server, [this]() {
            while (QTcpSocket* socket = m_server.nextPendingConnection()) {
                QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket]() {
                    const QString path = QString::fromLatin1(socket->readLine().split(' ').value(1));
                    asked << QUrl::fromPercentEncoding(path.toLatin1());
                    const QByteArray body = answer(asked.last());
                    socket->write((body.isEmpty() ? "HTTP/1.1 400 Bad Request" : "HTTP/1.1 200 OK") +
                                  QByteArray("\r\nConnection: close\r\nContent-Length: ") +
                                  QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }
    QString address(const QString& path) const
    {
        return QStringLiteral("http://127.0.0.1:%1/%2").arg(m_server.serverPort()).arg(path);
    }
    document::FontCatalog catalog() const { return {address(QStringLiteral("css2")), address(QStringLiteral("s/"))}; }
    void add(const QString& family, const QString& file, const QString& style = QStringLiteral("normal"), int weight = 400)
    {
        m_css[family] += QStringLiteral("@font-face { font-family: '%1'; font-style: %2; font-weight: %3; src: url(%4) "
                                        "format('truetype'); }\n").arg(family, style).arg(weight).arg(address(file));
    }

    QStringList asked;
    QByteArray font = QByteArray("\0\1\0\0", 4) + "font data";

private:
    QByteArray answer(const QString& path) const
    {
        if (path.startsWith(QStringLiteral("/s/")) || path.startsWith(QStringLiteral("/l/"))) {
            return font;
        }
        const QString family = path.section(QStringLiteral("family="), 1).section(u':', 0, 0);
        return m_css.value(family).toUtf8();
    }

    QTcpServer m_server;
    QHash<QString, QString> m_css;
};

document::OpenFonts::Found findFonts(document::OpenFonts& fonts, const QStringList& names)
{
    document::OpenFonts::Found result;
    bool done = false;
    QObject context;
    fonts.find(names, &context, [&](const document::OpenFonts::Found& found) {
        result = found;
        done = true;
    });
    EXPECT_FALSE(done) << "answers later";
    EXPECT_TRUE(QTest::qWaitFor([&]() { return done; }, 15000));
    return result;
}

} // namespace

TEST(OpenFontsTest, CandidatesForNames)
{
    using document::FontCandidate;
    const auto of = [](const char* name) { return document::fontCandidates(QString::fromLatin1(name)); };
    EXPECT_EQ(of("Calibri"), (QList<FontCandidate>{{QStringLiteral("Carlito"), 400}})) << "never the original";
    EXPECT_EQ(of("Poppins"), (QList<FontCandidate>{{QStringLiteral("Poppins"), 400}}));
    EXPECT_EQ(of("Montserrat SemiBold"), (QList<FontCandidate>{{QStringLiteral("Montserrat SemiBold"), 400},
                                                               {QStringLiteral("Montserrat"), 600}}));
    EXPECT_EQ(of("Inter Extra Light").last(), (FontCandidate{QStringLiteral("Inter"), 200}));
    EXPECT_TRUE(of("  ").isEmpty());
}

TEST(OpenFontsTest, DownloadsOnceAndOnlyFreeFonts)
{
    FakeCatalog catalog;
    catalog.add(QStringLiteral("Open Sans"), QStringLiteral("s/a.ttf"));
    catalog.add(QStringLiteral("Open Sans"), QStringLiteral("s/b.ttf"), QStringLiteral("italic"), 700);
    catalog.add(QStringLiteral("Verdana"), QStringLiteral("l/font?kit=x")); // known, but not free
    QTemporaryDir directory;
    {
        document::OpenFonts fonts(directory.path(), catalog.catalog());
        const auto found = findFonts(fonts, {QStringLiteral("Open Sans"), QStringLiteral("Verdana"), QStringLiteral("Aptos")});
        ASSERT_EQ(found.files.size(), 2);
        EXPECT_EQ(found.files.first().data, catalog.font);
        EXPECT_TRUE(found.files.last().bold && found.files.last().italic);
        EXPECT_EQ(found.missing, (QStringList{QStringLiteral("Aptos"), QStringLiteral("Verdana")}));
        EXPECT_TRUE(found.unreachable.isEmpty());
        EXPECT_TRUE(catalog.asked.filter(QStringLiteral("/l/")).isEmpty());
    }
    catalog.asked.clear();
    document::OpenFonts offline(directory.path(), catalog.catalog());
    offline.setDownloads(false);
    const auto found = findFonts(offline, {QStringLiteral("Open Sans"), QStringLiteral("Lobster")});
    EXPECT_EQ(found.files.size(), 2) << "kept";
    EXPECT_EQ(found.unreachable, QStringList{QStringLiteral("Lobster")});
    EXPECT_TRUE(catalog.asked.isEmpty());
}

TEST(OpenFontsTest, NoConnectionAndNoFont)
{
    FakeCatalog catalog;
    catalog.add(QStringLiteral("Lobster"), QStringLiteral("s/a.ttf"));
    catalog.font = "<html>not a font</html>";
    QTemporaryDir directory;
    document::OpenFonts fonts(directory.path(), catalog.catalog());
    EXPECT_EQ(findFonts(fonts, {QStringLiteral("Lobster")}).unreachable.size(), 1);
    catalog.font = QByteArray("\0\1\0\0", 4);
    EXPECT_EQ(findFonts(fonts, {QStringLiteral("Lobster")}).files.size(), 1) << "tried again";
    document::OpenFonts nowhere(directory.filePath(QStringLiteral("other")),
                                {QStringLiteral("http://127.0.0.1:1/css2"), QStringLiteral("http://127.0.0.1:1/s/")});
    const auto found = findFonts(nowhere, {QStringLiteral("Lobster"), QStringLiteral("../../x")});
    EXPECT_EQ(found.unreachable.size(), 2);
    EXPECT_TRUE(found.files.isEmpty());
}

// Opens PowerPoint on this Mac; macOS asks once whether the terminal may control it.
TEST(PowerPointTest, ConvertsAPresentation)
{
    const QString deck = qEnvironmentVariable("FUSION_TEST_PPTX");
    if (deck.isEmpty()) {
        GTEST_SKIP() << "set FUSION_TEST_PPTX to a presentation to convert it with PowerPoint";
    }
    QTemporaryDir directory;
    document::SlidePrograms programs;
    programs.push_back(document::powerPoint());
    document::PresentationConverter converter(std::move(programs), directory.path());
    QSignalSpy done(&converter, &document::PresentationConverter::converted);
    converter.convert(deck);
    ASSERT_TRUE(done.wait(50000));
    EXPECT_EQ(done.first().at(1).toString(), QString());
    EXPECT_FALSE(converter.pdfFor(deck).isEmpty());
}

#if defined(FUSION_HAS_WEBENGINE)
namespace {

struct BuiltIn {
    QTemporaryDir directory;
    FakeCatalog catalog; // the tests do not ask Google
    document::OpenFonts fonts;
    std::unique_ptr<document::PresentationConverter> converter;

    BuiltIn()
        : fonts(directory.filePath(QStringLiteral("fonts")),
                qEnvironmentVariableIsSet("FUSION_TEST_SLIDES") ? document::FontCatalog() : catalog.catalog())
    {
        document::SlidePrograms programs;
        programs.push_back(std::make_unique<document::WebSlideProgram>(fonts));
        converter = std::make_unique<document::PresentationConverter>(std::move(programs), directory.path());
    }
    // The error; empty if converted.
    QString convert(const QString& path)
    {
        QSignalSpy done(converter.get(), &document::PresentationConverter::converted);
        converter->convert(path);
        return done.wait(50000) ? done.first().at(1).toString() : QStringLiteral("no answer");
    }
};

} // namespace

// Real files: FUSION_TEST_SLIDES=<folder with .pptx files>; the pictures of their pages are
// written next to them.
TEST(SlideRendererTest, ConvertsTheFilesOfAFolder)
{
    const QDir folder(qEnvironmentVariable("FUSION_TEST_SLIDES", QStringLiteral("-")));
    const QStringList files = folder.entryList({QStringLiteral("*.pptx")}, QDir::Files);
    if (files.isEmpty()) {
        GTEST_SKIP() << "set FUSION_TEST_SLIDES to a folder with .pptx files";
    }
    BuiltIn builtIn;
    for (const QString& file : files) {
        const QString path = folder.filePath(file);
        ASSERT_EQ(builtIn.convert(path), QString()) << file.toStdString();
        QPdfDocument pdf;
        ASSERT_EQ(pdf.load(builtIn.converter->pdfFor(path)), QPdfDocument::Error::None);
        for (int i = 0; i < pdf.pageCount(); ++i) {
            const QSizeF points = pdf.pagePointSize(i);
            pdf.render(i, (points * (1280 / points.width())).toSize()).convertToFormat(QImage::Format_RGB32)
                .save(path + QStringLiteral(".%1.png").arg(i + 1));
        }
    }
}

TEST(SlideRendererTest, DrawsEverySlideOnItsPage)
{
    BuiltIn builtIn;
    const QString path = QStringLiteral(FUSION_TEST_DATA "/slides.pptx");
    QElapsedTimer time;
    time.start();
    ASSERT_EQ(builtIn.convert(path), QString());
    EXPECT_LT(time.elapsed(), 14000) << "nothing may wait for its time-out";
    const QString notice = document::PresentationConverter::noticeFor(builtIn.converter->pdfFor(path));
    EXPECT_FALSE(builtIn.catalog.asked.isEmpty());
    EXPECT_TRUE(notice.startsWith(QStringLiteral("Fonts not available"))) << notice.toStdString();
    QPdfDocument pdf;
    ASSERT_EQ(pdf.load(builtIn.converter->pdfFor(path)), QPdfDocument::Error::None);
    ASSERT_EQ(pdf.pageCount(), 2);
    for (int i = 0; i < 2; ++i) {
        EXPECT_NEAR(pdf.pagePointSize(i).width(), 960, 1);
        EXPECT_NEAR(pdf.pagePointSize(i).height(), 540, 1);
    }
    // The first column of the chart, full-grown.
    const QImage chart = pdf.render(1, QSize(1280, 720));
    const QColor column = chart.pixelColor(220, 460);
    EXPECT_GT(column.red(), 200);
    EXPECT_LT(column.green(), 60);
    EXPECT_EQ(pdf.render(0, QSize(1280, 720)).pixelColor(700, 320).blue() > 200, true) << "shapes of the first slide";
}

TEST(SlideRendererTest, ReportsWhatIsNoPresentation)
{
    BuiltIn builtIn;
    const auto write = [&](const QString& name) {
        const QString path = builtIn.directory.filePath(name);
        QFile file(path);
        EXPECT_TRUE(file.open(QIODevice::WriteOnly));
        file.write("this is not a presentation");
        return path;
    };
    EXPECT_TRUE(builtIn.convert(write(QStringLiteral("a.pptx"))).contains(QStringLiteral("could not be converted")));
    EXPECT_TRUE(builtIn.convert(write(QStringLiteral("b.ppt"))).contains(QStringLiteral(".pptx")));
}

TEST(SlideRendererTest, CanBeGivenUpAtAnyMoment)
{
    for (int i = 0; i < 6; ++i) {
        BuiltIn builtIn;
        const QString path = builtIn.directory.filePath(QStringLiteral("a.pptx"));
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(200000, 'x'));
        file.close();
        builtIn.converter->convert(path);
        QTest::qWait(i * 60);
        QElapsedTimer time;
        time.start();
        builtIn.converter.reset();
        EXPECT_LT(time.elapsed(), 3000);
    }
}
#endif
