#include "application/text_input.h"
#include "browser/web_page_renderer.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_runtime.h"
#include "inputs/input_source.h"

#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <QVideoFrame>

#include <gst/gst.h>

#include <gtest/gtest.h>

using namespace fusion;
using application::InputType;
using Command = inputs::InputSource::TextCommand;
namespace t = application::text_settings;

namespace {

constexpr int kTimeoutMs = 15000;

// Text inputs rendered at 640×360: what viewers see, checked in the pixels.
class TextInputTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        ASSERT_TRUE(media::initializeGStreamer());
        m_factory.setPageRendererFactory(m_pages.function());
    }

    void TearDown() override
    {
        if (m_source) {
            m_source->stopBlocking();
        }
    }

    // Starts a text of a kind: green box without text by default, in the middle.
    void start(const QString& kind, const QJsonObject& options = {})
    {
        QJsonObject settings = application::defaultTextSettings(kind);
        settings.insert(QLatin1String(t::kBackColor), QStringLiteral("#00ff00"));
        settings.insert(QLatin1String(t::kOpacity), 100);
        for (auto it = options.begin(); it != options.end(); ++it) {
            settings.insert(it.key(), it.value());
        }
        m_input = application::makeInputDefinition(InputType::Text, QStringLiteral("Text"), settings);
        ASSERT_TRUE(application::validateInputDefinition(m_input));
        m_source = m_factory.create(m_input, {640, 360, {30, 1}});
        m_source->start();
    }

    void change(const char* key, const QJsonValue& value)
    {
        m_input.settings.insert(QLatin1String(key), value);
        EXPECT_TRUE(m_source->updateDefinition(m_input)) << "changes without a restart";
    }

    QImage picture() const { return m_source->lastFrame().isValid() ? m_source->lastFrame().toImage() : QImage(); }
    // Number of pixels of about this colour (opaque).
    int count(const QColor& wanted) const
    {
        const QImage image = picture().convertToFormat(QImage::Format_ARGB32);
        int n = 0;
        for (int y = 0; y < image.height(); y += 2) {
            for (int x = 0; x < image.width(); x += 2) {
                const QColor c = image.pixelColor(x, y);
                n += c.alpha() > 200 && std::abs(c.red() - wanted.red()) < 60 && std::abs(c.green() - wanted.green()) < 60 &&
                     std::abs(c.blue() - wanted.blue()) < 60;
            }
        }
        return n;
    }
    template <typename Condition>
    bool becomes(Condition condition) const { return QTest::qWaitFor(condition, kTimeoutMs); }
    // Whether the picture is the same over some time.
    bool steady(int ms) const
    {
        const QImage before = picture();
        QTest::qWait(ms);
        return picture() == before;
    }

    QTemporaryDir m_dir;
    media::GstInputSourceFactory m_factory{nullptr};
    browser::WebPageRendererFactory m_pages;
    application::InputDefinition m_input;
    std::unique_ptr<inputs::InputSource> m_source;
};

const QColor kGreen(0, 255, 0);
const QColor kRed(255, 0, 0);

} // namespace

TEST_F(TextInputTest, EveryKindShowsItsBoxAndText)
{
    for (const QString& kind : application::textKinds()) {
        if (kind == QStringLiteral("credits")) {
            continue; // waits below the picture until played: CreditsRollUpUntilEverythingHasGone
        }
        start(kind, {{QLatin1String(t::kColor), QStringLiteral("#ff0000")}, {QLatin1String(t::kAccent), QStringLiteral("#0000ff")},
                     {QLatin1String(t::kDate), true}});
        EXPECT_TRUE(becomes([&]() { return count(kGreen) > 200 && count(kRed) > 20; }))
            << kind.toStdString() << ": box " << count(kGreen) << ", text " << count(kRed);
        EXPECT_EQ(picture().pixelColor(2, 180).alpha(), 0) << kind.toStdString() << ": transparent beside the box";
        m_source->stopBlocking();
    }
}

TEST_F(TextInputTest, TextAndLookChangeWhileRunning)
{
    start(QStringLiteral("plain"), {{QLatin1String(t::kText), QStringLiteral("A")}});
    ASSERT_TRUE(becomes([&]() { return count(kGreen) > 200; }));
    const int before = count(kGreen);
    change(t::kText, QStringLiteral("A much longer text\n<b>not markup</b>\"'\\ </script>"));
    EXPECT_TRUE(becomes([&]() { return count(kGreen) > 3 * before; }));
    change(t::kBackColor, QStringLiteral("#ff0000"));
    EXPECT_TRUE(becomes([&]() { return count(kRed) > 3 * before && count(kGreen) == 0; }));
    EXPECT_EQ(m_source->status(), inputs::InputStatus::Running);
}

