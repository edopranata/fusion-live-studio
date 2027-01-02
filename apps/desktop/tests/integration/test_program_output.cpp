#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_frame_converter.h"
#include "gstreamer/gst_program_output.h"
#include "gstreamer/gst_runtime.h"
#include "inputs/input_source.h"

#include <QElapsedTimer>
#include <QImage>
#include <QJsonObject>
#include <QTest>
#include <QVideoSink>

#include <gst/gst.h>

#include <gtest/gtest.h>

#include <atomic>

using namespace fusion;
using application::InputType;
using switcher::ActiveTransition;
using switcher::Clock;
using switcher::OutputStatus;
using switcher::ProgramState;
namespace keys = application::input_settings;

namespace {

constexpr int kTimeoutMs = 10000;

application::VideoFormat programFormat()
{
    return {320, 180, {30, 1}};
}

// Mean grey level (0–255) of a frame, sampled on a grid.
int meanLevel(const QVideoFrame& frame)
{
    if (!frame.isValid()) {
        return -1;
    }
    const QImage image = frame.toImage();
    if (image.isNull()) {
        return -1;
    }
    long long sum = 0;
    int samples = 0;
    for (int y = image.height() / 8; y < image.height(); y += image.height() / 4) {
        for (int x = image.width() / 8; x < image.width(); x += image.width() / 4) {
            sum += qGray(image.pixel(x, y));
            ++samples;
        }
    }
    return samples > 0 ? static_cast<int>(sum / samples) : -1;
}

class ProgramOutputTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        auto initialized = media::initializeGStreamer();
        ASSERT_TRUE(initialized) << initialized.error().toString().toStdString();
        m_output = std::make_unique<media::GstProgramOutput>(m_factory.sampleHub());
    }

    void TearDown() override
    {
        m_output->stopBlocking();
        for (auto& source : m_sources) {
            source->stopBlocking();
        }
    }

    // Starts a test pattern input (e.g. "white", "black", "blue") and waits for frames.
    QUuid addPattern(const QString& pattern)
    {
        auto definition = application::makeInputDefinition(
            InputType::TestPattern, pattern, QJsonObject{{QLatin1String(keys::kPattern), pattern}});
        auto source = m_factory.create(definition, programFormat());
        source->start();
        const bool running = QTest::qWaitFor([&]() { return source->frameCount() >= 3; }, kTimeoutMs);
        EXPECT_TRUE(running) << "pattern " << pattern.toStdString() << " produced no frames";
        m_sources.push_back(std::move(source));
        return definition.id;
    }

    bool startOutput()
    {
        m_output->start(programFormat());
        return QTest::qWaitFor(
            [&]() {
                return m_output->status() == OutputStatus::Running && m_output->lastFrame().isValid();
            },
            kTimeoutMs);
    }

    // Waits until the program shows a level within [low, high]; returns the time taken.
    qint64 waitForLevel(int low, int high, int timeoutMs = 3000)
    {
        QElapsedTimer timer;
        timer.start();
        const bool reached = QTest::qWaitFor(
            [&]() {
                const int level = meanLevel(m_output->lastFrame());
                return level >= low && level <= high;
            },
            timeoutMs);
        return reached ? timer.elapsed() : -1;
    }

    media::GstInputSourceFactory m_factory{nullptr};
    std::unique_ptr<media::GstProgramOutput> m_output;
    std::vector<std::unique_ptr<inputs::InputSource>> m_sources;
};

} // namespace

TEST_F(ProgramOutputTest, RendersBlackAtProjectRateWithoutInputs)
{
    ASSERT_TRUE(startOutput());
    EXPECT_EQ(m_output->lastFrame().width(), 320);
    EXPECT_EQ(m_output->lastFrame().height(), 180);
    EXPECT_LE(meanLevel(m_output->lastFrame()), 40);

    // The output measures its frame rate once per second.
    ASSERT_TRUE(QTest::qWaitFor([&]() { return m_output->measuredFrameRate() > 0.0; }, 3000));
    QTest::qWait(1100);
    EXPECT_NEAR(m_output->measuredFrameRate(), 30.0, 4.0);
    EXPECT_DOUBLE_EQ(m_output->targetFrameRate(), 30.0);
    EXPECT_TRUE(m_output->isFrameRateHealthy());
}

