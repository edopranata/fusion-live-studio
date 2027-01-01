#include "application/input_definition.h"
#include "browser/web_page_renderer.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/gst_scene_source.h"
#include "inputs/input_source.h"
#include "inputs/page_keys.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QGuiApplication>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUrl>
#include <QVideoFrame>
#include <QWheelEvent>

#include <gst/gst.h>
#include <gst/video/video.h>

#include <gtest/gtest.h>

#ifdef Q_OS_MACOS
#include <mach/mach.h>
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <ctime>
#include <iostream>
#include <mutex>

using namespace fusion;
using application::InputType;
using inputs::InputStatus;
namespace keys = application::input_settings;

namespace {

constexpr int kTimeoutMs = 20000;

// Newest sample of one input on the video hub: format, size and some pixels.
struct HubFrame {
    QString format;
    int width = 0;
    int height = 0;
    quint32 pixel(int x, int y) const { return pixels.value(y * width + x); } // BGRA as 0xAARRGGBB
    QList<quint32> pixels; // BGRA frames only
    int count = 0;
};

// Forwards mouse events from its own window, like the application's control window.
class ForwardingItem : public QQuickItem {
public:
    explicit ForwardingItem(inputs::InputSource& source) : m_source(source) { setAcceptedMouseButtons(Qt::AllButtons); }

protected:
    void mousePressEvent(QMouseEvent* event) override { forward(event); }
    void mouseReleaseEvent(QMouseEvent* event) override { forward(event); }
    void forward(QMouseEvent* event)
    {
        QMouseEvent copy(event->type(), event->position(), event->globalPosition(), event->button(),
                         event->buttons(), event->modifiers());
        m_source.interact(copy);
        event->accept();
    }

private:
    inputs::InputSource& m_source;
};

class BrowserInputTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        auto initialized = media::initializeGStreamer();
        ASSERT_TRUE(initialized) << initialized.error().toString().toStdString();
        m_factory.setPageRendererFactory(m_pages.function());
        m_consumer = m_factory.sampleHub().addConsumer([this](const QUuid& from, GstSample* sample) {
            if (from != m_inputId) {
                return;
            }
            GstVideoInfo info;
            if (!gst_video_info_from_caps(&info, gst_sample_get_caps(sample))) {
                return;
            }
            HubFrame frame;
            frame.format = QString::fromLatin1(gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(&info)));
            frame.width = GST_VIDEO_INFO_WIDTH(&info);
            frame.height = GST_VIDEO_INFO_HEIGHT(&info);
            if (GST_VIDEO_INFO_FORMAT(&info) == GST_VIDEO_FORMAT_BGRA) {
                GstVideoFrame mapped;
                if (gst_video_frame_map(&mapped, &info, gst_sample_get_buffer(sample), GST_MAP_READ)) {
                    const int stride = GST_VIDEO_FRAME_PLANE_STRIDE(&mapped, 0);
                    const auto* data = static_cast<const quint8*>(GST_VIDEO_FRAME_PLANE_DATA(&mapped, 0));
                    frame.pixels.reserve(frame.width * frame.height);
                    for (int y = 0; y < frame.height; ++y) {
                        const quint8* row = data + y * stride;
                        for (int x = 0; x < frame.width; ++x) {
                            const quint8* p = row + x * 4; // B G R A
                            frame.pixels.append(quint32(p[3]) << 24 | quint32(p[2]) << 16 | quint32(p[1]) << 8 | p[0]);
                        }
                    }
                    gst_video_frame_unmap(&mapped);
                }
            }
            std::lock_guard lock(m_mutex);
            frame.count = m_frame.count + 1;
            m_frame = std::move(frame);
        });
    }

    void TearDown() override
    {
        m_factory.sampleHub().removeConsumer(m_consumer);
        if (m_soundConsumer) {
            m_factory.audioHub().removeConsumer(m_soundConsumer);
        }
    }

    // Listens to the input's sound on the audio hub: the loudest sample since the last call.
    void listen()
    {
        m_soundConsumer = m_factory.audioHub().addConsumer([this](const QUuid& from, GstSample* sample) {
            if (from != m_inputId) {
                return;
            }
            GstMapInfo map;
            GstBuffer* buffer = gst_sample_get_buffer(sample);
            if (!buffer || !gst_buffer_map(buffer, &map, GST_MAP_READ)) {
                return;
            }
            const auto* values = reinterpret_cast<const float*>(map.data);
            float peak = 0.0F;
            for (gsize i = 0; i < map.size / sizeof(float); ++i) {
                peak = std::max(peak, std::abs(values[i]));
            }
            gst_buffer_unmap(buffer, &map);
            m_soundBlocks.fetch_add(1);
            float previous = m_soundPeak.load();
            while (peak > previous && !m_soundPeak.compare_exchange_weak(previous, peak)) {
            }
        });
    }

    // A page that plays a 440 Hz tone at half scale in its own way (script), once loaded.
    std::unique_ptr<inputs::InputSource> createSounding(const QString& name, const QString& script, bool sound = true)
    {
        listen();
        return create(writePage(name, QStringLiteral("<!DOCTYPE html><html><body style='margin:0'>"
                                                     "<div style='width:40px;height:40px;background:red'></div>"
                                                     "<script>") + script + QStringLiteral("</script></body></html>")),
                      false, {}, QJsonObject{{QLatin1String(keys::kPageAudio), sound}});
    }

    QString writePage(const QString& name, const QString& html)
    {
        const QString path = m_dir.filePath(name);
        QFile file(path);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            file.write(html.toUtf8());
        }
        return path;
    }

    std::unique_ptr<inputs::InputSource> create(const QString& path, bool transparent, const QString& css = {},
                                                const QJsonObject& more = {})
    {
        QJsonObject settings{{QLatin1String(keys::kUrl), QUrl::fromLocalFile(path).toString()},
                             {QLatin1String(keys::kPageWidth), 320},
                             {QLatin1String(keys::kPageHeight), 180},
                             {QLatin1String(keys::kTransparent), transparent},
                             {QLatin1String(keys::kCustomCss), css}};
        for (auto it = more.begin(); it != more.end(); ++it) {
            settings.insert(it.key(), it.value());
        }
        auto input = application::makeInputDefinition(InputType::Browser, QStringLiteral("Overlay"), settings);
        EXPECT_TRUE(application::validateInputDefinition(input));
        m_inputId = input.id;
        return m_factory.create(input, {640, 360, {30, 1}});
    }

    media::SampleHub::ConsumerId m_soundConsumer = 0;
    std::atomic<int> m_soundBlocks{0};
    std::atomic<float> m_soundPeak{0.0F};

    HubFrame frame()
    {
        std::lock_guard lock(m_mutex);
        return m_frame;
    }

    bool waitForHubFrames(int count)
    {
        return QTest::qWaitFor([&]() { return frame().count >= count; }, kTimeoutMs);
    }

    // A red box in the middle of an otherwise transparent page, and a counter that changes
    // every animation frame (so frames differ while the page runs).
    static QString boxPage(const QString& color = QStringLiteral("rgb(255, 0, 0)"))
    {
        return QStringLiteral(
                   "<!DOCTYPE html><html><body style='margin:0'>"
                   "<div id='box' style='position:absolute;left:110px;top:60px;width:100px;height:60px;background:%1'></div>"
                   "<div id='n' style='position:absolute;left:0;top:0;font:20px sans-serif;color:white'>0</div>"
                   "<script>var n=0;function f(){document.getElementById('n').textContent=++n;requestAnimationFrame(f)}f()</script>"
                   "</body></html>")
            .arg(color);
    }

    QTemporaryDir m_dir;
    media::GstInputSourceFactory m_factory{nullptr};
    browser::WebPageRendererFactory m_pages;
    media::SampleHub::ConsumerId m_consumer = 0;
    QUuid m_inputId;
    std::mutex m_mutex;
    HubFrame m_frame;
};

} // namespace

