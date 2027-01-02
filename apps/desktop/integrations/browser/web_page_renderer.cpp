#include "browser/web_page_renderer.h"

#include "application/text_input.h"
#include "audio/stream_mixer.h"
#include "core/logging.h"

#include <QGuiApplication>
#include <QCoreApplication>
#include <QJsonArray>
#include <QFile>
#include <QBuffer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QScreen>
#include <QThread>
#include <QWheelEvent>
#include <QtWebEngineCore/QWebEngineUrlRequestJob>
#include <QtWebEngineCore/QWebEngineUrlScheme>
#include <QtWebEngineCore/QWebEngineUrlSchemeHandler>
#include <QtWebEngineQuick/qquickwebengineprofile.h>
#include <QtWebEngineQuick/qtwebenginequickglobal.h>
#include <rhi/qrhi.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <utility>

#ifdef Q_OS_MACOS
extern "C" void* objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void* pool);
#endif

namespace fusion::browser {

namespace keys = application::input_settings;

namespace {

constexpr int kRetryMs = 5000;
#ifdef _WIN32
// Arrival jitter allowed to a page's sound that passes the page's main thread (Windows).
// Such blocks came up to ~270 ms apart on YouTube (user's check 2027-01-02, 0.6.0): 250 ms
// was just short, so it gets 400 ms.
constexpr int kMainThreadSoundJitterMs = 400;
#endif

// The page view; loadFinished reports the end of every load to C++.
constexpr auto kViewQml = R"qml(
import QtQuick
import QtWebEngine

WebEngineView {
    signal loadFinished(bool ok, string error)
    signal soundBlock(string message)
    // With the page's sound: captured in the page (page_sound.js), never played here.
    property string soundScript
    audioMuted: true
    Component.onCompleted: {
        if (soundScript.length === 0)
            return
        const script = WebEngine.script()
        script.name = "fusion-page-sound"
        script.sourceCode = soundScript
        script.injectionPoint = WebEngineScript.DocumentCreation
        script.worldId = WebEngineScript.MainWorld
        script.runsOnSubFrames = true
        userScripts.insert(script)
    }
    // Tests only (FUSION_TEST_LOCAL_PAGES_REMOTE): their pages are local files, which may not
    // load from other schemes, such as fusion-sound: for the page sound's worklet.
    property bool localPagesRemote: false
    settings.localContentCanAccessRemoteUrls: localPagesRemote
    settings.showScrollBars: false
    settings.playbackRequiresUserGesture: false
    settings.focusOnNavigationEnabled: false
    onLoadingChanged: (request) => {
        if (request.status === WebEngineView.LoadSucceededStatus)
            loadFinished(true, "")
        else if (request.status === WebEngineView.LoadFailedStatus)
            loadFinished(false, request.errorString)
    }
    // Nobody can answer a dialog in the hidden window: dismiss it, so the page goes on.
    onJavaScriptDialogRequested: (request) => { request.accepted = true; request.dialogReject() }
    onAuthenticationDialogRequested: (request) => { request.accepted = true; request.dialogReject() }
    onFileDialogRequested: (request) => { request.accepted = true; request.dialogReject() }
    onNewWindowRequested: (request) => { url = request.requestedUrl }
    onContextMenuRequested: (request) => { request.accepted = true }
    // Full screen (a presentation's Present button) is granted: the page already fills
    // the input's picture, and refusing it stopped some presentations from starting.
    onFullScreenRequested: (request) => request.accept()
    // Page messages may contain access tokens: keep them out of the log. Sound blocks of
    // page_sound.js start with a control character no page writes by chance.
    onJavaScriptConsoleMessage: (level, message) => {
        if (soundScript.length > 0 && message.startsWith("\u0001fusion-sound"))
            soundBlock(message)
    }
    onRenderProcessTerminated: (status, code) => loadFinished(false, "the page process ended (" + code + ")")
}
)qml";

bool hasContent(const QImage& frame)
{
    for (int y = 0; y < frame.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(frame.constScanLine(y));
        if (std::any_of(row, row + frame.width(), [](QRgb pixel) { return qAlpha(pixel) != 0; })) {
            return true;
        }
    }
    return false;
}

// Metal hands out objects that are only freed with the surrounding autorelease pool, among
// them command buffers that hold on to page pictures. Each picture gets its own pool instead
// of relying on the event loop's.
class AutoreleasePool {
public:
#ifdef Q_OS_MACOS
    AutoreleasePool() : m_pool(objc_autoreleasePoolPush()) {}
    ~AutoreleasePool() { objc_autoreleasePoolPop(m_pool); }

private:
    void* m_pool;
#else
    AutoreleasePool() {}
    ~AutoreleasePool() {}
#endif
public:
    AutoreleasePool(const AutoreleasePool&) = delete;
    AutoreleasePool& operator=(const AutoreleasePool&) = delete;
};

// Clears the page background of a transparent page (pages are white by default).
constexpr auto kTransparentCss = "html, body { background-color: rgba(0, 0, 0, 0) !important; "
                                 "margin: 0; overflow: hidden; }";

} // namespace

