#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_program_output.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/gst_scene_source.h"
#include "inputs/input_source.h"
#include "open_files.h"

#include <QImage>
#include <QJsonObject>
#include <QTest>
#include <QTimer>

#include <gst/gst.h>
#include <gtest/gtest.h>

using namespace fusion;
using application::InputType;
using application::KeyColor;
using application::LayoutPreset;
using application::SceneDefinition;
using application::SceneItem;
namespace keys = application::input_settings;

namespace {

constexpr int kTimeoutMs = 10000;

application::VideoFormat sceneFormat()
{
    return {320, 180, {30, 1}};
}

// Colour of the frame at a point given as fractions of its size.
QColor colorAt(const QVideoFrame& frame, double fx, double fy)
{
    if (!frame.isValid()) {
        return {};
    }
    const QImage image = frame.toImage();
    if (image.isNull()) {
        return {};
    }
    const int x = std::clamp(static_cast<int>(fx * image.width()), 0, image.width() - 1);
    const int y = std::clamp(static_cast<int>(fy * image.height()), 0, image.height() - 1);
    return image.pixelColor(x, y);
}

bool near(const QColor& color, int r, int g, int b, int tolerance = 40)
{
    return color.isValid() && std::abs(color.red() - r) <= tolerance &&
           std::abs(color.green() - g) <= tolerance && std::abs(color.blue() - b) <= tolerance;
}

std::string describe(const QColor& color)
{
    return color.isValid() ? color.name().toStdString() : std::string("invalid");
}

class SceneSourceTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        auto initialized = media::initializeGStreamer();
        ASSERT_TRUE(initialized) << initialized.error().toString().toStdString();
    }

    void TearDown() override
    {
        if (m_output) {
            m_output->stopBlocking();
        }
        if (m_scene) {
            m_scene->stopBlocking();
        }
        for (auto& source : m_sources) {
            source->stopBlocking();
        }
    }

    QUuid addPattern(const QString& pattern)
    {
        auto definition = application::makeInputDefinition(
            InputType::TestPattern, pattern, QJsonObject{{QLatin1String(keys::kPattern), pattern}});
        auto source = m_inputs.create(definition, sceneFormat());
        source->start();
        const bool running = QTest::qWaitFor([&]() { return source->frameCount() >= 3; }, kTimeoutMs);
        EXPECT_TRUE(running) << "pattern " << pattern.toStdString() << " produced no frames";
        m_sources.push_back(std::move(source));
        return definition.id;
    }

    bool startScene(const SceneDefinition& definition)
    {
        m_definition = definition;
        m_scene = m_scenes.create(definition, sceneFormat());
        m_scene->start();
        return QTest::qWaitFor(
            [&]() {
                return m_scene->status() == inputs::InputStatus::Running &&
                       m_scene->lastFrame().isValid();
            },
            kTimeoutMs);
    }

    void update(const SceneDefinition& definition)
    {
        m_definition = definition;
        m_scene->update(definition);
    }

    // Waits until the scene shows a colour near (r, g, b) at (fx, fy).
    ::testing::AssertionResult waitForColor(double fx, double fy, int r, int g, int b,
                                            int tolerance = 40)
    {
        QColor last;
        const bool reached = QTest::qWaitFor(
            [&]() {
                last = colorAt(m_scene->lastFrame(), fx, fy);
                return near(last, r, g, b, tolerance);
            },
            3000);
        if (reached) {
            return ::testing::AssertionSuccess();
        }
        return ::testing::AssertionFailure() << "at (" << fx << ", " << fy << ") got "
                                             << describe(last);
    }

    static SceneItem layer(const QUuid& source, LayoutPreset preset = LayoutPreset::FullScreen)
    {
        SceneItem item = application::makeSceneItem(source);
        application::applyLayoutPreset(item, preset);
        return item;
    }

    media::GstInputSourceFactory m_inputs{nullptr};
    media::GstSceneSourceFactory m_scenes{m_inputs.sampleHub()};
    std::vector<std::unique_ptr<inputs::InputSource>> m_sources;
    std::unique_ptr<scenes::SceneSource> m_scene;
    SceneDefinition m_definition;
    std::unique_ptr<media::GstProgramOutput> m_output;
};

} // namespace