TEST_F(TextInputTest, TimerWaitsForStartAndPauses)
{
    start(QStringLiteral("timer"));
    ASSERT_TRUE(becomes([&]() { return count(kGreen) > 200; }));
    QTest::qWait(700);
    const QImage zero = picture();
    EXPECT_TRUE(steady(1500)) << "stopped until Start";
    m_source->textCommand(Command::Start);
    EXPECT_TRUE(becomes([&]() { return picture() != zero; }));
    EXPECT_FALSE(steady(1500));
    m_source->textCommand(Command::Pause);
    QTest::qWait(400);
    EXPECT_TRUE(steady(1500));
    EXPECT_NE(picture(), zero);
    m_source->textCommand(Command::Reset);
    EXPECT_TRUE(becomes([&]() { return picture() == zero; }));
}

TEST_F(TextInputTest, CountdownEndsWithItsText)
{
    start(QStringLiteral("countdown"), {{QLatin1String(t::kDuration), 2}, {QLatin1String(t::kColor), QStringLiteral("#ff0000")},
                                        {QLatin1String(t::kEndText), QStringLiteral("SEGERA DIMULAI")}});
    ASSERT_TRUE(becomes([&]() { return count(kRed) > 20; }));
    QTest::qWait(500);
    const int digits = picture().width() ? count(kGreen) + count(kRed) : 0;
    EXPECT_TRUE(steady(1200)) << "stopped until Start";
    m_source->textCommand(Command::Start);
    EXPECT_TRUE(becomes([&]() { return count(kGreen) + count(kRed) > digits * 3 / 2; })) << "the end text is wider";
    QTest::qWait(300);
    EXPECT_TRUE(steady(1200));
}

TEST_F(TextInputTest, CreditsRollUpUntilEverythingHasGone)
{
    start(QStringLiteral("credits"), {{QLatin1String(t::kColor), QStringLiteral("#ff0000")}, {QLatin1String(t::kSize), 120},
                                      {QLatin1String(t::kSpeed), 600}});
    ASSERT_TRUE(m_source->hasPlayback());
    ASSERT_TRUE(becomes([&]() { return m_source->status() == inputs::InputStatus::Running && m_source->playback().durationMs > 0; }));
    const qint64 duration = m_source->playback().durationMs;
    EXPECT_EQ(count(kRed), 0) << "waits below the picture";
    EXPECT_EQ(m_source->playback().positionMs, 0);

    m_source->play();
    EXPECT_TRUE(becomes([&]() { return count(kRed) > 20; })) << "rolls in from the bottom";
    EXPECT_TRUE(becomes([&]() { return m_source->playback().positionMs > 0; })) << "reports where it is";
    m_source->pause();
    QTest::qWait(400);
    EXPECT_TRUE(steady(800)) << "stands still while paused";
    const qint64 paused = m_source->playback().positionMs;
    EXPECT_GT(paused, 0);

    change(t::kSpeed, 300);
    EXPECT_TRUE(becomes([&]() { return m_source->playback().durationMs > duration * 3 / 2; })) << "slower: takes longer";
    EXPECT_FALSE(m_source->playback().playing);

    m_source->seek(0);
    EXPECT_TRUE(becomes([&]() { return count(kRed) == 0; })) << "back below the picture";
    change(t::kSpeed, 1500);
    m_source->play();
    EXPECT_TRUE(becomes([&]() { return m_source->playback().ended; })) << "ends once everything has gone";
    EXPECT_FALSE(m_source->playback().playing);
    EXPECT_EQ(m_source->playback().positionMs, m_source->playback().durationMs);
    EXPECT_TRUE(becomes([&]() { return count(kRed) == 0; })) << "nothing left on the picture";

    m_source->play();
    EXPECT_TRUE(becomes([&]() { return count(kRed) > 20; })) << "plays again from the beginning";
    m_source->rewind();
    EXPECT_TRUE(becomes([&]() { return count(kRed) == 0 && m_source->playback().positionMs == 0; }));
    EXPECT_EQ(picture().pixelColor(320, 180).alpha(), 0) << "transparent";
}