TEST_F(ProgramOutputTest, CutSwitchesProgramInput)
{
    const QUuid white = addPattern(QStringLiteral("white"));
    const QUuid black = addPattern(QStringLiteral("black"));
    ASSERT_TRUE(startOutput());

    m_output->setState(ProgramState{white, std::nullopt});
    EXPECT_GE(waitForLevel(200, 255), 0) << "white input not on program";

    m_output->setState(ProgramState{black, std::nullopt});
    const qint64 cutMs = waitForLevel(0, 40);
    EXPECT_GE(cutMs, 0) << "black input not on program";
    EXPECT_LT(cutMs, 500);

    m_output->setState(ProgramState{});
    EXPECT_GE(waitForLevel(0, 40), 0);
}

TEST_F(ProgramOutputTest, FadeBlendsFromProgramToPreview)
{
    const QUuid white = addPattern(QStringLiteral("white"));
    const QUuid black = addPattern(QStringLiteral("black"));
    ASSERT_TRUE(startOutput());
    m_output->setState(ProgramState{white, std::nullopt});
    ASSERT_GE(waitForLevel(200, 255), 0);

    const auto start = Clock::now();
    m_output->setState(ProgramState{
        white, ActiveTransition{white, black, application::TransitionType::Fade, start,
                                std::chrono::milliseconds(3000)}});
    // Halfway the two inputs are mixed about evenly.
    QTest::qWait(1500);
    const int middle = meanLevel(m_output->lastFrame());
    EXPECT_GT(middle, 70);
    EXPECT_LT(middle, 190);

    QTest::qWait(1700);
    EXPECT_LE(meanLevel(m_output->lastFrame()), 40);
    m_output->setState(ProgramState{black, std::nullopt});
    QTest::qWait(300);
    EXPECT_LE(meanLevel(m_output->lastFrame()), 40);
}