TEST_F(SceneSourceTest, EmptySceneIsBlackAtProjectFormat)
{
    ASSERT_TRUE(startScene(application::makeSceneDefinition(QStringLiteral("Empty"))));
    EXPECT_EQ(m_scene->lastFrame().width(), 320);
    EXPECT_EQ(m_scene->lastFrame().height(), 180);
    EXPECT_TRUE(waitForColor(0.5, 0.5, 0, 0, 0));
}

TEST_F(SceneSourceTest, LayersStackBottomToTop)
{
    const QUuid white = addPattern(QStringLiteral("white"));
    const QUuid red = addPattern(QStringLiteral("red"));
    SceneDefinition scene = application::makeSceneDefinition(QStringLiteral("PiP"));
    scene.items = {layer(white), layer(red, LayoutPreset::PipBottomRight)};
    ASSERT_TRUE(startScene(scene));

    EXPECT_TRUE(waitForColor(0.3, 0.3, 255, 255, 255));
    EXPECT_TRUE(waitForColor(0.82, 0.82, 255, 0, 0)) << "PiP not on top";

    // Reordering puts the full-screen white layer above the PiP.
    std::swap(scene.items[0], scene.items[1]);
    update(scene);
    EXPECT_TRUE(waitForColor(0.82, 0.82, 255, 255, 255));
}

TEST_F(SceneSourceTest, PositionAndSizeChangeLive)
{
    const QUuid red = addPattern(QStringLiteral("red"));
    SceneDefinition scene = application::makeSceneDefinition(QStringLiteral("Move"));
    scene.items = {layer(red, LayoutPreset::PipTopLeft)};
    ASSERT_TRUE(startScene(scene));
    EXPECT_TRUE(waitForColor(0.15, 0.15, 255, 0, 0));
    EXPECT_TRUE(waitForColor(0.82, 0.82, 0, 0, 0));
    const quint64 framesBefore = m_scene->frameCount();

    application::applyLayoutPreset(scene.items[0], LayoutPreset::PipBottomRight);
    update(scene);
    EXPECT_TRUE(waitForColor(0.82, 0.82, 255, 0, 0));
    EXPECT_TRUE(waitForColor(0.15, 0.15, 0, 0, 0));
    // Same pipeline: it kept running.
    EXPECT_EQ(m_scene->status(), inputs::InputStatus::Running);
    EXPECT_GT(m_scene->frameCount(), framesBefore);
}

TEST_F(SceneSourceTest, OpacityAndVisibility)
{
    const QUuid black = addPattern(QStringLiteral("black"));
    const QUuid white = addPattern(QStringLiteral("white"));
    SceneDefinition scene = application::makeSceneDefinition(QStringLiteral("Blend"));
    scene.items = {layer(black), layer(white)};
    scene.items[1].opacity = 0.5;
    ASSERT_TRUE(startScene(scene));
    EXPECT_TRUE(waitForColor(0.5, 0.5, 128, 128, 128, 30));

    scene.items[1].visible = false;
    update(scene);
    EXPECT_TRUE(waitForColor(0.5, 0.5, 0, 0, 0));
}

TEST_F(SceneSourceTest, CropRemovesPartOfTheSource)
{
    const QUuid white = addPattern(QStringLiteral("white"));
    SceneDefinition scene = application::makeSceneDefinition(QStringLiteral("Crop"));
    scene.items = {layer(white)};
    ASSERT_TRUE(startScene(scene));
    EXPECT_TRUE(waitForColor(0.05, 0.5, 255, 255, 255));

    // Half the width remains; it keeps its aspect ratio, centred in the full-screen box.
    scene.items[0].cropLeft = 0.5;
    update(scene);
    EXPECT_TRUE(waitForColor(0.05, 0.5, 0, 0, 0));
    EXPECT_TRUE(waitForColor(0.5, 0.5, 255, 255, 255));
}