TEST_F(BrowserInputTest, TransparentPageKeepsItsAlphaAtThePageSize)
{
    auto source = create(writePage(QStringLiteral("box.html"), boxPage()), true);
    source->start();
    ASSERT_TRUE(waitForHubFrames(10)) << source->statusMessage().toStdString();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return frame().pixel(160, 90) >> 24 == 255u; }, kTimeoutMs));
    EXPECT_EQ(source->status(), InputStatus::Running);
    const HubFrame f = frame();
    EXPECT_EQ(f.format, QStringLiteral("BGRA"));
    EXPECT_EQ(f.width, 320);
    EXPECT_EQ(f.height, 180);
    ASSERT_EQ(f.pixels.size(), 320 * 180);
    EXPECT_EQ(f.pixel(300, 170) >> 24, 0u) << "transparent outside the box";
    const quint32 box = f.pixel(160, 90);
    EXPECT_EQ(box >> 24, 255u);
    EXPECT_GT((box >> 16) & 0xff, 200u);
    EXPECT_LT((box >> 8) & 0xff, 40u);

    // The page keeps running: new frames arrive and the UI gets them too.
    const quint64 before = source->frameCount();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->frameCount() >= before + 10; }, kTimeoutMs));
    source->stopBlocking();
}

TEST_F(BrowserInputTest, OpaquePageIsDeliveredLikeAnyInput)
{
    auto source = create(writePage(QStringLiteral("box.html"), boxPage()), false);
    source->start();
    ASSERT_TRUE(waitForHubFrames(5)) << source->statusMessage().toStdString();
    EXPECT_EQ(frame().format, QStringLiteral("NV12"));
    EXPECT_EQ(frame().width, 320);
    source->stopBlocking();
}

TEST_F(BrowserInputTest, CustomCssIsApplied)
{
    auto source = create(writePage(QStringLiteral("box.html"), boxPage()), true,
                         QStringLiteral("#box { background: rgb(0, 0, 255) !important; }"));
    source->start();
    ASSERT_TRUE(waitForHubFrames(5)) << source->statusMessage().toStdString();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return (frame().pixel(160, 90) & 0xff) > 200; }, kTimeoutMs))
        << "box color " << std::hex << frame().pixel(160, 90);
    source->stopBlocking();
}

TEST_F(BrowserInputTest, ReloadShowsTheChangedPage)
{
    const QString path = writePage(QStringLiteral("box.html"), boxPage());
    auto source = create(path, true);
    source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return ((frame().pixel(160, 90) >> 16) & 0xff) > 200; }, kTimeoutMs));
    writePage(QStringLiteral("box.html"), boxPage(QStringLiteral("rgb(0, 255, 0)")));
    source->reload();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return ((frame().pixel(160, 90) >> 8) & 0xff) > 200; }, kTimeoutMs))
        << "box color " << std::hex << frame().pixel(160, 90);
    source->stopBlocking();
}

TEST_F(BrowserInputTest, PageThatCannotBeLoadedIsDisconnectedAndTriedAgain)
{
    auto source = create(m_dir.filePath(QStringLiteral("later.html")), true);
    source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->status() == InputStatus::Disconnected; }, kTimeoutMs))
        << "status " << static_cast<int>(source->status());
    EXPECT_FALSE(source->statusMessage().isEmpty());
    writePage(QStringLiteral("later.html"), boxPage());
    ASSERT_TRUE(QTest::qWaitFor([&]() { return source->status() == InputStatus::Running && frame().count > 0; },
                                kTimeoutMs))
        << source->statusMessage().toStdString();
    source->stopBlocking();
}