TEST_F(TextInputTest, CreditsCanHaveAColourBehindTheirColumn)
{
    start(QStringLiteral("credits"), {{QLatin1String(t::kBackground), QStringLiteral("color")}, {QLatin1String(t::kOpacity), 100},
                                      {QLatin1String(t::kWidth), 50}});
    // The band stands still, as high as the picture, also before the roll is played.
    EXPECT_TRUE(becomes([&]() { return picture().pixelColor(320, 10).green() > 200 && picture().pixelColor(320, 350).green() > 200; }));
    EXPECT_EQ(picture().pixelColor(320, 10).alpha(), 255);
    EXPECT_EQ(picture().pixelColor(20, 180).alpha(), 0) << "transparent beside the column";
    change(t::kOpacity, 40);
    EXPECT_TRUE(becomes([&]() { return std::abs(picture().pixelColor(320, 180).alpha() - 102) < 15; })) << "see-through";
}

TEST_F(TextInputTest, CreditsColumnCanBeAtTheLeftOrRightEdge)
{
    start(QStringLiteral("credits"), {{QLatin1String(t::kBackground), QStringLiteral("color")}, {QLatin1String(t::kOpacity), 100},
                                      {QLatin1String(t::kWidth), 50}, {QLatin1String(t::kColumn), QStringLiteral("left")},
                                      {QLatin1String(t::kMargin), 0}});
    const auto covered = [&](int x) { return picture().pixelColor(x, 180).alpha() == 255; };
    EXPECT_TRUE(becomes([&]() { return covered(10) && covered(300) && !covered(340) && !covered(630); })) << "the left half";
    change(t::kColumn, QStringLiteral("right"));
    EXPECT_TRUE(becomes([&]() { return !covered(10) && !covered(300) && covered(340) && covered(630); })) << "the right half";
    change(t::kMargin, 60); // 20 pixels on a 360-line picture
    EXPECT_TRUE(becomes([&]() { return !covered(630) && covered(600); })) << "away from the edge";
    change(t::kWidth, 100);
    EXPECT_TRUE(becomes([&]() { return covered(10) && covered(600) && !covered(630); }))
        << "as wide as the picture less the margin, never past it";
}

TEST_F(TextInputTest, CreditsOnAirAtOnceRollWhenTheirPageIsThere)
{
    start(QStringLiteral("credits"), {{QLatin1String(t::kColor), QStringLiteral("#ff0000")}, {QLatin1String(t::kSize), 120},
                                      {QLatin1String(t::kSpeed), 600}});
    m_source->play(); // before the page has loaded, as the playback director does
    EXPECT_TRUE(becomes([&]() { return count(kRed) > 20; }));
}

TEST_F(TextInputTest, TickerMovesOnlyWhileShown)
{
    start(QStringLiteral("ticker"));
    ASSERT_TRUE(becomes([&]() { return count(kGreen) > 200; }));
    EXPECT_FALSE(steady(200));
    EXPECT_EQ(picture().pixelColor(320, 20).alpha(), 0) << "only the strip at the bottom";
    m_source->textCommand(Command::Hide);
    EXPECT_TRUE(becomes([&]() { return count(kGreen) == 0; }));
    m_source->textCommand(Command::Show);
    EXPECT_TRUE(becomes([&]() { return count(kGreen) > 200; }));
}

TEST_F(TextInputTest, StillTextIsNotGrabbedAllTheTime)
{
    start(QStringLiteral("plain"));
    ASSERT_TRUE(becomes([&]() { return count(kGreen) > 200; }));
    QTest::qWait(2000);
    const quint64 before = m_source->frameCount();
    QTest::qWait(3000);
    EXPECT_LE(m_source->frameCount() - before, 5u);
    EXPECT_GE(m_source->frameCount() - before, 2u) << "stays alive";
}

TEST_F(TextInputTest, PictureAndVideoBackgrounds)
{
    QImage red(64, 64, QImage::Format_RGB32);
    red.fill(kRed);
    const QString image = m_dir.filePath(QStringLiteral("latar #1.png"));
    ASSERT_TRUE(red.save(image));
    start(QStringLiteral("ticker"), {{QLatin1String(t::kBackground), QStringLiteral("image")}, {QLatin1String(t::kBackFile), image}});
    EXPECT_TRUE(becomes([&]() { return count(kRed) > 200; }));

    change(t::kBackFile, m_dir.filePath(QStringLiteral("missing.png")));
    EXPECT_TRUE(becomes([&]() { return !m_source->statusMessage().isEmpty() && count(kRed) == 0; }));
    EXPECT_GT(count(kGreen), 200) << "the colour shows instead";

    const QString video = m_dir.filePath(QStringLiteral("latar.webm"));
    GstElement* encode = gst_parse_launch(
        QStringLiteral("videotestsrc pattern=red num-buffers=30 ! video/x-raw,width=160,height=90,framerate=30/1 ! vp8enc ! webmmux ! filesink location=\"%1\"")
            .arg(video).toUtf8().constData(), nullptr);
    ASSERT_NE(encode, nullptr);
    gst_element_set_state(encode, GST_STATE_PLAYING);
    GstBus* bus = gst_element_get_bus(encode);
    if (GstMessage* end = gst_bus_timed_pop_filtered(bus, 10 * GST_SECOND, static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR))) {
        gst_message_unref(end);
    }
    gst_object_unref(bus);
    gst_element_set_state(encode, GST_STATE_NULL);
    gst_object_unref(encode);
    change(t::kBackFile, video);
    change(t::kBackground, QStringLiteral("video"));
    EXPECT_TRUE(becomes([&]() { return count(kRed) > 200 && m_source->statusMessage().isEmpty(); }))
        << m_source->statusMessage().toStdString();
}