TEST_F(SceneSourceTest, ChromaKeyRevealsLayerBelow)
{
    const QUuid white = addPattern(QStringLiteral("white"));
    const QUuid green = addPattern(QStringLiteral("green"));
    SceneDefinition scene = application::makeSceneDefinition(QStringLiteral("Key"));
    scene.items = {layer(white), layer(green)};
    ASSERT_TRUE(startScene(scene));
    EXPECT_TRUE(waitForColor(0.5, 0.5, 0, 255, 0, 60));

    scene.items[1].chromaKey.enabled = true;
    scene.items[1].chromaKey.color = KeyColor::Green;
    update(scene);
    EXPECT_TRUE(waitForColor(0.5, 0.5, 255, 255, 255));

    scene.items[1].chromaKey.color = KeyColor::Custom;
    scene.items[1].chromaKey.customColor = QStringLiteral("#ff0000"); // keys red: green stays
    update(scene);
    EXPECT_TRUE(waitForColor(0.5, 0.5, 0, 255, 0, 60));
}

TEST_F(SceneSourceTest, SceneGoesToProgramLikeAnInput)
{
    const QUuid white = addPattern(QStringLiteral("white"));
    const QUuid red = addPattern(QStringLiteral("red"));
    SceneDefinition scene = application::makeSceneDefinition(QStringLiteral("On air"));
    scene.items = {layer(white), layer(red, LayoutPreset::PipBottomRight)};
    ASSERT_TRUE(startScene(scene));

    m_output = std::make_unique<media::GstProgramOutput>(m_inputs.sampleHub());
    m_output->start(sceneFormat());
    m_output->setState(switcher::ProgramState{scene.id, std::nullopt});
    const auto programShows = [&](double fx, double fy, int r, int g, int b) {
        return QTest::qWaitFor(
            [&]() { return near(colorAt(m_output->lastFrame(), fx, fy), r, g, b); }, kTimeoutMs);
    };
    EXPECT_TRUE(programShows(0.3, 0.3, 255, 255, 255));
    EXPECT_TRUE(programShows(0.82, 0.82, 255, 0, 0));
}

TEST_F(SceneSourceTest, AddingLayerRebuildsAndRestarts)
{
    const QUuid white = addPattern(QStringLiteral("white"));
    const QUuid red = addPattern(QStringLiteral("red"));
    SceneDefinition scene = application::makeSceneDefinition(QStringLiteral("Grow"));
    scene.items = {layer(white)};
    ASSERT_TRUE(startScene(scene));
    EXPECT_TRUE(waitForColor(0.82, 0.82, 255, 255, 255));

    scene.items.push_back(layer(red, LayoutPreset::PipBottomRight));
    update(scene);
    EXPECT_TRUE(waitForColor(0.82, 0.82, 255, 0, 0));
    EXPECT_TRUE(waitForColor(0.3, 0.3, 255, 255, 255));
}

TEST_F(SceneSourceTest, StoppedScenesAreFreed)
{
    SceneDefinition scene = application::makeSceneDefinition(QStringLiteral("Freed"));
    scene.items = {layer(addPattern(QStringLiteral("white")))};
    const auto run = [&]() {
        EXPECT_TRUE(startScene(scene));
        m_scene->stopBlocking();
        m_scene.reset();
        QCoreApplication::processEvents(); // messages still queued hold the pipeline
    };
    run();
    const int before = test::openFileCount();
    for (int i = 0; i < 6; ++i) {
        run();
    }
    EXPECT_LE(test::openFileCount(), before + 2);
}

TEST_F(SceneSourceTest, SameInputInTwoLayers)
{
    const QUuid red = addPattern(QStringLiteral("red"));
    SceneDefinition scene = application::makeSceneDefinition(QStringLiteral("Twice"));
    scene.items = {layer(red, LayoutPreset::PipTopLeft), layer(red, LayoutPreset::PipBottomRight)};
    ASSERT_TRUE(startScene(scene));
    EXPECT_TRUE(waitForColor(0.15, 0.15, 255, 0, 0));
    EXPECT_TRUE(waitForColor(0.82, 0.82, 255, 0, 0));
    EXPECT_TRUE(waitForColor(0.5, 0.5, 0, 0, 0));
}