// Renders a window that is never shown into a texture and reads it back. One graphics
// device for the whole life of the page.
//
// Drawing stays on the UI thread. Qt WebEngine gives its textures back only on the thread
// of the graphics device or through a window that is on screen; with a render thread of its
// own every closed page, and every change to another site, leaked its pictures. What comes
// after the read-back (conversions, the way into the pipeline) has its own thread.
struct WebPageRenderer::PageSurface {
    using Deliver = std::function<void(const QImage&)>; // called on the delivery thread

    QQuickRenderControl control;
    QQuickWindow* window = nullptr;  // not owned
    bool opaque = false;             // the page has its own background
    bool changed = true;             // something to draw since the last picture
    std::atomic<bool> busy{false};   // a picture is being delivered

    PageSurface()
    {
        m_thread.setObjectName(QStringLiteral("fusion-page"));
        m_worker.moveToThread(&m_thread);
        m_thread.start();
    }

    ~PageSurface()
    {
        finish();
        m_thread.quit();
        m_thread.wait();
        if (window) {
            window->setRenderTarget({});
        }
        // The textures go before their device, which the control takes with it.
    }

    bool create(QQuickWindow& quickWindow, QSize pixels, qreal dpr)
    {
        window = &quickWindow;
        if (!control.initialize() || !window->rhi()) {
            return false;
        }
        QRhi* rhi = window->rhi();
        const auto flags = QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource;
        const QRhiTexture::Format format = rhi->isTextureFormatSupported(QRhiTexture::BGRA8, flags)
                                               ? QRhiTexture::BGRA8 : QRhiTexture::RGBA8;
        texture.reset(rhi->newTexture(format, pixels, 1, flags));
        depth.reset(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, pixels, 1));
        if (!texture->create() || !depth->create()) {
            return false;
        }
        QRhiTextureRenderTargetDescription description{QRhiColorAttachment(texture.get())};
        description.setDepthStencilBuffer(depth.get());
        target.reset(rhi->newTextureRenderTarget(description));
        pass.reset(target->newCompatibleRenderPassDescriptor());
        target->setRenderPassDescriptor(pass.get());
        if (!target->create()) {
            return false;
        }
        QQuickRenderTarget renderTarget = QQuickRenderTarget::fromRhiRenderTarget(target.get());
        renderTarget.setDevicePixelRatio(dpr);
        window->setRenderTarget(renderTarget);
        const auto mark = [this]() { changed = true; };
        QObject::connect(&control, &QQuickRenderControl::sceneChanged, &control, mark);
        QObject::connect(&control, &QQuickRenderControl::renderRequested, &control, mark);
        return true;
    }

    // Draws the page; deliver gets the picture unless the last one is still on its way.
    void takePicture(Deliver deliver)
    {
        if (busy) {
            return;
        }
        const AutoreleasePool pool;
        changed = false; // before: a change while rendering counts for the next picture
        control.polishItems();
        control.beginFrame();
        control.sync();
        control.render();
        QRhi* rhi = window->rhi();
        QRhiReadbackResult result;
        QRhiResourceUpdateBatch* batch = rhi->nextResourceUpdateBatch();
        batch->readBackTexture(QRhiReadbackDescription(texture.get()), &result);
        control.commandBuffer()->resourceUpdate(batch);
        control.endFrame(); // an offscreen frame: the result is there afterwards
        if (result.data.isEmpty()) {
            return;
        }
        busy = true;
        const bool bgra = texture->format() == QRhiTexture::BGRA8;
        const bool flipped = rhi->isYUpInFramebuffer();
        QMetaObject::invokeMethod(&m_worker, [this, bgra, flipped, size = result.pixelSize, data = std::move(result.data),
                                              deliver = std::move(deliver)]() mutable {
            deliver(toImage(std::move(data), size, bgra, flipped));
            busy = false;
        });
    }

    // Returns when no picture is on its way any more.
    void finish()
    {
        QMetaObject::invokeMethod(&m_worker, []() {}, Qt::BlockingQueuedConnection);
    }

