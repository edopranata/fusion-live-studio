#include "application/slideshow.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_runtime.h"
#include "inputs/input_source.h"
#include "slideshow/slide_pictures.h"
#include "slideshow/slide_thumbnails.h"
#include "slideshow/slideshow_renderer.h"

#include <QElapsedTimer>
#include <QImage>
#include <QJsonArray>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QVideoFrame>

#include <gtest/gtest.h>

#include <cstdlib>

using namespace fusion;
using application::InputType;
using application::PictureFit;
using application::PicturePlacement;
using application::SlideTransition;
using inputs::InputSource;
using inputs::InputStatus;
namespace keys = application::slideshow_settings;

namespace {

constexpr int kTimeoutMs = 10000;
const QColor kRed(220, 30, 30);
const QColor kGreen(30, 200, 30);
const QColor kBlue(30, 30, 220);

bool near(const QColor& c, const QColor& wanted, int tolerance = 40)
{
    return std::abs(c.red() - wanted.red()) < tolerance && std::abs(c.green() - wanted.green()) < tolerance &&
           std::abs(c.blue() - wanted.blue()) < tolerance;
}

QImage filled(QSize size, const QColor& color)
{
    QImage image(size, QImage::Format_ARGB32);
    image.fill(color);
    return image;
}

QString writePicture(const QTemporaryDir& dir, const QString& name, QSize size, const QColor& color)
{
    const QString path = dir.filePath(name);
    EXPECT_TRUE(filled(size, color).save(path));
    return path;
}

PicturePlacement placed(PictureFit fit)
{
    PicturePlacement placement;
    placement.fit = fit;
    return placement;
}

} // namespace

TEST(SlidePictures, FitShowsTheWholePictureAndFillTheWholeFrame)
{
    QTemporaryDir dir;
    // 2:1 into 16:9: fitted, bars above and below; filled, cropped at the sides.
    const QString wide = writePicture(dir, QStringLiteral("wide.png"), {400, 200}, kRed);
    const QImage fitted = slideshow::slidePicture(wide, {320, 180}, placed(PictureFit::Fit));
    ASSERT_EQ(fitted.size(), QSize(320, 180));
    EXPECT_EQ(fitted.format(), QImage::Format_ARGB32);
    EXPECT_TRUE(near(fitted.pixelColor(160, 90), kRed));
    EXPECT_TRUE(near(fitted.pixelColor(160, 2), Qt::black)) << "a bar above";
    EXPECT_TRUE(near(fitted.pixelColor(2, 90), kRed));
    const QImage fill = slideshow::slidePicture(wide, {320, 180}, placed(PictureFit::Fill));
    EXPECT_TRUE(near(fill.pixelColor(160, 2), kRed));
    EXPECT_TRUE(near(fill.pixelColor(2, 2), kRed));

    // Portrait into 16:9: bars at the sides.
    const QString tall = writePicture(dir, QStringLiteral("tall.jpg"), {300, 600}, kBlue);
    const QImage portrait = slideshow::slidePicture(tall, {320, 180}, placed(PictureFit::Fit));
    EXPECT_TRUE(near(portrait.pixelColor(160, 90), kBlue));
    EXPECT_TRUE(near(portrait.pixelColor(10, 90), Qt::black));
}

TEST(SlidePictures, OwnBoxAndCropPlaceThePicture)
{
    QTemporaryDir dir;
    // Left half red, right half green.
    QImage halves = filled({400, 200}, kRed);
    for (int y = 0; y < 200; ++y) {
        for (int x = 200; x < 400; ++x) {
            halves.setPixelColor(x, y, kGreen);
        }
    }
    const QString path = dir.filePath(QStringLiteral("halves.png"));
    ASSERT_TRUE(halves.save(path));

    // Stretched over the whole frame, the left half cropped away: green everywhere.
    PicturePlacement crop = placed(PictureFit::Custom);
    crop.cropLeft = 0.5;
    const QImage cropped = slideshow::slidePicture(path, {320, 180}, crop);
    EXPECT_TRUE(near(cropped.pixelColor(10, 90), kGreen));
    EXPECT_TRUE(near(cropped.pixelColor(310, 90), kGreen));

    // Into the right half of the frame: black on the left.
    PicturePlacement box = placed(PictureFit::Custom);
    box.x = 0.5;
    box.width = 0.5;
    const QImage boxed = slideshow::slidePicture(path, {320, 180}, box);
    EXPECT_TRUE(near(boxed.pixelColor(80, 90), Qt::black));
    EXPECT_TRUE(near(boxed.pixelColor(170, 90), kRed));
    EXPECT_TRUE(near(boxed.pixelColor(310, 90), kGreen));
}

