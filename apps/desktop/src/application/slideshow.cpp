#include "application/slideshow.h"

#include <QJsonArray>
#include <QJsonObject>

#include <algorithm>
#include <numeric>
#include <random>

namespace fusion::application {

namespace keys = slideshow_settings;

QString slideTransitionName(SlideTransition transition)
{
    switch (transition) {
    case SlideTransition::Cut:
        return QStringLiteral("cut");
    case SlideTransition::Fade:
        return QStringLiteral("fade");
    case SlideTransition::FadeThroughBlack:
        return QStringLiteral("fade_black");
    case SlideTransition::PushLeft:
        return QStringLiteral("push_left");
    case SlideTransition::PushRight:
        return QStringLiteral("push_right");
    case SlideTransition::PushUp:
        return QStringLiteral("push_up");
    case SlideTransition::PushDown:
        return QStringLiteral("push_down");
    case SlideTransition::WipeLeft:
        return QStringLiteral("wipe_left");
    case SlideTransition::WipeRight:
        return QStringLiteral("wipe_right");
    case SlideTransition::ZoomIn:
        return QStringLiteral("zoom_in");
    case SlideTransition::Random:
        return QStringLiteral("random");
    }
    return QStringLiteral("fade");
}

std::optional<SlideTransition> slideTransitionFromName(const QString& name)
{
    for (const SlideTransition transition : slideTransitions()) {
        if (slideTransitionName(transition) == name) {
            return transition;
        }
    }
    return std::nullopt;
}

const std::vector<SlideTransition>& slideTransitions()
{
    static const std::vector<SlideTransition> all{
        SlideTransition::Cut,      SlideTransition::Fade,      SlideTransition::FadeThroughBlack,
        SlideTransition::PushLeft, SlideTransition::PushRight, SlideTransition::PushUp,
        SlideTransition::PushDown, SlideTransition::WipeLeft,  SlideTransition::WipeRight,
        SlideTransition::ZoomIn,   SlideTransition::Random};
    return all;
}

int slideshowDefaultMs(const InputDefinition& input)
{
    return std::clamp(input.settings.value(QLatin1String(keys::kDefaultDuration)).toInt(kDefaultSlideMs), kMinSlideMs,
                      kMaxSlideMs);
}

std::vector<Slide> slideshowSlides(const InputDefinition& input)
{
    const int fallback = slideshowDefaultMs(input);
    const PictureFit defaultFit = slideshowFit(input);
    std::vector<Slide> slides;
    const QJsonArray entries = input.settings.value(QLatin1String(keys::kSlides)).toArray();
    for (const QJsonValue& value : entries) {
        if (static_cast<int>(slides.size()) >= kMaxSlides) {
            break;
        }
        const QJsonObject entry = value.toObject();
        Slide slide;
        slide.file = entry.value(QLatin1String(keys::kSlideFile)).toString();
        if (slide.file.trimmed().isEmpty()) {
            continue;
        }
        const int own = entry.value(QLatin1String(keys::kSlideDuration)).toInt(0);
        slide.ownDuration = own > 0;
        slide.durationMs = slide.ownDuration ? std::clamp(own, kMinSlideMs, kMaxSlideMs) : fallback;
        const QJsonObject picture = entry.value(QLatin1String(keys::kSlidePicture)).toObject();
        slide.ownPlacement = !picture.isEmpty();
        if (slide.ownPlacement) {
            slide.placement = placementFromJson(picture);
            slide.placement.style = {};
        } else {
            slide.placement.fit = defaultFit;
        }
        slides.push_back(slide);
    }
    return slides;
}

SlideTransition slideshowTransition(const InputDefinition& input)
{
    return slideTransitionFromName(input.settings.value(QLatin1String(keys::kTransition)).toString())
        .value_or(SlideTransition::Fade);
}

int slideshowTransitionMs(const InputDefinition& input)
{
    if (slideshowTransition(input) == SlideTransition::Cut) {
        return 0;
    }
    return std::clamp(input.settings.value(QLatin1String(keys::kTransitionDuration)).toInt(kDefaultSlideTransitionMs),
                      kMinSlideTransitionMs, kMaxSlideTransitionMs);
}

PictureFit slideshowFit(const InputDefinition& input)
{
    const QString name = input.settings.value(QLatin1String(keys::kFit)).toString();
    for (const PictureFit fit : {PictureFit::Fill, PictureFit::Custom}) {
        if (name == pictureFitName(fit)) {
            return fit;
        }
    }
    return PictureFit::Fit;
}

bool slideshowShuffles(const InputDefinition& input)
{
    return input.settings.value(QLatin1String(keys::kShuffle)).toBool(false);
}

std::vector<int> slideOrder(int count, bool shuffle, quint32 seed)
{
    std::vector<int> order(static_cast<std::size_t>(std::max(0, count)));
    std::iota(order.begin(), order.end(), 0);
    if (shuffle && order.size() > 1) {
        std::mt19937 generator(seed);
        // Fisher-Yates with the generator's own numbers: std::shuffle's results differ
        // between standard libraries, and the order is to be the same on every system.
        for (std::size_t i = order.size() - 1; i > 0; --i) {
            const auto j = static_cast<std::size_t>(generator() % (i + 1));
            std::swap(order[i], order[j]);
        }
    }
    return order;
}

namespace {

int durationAt(const std::vector<Slide>& slides, const std::vector<int>& order, int index)
{
    const int slide = order[static_cast<std::size_t>(index)];
    return slide >= 0 && slide < static_cast<int>(slides.size()) ? slides[static_cast<std::size_t>(slide)].durationMs : 0;
}

} // namespace

qint64 slideshowDurationMs(const std::vector<Slide>& slides, const std::vector<int>& order)
{
    qint64 total = 0;
    for (int i = 0; i < static_cast<int>(order.size()); ++i) {
        total += durationAt(slides, order, i);
    }
    return total;
}

qint64 slideStartMs(const std::vector<Slide>& slides, const std::vector<int>& order, int index)
{
    qint64 start = 0;
    const int end = std::clamp(index, 0, static_cast<int>(order.size()));
    for (int i = 0; i < end; ++i) {
        start += durationAt(slides, order, i);
    }
    return start;
}

SlidePosition slideAt(const std::vector<Slide>& slides, const std::vector<int>& order, qint64 positionMs)
{
    if (order.empty()) {
        return {};
    }
    qint64 start = 0;
    const int last = static_cast<int>(order.size()) - 1;
    for (int i = 0; i < last; ++i) {
        const int duration = durationAt(slides, order, i);
        if (positionMs < start + duration) {
            return {i, std::max<qint64>(0, positionMs - start)};
        }
        start += duration;
    }
    return {last, std::clamp<qint64>(positionMs - start, 0, durationAt(slides, order, last))};
}

int slideTransitionMs(int transitionMs, int slideMs)
{
    return std::clamp(transitionMs, 0, std::max(0, slideMs / 2));
}

} // namespace fusion::application