// A transparent page as the top layer of a scene: its transparent parts show the layer
// below, so the scene blends with alpha.
TEST_F(BrowserInputTest, TransparentPageIsAnOverlayInAScene)
{
    std::vector<application::InputDefinition> inputs;
    media::GstSceneSourceFactory scenes(m_factory.sampleHub());
    bool transparent = true;
    scenes.setAlphaSources([&inputs, &transparent](const QUuid& id) {
        for (const auto& input : inputs) {
            if (input.id == id) {
                return transparent && application::hasAlpha(input);
            }
        }
        return false;
    });

    auto blueDefinition = application::makeInputDefinition(
        InputType::TestPattern, QStringLiteral("Blue"), QJsonObject{{QLatin1String(keys::kPattern), QStringLiteral("blue")}});
    auto blue = m_factory.create(blueDefinition, {320, 180, {30, 1}});
    blue->start();
    auto page = create(writePage(QStringLiteral("box.html"), boxPage()), true);
    inputs = {blueDefinition, application::makeInputDefinition(InputType::Browser, QStringLiteral("x"))};
    inputs.back().id = m_inputId;
    inputs.back().settings.insert(QLatin1String(keys::kTransparent), true);
    page->start();
    ASSERT_TRUE(waitForHubFrames(5)) << page->statusMessage().toStdString();

    application::SceneDefinition definition = application::makeSceneDefinition(QStringLiteral("Overlay"));
    for (const QUuid& id : {blueDefinition.id, m_inputId}) {
        application::SceneItem item = application::makeSceneItem(id);
        application::applyLayoutPreset(item, application::LayoutPreset::FullScreen);
        definition.items.push_back(item);
    }
    auto scene = scenes.create(definition, {320, 180, {30, 1}});
    scene->start();
    const auto colorAt = [&](int x, int y) {
        const QImage image = scene->lastFrame().toImage();
        return image.isNull() ? QColor() : image.pixelColor(x, y);
    };
    const auto near = [](const QColor& c, int r, int g, int b) {
        return c.isValid() && std::abs(c.red() - r) < 50 && std::abs(c.green() - g) < 50 && std::abs(c.blue() - b) < 50;
    };
    QColor box;
    QColor outside;
    const bool shown = QTest::qWaitFor(
        [&]() {
            box = colorAt(160, 90);
            outside = colorAt(300, 170);
            return near(box, 255, 0, 0) && near(outside, 0, 0, 255);
        },
        kTimeoutMs);
    EXPECT_TRUE(shown) << "box " << box.name().toStdString() << ", outside " << outside.name().toStdString();

    // The input's transparency changed while the scene runs (SceneManager::refresh): the
    // scene rebuilds without alpha and the page covers the layer below.
    transparent = false;
    scene->update(definition);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return near(colorAt(300, 170), 0, 0, 0); }, kTimeoutMs));
    scene->stopBlocking();
    page->stopBlocking();
    blue->stopBlocking();
}

// An alert would wait for an answer that nobody can give in the hidden window.
TEST_F(BrowserInputTest, PageDialogsDoNotStopThePage)
{
    auto source = create(writePage(QStringLiteral("alert.html"),
                                   QStringLiteral("<!DOCTYPE html><html><body><div id='box' style='position:absolute;"
                                                  "left:110px;top:60px;width:100px;height:60px;background:red'></div><script>"
                                                  "setTimeout(function(){alert('hi');document.getElementById('box')"
                                                  ".style.background='rgb(0,255,0)'},200)</script></body></html>")),
                         true);
    source->start();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return ((frame().pixel(160, 90) >> 8) & 0xff) > 200; }, kTimeoutMs))
        << "box color " << std::hex << frame().pixel(160, 90);
    source->stopBlocking();
}