// The other transitions move or scale the pictures in the compositor; held halfway (as by
// the T-bar) each shows its own mix of the two.
TEST_F(ProgramOutputTest, PushZoomAndFadeThroughBlackPlaceBothPictures)
{
    const QUuid white = addPattern(QStringLiteral("white"));
    const QUuid black = addPattern(QStringLiteral("black"));
    ASSERT_TRUE(startOutput());
    m_output->setState(ProgramState{white, std::nullopt});
    ASSERT_GE(waitForLevel(200, 255), 0);

    const auto grey = [&](double fx, double fy, int low, int high) {
        return QTest::qWaitFor(
            [&]() {
                const QImage image = m_output->lastFrame().toImage();
                if (image.isNull()) {
                    return false;
                }
                const int level = qGray(image.pixel(static_cast<int>(fx * image.width()),
                                                    static_cast<int>(fy * image.height())));
                return level >= low && level <= high;
            },
            3000);
    };
    const auto hold = [&](application::TransitionType type, double position) {
        m_output->setState(ProgramState{
            white, ActiveTransition{white, black, type, Clock::now(), std::chrono::milliseconds(1000), position}});
    };

    using application::TransitionType;
    hold(TransitionType::PushLeft, 0.5); // white goes out to the left, black comes in
    EXPECT_TRUE(grey(0.25, 0.5, 200, 255)) << "push left: Program in the left half";
    EXPECT_TRUE(grey(0.75, 0.5, 0, 40)) << "push left: Preview in the right half";
    hold(TransitionType::PushRight, 0.5);
    EXPECT_TRUE(grey(0.25, 0.5, 0, 40)) << "push right";
    EXPECT_TRUE(grey(0.75, 0.5, 200, 255));
    hold(TransitionType::PushUp, 0.5);
    EXPECT_TRUE(grey(0.5, 0.25, 200, 255)) << "push up";
    EXPECT_TRUE(grey(0.5, 0.75, 0, 40));
    hold(TransitionType::PushDown, 0.5);
    EXPECT_TRUE(grey(0.5, 0.25, 0, 40)) << "push down";
    EXPECT_TRUE(grey(0.5, 0.75, 200, 255));

    hold(TransitionType::CoverUp, 0.5); // black comes up over white, which stays
    EXPECT_TRUE(grey(0.5, 0.25, 200, 255)) << "cover up: Program in the upper half";
    EXPECT_TRUE(grey(0.5, 0.75, 0, 40)) << "cover up: Preview in the lower half";
    hold(TransitionType::UncoverRight, 0.5); // white goes out to the right, over black
    EXPECT_TRUE(grey(0.25, 0.5, 0, 40)) << "uncover right: Preview in the left half";
    EXPECT_TRUE(grey(0.75, 0.5, 200, 255)) << "uncover right: Program in the right half";

    hold(TransitionType::ZoomIn, 0.5); // black at 65 % in the middle, over white
    EXPECT_TRUE(grey(0.5, 0.5, 0, 40)) << "zoom: Preview in the middle";
    EXPECT_TRUE(grey(0.05, 0.05, 200, 255)) << "zoom: Program around it";
    hold(TransitionType::ZoomOut, 0.5); // white at 65 % in the middle, over black
    EXPECT_TRUE(grey(0.5, 0.5, 200, 255)) << "zoom out: Program in the middle, on top";
    EXPECT_TRUE(grey(0.05, 0.05, 0, 40)) << "zoom out: Preview around it";

    hold(TransitionType::FadeThroughBlack, 0.5);
    EXPECT_GE(waitForLevel(0, 40), 0) << "fade through black: black halfway";
    hold(TransitionType::FadeThroughBlack, 0.25);
    EXPECT_GE(waitForLevel(90, 170), 0) << "fade through black: Program half faded";

    // Over: Preview whole, in its place (no offset or size left on the pad).
    m_output->setState(ProgramState{black, std::nullopt});
    EXPECT_TRUE(grey(0.05, 0.05, 0, 40));
    EXPECT_TRUE(grey(0.95, 0.95, 0, 40));
    m_output->setState(ProgramState{white, std::nullopt});
    EXPECT_TRUE(grey(0.05, 0.05, 200, 255)) << "white whole again";
    EXPECT_TRUE(grey(0.95, 0.95, 200, 255));
}

TEST_F(ProgramOutputTest, SwitchNeverShowsStaleInput)
{
    const QUuid white = addPattern(QStringLiteral("white"));
    const QUuid black = addPattern(QStringLiteral("black"));
    const QUuid blue = addPattern(QStringLiteral("blue"));
    ASSERT_TRUE(startOutput());

    QVideoSink sink;
    int brightFrames = 0;
    bool watching = false;
    QObject::connect(&sink, &QVideoSink::videoFrameChanged, &sink, [&](const QVideoFrame& frame) {
        if (watching && meanLevel(frame) > 200) {
            ++brightFrames;
        }
    });
    m_output->addVideoSink(&sink);

    // white → black → blue: blue reuses the slot that last held white.
    m_output->setState(ProgramState{white, std::nullopt});
    ASSERT_GE(waitForLevel(200, 255), 0);
    m_output->setState(ProgramState{black, std::nullopt});
    ASSERT_GE(waitForLevel(0, 40), 0);
    watching = true;
    m_output->setState(ProgramState{blue, std::nullopt});
    QTest::qWait(800);
    m_output->removeVideoSink(&sink);

    EXPECT_EQ(brightFrames, 0) << "a frame of the previous input appeared after the switch";
    const int level = meanLevel(m_output->lastFrame());
    EXPECT_GT(level, 10);
    EXPECT_LT(level, 120);
}