TEST_F(TextInputTest, BackgroundOpacityCoversPicturesToo)
{
    QImage red(64, 64, QImage::Format_RGB32);
    red.fill(kRed);
    const QString image = m_dir.filePath(QStringLiteral("latar.png"));
    ASSERT_TRUE(red.save(image));
    start(QStringLiteral("plain"), {{QLatin1String(t::kText), QStringLiteral("           ")}, {QLatin1String(t::kSize), 200},
                                    {QLatin1String(t::kOpacity), 50}});
    const auto middle = [&]() { return picture().isNull() ? QColor(0, 0, 0, 0) : picture().pixelColor(320, 180); };
    EXPECT_TRUE(becomes([&]() { return std::abs(middle().alpha() - 128) < 12 && middle().green() > 200; })) << middle().alpha();
    change(t::kBackFile, image);
    change(t::kBackground, QStringLiteral("image"));
    EXPECT_TRUE(becomes([&]() { return middle().red() > 200 && std::abs(middle().alpha() - 128) < 12; })) << middle().alpha();
    change(t::kOpacity, 0);
    EXPECT_TRUE(becomes([&]() { return middle().alpha() == 0; }));
}

TEST_F(TextInputTest, OwnPositionFollowsTheAlignedSideAndStaysInside)
{
    start(QStringLiteral("plain"), {{QLatin1String(t::kText), QStringLiteral("A")}, {QLatin1String(t::kAlign), QStringLiteral("left")},
                                    {QLatin1String(t::kPosition), QStringLiteral("custom")}, {QLatin1String(t::kPosX), 2500},
                                    {QLatin1String(t::kPosY), 2500}});
    const auto box = [&]() { return m_source->contentBox(); };
    const auto near = [](double a, double b) { return std::abs(a - b) < 0.005; };
    ASSERT_TRUE(becomes([&]() { return count(kGreen) > 100 && near(box().x(), 0.25) && near(box().center().y(), 0.25); }))
        << box().x() << " " << box().center().y();
    // The box that is told is the box that is seen.
    const QColor inside = picture().pixelColor(static_cast<int>(box().x() * 640) + 3, 90);
    EXPECT_GT(inside.alpha(), 200);
    EXPECT_EQ(picture().pixelColor(static_cast<int>(box().x() * 640) - 4, 90).alpha(), 0);

    const double width = box().width();
    change(t::kText, QStringLiteral("A longer text"));
    EXPECT_TRUE(becomes([&]() { return box().width() > 2 * width && near(box().x(), 0.25); })) << "the left edge stays";
    change(t::kPosX, 10000);
    change(t::kPosY, 10000);
    EXPECT_TRUE(becomes([&]() { return near(box().right(), 1) && near(box().bottom(), 1); })) << "never outside the picture";
    change(t::kAlign, QStringLiteral("center"));
    change(t::kPosX, 5000);
    EXPECT_TRUE(becomes([&]() { return near(box().center().x(), 0.5); }));

    m_source->textCommand(Command::Hide);
    EXPECT_TRUE(becomes([&]() { return count(kGreen) == 0; }));
    EXPECT_TRUE(near(box().center().x(), 0.5)) << "hiding does not move the place";
    m_source->textCommand(Command::Show);
    change(t::kPosition, QStringLiteral("top-left"));
    change(t::kMargin, 0);
    EXPECT_TRUE(becomes([&]() { return near(box().x(), 0) && near(box().y(), 0) && count(kGreen) > 100; }));
}