// The operator uses the page: click, hover, typing and scrolling reach it in page pixels.
TEST_F(BrowserInputTest, PageCanBeOperated)
{
    auto source = create(
        writePage(QStringLiteral("use.html"),
                  QStringLiteral("<!DOCTYPE html><html><body style='margin:0'>"
                                 "<div id='box' style='position:absolute;left:110px;top:60px;width:100px;height:60px;background:red'></div>"
                                 "<input id='t' style='position:absolute;left:10px;top:140px;width:120px;height:24px'>"
                                 "<script>var b=document.getElementById('box'),t=document.getElementById('t');"
                                 "b.onclick=function(e){if(e.clientX==200&&e.clientY==110)b.style.background='rgb(0,255,0)'};"
                                 "t.oninput=function(){if(t.value=='a b')b.style.background='rgb(0,0,255)'};"
                                 "addEventListener('wheel',function(){b.style.background='rgb(255,255,0)'});"
                                 "</script></body></html>")),
        true);
    source->start();
    const auto box = [&]() { return frame().pixel(160, 90) & 0xffffff; };
    ASSERT_TRUE(QTest::qWaitFor([&]() { return box() == 0xff0000; }, kTimeoutMs)) << std::hex << box();

    const auto mouse = [&](QEvent::Type type, QPointF at, Qt::MouseButtons buttons) {
        QMouseEvent event(type, at, at, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, buttons, Qt::NoModifier);
        source->interact(event);
    };
    const auto click = [&](QPointF at) {
        mouse(QEvent::MouseMove, at, Qt::NoButton);
        mouse(QEvent::MouseButtonPress, at, Qt::LeftButton);
        mouse(QEvent::MouseButtonRelease, at, Qt::NoButton);
    };
    QFocusEvent focus(QEvent::FocusIn);
    source->interact(focus);
    click({200, 110});
    EXPECT_TRUE(QTest::qWaitFor([&]() { return box() == 0x00ff00; }, kTimeoutMs)) << std::hex << box();

    click({50, 152});
    for (const auto& [key, text] : {std::pair{Qt::Key_A, "a"}, {Qt::Key_Space, " "}, {Qt::Key_B, "b"}}) {
        for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
            QKeyEvent event(type, key, Qt::NoModifier, QLatin1String(text));
            source->interact(event);
        }
    }
    EXPECT_TRUE(QTest::qWaitFor([&]() { return box() == 0x0000ff; }, kTimeoutMs)) << std::hex << box();

    QWheelEvent wheel({160, 90}, {160, 90}, {}, {0, -120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    source->interact(wheel);
    EXPECT_TRUE(QTest::qWaitFor([&]() { return box() == 0xffff00; }, kTimeoutMs)) << std::hex << box();
    EXPECT_EQ(frame().width, 320);
    source->stopBlocking();
}

TEST_F(BrowserInputTest, LinksAndNavigationStayInThePage)
{
    writePage(QStringLiteral("second.html"), boxPage(QStringLiteral("rgb(0,255,0)")));
    auto source = create(writePage(QStringLiteral("first.html"),
                                   QStringLiteral("<!DOCTYPE html><html><body style='margin:0'><a href='second.html' target='_blank' "
                                                  "style='position:absolute;left:110px;top:60px;width:100px;height:60px;background:red'></a></body></html>")),
                         true);
    source->start();
    const auto shows = [&](quint32 color, int timeoutMs = kTimeoutMs) {
        return QTest::qWaitFor([&]() { return (frame().pixel(160, 90) & 0xffffff) == color; }, timeoutMs);
    };
    ASSERT_TRUE(shows(0xff0000));
    for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent event(type, QPointF(160, 90), QPointF(160, 90), Qt::LeftButton,
                          type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        source->interact(event);
    }
    EXPECT_TRUE(shows(0x00ff00)) << "a link to a new window opens in the page";
    // On a busy macOS CI runner Back right after the second page appeared was ignored (still
    // loading, 2026-12-25): the command is sent again until the page shows. Extra Backs on the
    // first page and Forwards on the last change nothing, so a Back that does not work still fails.
    const auto showsAfter = [&](inputs::InputSource::PageCommand command, quint32 color) {
        QElapsedTimer waited;
        waited.start();
        while (waited.elapsed() < kTimeoutMs) {
            source->pageCommand(command);
            if (shows(color, 2000)) {
                return true;
            }
        }
        return false;
    };
    EXPECT_TRUE(showsAfter(inputs::InputSource::PageCommand::Back, 0xff0000)) << "Back";
    EXPECT_TRUE(showsAfter(inputs::InputSource::PageCommand::Forward, 0x00ff00)) << "Forward";
    source->pageCommand(inputs::InputSource::PageCommand::Home);
    EXPECT_TRUE(shows(0xff0000));
    source->stopBlocking();
}

// Two windows handle one click: the control window and the page's hidden window. Note: in
// the application the click was lost until forwarded events got their own pointing device
// (WebPageRenderer::m_mouse); this test also passes without it, so it does not guard that.
TEST_F(BrowserInputTest, ClicksForwardedFromAnotherWindowReachThePage)
{
    auto source = create(
        writePage(QStringLiteral("click.html"),
                  QStringLiteral("<!DOCTYPE html><html><body style='margin:0'><div id='box' onclick=\"this.style.background='rgb(0,255,0)'\" "
                                 "style='position:absolute;left:110px;top:60px;width:100px;height:60px;background:red'></div></body></html>")),
        true);
    source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return (frame().pixel(160, 90) & 0xffffff) == 0xff0000; }, kTimeoutMs));

    QQuickWindow control;
    control.resize(320, 180);
    ForwardingItem item(*source);
    item.setParentItem(control.contentItem());
    item.setSize({320, 180});
    control.show();
    // Sent with the primary pointing device, like real clicks (QTest uses its own). Each
    // event is made just before it is sent, as real input is: an event takes the state of
    // the device's point when it is made, so a release made before the press is delivered
    // loses the press's grab and reaches no item (on Windows).
    const QPointF at(160, 90);
    for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent event(type, at, at, at, Qt::LeftButton,
                          type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&control, &event);
    }
    EXPECT_TRUE(QTest::qWaitFor([&]() { return (frame().pixel(160, 90) & 0xffffff) == 0x00ff00; }, 5000));
    source->stopBlocking();
}

// In the application the control window is the active one, never the page's hidden window.
TEST_F(BrowserInputTest, TypingReachesThePageWhileAnotherWindowIsActive)
{
    auto source = create(
        writePage(QStringLiteral("type.html"),
                  QStringLiteral("<!DOCTYPE html><html><body style='margin:0'>"
                                 "<div id='box' style='position:absolute;left:110px;top:60px;width:100px;height:60px;background:red'></div>"
                                 "<input id='t' style='position:absolute;left:10px;top:140px;width:120px;height:24px'>"
                                 "<script>var b=document.getElementById('box'),t=document.getElementById('t');"
                                 "t.oninput=function(){b.style.background=t.value=='ab'?'rgb(0,255,0)':t.value=='a'?'rgb(0,0,255)':'rgb(255,255,0)'};"
                                 "</script></body></html>")),
        true);
    source->start();
    const auto box = [&]() { return frame().pixel(160, 90) & 0xffffff; };
    ASSERT_TRUE(QTest::qWaitFor([&]() { return box() == 0xff0000; }, kTimeoutMs));

    QQuickWindow control;
    control.resize(320, 180);
    control.show();
    control.requestActivate();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&control));
    QFocusEvent focus(QEvent::FocusIn);
    source->interact(focus);
    const QPointF field(50, 152);
    for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent event(type, field, field, field, Qt::LeftButton,
                          type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        source->interact(event);
    }
    QTest::qWait(300);
    const auto press = [&](Qt::Key key, const char* text) {
        for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
            QKeyEvent event(type, key, Qt::NoModifier, QLatin1String(text));
            source->interact(event);
        }
    };
    press(Qt::Key_A, "a");
    press(Qt::Key_B, "b");
    EXPECT_TRUE(QTest::qWaitFor([&]() { return box() == 0x00ff00; }, 4000)) << std::hex << box();
    press(Qt::Key_Backspace, "\b");
    EXPECT_TRUE(QTest::qWaitFor([&]() { return box() == 0x0000ff; }, 4000)) << std::hex << box();
    EXPECT_TRUE(control.isActive());
    source->stopBlocking();
}

