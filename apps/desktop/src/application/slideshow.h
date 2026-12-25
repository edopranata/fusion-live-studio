#pragma once

#include "application/input_definition.h"
#include "application/picture_placement.h"

#include <QString>
#include <QtGlobal>

#include <optional>
#include <vector>

namespace fusion::application {

// Image slideshow input (InputType::Slideshow): pictures shown one after the other, each for
// its time, with a transition from one to the next. It has a transport like a clip: it plays
// on air (auto play) and pauses off air, its position runs over all the pictures.

// Keys used in InputDefinition::settings of a slideshow.
namespace slideshow_settings {
inline constexpr auto kSlides = "slides"; // array of {"file", "duration_ms", "picture"}; missing: the defaults
inline constexpr auto kSlideFile = "file";
inline constexpr auto kSlideDuration = "duration_ms";
// The picture's own fit, box and crop, stored like an input's "picture" setting (no style).
inline constexpr auto kSlidePicture = "picture";
inline constexpr auto kDefaultDuration = "slide_duration_ms"; // time a picture is shown
inline constexpr auto kTransition = "transition";             // name of a SlideTransition
inline constexpr auto kTransitionDuration = "transition_ms";
inline constexpr auto kFit = "slide_fit"; // default for pictures: "fit", "fill" or "custom" (stretched)
inline constexpr auto kShuffle = "shuffle"; // bool, default false: a new order for every round
} // namespace slideshow_settings

inline constexpr int kDefaultSlideMs = 5000;
inline constexpr int kMinSlideMs = 1000;
inline constexpr int kMaxSlideMs = 3'600'000;
inline constexpr int kDefaultSlideTransitionMs = 800;
inline constexpr int kMinSlideTransitionMs = 100;
inline constexpr int kMaxSlideTransitionMs = 5000;
inline constexpr int kMaxSlides = 1000;

// How one picture gives way to the next.
enum class SlideTransition {
    Cut,              // at once
    Fade,             // the new picture fades in over the old one
    FadeThroughBlack, // the old one fades to black, the new one comes out of it
    PushLeft,         // the new picture pushes the old one out to the left
    PushRight,
    PushUp,
    PushDown,
    WipeLeft, // a straight edge uncovers the new picture, moving to the left
    WipeRight,
    ZoomIn, // the new picture grows from the middle over the old one
    Random, // another of the above (not Cut) at each change
};
[[nodiscard]] QString slideTransitionName(SlideTransition transition);
[[nodiscard]] std::optional<SlideTransition> slideTransitionFromName(const QString& name);
// Every transition, in the order the menus list them.
[[nodiscard]] const std::vector<SlideTransition>& slideTransitions();

// One picture with the time it is shown and its place in the frame (each its own, or the
// slideshow's default).
struct Slide {
    QString file;
    int durationMs = kDefaultSlideMs;
    bool ownDuration = false; // set for this picture rather than the default
    PicturePlacement placement; // style always the default one: the input's own style applies
    bool ownPlacement = false;

    bool operator==(const Slide&) const = default;
};

// The settings with defaults, clamped to the limits. Entries without a file are left out.
[[nodiscard]] std::vector<Slide> slideshowSlides(const InputDefinition& input);
[[nodiscard]] int slideshowDefaultMs(const InputDefinition& input);
[[nodiscard]] SlideTransition slideshowTransition(const InputDefinition& input);
// 0 for Cut.
[[nodiscard]] int slideshowTransitionMs(const InputDefinition& input);
// Fit, Fill or Custom (stretched over the whole frame): pictures without their own placement.
[[nodiscard]] PictureFit slideshowFit(const InputDefinition& input);
[[nodiscard]] bool slideshowShuffles(const InputDefinition& input);

// The order in which the pictures are shown, as indexes into the slides: as listed, or
// shuffled with the seed (the same seed gives the same order).
[[nodiscard]] std::vector<int> slideOrder(int count, bool shuffle, quint32 seed);

// The slideshow's timeline: the pictures in their order, each for its time.
// Where a position is: the picture (an index into the order) and how far into its time.
struct SlidePosition {
    int index = 0;
    qint64 offsetMs = 0;

    bool operator==(const SlidePosition&) const = default;
};
[[nodiscard]] qint64 slideshowDurationMs(const std::vector<Slide>& slides, const std::vector<int>& order);
[[nodiscard]] qint64 slideStartMs(const std::vector<Slide>& slides, const std::vector<int>& order, int index);
// Positions before the start are the first picture's start; at or after the end, the last
// picture's end (offset = its time).
[[nodiscard]] SlidePosition slideAt(const std::vector<Slide>& slides, const std::vector<int>& order, qint64 positionMs);

// How long the change to a picture takes: the transition's time, at most half the picture's
// time, so it is seen still for at least as long as the change takes.
[[nodiscard]] int slideTransitionMs(int transitionMs, int slideMs);

} // namespace fusion::application