private:
    // Straight alpha, BGRA in memory: what the input's appsrc expects.
    QImage toImage(QByteArray&& bytes, QSize size, bool bgra, bool flipped) const
    {
        // The image takes the read-back data over; nothing is copied for an opaque page.
        auto* data = new QByteArray(std::move(bytes));
        QImage image(reinterpret_cast<uchar*>(data->data()), size.width(), size.height(),
                     bgra ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGBA8888_Premultiplied,
                     [](void* owned) { delete static_cast<QByteArray*>(owned); }, data);
        if (flipped) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
            image = image.flipped(Qt::Vertical);
#else
            image = image.mirrored();
#endif
        }
        if (opaque && image.format() == QImage::Format_ARGB32_Premultiplied && image.reinterpretAsFormat(QImage::Format_ARGB32)) {
            return image; // alpha is 255 (or 0 without a page): the same bytes
        }
        return image.convertToFormat(QImage::Format_ARGB32);
    }

    std::unique_ptr<QRhiTexture> texture;
    std::unique_ptr<QRhiRenderBuffer> depth;
    std::unique_ptr<QRhiTextureRenderTarget> target;
    std::unique_ptr<QRhiRenderPassDescriptor> pass;
    QThread m_thread;
    QObject m_worker; // lives in m_thread
};