// A page that does not move keeps its picture (it turned white on macOS), and one with
// animations keeps running through page changes (it crashed there). Meaningful with the
// real graphics path: see browser_metal_tests in CMakeLists.txt.
TEST_F(BrowserInputTest, StillPageKeepsItsPicture)
{
    for (const bool transparent : {false, true}) {
        auto source = create(writePage(QStringLiteral("still.html"),
                                       QStringLiteral("<!DOCTYPE html><html><body style='margin:0'><div style='position:absolute;left:110px;"
                                                      "top:60px;width:100px;height:60px;background:rgb(255,0,0)'></div></body></html>")),
                             transparent);
        source->start();
        const auto color = [&](int x, int y) {
            const QImage image = source->lastFrame().isValid() ? source->lastFrame().toImage().convertToFormat(QImage::Format_ARGB32) : QImage();
            return image.isNull() ? QColor(1, 2, 3) : image.pixelColor(x, y);
        };
        ASSERT_TRUE(QTest::qWaitFor([&]() { return color(160, 90).red() > 200 && color(160, 90).green() < 60; }, kTimeoutMs));
        EXPECT_EQ(color(10, 10).alpha(), transparent ? 0 : 255);

        const quint64 before = source->frameCount();
        int lost = 0;
        for (int k = 0; k < 60; ++k) {
            QTest::qWait(50);
            lost += color(160, 90).red() <= 200 || color(160, 90).green() >= 60 || color(10, 10).alpha() != (transparent ? 0 : 255);
        }
        EXPECT_EQ(lost, 0);
        EXPECT_GE(source->frameCount(), before + 2) << "still alive";
        source->stopBlocking();
    }
}

TEST_F(BrowserInputTest, ManyPageChangesWithAnimations)
{
    const auto page = [&](const QString& name, const QString& next, const QString& color) {
        return writePage(name, QStringLiteral(
            "<!DOCTYPE html><html><head><style>@keyframes spin{to{transform:rotate(360deg) scale(1.3)}}"
            ".s{position:absolute;width:60px;height:60px;border-radius:12px;filter:blur(1px);animation:spin .7s linear infinite;"
            "background:linear-gradient(#fa0,#0af)}</style></head><body style='margin:0;background:%1'>"
            "<div class=s style='left:20px;top:20px'></div><div class=s style='left:220px;top:90px'></div><canvas id=c width=320 height=60></canvas>"
            "<script>var g=c.getContext('2d'),n=0;(function f(){g.clearRect(0,0,320,60);g.fillRect(n++%300,10,20,20);requestAnimationFrame(f)})();"
            "setTimeout(function(){location.href='%2'},350)</script></body></html>").arg(color, next));
    };
    page(QStringLiteral("b.html"), QStringLiteral("a.html"), QStringLiteral("rgb(0,0,255)"));
    auto source = create(page(QStringLiteral("a.html"), QStringLiteral("b.html"), QStringLiteral("rgb(255,0,0)")), false);
    source->start();
    const auto corner = [&]() { return source->lastFrame().isValid() ? source->lastFrame().toImage().pixelColor(310, 170) : QColor(); };
    ASSERT_TRUE(QTest::qWaitFor([&]() { return corner().red() > 200 && corner().blue() < 60; }, kTimeoutMs));
    int changes = 0;
    bool red = true;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 8000) {
        QTest::qWait(20);
        const QColor c = corner();
        if (red ? c.blue() > 200 && c.red() < 60 : c.red() > 200 && c.blue() < 60) {
            red = !red;
            ++changes;
        }
    }
    EXPECT_GT(changes, 8);
    EXPECT_EQ(source->status(), InputStatus::Running);
    source->stopBlocking();
}