TEST_F(ProgramOutputTest, HeldInputKeepsItsPictureOnProgramWhileItGoesOn)
{
    const QUuid ball = addPattern(QStringLiteral("ball")); // a moving picture
    ASSERT_TRUE(startOutput());
    m_output->setState(ProgramState{ball, std::nullopt});
    ASSERT_TRUE(QTest::qWaitFor([&]() { return meanLevel(m_output->lastFrame()) >= 0; }, kTimeoutMs));
    const auto changes = [&](int ms) {
        const QImage first = m_output->lastFrame().toImage();
        return QTest::qWaitFor([&]() { return m_output->lastFrame().toImage() != first; }, ms);
    };
    ASSERT_TRUE(changes(kTimeoutMs)) << "the ball does not move on Program";

    ProgramState held{ball, std::nullopt};
    held.held = {ball};
    m_output->setState(held);
    // Counted in the input's frames, not in time: on a busy CI runner the input brought a
    // frame every few hundred ms, and a frame from before the hold came after 200 ms. A
    // frame on its way may change Program once; then it keeps its picture while the input
    // goes on for 10 frames.
    QImage shown = m_output->lastFrame().toImage();
    quint64 since = m_sources.front()->frameCount();
    const bool keeps = QTest::qWaitFor(
        [&]() {
            const QImage now = m_output->lastFrame().toImage();
            if (now != shown) {
                shown = now;
                since = m_sources.front()->frameCount();
                return false;
            }
            return m_sources.front()->frameCount() >= since + 10;
        },
        kTimeoutMs);
    EXPECT_TRUE(keeps) << "Program did not keep the held picture while the input went on";

    m_output->setState(ProgramState{ball, std::nullopt});
    EXPECT_TRUE(changes(kTimeoutMs)) << "Program did not go on after the hold";
}

TEST_F(ProgramOutputTest, FormatChangeRestartsAtNewSize)
{
    ASSERT_TRUE(startOutput());
    m_output->start({640, 360, {25, 1}});
    ASSERT_TRUE(QTest::qWaitFor(
        [&]() { return m_output->lastFrame().isValid() && m_output->lastFrame().width() == 640; },
        kTimeoutMs));
    EXPECT_EQ(m_output->lastFrame().height(), 360);
    EXPECT_DOUBLE_EQ(m_output->targetFrameRate(), 25.0);
}

TEST_F(ProgramOutputTest, StopAndRestart)
{
    ASSERT_TRUE(startOutput());
    m_output->stop();
    EXPECT_EQ(m_output->status(), OutputStatus::Stopped);
    ASSERT_TRUE(startOutput());
}

TEST_F(ProgramOutputTest, CutHasNoBlackGap)
{
    const QUuid white = addPattern(QStringLiteral("white"));
    const QUuid blue = addPattern(QStringLiteral("blue"));
    ASSERT_TRUE(startOutput());
    m_output->setState(ProgramState{white, std::nullopt});
    ASSERT_GE(waitForLevel(200, 255), 0);

    QVideoSink sink;
    std::vector<int> levels;
    QObject::connect(&sink, &QVideoSink::videoFrameChanged, &sink,
                     [&](const QVideoFrame& frame) { levels.push_back(meanLevel(frame)); });
    m_output->addVideoSink(&sink);
    m_output->setState(ProgramState{blue, std::nullopt});
    QTest::qWait(600);
    m_output->removeVideoSink(&sink);

    ASSERT_GT(levels.size(), 5u);
    const int blueLevel = levels.back();
    std::string trace;
    int blackFrames = 0;
    for (const int level : levels) {
        trace += std::to_string(level) + " ";
        if (level < blueLevel / 2) {
            ++blackFrames;
        }
    }
    EXPECT_EQ(blackFrames, 0) << "levels after cut: " << trace;
}

