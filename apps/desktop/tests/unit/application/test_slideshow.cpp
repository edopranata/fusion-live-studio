#include "application/input_definition.h"
#include "application/project_manager.h"
#include "application/slideshow.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <algorithm>

using namespace fusion;
using application::InputDefinition;
using application::InputType;
using application::Slide;
using application::SlideTransition;
namespace keys = application::slideshow_settings;

namespace {

QJsonObject slide(const QString& file, int durationMs = 0)
{
    QJsonObject entry{{QLatin1String(keys::kSlideFile), file}};
    if (durationMs > 0) {
        entry.insert(QLatin1String(keys::kSlideDuration), durationMs);
    }
    return entry;
}

// A slide with the default placement (Fit).
Slide timed(const QString& file, int durationMs, bool ownDuration)
{
    Slide slide;
    slide.file = file;
    slide.durationMs = durationMs;
    slide.ownDuration = ownDuration;
    return slide;
}

InputDefinition slideshow(const QJsonArray& slides, QJsonObject options = {})
{
    options.insert(QLatin1String(keys::kSlides), slides);
    return application::makeInputDefinition(InputType::Slideshow, QStringLiteral("Photos"), options);
}

} // namespace

TEST(Slideshow, IsAVideoClipWithoutSoundThatLoopsByDefault)
{
    const InputDefinition input = slideshow({slide(QStringLiteral("/p/a.jpg"))});
    EXPECT_EQ(application::inputTypeName(InputType::Slideshow), QStringLiteral("slideshow"));
    EXPECT_EQ(application::inputTypeFromName(QStringLiteral("slideshow")), InputType::Slideshow);
    EXPECT_TRUE(application::hasVideo(input));
    EXPECT_FALSE(application::hasAudio(input));
    EXPECT_TRUE(application::hasPlayback(input));
    EXPECT_FALSE(application::playsFile(input));
    EXPECT_TRUE(application::loops(input));
    EXPECT_TRUE(application::autoPlays(input));
    EXPECT_TRUE(application::autoPauses(input));
    EXPECT_FALSE(application::canRecordIso(input));
    EXPECT_TRUE(application::validateInputDefinition(input));
}

TEST(Slideshow, NeedsAtLeastOnePicture)
{
    EXPECT_FALSE(application::validateInputDefinition(slideshow({})));
    // Entries without a file do not count.
    EXPECT_FALSE(application::validateInputDefinition(slideshow({slide(QStringLiteral("  "))})));
}

TEST(Slideshow, PicturesTakeTheDefaultTimeOrTheirOwn)
{
    const InputDefinition input = slideshow(
        {slide(QStringLiteral("/p/a.jpg")), slide(QStringLiteral("/p/b.jpg"), 12000), slide(QString()),
         slide(QStringLiteral("/p/c.jpg"), 50), slide(QStringLiteral("/p/d.jpg"), 99'000'000)},
        {{QLatin1String(keys::kDefaultDuration), 3000}});
    const std::vector<Slide> slides = application::slideshowSlides(input);
    ASSERT_EQ(slides.size(), 4u) << "the entry without a file is left out";
    EXPECT_EQ(slides[0], timed(QStringLiteral("/p/a.jpg"), 3000, false));
    EXPECT_EQ(slides[1], timed(QStringLiteral("/p/b.jpg"), 12000, true));
    EXPECT_EQ(slides[2].durationMs, application::kMinSlideMs);
    EXPECT_EQ(slides[3].durationMs, application::kMaxSlideMs);
}