TEST_F(TextInputTest, FixedPositionsMoveEveryKind)
{
    for (const QString& kind : {QStringLiteral("plain"), QStringLiteral("lower_third"), QStringLiteral("timer"),
                                QStringLiteral("countdown"), QStringLiteral("clock")}) {
        start(kind, {{QLatin1String(t::kPosition), QStringLiteral("custom")}, {QLatin1String(t::kMargin), 0}});
        ASSERT_TRUE(becomes([&]() { return count(kGreen) > 100; })) << kind.toStdString();
        for (const char* place : {"bottom-right", "top-left", "middle-center", "top-right", "bottom-left"}) {
            change(t::kPosition, QLatin1String(place));
            const QString wanted = QLatin1String(place);
            const auto there = [&]() {
                const QRectF box = m_source->contentBox();
                const double x = wanted.endsWith(QStringLiteral("left")) ? box.left() : wanted.endsWith(QStringLiteral("right")) ? 1 - box.right() : box.center().x() - 0.5;
                const double y = wanted.startsWith(QStringLiteral("top")) ? box.top() : wanted.startsWith(QStringLiteral("bottom")) ? 1 - box.bottom() : box.center().y() - 0.5;
                // Also in the picture, not only in what the page says.
                const QPoint edge(static_cast<int>(box.center().x() * 640), static_cast<int>(box.top() * 360) + 2);
                return std::abs(x) < 0.01 && std::abs(y) < 0.01 && picture().pixelColor(edge).alpha() > 200;
            };
            EXPECT_TRUE(becomes(there)) << kind.toStdString() << " " << place;
        }
        m_source->stopBlocking();
    }
}

TEST_F(TextInputTest, TickerOnlyMovesUpAndDown)
{
    start(QStringLiteral("ticker"), {{QLatin1String(t::kPosition), QStringLiteral("custom")}, {QLatin1String(t::kPosX), 9000},
                                     {QLatin1String(t::kPosY), 5000}});
    EXPECT_TRUE(becomes([&]() {
        const QRectF box = m_source->contentBox();
        return count(kGreen) > 200 && box.x() == 0 && std::abs(box.width() - 1) < 0.005 && std::abs(box.center().y() - 0.5) < 0.005;
    }));
}

// On a real display the page can be loaded before it has its size (seen on macOS when a
// project with a ticker was opened: nothing to see until a setting changed).
TEST(TextPage, TakesItsSizeWhenItArrivesAfterTheText)
{
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQuick\nimport QtWebEngine\nWebEngineView {}", QUrl());
    QQuickWindow window;
    window.resize(640, 360);
    std::unique_ptr<QQuickItem> view(qobject_cast<QQuickItem*>(component.create()));
    ASSERT_NE(view, nullptr) << component.errorString().toStdString();
    view->setParentItem(window.contentItem());
    view->setSize({640, 0});
    window.show();

    QFile page(QStringLiteral(":/fusion/browser/text_page.html"));
    ASSERT_TRUE(page.open(QIODevice::ReadOnly));
    const QString script = QStringLiteral("<script>fusionApply(%1)</script>")
                               .arg(QString::fromUtf8(QJsonDocument(application::defaultTextSettings(QStringLiteral("ticker"))).toJson()));
    QMetaObject::invokeMethod(view.get(), "loadHtml", Q_ARG(QString, QString::fromUtf8(page.readAll()) + script),
                              Q_ARG(QUrl, QUrl(QStringLiteral("file:///"))));
    const auto title = [&]() { return view->property("title").toString(); };
    ASSERT_TRUE(QTest::qWaitFor([&]() { return title().startsWith(QStringLiteral("still")); }, kTimeoutMs))
        << title().toStdString();
    view->setSize({640, 360});
    EXPECT_TRUE(QTest::qWaitFor([&]() { return title().startsWith(QStringLiteral("live")); }, 5000)) << title().toStdString();
}

TEST_F(TextInputTest, HiddenTextIsCompletelyEmpty)
{
    start(QStringLiteral("plain"), {{QLatin1String(t::kAnimation), QStringLiteral("none")}});
    ASSERT_TRUE(becomes([&]() { return count(kGreen) > 200; }));
    const auto visible = [&]() {
        const QImage image = picture().convertToFormat(QImage::Format_ARGB32);
        int n = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                n += qAlpha(image.pixel(x, y)) != 0;
            }
        }
        return n;
    };
    m_source->textCommand(Command::Hide);
    EXPECT_TRUE(becomes([&]() { return visible() == 0; })) << "not even the renderer's mark";
    const quint64 before = m_source->frameCount();
    EXPECT_TRUE(becomes([&]() { return m_source->frameCount() > before + 1; })) << "still alive";
}