TEST_F(ProgramOutputTest, RendersFullHdAt60Fps)
{
    m_output->start({1920, 1080, {60, 1}});
    ASSERT_TRUE(QTest::qWaitFor(
        [&]() {
            return m_output->status() == OutputStatus::Running && m_output->lastFrame().isValid();
        },
        kTimeoutMs))
        << "no program frame at 1920x1080@60";
    EXPECT_EQ(m_output->lastFrame().width(), 1920);
    EXPECT_EQ(m_output->lastFrame().height(), 1080);
    // Frames keep flowing. The exact rate depends on the CPU (hosted CI runners reach
    // about half of 60 fps in debug builds); RendersBlackAtProjectRateWithoutInputs
    // checks the rate at a small format.
    QTest::qWait(2200);
    EXPECT_GT(m_output->measuredFrameRate(), 10.0);
}

TEST_F(ProgramOutputTest, StartsReliably)
{
    addPattern(QStringLiteral("smpte"));
    addPattern(QStringLiteral("ball"));
    const application::VideoFormat formats[] = {{1920, 1080, {60, 1}}, {1280, 720, {30, 1}}};
    int failures = 0;
    for (int attempt = 0; attempt < 12; ++attempt) {
        media::GstProgramOutput output(m_factory.sampleHub());
        output.start(formats[attempt % 2]);
        const bool producing =
            QTest::qWaitFor([&]() { return output.lastFrame().isValid(); }, 3000);
        if (!producing) {
            ++failures;
        }
        output.stopBlocking();
    }
    // The fixture's own output must not take the sample hub away; restore it.
    m_output = std::make_unique<media::GstProgramOutput>(m_factory.sampleHub());
    EXPECT_EQ(failures, 0);
}

namespace {

// A picture as an input would publish it: transparent (if alpha) with one filled box.
GstSample* picture(int width, int height, QRgb color, QRect box, bool alpha = true)
{
    QImage image(width, height, QImage::Format_ARGB32);
    image.fill(alpha ? Qt::transparent : Qt::black);
    for (int y = box.top(); y <= box.bottom(); ++y) {
        for (int x = box.left(); x <= box.right(); ++x) {
            image.setPixel(x, y, color);
        }
    }
    GstBuffer* buffer = gst_buffer_new_memdup(image.constBits(), static_cast<gsize>(image.sizeInBytes()));
    GstCaps* caps = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, alpha ? "BGRA" : "BGRx", "width", G_TYPE_INT, width,
                                        "height", G_TYPE_INT, height, "framerate", GST_TYPE_FRACTION, 30, 1, nullptr);
    GstSample* sample = gst_sample_new(buffer, caps, nullptr, nullptr);
    gst_buffer_unref(buffer);
    gst_caps_unref(caps);
    return sample;
}

} // namespace