TEST(Slideshow, OptionsHaveDefaultsAndLimits)
{
    const InputDefinition plain = slideshow({slide(QStringLiteral("/p/a.jpg"))});
    EXPECT_EQ(application::slideshowDefaultMs(plain), application::kDefaultSlideMs);
    EXPECT_EQ(application::slideshowTransition(plain), SlideTransition::Fade);
    EXPECT_EQ(application::slideshowTransitionMs(plain), application::kDefaultSlideTransitionMs);
    EXPECT_EQ(application::slideshowFit(plain), application::PictureFit::Fit);
    EXPECT_FALSE(application::slideshowShuffles(plain));

    const InputDefinition set = slideshow({slide(QStringLiteral("/p/a.jpg"))},
                                          {{QLatin1String(keys::kDefaultDuration), 100},
                                           {QLatin1String(keys::kTransition), QStringLiteral("push_left")},
                                           {QLatin1String(keys::kTransitionDuration), 60'000},
                                           {QLatin1String(keys::kFit), QStringLiteral("fill")},
                                           {QLatin1String(keys::kShuffle), true}});
    EXPECT_EQ(application::slideshowDefaultMs(set), application::kMinSlideMs);
    EXPECT_EQ(application::slideshowTransition(set), SlideTransition::PushLeft);
    EXPECT_EQ(application::slideshowTransitionMs(set), application::kMaxSlideTransitionMs);
    EXPECT_EQ(application::slideshowFit(set), application::PictureFit::Fill);
    EXPECT_TRUE(application::slideshowShuffles(set));

    // A cut takes no time; an unknown name is a fade.
    EXPECT_EQ(application::slideshowTransitionMs(slideshow({slide(QStringLiteral("/p/a.jpg"))},
                                                           {{QLatin1String(keys::kTransition), QStringLiteral("cut")}})),
              0);
    EXPECT_EQ(application::slideshowTransition(slideshow({slide(QStringLiteral("/p/a.jpg"))},
                                                         {{QLatin1String(keys::kTransition), QStringLiteral("spin")}})),
              SlideTransition::Fade);
}

TEST(Slideshow, EveryTransitionHasAName)
{
    EXPECT_EQ(application::slideTransitions().size(), 11u);
    for (const SlideTransition transition : application::slideTransitions()) {
        EXPECT_EQ(application::slideTransitionFromName(application::slideTransitionName(transition)), transition);
    }
}

TEST(Slideshow, OrderIsAsListedOrShuffledTheSameWayForASeed)
{
    EXPECT_EQ(application::slideOrder(4, false, 7), (std::vector<int>{0, 1, 2, 3}));
    const std::vector<int> shuffled = application::slideOrder(20, true, 7);
    EXPECT_EQ(application::slideOrder(20, true, 7), shuffled);
    EXPECT_NE(shuffled, application::slideOrder(20, false, 7));
    std::vector<int> sorted = shuffled;
    std::sort(sorted.begin(), sorted.end());
    EXPECT_EQ(sorted, application::slideOrder(20, false, 0)) << "every picture once";
    EXPECT_TRUE(application::slideOrder(0, true, 1).empty());
}

TEST(Slideshow, TimelinePutsEachPictureAfterTheOnesBefore)
{
    const std::vector<Slide> slides{timed(QStringLiteral("a"), 2000, false), timed(QStringLiteral("b"), 5000, true),
                                    timed(QStringLiteral("c"), 3000, false)};
    const std::vector<int> listed{0, 1, 2};
    EXPECT_EQ(application::slideshowDurationMs(slides, listed), 10000);
    EXPECT_EQ(application::slideStartMs(slides, listed, 0), 0);
    EXPECT_EQ(application::slideStartMs(slides, listed, 2), 7000);
    EXPECT_EQ(application::slideAt(slides, listed, -5), (application::SlidePosition{0, 0}));
    EXPECT_EQ(application::slideAt(slides, listed, 1999), (application::SlidePosition{0, 1999}));
    EXPECT_EQ(application::slideAt(slides, listed, 2000), (application::SlidePosition{1, 0}));
    EXPECT_EQ(application::slideAt(slides, listed, 9000), (application::SlidePosition{2, 2000}));
    EXPECT_EQ(application::slideAt(slides, listed, 60000), (application::SlidePosition{2, 3000}));

    // In another order the times go with the pictures.
    const std::vector<int> other{2, 0, 1};
    EXPECT_EQ(application::slideStartMs(slides, other, 2), 5000);
    EXPECT_EQ(application::slideAt(slides, other, 4000), (application::SlidePosition{1, 1000}));
    EXPECT_EQ(application::slideAt(slides, {}, 100), (application::SlidePosition{}));
}

TEST(Slideshow, ChangeTakesAtMostHalfThePicturesTime)
{
    EXPECT_EQ(application::slideTransitionMs(800, 5000), 800);
    EXPECT_EQ(application::slideTransitionMs(4000, 5000), 2500);
    EXPECT_EQ(application::slideTransitionMs(0, 5000), 0);
}

TEST(Slideshow, PicturesTakeTheDefaultPlacementOrTheirOwn)
{
    QJsonObject own = slide(QStringLiteral("/p/b.jpg"));
    own.insert(QLatin1String(keys::kSlidePicture),
               QJsonObject{{QStringLiteral("fit"), QStringLiteral("custom")},
                           {QStringLiteral("x"), 0.1},
                           {QStringLiteral("y"), 0.2},
                           {QStringLiteral("width"), 0.5},
                           {QStringLiteral("height"), 0.4},
                           {QStringLiteral("crop_left"), 0.25},
                           {QStringLiteral("border_width"), 8}}); // a style is not the picture's own
    const InputDefinition input = slideshow({slide(QStringLiteral("/p/a.jpg")), own},
                                            {{QLatin1String(keys::kFit), QStringLiteral("custom")}});
    EXPECT_EQ(application::slideshowFit(input), application::PictureFit::Custom);
    const std::vector<Slide> slides = application::slideshowSlides(input);
    ASSERT_EQ(slides.size(), 2u);

    EXPECT_FALSE(slides[0].ownPlacement);
    EXPECT_EQ(slides[0].placement.fit, application::PictureFit::Custom); // the default: stretched
    EXPECT_DOUBLE_EQ(slides[0].placement.width, 1.0);

    EXPECT_TRUE(slides[1].ownPlacement);
    EXPECT_EQ(slides[1].placement.fit, application::PictureFit::Custom);
    EXPECT_DOUBLE_EQ(slides[1].placement.x, 0.1);
    EXPECT_DOUBLE_EQ(slides[1].placement.height, 0.4);
    EXPECT_DOUBLE_EQ(slides[1].placement.cropLeft, 0.25);
    EXPECT_TRUE(slides[1].placement.style.isDefault());
}

TEST(Slideshow, PlacementIsStoredAsAnInputPictureIs)
{
    application::PicturePlacement placement;
    placement.fit = application::PictureFit::Fill;
    placement.cropTop = 0.1;
    placement.cropBottom = 0.2;
    const QJsonObject json = application::placementToJson(placement);
    EXPECT_EQ(json.value(QStringLiteral("fit")).toString(), QStringLiteral("fill"));
    EXPECT_FALSE(json.contains(QStringLiteral("border_width")));
    EXPECT_EQ(application::placementFromJson(json), placement);
    EXPECT_EQ(application::placementFromJson({}), application::PicturePlacement{});

    InputDefinition input = application::makeInputDefinition(InputType::Image, QStringLiteral("Logo"));
    application::setPicturePlacement(input, placement);
    EXPECT_EQ(input.settings.value(QLatin1String(application::input_settings::kPicture)).toObject(), json);
}

TEST(Slideshow, IsSavedAndReloaded)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("show.flsproj"));
    InputDefinition saved;
    {
        application::ProjectManager manager;
        application::ProjectSettings settings;
        settings.name = QStringLiteral("Show");
        ASSERT_TRUE(manager.createProject(path, settings));
        ASSERT_TRUE(manager.addInput(slideshow({slide(QStringLiteral("/p/a.jpg")), slide(QStringLiteral("/p/b.png"), 9000)},
                                               {{QLatin1String(keys::kTransition), QStringLiteral("zoom_in")}})));
        ASSERT_TRUE(manager.saveProject());
        saved = manager.currentProject()->inputs.front();
    }
    application::ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(path));
    ASSERT_EQ(reopened.currentProject()->inputs.size(), 1u);
    EXPECT_EQ(reopened.currentProject()->inputs.front(), saved);
    EXPECT_EQ(application::slideshowSlides(reopened.currentProject()->inputs.front()).size(), 2u);
}
