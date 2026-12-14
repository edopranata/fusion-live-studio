#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_program_output.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/gst_scene_source.h"
#include "inputs/input_source.h"

#include <QElapsedTimer>
#include <QJsonObject>
#include <QImage>
#include <QTest>
#include <QTimer>

#include <gst/gst.h>
#include <array>
#include <gtest/gtest.h>

#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/resource.h>
#endif

#include <cstdlib>
#include <iostream>

using namespace fusion;
using application::InputType;
using application::LayoutPreset;
using application::SceneDefinition;
namespace keys = application::input_settings;

namespace {

// Opt-in measurements (not pass/fail): FUSION_PERF=1 ctest -R Performance --verbose
bool perfEnabled()
{
    return qEnvironmentVariableIntValue("FUSION_PERF") == 1;
}

double cpuSeconds()
{
#ifdef Q_OS_WIN
    FILETIME created{}, exited{}, kernel{}, user{};
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    const auto seconds = [](const FILETIME& t) {
        return ((static_cast<unsigned long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime) / 1e7;
    };
    return seconds(kernel) + seconds(user);
#else
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    const auto seconds = [](const timeval& t) { return t.tv_sec + t.tv_usec / 1e6; };
    return seconds(usage.ru_utime) + seconds(usage.ru_stime);
#endif
}

application::VideoFormat fullHd60()
{
    return {1920, 1080, {60, 1}};
}

class PerformanceTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        if (!perfEnabled()) {
            GTEST_SKIP() << "set FUSION_PERF=1 to run performance measurements";
        }
        ASSERT_TRUE(media::initializeGStreamer());
        m_output = std::make_unique<media::GstProgramOutput>(m_inputs.sampleHub());
    }

    void TearDown() override
    {
        if (m_output) {
            m_output->stopBlocking();
        }
        for (auto& scene : m_scenes) {
            scene->stopBlocking();
        }
        for (auto& source : m_sources) {
            source->stopBlocking();
        }
    }

    QUuid addPattern(const QString& pattern)
    {
        auto definition = application::makeInputDefinition(
            InputType::TestPattern, pattern, QJsonObject{{QLatin1String(keys::kPattern), pattern}});
        auto source = m_inputs.create(definition, m_format);
        source->start();
        EXPECT_TRUE(QTest::qWaitFor([&]() { return source->frameCount() >= 3; }, 10000));
        m_sources.push_back(std::move(source));
        return definition.id;
    }

    QUuid addScene(const SceneDefinition& scene)
    {
        auto source = m_sceneFactory.create(scene, m_format);
        source->start();
        EXPECT_TRUE(QTest::qWaitFor([&]() { return source->frameCount() >= 3; }, 10000));
        m_scenes.push_back(std::move(source));
        return scene.id;
    }

    // Puts the source on Program, lets it settle, then measures output fps and CPU use.
    void measure(const char* name, const QUuid& program,
                 const std::array<switcher::ProgramLayer, switcher::kLayerCount>& layers = {})
    {
        m_output->start(m_format);
        m_output->setState(switcher::ProgramState{program, std::nullopt, layers});
        QTest::qWait(1500);
        const double cpuBefore = cpuSeconds();
        QElapsedTimer timer;
        timer.start();
        QTest::qWait(3000);
        const double wall = timer.elapsed() / 1000.0;
        const double cpu = cpuSeconds() - cpuBefore;
        std::cout << "[perf] " << name << ": output " << m_output->measuredFrameRate()
                  << " fps, CPU " << static_cast<int>(100.0 * cpu / wall) << " % of one core\n";
        RecordProperty("fps", std::to_string(m_output->measuredFrameRate()));
    }

    application::VideoFormat m_format = fullHd60();
    media::GstInputSourceFactory m_inputs{nullptr};
    media::GstSceneSourceFactory m_sceneFactory{m_inputs.sampleHub()};
    std::unique_ptr<media::GstProgramOutput> m_output;
    std::vector<std::unique_ptr<inputs::InputSource>> m_sources;
    std::vector<std::unique_ptr<scenes::SceneSource>> m_scenes;
};