TEST(SlidePictures, PreviewKeyNamesFilePlacementAndFrame)
{
    slideshow::SlidePreview preview;
    preview.file = QStringLiteral("/Pictures/Holiday & friends/#1 ä.jpg");
    preview.placement = placed(PictureFit::Fill);
    preview.placement.cropTop = 0.1;
    preview.frame = QSize(1080, 1920);
    const QString key = slideshow::slidePreviewKey(preview);
    EXPECT_FALSE(key.contains(QLatin1Char('/')));
    EXPECT_FALSE(key.contains(QLatin1Char('#')));
    EXPECT_EQ(slideshow::slidePreviewFromKey(key), preview);
    EXPECT_FALSE(slideshow::slidePreviewFromKey(QStringLiteral("not*a*key")));

    // The provider draws it in the frame's shape, inside the size asked for.
    QTemporaryDir dir;
    preview.file = writePicture(dir, QStringLiteral("blue.png"), {200, 200}, kBlue);
    preview.placement = placed(PictureFit::Fit);
    preview.frame = QSize(1920, 1080);
    slideshow::SlideThumbnailProvider provider;
    QSize size;
    const QImage image = provider.requestImage(slideshow::slidePreviewKey(preview), &size, QSize(320, 320));
    EXPECT_EQ(size, QSize(320, 180));
    EXPECT_TRUE(near(image.pixelColor(160, 90), kBlue));
    EXPECT_TRUE(near(image.pixelColor(5, 90), Qt::black)) << "a bar at the side";
}

TEST(SlidePictures, FileThatIsNoPictureGivesNothing)
{
    QTemporaryDir dir;
    QFile text(dir.filePath(QStringLiteral("notes.png")));
    ASSERT_TRUE(text.open(QIODevice::WriteOnly));
    text.write("not a picture");
    text.close();
    EXPECT_TRUE(slideshow::slidePicture(text.fileName(), {320, 180}, placed(PictureFit::Fit)).isNull());
    EXPECT_TRUE(slideshow::slidePicture(dir.filePath(QStringLiteral("gone.png")), {320, 180}, placed(PictureFit::Fit)).isNull());
}

// Each transition starts on the old picture, ends on the new one and is in between halfway.
TEST(SlideTransitions, EachGoesFromTheOldPictureToTheNewOne)
{
    const QImage from = filled({320, 180}, kRed);
    const QImage to = filled({320, 180}, kBlue);
    for (const SlideTransition transition : application::slideTransitions()) {
        if (transition == SlideTransition::Random) {
            continue;
        }
        const std::string name = application::slideTransitionName(transition).toStdString();
        EXPECT_TRUE(near(slideshow::composeSlides(from, to, transition, 0.0).pixelColor(160, 90), kRed)) << name;
        EXPECT_TRUE(near(slideshow::composeSlides(from, to, transition, 1.0).pixelColor(160, 90), kBlue)) << name;
    }
    const auto at = [&](SlideTransition transition, double t, int x, int y) {
        return slideshow::composeSlides(from, to, transition, t).pixelColor(x, y);
    };
    // Halfway.
    const QColor mixed = at(SlideTransition::Fade, 0.5, 160, 90);
    EXPECT_TRUE(mixed.red() > 80 && mixed.red() < 160 && mixed.blue() > 80 && mixed.blue() < 160) << "a mix";
    EXPECT_TRUE(near(at(SlideTransition::FadeThroughBlack, 0.5, 160, 90), Qt::black));
    EXPECT_TRUE(near(at(SlideTransition::FadeThroughBlack, 0.25, 160, 90), QColor(110, 15, 15)));
    EXPECT_TRUE(near(at(SlideTransition::PushLeft, 0.5, 40, 90), kRed));
    EXPECT_TRUE(near(at(SlideTransition::PushLeft, 0.5, 280, 90), kBlue)) << "the new one comes from the right";
    EXPECT_TRUE(near(at(SlideTransition::PushRight, 0.5, 40, 90), kBlue));
    EXPECT_TRUE(near(at(SlideTransition::PushRight, 0.5, 280, 90), kRed));
    EXPECT_TRUE(near(at(SlideTransition::PushUp, 0.5, 160, 20), kRed));
    EXPECT_TRUE(near(at(SlideTransition::PushUp, 0.5, 160, 160), kBlue)) << "the new one comes from below";
    EXPECT_TRUE(near(at(SlideTransition::PushDown, 0.5, 160, 20), kBlue));
    EXPECT_TRUE(near(at(SlideTransition::PushDown, 0.5, 160, 160), kRed));
    EXPECT_TRUE(near(at(SlideTransition::WipeLeft, 0.5, 40, 90), kRed));
    EXPECT_TRUE(near(at(SlideTransition::WipeLeft, 0.5, 280, 90), kBlue));
    EXPECT_TRUE(near(at(SlideTransition::WipeRight, 0.5, 40, 90), kBlue));
    EXPECT_TRUE(near(at(SlideTransition::WipeRight, 0.5, 280, 90), kRed));
    EXPECT_TRUE(near(at(SlideTransition::ZoomIn, 0.5, 160, 90), kBlue)) << "grows from the middle";
    EXPECT_TRUE(near(at(SlideTransition::ZoomIn, 0.5, 5, 5), kRed));
    EXPECT_TRUE(near(at(SlideTransition::Cut, 0.5, 160, 90), kBlue));
}