namespace {

// A text-like input: the top half transparent, the bottom half blue; published 30 times a
// second as long as it lives.
class TransparentInput {
public:
    TransparentInput(media::SampleHub& hub, int width, int height) : m_hub(hub)
    {
        QImage image(width, height, QImage::Format_ARGB32);
        image.fill(Qt::transparent);
        for (int y = height / 2; y < height; ++y) {
            std::fill_n(reinterpret_cast<QRgb*>(image.scanLine(y)), width, qRgba(0, 0, 255, 255));
        }
        GstBuffer* buffer = gst_buffer_new_memdup(image.constBits(), static_cast<gsize>(image.sizeInBytes()));
        GstCaps* caps = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "BGRA", "width", G_TYPE_INT,
                                            width, "height", G_TYPE_INT, height, "framerate", GST_TYPE_FRACTION,
                                            30, 1, nullptr);
        m_sample = gst_sample_new(buffer, caps, nullptr, nullptr);
        gst_buffer_unref(buffer);
        gst_caps_unref(caps);
        m_hub.publish(m_id, m_sample);
        QObject::connect(&m_timer, &QTimer::timeout, [this]() { m_hub.publish(m_id, m_sample); });
        m_timer.start(33);
    }
    ~TransparentInput()
    {
        m_timer.stop();
        m_hub.forget(m_id);
        gst_sample_unref(m_sample);
    }
    TransparentInput(const TransparentInput&) = delete;
    TransparentInput& operator=(const TransparentInput&) = delete;

    [[nodiscard]] QUuid id() const { return m_id; }

private:
    media::SampleHub& m_hub;
    QUuid m_id = QUuid::createUuid();
    GstSample* m_sample = nullptr;
    QTimer m_timer;
};

} // namespace

// A layer whose source has alpha is drawn onto the finished frame: its transparent part
// shows the layers below, with its opacity, visibility, place and crop.
TEST_F(SceneSourceTest, TransparentLayerShowsTheLayersBelow)
{
    const QUuid white = addPattern(QStringLiteral("white"));
    TransparentInput text(m_inputs.sampleHub(), 320, 180);
    m_scenes.setAlphaSources([&text](const QUuid& id) { return id == text.id(); });
    SceneDefinition scene = application::makeSceneDefinition(QStringLiteral("Text"));
    scene.items = {layer(white), layer(text.id())};
    ASSERT_TRUE(startScene(scene));
    EXPECT_TRUE(waitForColor(0.5, 0.25, 255, 255, 255));
    EXPECT_TRUE(waitForColor(0.5, 0.75, 0, 0, 255));

    scene.items[1].opacity = 0.5;
    update(scene);
    EXPECT_TRUE(waitForColor(0.5, 0.75, 128, 128, 255, 30));
    scene.items[1].visible = false;
    update(scene);
    EXPECT_TRUE(waitForColor(0.5, 0.75, 255, 255, 255));

    // The bottom-right quarter: the blue half fills its lower half.
    scene.items[1].visible = true;
    scene.items[1].opacity = 1.0;
    scene.items[1].x = 0.5;
    scene.items[1].y = 0.5;
    scene.items[1].width = 0.5;
    scene.items[1].height = 0.5;
    update(scene);
    EXPECT_TRUE(waitForColor(0.75, 0.9, 0, 0, 255));
    EXPECT_TRUE(waitForColor(0.75, 0.6, 255, 255, 255));
    EXPECT_TRUE(waitForColor(0.25, 0.9, 255, 255, 255));

    // Only the blue half is left, twice as wide as high: full width, centred.
    scene.items[1].x = 0.0;
    scene.items[1].y = 0.0;
    scene.items[1].width = 1.0;
    scene.items[1].height = 1.0;
    scene.items[1].cropTop = 0.5;
    update(scene);
    EXPECT_TRUE(waitForColor(0.5, 0.5, 0, 0, 255));
    EXPECT_TRUE(waitForColor(0.5, 0.1, 255, 255, 255));
    EXPECT_TRUE(waitForColor(0.5, 0.9, 255, 255, 255));
    EXPECT_EQ(m_scene->status(), inputs::InputStatus::Running);
}