// Opt-in (FUSION_PERF=1): two animated 1080p pages at 30 fps, started and stopped again and
// again as settings changes do; prints the CPU time of this process.
TEST_F(BrowserInputTest, PerformanceAndRestarts)
{
    if (qEnvironmentVariableIntValue("FUSION_PERF") != 1) {
        GTEST_SKIP() << "Set FUSION_PERF=1 to measure.";
    }
    const QString path = writePage(QStringLiteral("anim.html"), QStringLiteral(
        "<!DOCTYPE html><html><style>@keyframes s{to{transform:rotate(360deg)}}div{position:absolute;width:300px;height:300px;"
        "border-radius:40px;background:linear-gradient(#fa0,#0af);animation:s 2s linear infinite}</style><body style='background:#123'>"
        "<div style='left:200px;top:200px'></div><div style='left:1200px;top:500px'></div></body></html>"));
    const auto make = [&](bool transparent) {
        auto input = application::makeInputDefinition(InputType::Browser, QStringLiteral("P"),
            QJsonObject{{QLatin1String(keys::kUrl), QUrl::fromLocalFile(path).toString()}, {QLatin1String(keys::kTransparent), transparent}});
        return m_factory.create(input, {1920, 1080, {60, 1}});
    };
    auto a = make(false);
    auto b = make(true);
    a->start();
    b->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return a->frameCount() > 30 && b->frameCount() > 30; }, kTimeoutMs));
    EXPECT_EQ(a->lastFrame().size(), QSize(1920, 1080));
    const quint64 before = a->frameCount();
    // How long the UI thread is kept from its event loop: the application's window needs it
    // sixty times a second.
    double heldMs = 0;
    double longestMs = 0;
    QElapsedTimer sinceTick;
    QTimer tick;
    tick.setTimerType(Qt::PreciseTimer);
    QObject::connect(&tick, &QTimer::timeout, &tick, [&]() {
        const double ms = sinceTick.isValid() ? static_cast<double>(sinceTick.nsecsElapsed()) / 1e6 : 0.0;
        sinceTick.start();
        if (ms > 4.0) { // a tick is due every 2 ms
            heldMs += ms - 2.0;
            longestMs = std::max(longestMs, ms);
        }
    });
    tick.start(2);
    const std::clock_t cpu = std::clock();
    QEventLoop loop; // QTest::qWait sleeps between rounds
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);
    loop.exec();
    tick.stop();
    std::cout << "[perf] UI thread held up " << static_cast<int>(heldMs / 50.0) << " % of the time, longest " << longestMs
              << " ms" << std::endl;
    std::cout << "[perf] two 1080p pages: " << (a->frameCount() - before) / 5.0 << " fps, CPU "
              << static_cast<int>(100.0 * (std::clock() - cpu) / CLOCKS_PER_SEC / 5.0) << " % of one core" << std::endl;
    auto still = m_factory.create(application::makeInputDefinition(InputType::Browser, QStringLiteral("S"),
        QJsonObject{{QLatin1String(keys::kUrl), QUrl::fromLocalFile(writePage(QStringLiteral("s.html"), QStringLiteral("<h1>still</h1>"))).toString()}}),
        {1920, 1080, {60, 1}});
    a->stopBlocking();
    b->stopBlocking();
    still->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return still->frameCount() > 1; }, kTimeoutMs));
    QTest::qWait(1500);
    const quint64 stillBefore = still->frameCount();
    const std::clock_t stillCpu = std::clock();
    QTest::qWait(5000);
    std::cout << "[perf] one still 1080p page: " << (still->frameCount() - stillBefore) / 5.0 << " fps, CPU "
              << static_cast<int>(100.0 * (std::clock() - stillCpu) / CLOCKS_PER_SEC / 5.0) << " % of one core" << std::endl;
    still->stopBlocking();
    b->start();
    for (int i = 0; i < 25; ++i) {
        a->stop();
        a->start();
        QTest::qWait(i % 3 == 0 ? 400 : 60);
    }
    const quint64 restarted = a->frameCount();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return a->frameCount() > restarted + 20; }, kTimeoutMs));
    a->stopBlocking();
    b->stopBlocking();
}

#ifdef Q_OS_MACOS
extern "C" void* objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void* pool);

// Opt-in (FUSION_PERF=1), prints only: Qt WebEngine 6.140 keeps about 14 MB of graphics
// memory for every 1080p page that was closed or left, also in a program without our code.
// The "minimal" platform has no autorelease pool in its event loop, unlike the application,
// so the test brings its own.
TEST_F(BrowserInputTest, MemoryAfterManyPages)
{
    if (qEnvironmentVariableIntValue("FUSION_PERF") != 1) {
        GTEST_SKIP() << "Set FUSION_PERF=1 to measure.";
    }
    const auto footprintMb = []() {
        task_vm_info_data_t info;
        mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
        task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count);
        return static_cast<double>(info.phys_footprint) / 1e6;
    };
    const QString path = writePage(QStringLiteral("r.html"), boxPage());
    for (int i = 0; i < 80; ++i) {
        void* pool = objc_autoreleasePoolPush();
        auto source = m_factory.create(application::makeInputDefinition(InputType::Browser, QStringLiteral("R"),
            QJsonObject{{QLatin1String(keys::kUrl), QUrl::fromLocalFile(path).toString()}}), {1920, 1080, {60, 1}});
        source->start();
        EXPECT_TRUE(QTest::qWaitFor([&]() { return source->frameCount() > 5; }, kTimeoutMs));
        source->stopBlocking();
        source.reset();
        QTest::qWait(20);
        objc_autoreleasePoolPop(pool);
        if (i % 10 == 9) {
            std::cout << "[perf] after " << i + 1 << " pages: " << static_cast<int>(footprintMb()) << " MB" << std::endl;
        }
    }
}
#endif