TEST_F(ProgramOutputTest, PictureIsFilledStretchedMovedAndCropped)
{
    ASSERT_TRUE(startOutput());
    // 4:3, the right half red, the left half black; published once, like a window that
    // stands still.
    const QUuid window = QUuid::createUuid();
    GstSample* sample = picture(240, 180, qRgba(255, 0, 0, 255), QRect(120, 0, 120, 180), false);
    m_factory.sampleHub().publish(window, sample);
    gst_sample_unref(sample);
    const auto near = [&](double fx, double fy, QColor want) {
        return QTest::qWaitFor([&]() {
            const QImage image = m_output->lastFrame().toImage();
            if (image.isNull()) {
                return false;
            }
            const QColor c = image.pixelColor(static_cast<int>(fx * image.width()), static_cast<int>(fy * image.height()));
            return std::abs(c.red() - want.red()) < 40 && std::abs(c.green() - want.green()) < 40 && std::abs(c.blue() - want.blue()) < 40;
        }, 3000);
    };
    ProgramState state{window, std::nullopt};
    const auto show = [&](application::PictureFit fit, double x, double width, double cropLeft = 0.0) {
        application::PicturePlacement placement;
        placement.fit = fit;
        placement.x = x;
        placement.width = width;
        placement.cropLeft = cropLeft;
        state.placed = {{window, placement}};
        m_output->setState(state);
    };
    m_output->setState(state);
    EXPECT_TRUE(near(0.8, 0.5, Qt::red));
    EXPECT_TRUE(near(0.95, 0.5, Qt::black)) << "bar on the right";

    using application::PictureFit;
    show(PictureFit::Custom, 0.0, 1.0); // stretched over the whole screen
    EXPECT_TRUE(near(0.97, 0.5, Qt::red));
    EXPECT_TRUE(near(0.97, 0.03, Qt::red));
    EXPECT_TRUE(near(0.4, 0.5, Qt::black));
    show(PictureFit::Custom, 0.0, 0.5); // in the left half of the screen
    EXPECT_TRUE(near(0.4, 0.5, Qt::red));
    EXPECT_TRUE(near(0.6, 0.5, Qt::black));
    // Style: a border inside the box; fading towards black.
    state.placed[0].placement.style.borderWidth = 60; // 10 px at 180 lines
    state.placed[0].placement.style.borderColor = 0xffffff00;
    m_output->setState(state);
    EXPECT_TRUE(near(4.0 / 320, 0.5, Qt::yellow)) << "border";
    EXPECT_TRUE(near(0.25, 0.5, Qt::red)) << "inside the border";
    state.placed[0].placement.style = {};
    state.placed[0].placement.style.opacity = 0.5;
    m_output->setState(state);
    EXPECT_TRUE(near(0.25, 0.5, QColor(128, 0, 0)));
    show(PictureFit::Custom, -0.5, 1.0); // half of it off the screen
    EXPECT_TRUE(near(0.1, 0.5, Qt::red));
    EXPECT_TRUE(near(0.7, 0.5, Qt::black));
    show(PictureFit::Custom, 1.5, 1.0); // all of it
    EXPECT_TRUE(near(0.1, 0.5, Qt::black));
    show(PictureFit::Custom, 0.0, 1.0, 0.5); // only the red half
    EXPECT_TRUE(near(0.1, 0.5, Qt::red));
    EXPECT_TRUE(near(0.9, 0.5, Qt::red));
    show(PictureFit::Fill, 0.0, 1.0);
    EXPECT_TRUE(near(0.1, 0.5, Qt::black));
    EXPECT_TRUE(near(0.97, 0.5, Qt::red));

    state.placed.clear(); // the whole picture again
    m_output->setState(state);
    EXPECT_TRUE(near(0.95, 0.5, Qt::black));
    EXPECT_TRUE(near(0.8, 0.5, Qt::red));
}