// Layers above a transparent one are drawn too, so they stay on top; they move live.
TEST_F(SceneSourceTest, LayersAboveATransparentLayerStayOnTop)
{
    const QUuid white = addPattern(QStringLiteral("white"));
    const QUuid red = addPattern(QStringLiteral("red"));
    TransparentInput text(m_inputs.sampleHub(), 320, 180);
    m_scenes.setAlphaSources([&text](const QUuid& id) { return id == text.id(); });
    SceneDefinition scene = application::makeSceneDefinition(QStringLiteral("Order"));
    SceneItem quarter = layer(red);
    quarter.x = 0.5;
    quarter.y = 0.5;
    quarter.width = 0.5;
    quarter.height = 0.5;
    scene.items = {layer(white), layer(text.id()), quarter};
    ASSERT_TRUE(startScene(scene));
    EXPECT_TRUE(waitForColor(0.75, 0.9, 255, 0, 0)) << "the red layer is above the text";
    EXPECT_TRUE(waitForColor(0.25, 0.9, 0, 0, 255));
    EXPECT_TRUE(waitForColor(0.25, 0.25, 255, 255, 255));
    const quint64 framesBefore = m_scene->frameCount();

    scene.items[2].x = 0.0;
    update(scene);
    EXPECT_TRUE(waitForColor(0.25, 0.9, 255, 0, 0));
    EXPECT_TRUE(waitForColor(0.75, 0.9, 0, 0, 255));
    EXPECT_GT(m_scene->frameCount(), framesBefore);
    EXPECT_EQ(m_scene->status(), inputs::InputStatus::Running);

    // Below the text (from y 0.25 to 0.75), the red layer is covered by its blue half.
    std::swap(scene.items[1], scene.items[2]);
    scene.items[1].y = 0.25;
    update(scene);
    EXPECT_TRUE(waitForColor(0.25, 0.4, 255, 0, 0));
    EXPECT_TRUE(waitForColor(0.25, 0.6, 0, 0, 255));
    EXPECT_TRUE(waitForColor(0.25, 0.1, 255, 255, 255));
}

// A keyed layer is drawn in its box; changing the key keeps the scene running.
TEST_F(SceneSourceTest, KeyedLayerInItsBoxChangesLive)
{
    const QUuid white = addPattern(QStringLiteral("white"));
    const QUuid green = addPattern(QStringLiteral("green"));
    const QUuid red = addPattern(QStringLiteral("red"));
    SceneDefinition scene = application::makeSceneDefinition(QStringLiteral("Keyed PiP"));
    SceneItem quarter = layer(green);
    quarter.x = 0.5;
    quarter.y = 0.5;
    quarter.width = 0.5;
    quarter.height = 0.5;
    quarter.chromaKey.enabled = true;
    quarter.chromaKey.color = KeyColor::Custom;
    quarter.chromaKey.customColor = QStringLiteral("#ff0000"); // keys red: green stays
    SceneItem top = layer(red);
    top.x = 0.0;
    top.y = 0.5;
    top.width = 0.25;
    top.height = 0.25;
    scene.items = {layer(white), quarter, top};
    ASSERT_TRUE(startScene(scene));
    EXPECT_TRUE(waitForColor(0.75, 0.75, 0, 255, 0, 60));
    EXPECT_TRUE(waitForColor(0.25, 0.25, 255, 255, 255));
    EXPECT_TRUE(waitForColor(0.1, 0.6, 255, 0, 0)) << "the layer above the keyed one";
    const quint64 framesBefore = m_scene->frameCount();

    scene.items[1].chromaKey.color = KeyColor::Green;
    update(scene);
    EXPECT_TRUE(waitForColor(0.75, 0.75, 255, 255, 255));
    EXPECT_GT(m_scene->frameCount(), framesBefore);
    EXPECT_EQ(m_scene->status(), inputs::InputStatus::Running);

    scene.items[1].chromaKey.color = KeyColor::Custom;
    scene.items[1].opacity = 0.5;
    update(scene);
    EXPECT_TRUE(waitForColor(0.75, 0.75, 128, 255, 128, 40));
}