namespace {

class SlideshowInputTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        ASSERT_TRUE(media::initializeGStreamer());
        ASSERT_TRUE(m_dir.isValid());
        m_factory.setSlideshowRendererFactory(m_slideshows.function());
        m_files = {writePicture(m_dir, QStringLiteral("1.png"), {640, 360}, kRed),
                   writePicture(m_dir, QStringLiteral("2.png"), {640, 360}, kGreen),
                   writePicture(m_dir, QStringLiteral("3.jpg"), {640, 360}, kBlue)};
    }
    void TearDown() override
    {
        if (m_source) {
            m_source->stopBlocking();
        }
    }

    void setPictures(const QStringList& files, QJsonObject options = {})
    {
        QJsonArray slides;
        for (const QString& file : files) {
            slides.append(QJsonObject{{QLatin1String(keys::kSlideFile), file}});
        }
        options.insert(QLatin1String(keys::kSlides), slides);
        // Pictures change at once unless a test sets a transition.
        if (!options.contains(QLatin1String(keys::kTransition))) {
            options.insert(QLatin1String(keys::kTransition), QStringLiteral("cut"));
        }
        if (!options.contains(QLatin1String(keys::kDefaultDuration))) {
            options.insert(QLatin1String(keys::kDefaultDuration), application::kMinSlideMs);
        }
        m_input.settings = options;
    }
    void start(const QStringList& files, const QJsonObject& options = {})
    {
        m_input = application::makeInputDefinition(InputType::Slideshow, QStringLiteral("Photos"));
        setPictures(files, options);
        m_source = m_factory.create(m_input, {640, 360, {30, 1}});
        m_source->start();
    }
    QColor middle() const
    {
        const QVideoFrame& frame = m_source->lastFrame();
        return frame.isValid() ? frame.toImage().pixelColor(320, 180) : QColor();
    }
    bool shows(const QColor& wanted, int timeoutMs = kTimeoutMs) const
    {
        return QTest::qWaitFor([&]() { return near(middle(), wanted); }, timeoutMs);
    }
    bool atPage(int page) const
    {
        return QTest::qWaitFor([&]() { return m_source->playback().page == page; }, kTimeoutMs);
    }

    QTemporaryDir m_dir;
    QStringList m_files;
    slideshow::SlideshowRendererFactory m_slideshows; // outlives the sources
    media::GstInputSourceFactory m_factory{nullptr};
    application::InputDefinition m_input;
    std::unique_ptr<InputSource> m_source;
};

} // namespace

TEST_F(SlideshowInputTest, StartsPausedOnTheFirstPictureAndPlaysThemInTurn)
{
    start(m_files);
    ASSERT_TRUE(shows(kRed));
    EXPECT_EQ(m_source->status(), InputStatus::Running);
    EXPECT_TRUE(m_source->hasPlayback());
    EXPECT_EQ(m_source->lastFrame().size(), QSize(640, 360));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_source->playback().pageCount == 3; }, kTimeoutMs));
    EXPECT_EQ(m_source->playback().durationMs, 3 * application::kMinSlideMs);
    EXPECT_EQ(m_source->playback().page, 1);
    QTest::qWait(1300);
    EXPECT_TRUE(near(middle(), kRed)) << "paused until played";

    QElapsedTimer clock;
    m_source->play();
    clock.start();
    ASSERT_TRUE(shows(kGreen));
    EXPECT_GT(clock.elapsed(), 800) << "after the picture's time";
    EXPECT_EQ(m_source->playback().page, 2);
    ASSERT_TRUE(shows(kBlue));
    ASSERT_TRUE(shows(kRed, 2500)) << "loops by default";
    EXPECT_TRUE(m_source->playback().playing);
}

TEST_F(SlideshowInputTest, NextPreviousAndSeekChooseAPicture)
{
    start(m_files);
    ASSERT_TRUE(shows(kRed));
    m_source->pageCommand(InputSource::PageCommand::Forward);
    EXPECT_TRUE(shows(kGreen));
    EXPECT_TRUE(atPage(2));
    m_source->pageCommand(InputSource::PageCommand::Forward);
    EXPECT_TRUE(shows(kBlue));
    m_source->pageCommand(InputSource::PageCommand::Forward); // loop: the first again
    EXPECT_TRUE(shows(kRed));
    m_source->pageCommand(InputSource::PageCommand::Back); // and back to the last
    EXPECT_TRUE(shows(kBlue));
    m_source->seek(1500); // within the second picture
    EXPECT_TRUE(shows(kGreen));
    EXPECT_TRUE(QTest::qWaitFor([&]() { return std::abs(m_source->playback().positionMs - 1500) < 100; }, kTimeoutMs));
    m_source->pageCommand(InputSource::PageCommand::Home);
    EXPECT_TRUE(shows(kRed));
    EXPECT_FALSE(m_source->playback().playing) << "choosing a picture does not play";
}