namespace {

constexpr auto kSoundScheme = "fusion-sound";

QByteArray resource(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

// Serves the page sound's AudioWorklet (fusion-sound:tap.js) to every page. The scheme is
// exempt from Content Security Policies: a video site's policies allow scripts only from its
// own hosts (YouTube, 2027-01-01), so a worklet from a blob address was refused there.
class PageSoundSchemeHandler final : public QWebEngineUrlSchemeHandler {
public:
    using QWebEngineUrlSchemeHandler::QWebEngineUrlSchemeHandler;

    void requestStarted(QWebEngineUrlRequestJob* job) override
    {
        if (job->requestUrl().path() != QStringLiteral("/tap.js")) {
            job->fail(QWebEngineUrlRequestJob::UrlNotFound);
            return;
        }
        auto* buffer = new QBuffer(job); // freed with the job
        buffer->setData(resource(QStringLiteral(":/fusion/browser/page_sound_tap.js")));
        buffer->open(QIODevice::ReadOnly);
        // A worklet's module is fetched with CORS from the page's origin.
        job->setAdditionalResponseHeaders({{"Access-Control-Allow-Origin", "*"}});
        job->reply("text/javascript", buffer);
    }
};

namespace {

// One handler for the application, on the UI thread; installed on each profile a page uses.
void installSoundScheme(QQuickWebEngineProfile* profile)
{
    static PageSoundSchemeHandler* handler = new PageSoundSchemeHandler(QCoreApplication::instance());
    if (profile && !profile->urlSchemeHandler(kSoundScheme)) {
        profile->installUrlSchemeHandler(kSoundScheme, handler);
    }
}

} // namespace

void initializeBeforeApplication()
{
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QWebEngineUrlScheme scheme(kSoundScheme);
    scheme.setSyntax(QWebEngineUrlScheme::Syntax::Host);
    scheme.setFlags(QWebEngineUrlScheme::SecureScheme | QWebEngineUrlScheme::ContentSecurityPolicyIgnored |
                    QWebEngineUrlScheme::CorsEnabled | QWebEngineUrlScheme::FetchApiAllowed);
    QWebEngineUrlScheme::registerScheme(scheme);
    QtWebEngineQuick::initialize();
}

WebPageRenderer::WebPageRenderer(QQmlEngine& engine, application::InputDefinition input,
                                 QSize pageSize, int fps, QObject* parent)
    : media::PageRenderer(parent), m_engine(engine), m_input(std::move(input)),
      m_pageSize(pageSize), m_fps(std::clamp(fps, 1, application::kMaxPageFps)),
      m_mouse(QStringLiteral("Fusion page control"), 1, QInputDevice::DeviceType::Mouse,
              QPointingDevice::PointerType::Generic,
              QInputDevice::Capability::Position | QInputDevice::Capability::Hover |
                  QInputDevice::Capability::Scroll | QInputDevice::Capability::PixelScroll,
              1, 5)
{
    m_frameTimer.setTimerType(Qt::PreciseTimer);
    m_frameTimer.setInterval(1000 / m_fps);
    connect(&m_frameTimer, &QTimer::timeout, this, &WebPageRenderer::grab);
    m_retryTimer.setSingleShot(true);
    m_retryTimer.setInterval(kRetryMs);
    connect(&m_retryTimer, &QTimer::timeout, this, &WebPageRenderer::reload);
}

WebPageRenderer::~WebPageRenderer()
{
    stop();
}

void WebPageRenderer::start()
{
    if (m_window) {
        return;
    }
    const bool transparent = application::hasAlpha(m_input);
    const QScreen* screen = QGuiApplication::primaryScreen();
    const qreal dpr = screen ? std::max<qreal>(1.0, screen->devicePixelRatio()) : 1.0;

    m_dpr = dpr;
    const QSize logical(static_cast<int>(std::ceil(m_pageSize.width() / dpr)),
                        static_cast<int>(std::ceil(m_pageSize.height() / dpr)));
    if (QQuickWindow::graphicsApi() != QSGRendererInterface::Software &&
        QQuickWindow::sceneGraphBackend() != QStringLiteral("software")) {
        m_surface = std::make_unique<PageSurface>();
        m_surface->opaque = !transparent;
        m_window = std::make_unique<QQuickWindow>(&m_surface->control);
        m_window->setGeometry(QRect(QPoint(0, 0), logical));
        m_window->setColor(Qt::transparent); // a grab without the page has no alpha at all
        if (!m_surface->create(*m_window, m_pageSize, dpr)) {
            qCInfo(lcMedia) << "No render control for web pages; grabbing a hidden window instead";
            m_surface.reset();
        }
    }
    if (!m_surface) {
        m_window = std::make_unique<QQuickWindow>();
        m_window->setTitle(QStringLiteral("Fusion browser input"));
        m_window->setFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus |
                           Qt::WindowTransparentForInput | Qt::NoDropShadowWindowHint);
        m_window->setColor(Qt::transparent);
        m_window->resize(logical);
    }
    m_window->contentItem()->setSize(logical);

    QQmlComponent component(&m_engine);
    component.setData(kViewQml, QUrl());
    QString soundScript;
    if (m_input.type == application::InputType::Browser && application::hasAudio(m_input)) {
        QFile script(QStringLiteral(":/fusion/browser/page_sound.js"));
        if (script.open(QIODevice::ReadOnly)) {
            soundScript = QString::fromUtf8(script.readAll());
            m_soundServer = std::make_unique<PageSoundServer>(
                [this](const QString& stream, const float* samples, std::size_t frames) {
                    deliverSound(stream, samples, frames);
                });
            // Without a server the placeholder stays, and the page uses console messages.
            soundScript.replace(QStringLiteral("__FUSION_SOUND_SOCKET__"), m_soundServer->url());
            // The worklet's code as a string, for a blob address where the scheme is missing.
            const QByteArray tap = QJsonDocument(QJsonArray{QString::fromUtf8(
                                                     resource(QStringLiteral(":/fusion/browser/page_sound_tap.js")))})
                                       .toJson(QJsonDocument::Compact);
            soundScript.replace(QStringLiteral("__FUSION_SOUND_TAP__"),
                                QString::fromUtf8(tap.mid(1, tap.size() - 2)));
        } else {
            qCWarning(lcMedia) << "The page sound script is missing from this build";
        }
    }
    QObject* object = component.createWithInitialProperties(
        {{QStringLiteral("soundScript"), soundScript},
         {QStringLiteral("localPagesRemote"), qEnvironmentVariableIsSet("FUSION_TEST_LOCAL_PAGES_REMOTE")},
         {QStringLiteral("zoomFactor"), 1.0 / dpr},
         {QStringLiteral("backgroundColor"), transparent ? QColor(Qt::transparent) : QColor(Qt::white)}});
    m_view = qobject_cast<QQuickItem*>(object);
    if (!m_view) {
        delete object;
        qCWarning(lcMedia).noquote() << "Browser input" << m_input.name
                                     << ": cannot create the page view:" << component.errorString();
        m_surface.reset();
        m_window.reset();
        emit failed(tr("The web page could not be prepared."));
        return;
    }
    if (!soundScript.isEmpty()) {
        installSoundScheme(m_view->property("profile").value<QQuickWebEngineProfile*>());
    }
    m_view->setParentItem(m_window->contentItem());
    m_view->setSize(logical);
    connect(m_view, SIGNAL(loadFinished(bool,QString)), this, SLOT(onLoadFinished(bool,QString)));
    if (!soundScript.isEmpty()) {
        connect(m_view, SIGNAL(soundBlock(QString)), this, SLOT(onSoundBlock(QString)));
        qCInfo(lcMedia).noquote() << "Browser input" << m_input.name << ": with the page's sound";
    }

    if (!m_surface) {
        // Never seen: transparent, outside every screen; Qt WebEngine still renders the page.
        m_window->setOpacity(0.0);
        m_window->setPosition(-32000, -32000);
        m_window->show();
    }

    if (m_input.type == application::InputType::Text) {
        connect(m_view, SIGNAL(titleChanged()), this, SLOT(onTitleChanged()));
    }
    loadPage();
}

void WebPageRenderer::onSoundBlock(const QString& message)
{
    // "\u0001fusion-sound:<frame>:<base64 of 16-bit stereo at 48 kHz>", or the way a frame
    // sends its sound: "\u0001fusion-sound-status:<way>" (logged once per way).
    static const QString kTag = QStringLiteral("\u0001fusion-sound:");
    static const QString kStatusTag = QStringLiteral("\u0001fusion-sound-status:");
    if (message.startsWith(kStatusTag)) {
        const QString way = message.mid(kStatusTag.size()).left(100);
        if (!m_soundWays.contains(way)) {
            m_soundWays.insert(way);
            qCInfo(lcMedia).noquote() << "Browser input" << m_input.name << ": a frame of the page sends its sound by"
                                      << way;
#ifdef _WIN32
            // Windows: blocks that pass the page's main thread (a site that allows no Worker,
            // such as YouTube) or console messages were still held there past the 100 ms
            // allowance now and then (user's check 2027-01-01: one 137 ms gap a minute). Such
            // a page's sound gets 400 ms; a worklet with a Worker keeps 100 ms. The Mac
            // showed no such gaps, so it keeps 100 ms everywhere.
            if (way != QLatin1String("worklet and worker")) {
                qCInfo(lcMedia).noquote() << "Browser input" << m_input.name << ": its sound is played"
                                          << kMainThreadSoundJitterMs << "ms later (it passes the page's main thread)";
                emit soundJitterChanged(kMainThreadSoundJitterMs);
            }
#endif
        }
        return;
    }
    constexpr qsizetype kMaxLength = 64 * 1024; // a block is about 5.5 kB
    if (!message.startsWith(kTag) || message.size() > kMaxLength) {
        return;
    }
    const qsizetype split = message.indexOf(u':', kTag.size());
    if (split < 0) {
        return;
    }
    const QString frame = message.mid(kTag.size(), split - kTag.size());
    const std::vector<float> samples =
        PageSoundServer::toFloat(QByteArray::fromBase64(message.mid(split + 1).toLatin1()));
    if (samples.empty()) {
        return;
    }
    // Some console blocks come before the socket is open; later ones mean the site refused it.
    if (!m_consoleSoundLogged && m_sinceLoad.isValid() && m_sinceLoad.elapsed() > 5000 &&
        (!m_soundServer || m_soundServer->connectionCount() == 0)) {
        m_consoleSoundLogged = true;
        qCInfo(lcMedia).noquote() << "Browser input" << m_input.name
                                  << ": the page sends its sound as console messages (the site does not "
                                     "allow the local socket); it may break while the window is busy";
    }
    deliverSound(frame, samples.data(), samples.size() / 2);
}

void WebPageRenderer::deliverSound(const QString& stream, const float* samples, std::size_t frames)
{
    // No sound before the page's first picture: a video site starts playing while its page is
    // still being drawn (user's check 2027-01-02: sound about 1 s before the picture).
    if (!m_soundOpen.load()) {
        return;
    }
    std::lock_guard lock(m_soundMutex);
    const std::vector<float> mixed = m_soundMixer.add(stream, samples, frames);
    if (!mixed.empty()) {
        emit soundReady(QByteArray(reinterpret_cast<const char*>(mixed.data()),
                                   static_cast<qsizetype>(mixed.size() * sizeof(float))));
    }
}

void WebPageRenderer::loadPage()
{
    if (m_input.type == application::InputType::Text) {
        QFile page(QStringLiteral(":/fusion/browser/text_page.html"));
        if (!page.open(QIODevice::ReadOnly)) {
            emit failed(tr("The text page is missing from this build."));
            return;
        }
        qCInfo(lcMedia).noquote() << "Text input" << m_input.name << ":" << m_pageSize.width() << "x"
                                  << m_pageSize.height() << "at" << m_fps << "fps";
        // The file base allows background pictures and videos from disk.
        QMetaObject::invokeMethod(m_view, "loadHtml", Q_ARG(QString, QString::fromUtf8(page.readAll())),
                                  Q_ARG(QUrl, QUrl(QStringLiteral("file:///"))));
        return;
    }
    const QString url = m_input.settings.value(QLatin1String(keys::kUrl)).toString().trimmed();
    qCInfo(lcMedia).noquote() << "Browser input" << m_input.name << ": loading"
                              << application::browserUrlForLog(url) << m_pageSize.width() << "x"
                              << m_pageSize.height() << "at" << m_fps << "fps";
    m_view->setProperty("url", QUrl(url));
}

void WebPageRenderer::stop()
{
    const AutoreleasePool pool;
    m_frameTimer.stop();
    m_retryTimer.stop();
    m_loaded = false;
    m_pictured = false;
    m_soundOpen = false;
    if (m_surface) {
        m_surface->finish(); // no picture is delivered after this
    }
    if (m_view) {
        m_view->disconnect(this);
        delete m_view.data();
    }
    m_surface.reset(); // before its window
    m_window.reset();
    m_soundServer.reset(); // after the page: no block is delivered after this
}

void WebPageRenderer::reload()
{
    if (!m_view) {
        return;
    }
    if (m_input.type == application::InputType::Text) {
        loadPage();
    } else {
        QMetaObject::invokeMethod(m_view, "reload");
    }
}

void WebPageRenderer::runScript(const QString& script)
{
    if (m_view && m_loaded) {
        QMetaObject::invokeMethod(m_view, "runJavaScript", Q_ARG(QString, script));
    }
}

void WebPageRenderer::updateInput(const application::InputDefinition& input)
{
    m_input = input;
    applyText();
}

void WebPageRenderer::applyText()
{
    QJsonObject settings = application::textSettings(m_input);
    const QString file = settings.take(QLatin1String(application::text_settings::kBackFile)).toString();
    settings.insert(QStringLiteral("back_url"),
                    file.isEmpty() ? QString() : QUrl::fromLocalFile(file).toString(QUrl::FullyEncoded));
    runScript(QStringLiteral("fusionApply(%1)")
                  .arg(QString::fromUtf8(QJsonDocument(settings).toJson(QJsonDocument::Compact))));
}

void WebPageRenderer::textCommand(inputs::InputSource::TextCommand command)
{
    using Command = inputs::InputSource::TextCommand;
    const char* name = "";
    switch (command) {
    case Command::Start: name = "start"; m_rolling = true; break;
    case Command::Pause: name = "pause"; m_rolling = false; break;
    case Command::Reset: name = "reset"; m_rolling = false; break;
    case Command::Show: name = "show"; break;
    case Command::Hide: name = "hide"; break;
    }
    runScript(QStringLiteral("fusionCommand('%1')").arg(QLatin1String(name)));
}

void WebPageRenderer::textSeek(qint64 positionMs)
{
    if (!m_loaded) {
        m_rollSeekMs = std::max<qint64>(0, positionMs);
        return;
    }
    runScript(QStringLiteral("fusionSeek(%1)").arg(std::max<qint64>(0, positionMs)));
}

void WebPageRenderer::onTitleChanged()
{
    const QString title = m_view->property("title").toString();
    if (!title.startsWith(QStringLiteral("live ")) && !title.startsWith(QStringLiteral("still ")) &&
        !title.startsWith(QStringLiteral("problem "))) {
        return;
    }
    const bool problemNow = title.startsWith(QStringLiteral("problem "));
    m_moving = title.startsWith(QStringLiteral("live ")) || problemNow;
    m_sinceChange.restart();
    // state, counter, x, y, width, height; credits: then position, duration (ms), ended
    const QStringList parts = title.split(QLatin1Char(' '));
    if (parts.size() == 6 || parts.size() == 9) {
        emit contentBoxChanged({parts[2].toDouble(), parts[3].toDouble(), parts[4].toDouble(), parts[5].toDouble()});
    }
    if (parts.size() == 9) {
        emit rollChanged(parts[6].toLongLong(), parts[7].toLongLong(), parts[8] == QStringLiteral("1"));
    }
    emit problem(problemNow ? tr("The background file cannot be shown.") : QString());
}

void WebPageRenderer::pageCommand(inputs::InputSource::PageCommand command)
{
    if (!m_view) {
        return;
    }
    switch (command) {
    case inputs::InputSource::PageCommand::Back:
        QMetaObject::invokeMethod(m_view, "goBack");
        break;
    case inputs::InputSource::PageCommand::Forward:
        QMetaObject::invokeMethod(m_view, "goForward");
        break;
    case inputs::InputSource::PageCommand::Home:
        m_view->setProperty("url", QUrl(m_input.settings.value(QLatin1String(keys::kUrl)).toString().trimmed()));
        break;
    }
}

void WebPageRenderer::sendToPage(QEvent&& event)
{
    // A window hands keys and focus only to its active focus item, and the hidden window
    // never is the active one: give them to the page's input item itself.
    QQuickItem* page = m_view->scopedFocusItem();
    if (!page) {
        const QList<QQuickItem*> children = m_view->childItems();
        page = children.isEmpty() ? m_view.data() : children.constFirst();
    }
    QCoreApplication::sendEvent(page, &event);
}

void WebPageRenderer::interact(QEvent& event)
{
    if (!m_window || !m_view) {
        return;
    }
    // Positions in the hidden window; its units are smaller than page pixels on
    // high-density screens. The event is rebuilt for that window.
    const auto send = [this](QEvent&& forwarded) { QCoreApplication::sendEvent(m_window.get(), &forwarded); };
    switch (event.type()) {
    case QEvent::MouseButtonPress:
        if (!m_view->hasActiveFocus()) {
            m_view->forceActiveFocus(Qt::MouseFocusReason);
        }
        [[fallthrough]];
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseMove: {
        const auto& mouse = static_cast<const QMouseEvent&>(event);
        const QPointF position = mouse.position() / m_dpr;
        send(QMouseEvent(mouse.type(), position, position, m_window->mapToGlobal(position), mouse.button(),
                         mouse.buttons(), mouse.modifiers(), &m_mouse));
        break;
    }
    case QEvent::Wheel: {
        const auto& wheel = static_cast<const QWheelEvent&>(event);
        const QPointF position = wheel.position() / m_dpr;
        send(QWheelEvent(position, m_window->mapToGlobal(position), wheel.pixelDelta(), wheel.angleDelta(),
                         wheel.buttons(), wheel.modifiers(), wheel.phase(), wheel.inverted(),
                         Qt::MouseEventNotSynthesized, &m_mouse));
        break;
    }
    case QEvent::KeyPress:
    case QEvent::KeyRelease: {
        const auto& key = static_cast<const QKeyEvent&>(event);
        // Esc leaves full screen, as in a browser; the page gets it otherwise.
        if (key.key() == Qt::Key_Escape && m_view->property("isFullScreen").toBool()) {
            if (key.type() == QEvent::KeyPress) {
                QMetaObject::invokeMethod(m_view, "fullScreenCancelled");
            }
            break;
        }
        sendToPage(QKeyEvent(key.type(), key.key(), key.modifiers(), key.nativeScanCode(), key.nativeVirtualKey(),
                             key.nativeModifiers(), key.text(), key.isAutoRepeat(), static_cast<quint16>(key.count())));
        break;
    }
    case QEvent::FocusIn:
        m_view->forceActiveFocus(Qt::OtherFocusReason);
        sendToPage(QFocusEvent(QEvent::FocusIn, Qt::OtherFocusReason));
        break;
    case QEvent::FocusOut:
        sendToPage(QFocusEvent(QEvent::FocusOut, Qt::OtherFocusReason));
        break;
    case QEvent::Leave:
        send(QEvent(QEvent::Leave));
        break;
    default:
        break;
    }
}

void WebPageRenderer::onLoadFinished(bool ok, const QString& error)
{
    if (!ok) {
        // Keep showing the last frames of a page that was loaded before (a failed reload).
        qCWarning(lcMedia).noquote() << "Browser input" << m_input.name << ": page not loaded:" << error;
        if (!m_loaded) {
            m_frameTimer.stop();
        }
        emit failed(error.isEmpty() ? tr("The web page could not be loaded.")
                                    : tr("The web page could not be loaded: %1").arg(error));
        m_retryTimer.start();
        return;
    }
    m_retryTimer.stop();
    m_loaded = true;
    m_sinceLoad.restart();
    if (m_input.type == application::InputType::Text) {
        applyText();
        // Credits: what was asked before the page was there (on air at once).
        if (m_rollSeekMs >= 0) {
            runScript(QStringLiteral("fusionSeek(%1)").arg(std::exchange(m_rollSeekMs, -1)));
        }
        if (m_rolling) {
            runScript(QStringLiteral("fusionCommand('start')"));
        }
    } else {
        applyCss();
    }
    qCInfo(lcMedia).noquote() << "Browser input" << m_input.name << ": page loaded";
    emit loaded();
    if (!m_frameTimer.isActive()) {
        m_frameTimer.start();
    }
}

void WebPageRenderer::applyCss()
{
    QString css = m_input.settings.value(QLatin1String(keys::kCustomCss)).toString();
    if (application::hasAlpha(m_input)) {
        css.prepend(QLatin1String(kTransparentCss) + QLatin1Char('\n'));
    }
    if (css.trimmed().isEmpty() || !m_view) {
        return;
    }
    // The CSS goes in as a JSON string literal, so no character can end the script.
    const QString literal = QString::fromUtf8(QJsonDocument(QJsonArray{css}).toJson(QJsonDocument::Compact));
    const QString script =
        QStringLiteral("(function(){var s=document.createElement('style');s.id='fusion-custom-css';"
                       "s.textContent=%1[0];var o=document.getElementById('fusion-custom-css');"
                       "if(o)o.remove();(document.head||document.documentElement).appendChild(s);})();")
            .arg(literal);
    QMetaObject::invokeMethod(m_view, "runJavaScript", Q_ARG(QString, script));
}

void WebPageRenderer::grab()
{
    if (!m_window) {
        return;
    }
    // A still text: grab while it changes (Show and Hide take half a second), then only
    // once a second, which keeps the input alive at almost no cost. Not before its first
    // picture: the browser engine needs some rounds for it.
    constexpr int kSettleMs = 1000;
    constexpr int kFirstPictureMs = 30000; // then it may really be empty
    const bool waiting = !m_pictured && m_sinceLoad.isValid() && m_sinceLoad.elapsed() < kFirstPictureMs;
    if (!waiting && m_sinceLoad.isValid() && !m_soundOpen.load()) {
        m_soundOpen = true; // no picture in time (e.g. a transparent page): its sound goes on anyway
    }
    if (!waiting && !m_moving && m_sinceChange.isValid() && m_sinceChange.elapsed() > kSettleMs &&
        m_sinceGrab.isValid() && m_sinceGrab.elapsed() < kSettleMs) {
        return;
    }
    // A page that stands still costs nothing but a sign of life a second.
    if (m_surface && m_surface->busy) {
        return; // still at the last one: skip this round
    }
    if (!waiting && m_surface && !m_surface->changed && m_sinceGrab.isValid() && m_sinceGrab.elapsed() < kSettleMs) {
        return;
    }
    m_sinceGrab.restart();
    const bool opaque = !application::hasAlpha(m_input);
    // Runs on the delivery thread (software renderer: here). stop() waits for it.
    const auto deliver = [this, waiting, opaque](const QImage& frame) {
        if (opaque && qAlpha(frame.pixel(0, 0)) == 0) {
            return; // the page is not in it: keep showing the last picture
        }
        if (waiting && hasContent(frame)) {
            QMetaObject::invokeMethod(this, &WebPageRenderer::onFirstPicture, Qt::QueuedConnection);
        }
        emit frameReady(frame);
    };
    if (m_surface) {
        m_surface->takePicture(deliver);
    } else if (const QImage frame = m_window->grabWindow().convertToFormat(QImage::Format_ARGB32); !frame.isNull()) {
        deliver(frame);
    }
}

void WebPageRenderer::onFirstPicture()
{
    if (!m_window || m_pictured) {
        return;
    }
    m_pictured = true;
    m_soundOpen = true;
    qCInfo(lcMedia).noquote() << "Page of" << m_input.name << ": first picture after" << m_sinceLoad.elapsed() << "ms";
}

WebPageRendererFactory::WebPageRendererFactory() : m_engine(std::make_unique<QQmlEngine>())
{
}

WebPageRendererFactory::~WebPageRendererFactory() = default;

media::PageRendererFactory WebPageRendererFactory::function()
{
    return [engine = m_engine.get()](const application::InputDefinition& input, QSize pageSize,
                                     int fps) -> std::unique_ptr<media::PageRenderer> {
        return std::make_unique<WebPageRenderer>(*engine, input, pageSize, fps);
    };
}

} // namespace fusion::browser