// Buttons and clickers press keys on a page nobody clicked: a presentation goes to the next
// slide, may go full screen (its Present button), and Esc leaves full screen.
TEST_F(BrowserInputTest, PageKeysReachAPageAndFullScreenIsGranted)
{
    auto source = create(
        writePage(QStringLiteral("keys.html"),
                  QStringLiteral("<!DOCTYPE html><html><body style='margin:0'>"
                                 "<div id='box' style='position:absolute;left:110px;top:60px;width:100px;height:60px;background:red'></div>"
                                 "<script>var b=document.getElementById('box');"
                                 "function paint(c){b.style.background=c}"
                                 "addEventListener('keydown',function(e){"
                                 "if(e.key=='ArrowRight')paint('rgb(0,255,0)');"
                                 "if(e.key=='PageDown')document.documentElement.requestFullscreen()"
                                 ".then(function(){paint('rgb(0,0,255)')},function(){paint('rgb(255,255,0)')})});"
                                 "addEventListener('fullscreenchange',function(){"
                                 "if(!document.fullscreenElement)paint('rgb(255,0,255)')});"
                                 "</script></body></html>")),
        true);
    source->start();
    const auto box = [&]() { return frame().pixel(160, 90) & 0xffffff; };
    ASSERT_TRUE(QTest::qWaitFor([&]() { return box() == 0xff0000; }, kTimeoutMs)) << std::hex << box();

    ASSERT_TRUE(inputs::pressPageKey(*source, QStringLiteral("right")));
    EXPECT_TRUE(QTest::qWaitFor([&]() { return box() == 0x00ff00; }, 4000)) << std::hex << box();
    ASSERT_TRUE(inputs::pressPageKey(*source, QStringLiteral("pagedown")));
    EXPECT_TRUE(QTest::qWaitFor([&]() { return box() == 0x0000ff; }, 4000)) << "full screen refused: " << std::hex << box();
    ASSERT_TRUE(inputs::pressPageKey(*source, QStringLiteral("escape")));
    EXPECT_TRUE(QTest::qWaitFor([&]() { return box() == 0xff00ff; }, 4000)) << std::hex << box();
    EXPECT_EQ(frame().width, 320);
    source->stopBlocking();
}

// The page's sound (setting page_audio) reaches the audio hub like any input's sound: from
// the page's own Web Audio, from an <audio> element, and from a frame inside the page. The
// tones are at half scale; 16-bit transport and resampling keep them near 0.5.
namespace {

const auto kWebAudioTone = QStringLiteral(
    "var c=new AudioContext();var o=c.createOscillator();var g=c.createGain();g.gain.value=0.5;"
    "o.frequency.value=440;o.connect(g);g.connect(c.destination);o.start();");

// A one-second 440 Hz WAV made in the page (a blob of the page's own origin), looped.
const auto kAudioElementTone = QStringLiteral(
    "var n=48000,b=new ArrayBuffer(44+n*2),v=new DataView(b);"
    "function s(o,t){for(var i=0;i<t.length;i++)v.setUint8(o+i,t.charCodeAt(i))}"
    "s(0,'RIFF');v.setUint32(4,36+n*2,true);s(8,'WAVEfmt ');v.setUint32(16,16,true);v.setUint16(20,1,true);"
    "v.setUint16(22,1,true);v.setUint32(24,48000,true);v.setUint32(28,96000,true);v.setUint16(32,2,true);"
    "v.setUint16(34,16,true);s(36,'data');v.setUint32(40,n*2,true);"
    "for(var i=0;i<n;i++)v.setInt16(44+i*2,Math.round(16383*Math.sin(2*Math.PI*440*i/48000)),true);"
    "var a=new Audio(URL.createObjectURL(new Blob([b],{type:'audio/wav'})));a.loop=true;a.play();");

} // namespace

TEST_F(BrowserInputTest, PageWebAudioReachesTheMixer)
{
    auto source = createSounding(QStringLiteral("webaudio.html"), kWebAudioTone);
    source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_soundPeak.load() > 0.3F; }, kTimeoutMs))
        << "peak " << m_soundPeak.load() << " in " << m_soundBlocks.load() << " blocks";
    EXPECT_LT(m_soundPeak.load(), 0.6F);
    source->stopBlocking();
}

namespace {

// Log lines while a test runs (the page sound server logs on its own thread).
struct LogCapture {
    static inline std::mutex mutex;
    static inline QStringList lines;
    QtMessageHandler previous;

    LogCapture()
    {
        {
            std::lock_guard lock(mutex);
            lines.clear();
        }
        previous = qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString& text) {
            std::lock_guard lock(mutex);
            lines.append(text);
        });
    }
    ~LogCapture() { qInstallMessageHandler(previous); }
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;

    QString all()
    {
        std::lock_guard lock(mutex);
        return lines.join(QLatin1Char('\n'));
    }

    bool contains(const QString& text)
    {
        std::lock_guard lock(mutex);
        return std::any_of(lines.cbegin(), lines.cend(), [&](const QString& line) { return line.contains(text); });
    }
};

} // namespace

// The page's sound goes through the local socket (its own thread), not through console
// messages on the UI thread, whose delays were heard as breaks (2027-01-01).
TEST_F(BrowserInputTest, PageSoundComesThroughTheLocalSocket)
{
    LogCapture log;
    auto source = createSounding(QStringLiteral("socket.html"), kWebAudioTone);
    source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_soundPeak.load() > 0.3F; }, kTimeoutMs))
        << "peak " << m_soundPeak.load() << " in " << m_soundBlocks.load() << " blocks";
    EXPECT_TRUE(QTest::qWaitFor([&]() { return log.contains(QStringLiteral("through the local socket")); }, 2000));
    // Made on the audio thread and sent by a Worker: the page's main thread has no part in it.
    EXPECT_TRUE(QTest::qWaitFor([&]() { return log.contains(QStringLiteral("sound by worklet and worker")); }, 2000));
    // It keeps the page sound's usual allowance (100 ms).
    EXPECT_FALSE(log.contains(QStringLiteral("passes the page's main thread"))) << log.all().toStdString();
    source->stopBlocking();
}