TEST_F(ProgramOutputTest, LayersAreDrawnOverProgramWithTheirTransparency)
{
    const QUuid white = addPattern(QStringLiteral("white"));
    const QUuid black = addPattern(QStringLiteral("black"));
    ASSERT_TRUE(startOutput());
    const QUuid ticker = QUuid::createUuid();
    const QUuid video = QUuid::createUuid();
    const auto publish = [&](const QUuid& id, GstSample* sample) {
        m_factory.sampleHub().publish(id, sample);
        gst_sample_unref(sample);
    };
    publish(ticker, picture(640, 360, qRgba(255, 0, 0, 255), QRect(0, 320, 640, 40)));
    publish(video, picture(160, 90, qRgba(0, 0, 255, 255), QRect(0, 0, 160, 90), false));
    const auto near = [&](double fx, double fy, QColor want) {
        return QTest::qWaitFor([&]() {
            const QImage image = m_output->lastFrame().toImage();
            if (image.isNull()) {
                return false;
            }
            const QColor c = image.pixelColor(static_cast<int>(fx * image.width()), static_cast<int>(fy * image.height()));
            return std::abs(c.red() - want.red()) < 40 && std::abs(c.green() - want.green()) < 40 && std::abs(c.blue() - want.blue()) < 40;
        }, 3000);
    };
    // Frames published for the encoders show the layers too.
    std::atomic<int> redInHub{0};
    const auto consumer = m_factory.sampleHub().addConsumer([&](const QUuid& id, GstSample* sample) {
        if (id != media::GstProgramOutput::programId()) {
            return;
        }
        const auto frame = media::videoFrameFromSample(sample);
        const QColor c = frame ? frame->toImage().pixelColor(160, 170) : QColor();
        redInHub += c.red() > 200 && c.green() < 60;
    });

    ProgramState state{white, std::nullopt};
    state.layers[0].input = ticker;
    m_output->setState(state);
    EXPECT_TRUE(near(0.5, 0.95, Qt::red));
    EXPECT_TRUE(near(0.5, 0.5, Qt::white)) << "transparent part";
    EXPECT_GT(redInHub.load(), 0);

    // The layer stays through a cut; a new frame of the input replaces the old one.
    state.program = black;
    m_output->setState(state);
    EXPECT_TRUE(near(0.5, 0.5, Qt::black));
    EXPECT_TRUE(near(0.5, 0.95, Qt::red));
    publish(ticker, picture(640, 360, qRgba(0, 255, 0, 255), QRect(0, 320, 640, 40)));
    EXPECT_TRUE(near(0.5, 0.95, Qt::green));

    // Without a layer position it lies where Preview shows it: over everything, or in the
    // box and crop of its picture placement. What it does not cover stays visible.
    state.layers[7].input = video;
    m_output->setState(state);
    EXPECT_TRUE(near(0.1, 0.1, Qt::blue));
    EXPECT_TRUE(near(0.1, 0.95, Qt::blue));
    state.layers[7].placement = {application::PictureFit::Custom, 0.5, 0.0, 0.5, 0.5, 0, 0, 0, 0, {}};
    m_output->setState(state);
    EXPECT_TRUE(near(0.1, 0.1, Qt::black));
    EXPECT_TRUE(near(0.97, 0.05, Qt::blue));
    EXPECT_TRUE(near(0.55, 0.45, Qt::blue));
    EXPECT_TRUE(near(0.75, 0.6, Qt::black));
    // Its style: a border inside the box, round corners that show what lies below.
    state.layers[7].placement.style.borderWidth = 60; // 10 px at 180 lines
    state.layers[7].placement.style.borderColor = 0xffffff00;
    state.layers[7].placement.style.cornerRadius = 240; // 40 px
    state.layers[7].placement.style.shadow = 30;
    m_output->setState(state);
    EXPECT_TRUE(near(164.0 / 320, 0.25, Qt::yellow)) << "border";
    EXPECT_TRUE(near(0.75, 0.25, Qt::blue)) << "inside the border";
    EXPECT_TRUE(near(161.0 / 320, 88.0 / 180, Qt::black)) << "round corner";
    EXPECT_TRUE(near(0.75, 0.6, Qt::black)) << "shadow on black";
    state.layers[7].placement.style = {};

    // Or in a corner, above lower layers.
    state.layers[7].position = application::LayerPosition::BottomRight;
    m_output->setState(state);
    EXPECT_TRUE(near(0.85, 0.85, Qt::blue));
    EXPECT_TRUE(near(0.3, 0.3, Qt::black));
    EXPECT_TRUE(near(0.1, 0.95, Qt::green));
    state.layers[7].position = application::LayerPosition::TopLeft;
    m_output->setState(state);
    EXPECT_TRUE(near(0.15, 0.15, Qt::blue));
    EXPECT_TRUE(near(0.85, 0.85, Qt::black));
    state.layers[7].position = application::LayerPosition::Full;
    m_output->setState(state);
    EXPECT_TRUE(near(0.1, 0.95, Qt::blue));

    // Off: gone, and a changed program format keeps the remaining layers.
    state.layers[7] = {};
    m_output->setState(state);
    EXPECT_TRUE(near(0.5, 0.5, Qt::black));
    m_output->start({160, 90, {30, 1}});
    EXPECT_TRUE(QTest::qWaitFor([&]() { return m_output->lastFrame().width() == 160; }, 5000));
    EXPECT_TRUE(near(0.5, 0.95, Qt::green));
    state.layers[0] = {};
    m_output->setState(state);
    EXPECT_TRUE(near(0.5, 0.95, Qt::black));
    m_factory.sampleHub().removeConsumer(consumer);
}