SceneDefinition pipScene(const QUuid& main, const QUuid& pip)
{
    SceneDefinition scene = application::makeSceneDefinition(QStringLiteral("PiP"));
    scene.items.push_back(application::makeSceneItem(main));
    if (!pip.isNull()) {
        auto item = application::makeSceneItem(pip);
        application::applyLayoutPreset(item, LayoutPreset::PipBottomRight);
        scene.items.push_back(item);
    }
    return scene;
}

} // namespace

TEST_F(PerformanceTest, InputsOnly)
{
    addPattern(QStringLiteral("smpte"));
    addPattern(QStringLiteral("ball"));
    measure("2 inputs, black on Program", QUuid());
}

TEST_F(PerformanceTest, InputOnProgram)
{
    const QUuid a = addPattern(QStringLiteral("smpte"));
    addPattern(QStringLiteral("ball"));
    measure("2 inputs, input on Program", a);
}

TEST_F(PerformanceTest, OneLayerSceneOnProgram)
{
    const QUuid a = addPattern(QStringLiteral("smpte"));
    addPattern(QStringLiteral("ball"));
    measure("2 inputs, 1-layer scene on Program", addScene(pipScene(a, {})));
}

TEST_F(PerformanceTest, PipSceneOnProgram)
{
    const QUuid a = addPattern(QStringLiteral("smpte"));
    const QUuid b = addPattern(QStringLiteral("ball"));
    measure("2 inputs, PiP scene on Program", addScene(pipScene(a, b)));
}

TEST_F(PerformanceTest, OutputOnly)
{
    measure("no inputs, black on Program", QUuid());
}

TEST_F(PerformanceTest, CheapInputsOnly)
{
    addPattern(QStringLiteral("black"));
    addPattern(QStringLiteral("white"));
    measure("2 solid-colour inputs, black on Program", QUuid());
}

TEST_F(PerformanceTest, ChromaKeySceneOnProgram)
{
    const QUuid a = addPattern(QStringLiteral("smpte"));
    const QUuid b = addPattern(QStringLiteral("ball"));
    SceneDefinition scene = pipScene(a, b);
    scene.items.back().chromaKey.enabled = true;
    measure("2 inputs, PiP scene with chroma key on Program", addScene(scene));
}

// Program layers (M7i) with pictures that change 30 times a second, like a running text.
TEST_F(PerformanceTest, ProgramLayers)
{
    const QUuid a = addPattern(QStringLiteral("smpte"));
    const QUuid ticker = QUuid::createUuid();
    const QUuid full = QUuid::createUuid();
    const auto sample = [](int top) {
        QImage image(1920, 1080, QImage::Format_ARGB32);
        image.fill(Qt::transparent);
        for (int y = top; y < 1080; ++y) {
            std::fill_n(reinterpret_cast<QRgb*>(image.scanLine(y)), 1920, qRgba(20, 30, 40, 220));
        }
        GstBuffer* buffer = gst_buffer_new_memdup(image.constBits(), static_cast<gsize>(image.sizeInBytes()));
        GstCaps* caps = gst_caps_from_string("video/x-raw,format=BGRA,width=1920,height=1080,framerate=30/1");
        GstSample* s = gst_sample_new(buffer, caps, nullptr, nullptr);
        gst_buffer_unref(buffer);
        gst_caps_unref(caps);
        return s;
    };
    std::vector<std::pair<QUuid, GstSample*>> frames;
    for (int i = 0; i < 2; ++i) {
        frames.emplace_back(ticker, sample(1000));
        frames.emplace_back(full, sample(0));
    }
    QTimer timer;
    int turn = 0;
    QObject::connect(&timer, &QTimer::timeout, [&]() {
        turn = 2 - turn;
        for (int i = turn; i < turn + 2; ++i) {
            m_inputs.sampleHub().publish(frames[static_cast<std::size_t>(i)].first, frames[static_cast<std::size_t>(i)].second);
        }
    });
    timer.start(33);
    std::array<switcher::ProgramLayer, switcher::kLayerCount> layers{};
    measure("input on Program, no layer", a, layers);
    layers[0].input = ticker;
    measure("input on Program, ticker layer", a, layers);
    for (auto& layer : layers) {
        layer.input = ticker;
    }
    measure("input on Program, 8 ticker layers", a, layers);
    layers = {};
    layers[0].input = full;
    measure("input on Program, full-picture layer", a, layers);
    for (auto& [id, s] : frames) {
        gst_sample_unref(s);
    }
}