TEST_F(SlideshowInputTest, WithoutLoopItEndsOnTheLastPicture)
{
    start(m_files, {{QLatin1String(application::input_settings::kLoop), false}});
    ASSERT_TRUE(shows(kRed));
    m_source->seek(2500);
    ASSERT_TRUE(shows(kBlue));
    m_source->play();
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_source->playback().ended; }, kTimeoutMs));
    EXPECT_FALSE(m_source->playback().playing);
    EXPECT_EQ(m_source->playback().positionMs, m_source->playback().durationMs);
    QTest::qWait(300);
    EXPECT_TRUE(near(middle(), kBlue)) << "stays on the last picture";
    m_source->play(); // from the start again, like a clip
    EXPECT_TRUE(shows(kRed));
    EXPECT_FALSE(m_source->playback().ended);
}

TEST_F(SlideshowInputTest, TransitionMixesThePictures)
{
    start(m_files, {{QLatin1String(keys::kTransition), QStringLiteral("fade")},
                    {QLatin1String(keys::kTransitionDuration), 400}});
    ASSERT_TRUE(shows(kRed));
    m_source->pageCommand(InputSource::PageCommand::Forward);
    bool between = false;
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < 1500 && !between) {
        QTest::qWait(15);
        const QColor c = middle();
        between = c.red() > 70 && c.red() < 180 && c.green() > 60 && c.green() < 160;
    }
    EXPECT_TRUE(between) << "a mix of both pictures during the fade";
    EXPECT_TRUE(shows(kGreen));
}

TEST_F(SlideshowInputTest, ChangedPicturesApplyWithoutRestartAndKeepThePictureShown)
{
    start(m_files);
    ASSERT_TRUE(shows(kRed));
    m_source->pageCommand(InputSource::PageCommand::Forward);
    ASSERT_TRUE(shows(kGreen));
    QSignalSpy status(m_source.get(), &InputSource::statusChanged);
    setPictures({m_files.at(1), m_files.at(2)}); // the red one removed
    EXPECT_TRUE(m_source->updateDefinition(m_input));
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_source->playback().pageCount == 2; }, kTimeoutMs));
    EXPECT_TRUE(atPage(1)) << "the green picture, now the first";
    EXPECT_TRUE(near(middle(), kGreen));
    EXPECT_EQ(m_source->playback().durationMs, 2 * application::kMinSlideMs);
    EXPECT_EQ(status.count(), 0) << "the input keeps running";
}

TEST_F(SlideshowInputTest, ChangedPlacementOfThePictureShownAppliesAtOnce)
{
    start(m_files);
    ASSERT_TRUE(shows(kRed));
    // The red picture into the left half of the frame: the middle turns black.
    QJsonArray slides = m_input.settings.value(QLatin1String(keys::kSlides)).toArray();
    QJsonObject first = slides.at(0).toObject();
    first.insert(QLatin1String(keys::kSlidePicture), QJsonObject{{QStringLiteral("fit"), QStringLiteral("custom")},
                                                                 {QStringLiteral("width"), 0.4}});
    slides.replace(0, first);
    m_input.settings.insert(QLatin1String(keys::kSlides), slides);
    QSignalSpy status(m_source.get(), &InputSource::statusChanged);
    EXPECT_TRUE(m_source->updateDefinition(m_input));
    EXPECT_TRUE(shows(Qt::black));
    EXPECT_TRUE(atPage(1));
    const QImage frame = m_source->lastFrame().toImage();
    EXPECT_TRUE(near(frame.pixelColor(100, 180), kRed));
    EXPECT_EQ(status.count(), 0) << "the input keeps running";
}

TEST_F(SlideshowInputTest, PictureThatCannotBeReadIsBlackWithAMessage)
{
    start({m_files.at(0), m_dir.filePath(QStringLiteral("gone.png"))});
    ASSERT_TRUE(shows(kRed));
    m_source->pageCommand(InputSource::PageCommand::Forward);
    EXPECT_TRUE(shows(Qt::black));
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_source->statusMessage().contains(QStringLiteral("gone.png")); },
                                kTimeoutMs));
    m_source->pageCommand(InputSource::PageCommand::Forward);
    EXPECT_TRUE(shows(kRed));
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_source->statusMessage().isEmpty(); }, kTimeoutMs));
}