// A site whose Content Security Policy refuses the connection still sends its sound, as
// console messages.
TEST_F(BrowserInputTest, PageSoundFallsBackToConsoleMessagesWhenTheSiteRefusesTheSocket)
{
    LogCapture log;
    const QString page = writePage(
        QStringLiteral("strict.html"),
        QStringLiteral("<!DOCTYPE html><html><head><meta http-equiv='Content-Security-Policy' "
                       "content=\"connect-src 'none'\"></head><body><script>") +
            kWebAudioTone + QStringLiteral("</script></body></html>"));
    listen();
    auto source = create(page, false, {}, QJsonObject{{QLatin1String(keys::kPageAudio), true}});
    source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_soundPeak.load() > 0.3F; }, kTimeoutMs))
        << "peak " << m_soundPeak.load() << " in " << m_soundBlocks.load() << " blocks";
    QTest::qWait(500);
    EXPECT_FALSE(log.contains(QStringLiteral("through the local socket")));
    EXPECT_TRUE(QTest::qWaitFor([&]() { return log.contains(QStringLiteral("socket refused")); }, 6000))
        << log.all().toStdString();
    source->stopBlocking();
}

// A site that allows no scripts from blob addresses (no worklet, no Worker) still sends its
// sound, made by a ScriptProcessor on the page's main thread.
TEST_F(BrowserInputTest, PageSoundWithoutWorkletComesFromTheMainThread)
{
    LogCapture log;
    const QString page = writePage(
        QStringLiteral("noblob.html"),
        QStringLiteral("<!DOCTYPE html><html><head><meta http-equiv='Content-Security-Policy' "
                       "content=\"script-src 'unsafe-inline'\"></head><body><script>") +
            kWebAudioTone + QStringLiteral("</script></body></html>"));
    listen();
    auto source = create(page, false, {}, QJsonObject{{QLatin1String(keys::kPageAudio), true}});
    source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_soundPeak.load() > 0.3F; }, kTimeoutMs))
        << "peak " << m_soundPeak.load() << " in " << m_soundBlocks.load() << " blocks";
    EXPECT_TRUE(QTest::qWaitFor([&]() { return log.contains(QStringLiteral("script processor")); }, 2000));
#ifdef _WIN32
    // Windows: sound that passes the page's main thread is played 250 ms later (user's check
    // 2027-01-01: gaps at 100 ms); elsewhere it keeps 100 ms.
    EXPECT_TRUE(QTest::qWaitFor(
        [&]() { return log.contains(QStringLiteral("played 250 ms later (it passes the page's main thread)")); }, 2000))
        << log.all().toStdString();
#else
    EXPECT_FALSE(log.contains(QStringLiteral("passes the page's main thread"))) << log.all().toStdString();
#endif
    source->stopBlocking();
}

// A video site's policies (YouTube, 2027-01-01): scripts only from its own hosts, only with
// a nonce ('strict-dynamic', which ignores scheme sources such as blob:), and Trusted Types.
// The sound must still be made on the audio thread (the worklet comes from fusion-sound:).
TEST_F(BrowserInputTest, PageSoundUnderAStrictPolicyIsMadeByTheWorklet)
{
    LogCapture log;
    const QString page = writePage(
        QStringLiteral("strictdynamic.html"),
        QStringLiteral("<!DOCTYPE html><html><head><meta http-equiv='Content-Security-Policy' "
                       "content=\"script-src 'nonce-fusion' 'strict-dynamic' 'unsafe-eval' https: http:; "
                       "require-trusted-types-for 'script'\"><meta http-equiv='Content-Security-Policy' "
                       "content=\"script-src 'self' 'unsafe-inline' 'unsafe-eval' https://example.com\">"
                       "</head><body><script nonce='fusion'>") +
            kWebAudioTone + QStringLiteral("</script></body></html>"));
    // The page is a local file: let it load the worklet from fusion-sound: as a site would.
    struct LocalPagesRemote {
        LocalPagesRemote() { qputenv("FUSION_TEST_LOCAL_PAGES_REMOTE", "1"); }
        ~LocalPagesRemote() { qunsetenv("FUSION_TEST_LOCAL_PAGES_REMOTE"); }
    } localPagesRemote;
    listen();
    auto source = create(page, false, {}, QJsonObject{{QLatin1String(keys::kPageAudio), true}});
    source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_soundPeak.load() > 0.3F; }, kTimeoutMs))
        << "peak " << m_soundPeak.load() << " in " << m_soundBlocks.load() << " blocks";
    EXPECT_TRUE(QTest::qWaitFor([&]() { return log.contains(QStringLiteral("sound by worklet")); }, 3000))
        << log.all().toStdString();
    source->stopBlocking();
}

TEST_F(BrowserInputTest, PageAudioElementReachesTheMixer)
{
    auto source = createSounding(QStringLiteral("element.html"), kAudioElementTone);
    source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_soundPeak.load() > 0.3F; }, kTimeoutMs))
        << "peak " << m_soundPeak.load() << " in " << m_soundBlocks.load() << " blocks";
    source->stopBlocking();
}

TEST_F(BrowserInputTest, SoundOfAFrameInThePageReachesTheMixer)
{
    const QString inner = writePage(QStringLiteral("inner.html"),
                                    QStringLiteral("<!DOCTYPE html><html><body><script>") + kWebAudioTone +
                                        QStringLiteral("</script></body></html>"));
    auto source = createSounding(QStringLiteral("outer.html"),
                                 QStringLiteral("var f=document.createElement('iframe');f.src='") +
                                     QUrl::fromLocalFile(inner).toString() +
                                     QStringLiteral("';document.body.appendChild(f);"));
    source->start();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_soundPeak.load() > 0.3F; }, kTimeoutMs))
        << "peak " << m_soundPeak.load() << " in " << m_soundBlocks.load() << " blocks";
    source->stopBlocking();
}

TEST_F(BrowserInputTest, PageWithoutSoundSettingSendsNoSound)
{
    auto source = createSounding(QStringLiteral("quiet.html"), kWebAudioTone, false);
    source->start();
    ASSERT_TRUE(waitForHubFrames(10));
    QTest::qWait(1000);
    EXPECT_EQ(m_soundBlocks.load(), 0);
    source->stopBlocking();
}