namespace {

// A text-like picture: transparent, with a strip at the bottom (a lower third or ticker).
GstSample* textSample(int width, int height)
{
    QImage image(width, height, QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    for (int y = height * 80 / 100; y < height * 92 / 100; ++y) {
        std::fill_n(reinterpret_cast<QRgb*>(image.scanLine(y)) + width / 20, width * 9 / 10, qRgba(20, 30, 40, 220));
    }
    GstBuffer* buffer = gst_buffer_new_memdup(image.constBits(), static_cast<gsize>(image.sizeInBytes()));
    GstCaps* caps = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "BGRA", "width", G_TYPE_INT, width,
                                        "height", G_TYPE_INT, height, "framerate", GST_TYPE_FRACTION, 30, 1, nullptr);
    GstSample* sample = gst_sample_new(buffer, caps, nullptr, nullptr);
    gst_buffer_unref(buffer);
    gst_caps_unref(caps);
    return sample;
}

} // namespace

// Scenes with a transparent layer (a text) or a chroma key at several formats; FUSION_PERF_FORMATS limits
// them, e.g. "1080p60,2160p30".
TEST_F(PerformanceTest, TextSceneFormats)
{
    const QString wanted = qEnvironmentVariable("FUSION_PERF_FORMATS", QStringLiteral("1080p30,1080p60,2160p30,2160p60"));
    const QUuid text = QUuid::createUuid();
    m_sceneFactory.setAlphaSources([text](const QUuid& id) { return id == text; });
    for (const QString& name : wanted.split(QLatin1Char(','))) {
        const int lines = name.section(QLatin1Char('p'), 0, 0).toInt();
        const int fps = name.section(QLatin1Char('p'), 1).toInt();
        m_format = {lines * 16 / 9, lines, {fps, 1}};
        const QUuid a = addPattern(QStringLiteral("smpte"));
        const QUuid b = addPattern(QStringLiteral("ball"));
        // Two pictures in turn: each frame is new to the scene, like a running text.
        std::array<GstSample*, 2> samples{textSample(m_format.width, m_format.height),
                                          textSample(m_format.width, m_format.height)};
        int turn = 0;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, [&]() {
            turn = 1 - turn;
            m_inputs.sampleHub().publish(text, samples[static_cast<std::size_t>(turn)]);
        });
        timer.start(33);

        const QByteArray label = name.toUtf8();
        // One scene at a time: a scene runs (and costs) until it is stopped.
        const auto measureScene = [&](const char* what, const SceneDefinition& scene) {
            measure((label + ": " + what).constData(), addScene(scene));
            m_output->stopBlocking();
            m_scenes.back()->stopBlocking();
            m_scenes.pop_back();
        };
        measureScene("2 inputs, PiP scene", pipScene(a, b));
        SceneDefinition withText = pipScene(a, b);
        withText.items.push_back(application::makeSceneItem(text));
        measureScene("2 inputs, PiP scene with a text layer", withText);
        SceneDefinition fullText = pipScene(a, {});
        fullText.items.push_back(application::makeSceneItem(text));
        measureScene("1 input, scene with a text layer", fullText);
        SceneDefinition keyed = pipScene(a, b);
        keyed.items.back().chromaKey.enabled = true;
        measureScene("2 inputs, PiP scene with chroma key", keyed);
        SceneDefinition keyedFull = pipScene(a, {});
        keyedFull.items.push_back(application::makeSceneItem(b));
        keyedFull.items.back().chromaKey.enabled = true;
        measureScene("2 inputs, full-picture chroma key", keyedFull);

        timer.stop();
        for (auto& scene : m_scenes) {
            scene->stopBlocking();
        }
        m_scenes.clear();
        for (auto& source : m_sources) {
            source->stopBlocking();
        }
        m_sources.clear();
        for (GstSample* sample : samples) {
            gst_sample_unref(sample);
        }
    }
}
