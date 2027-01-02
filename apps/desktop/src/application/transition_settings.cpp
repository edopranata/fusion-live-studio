#include "application/transition_settings.h"

namespace fusion::application {

namespace {
constexpr auto kModule = "application.transition";
}

QString transitionTypeName(TransitionType type)
{
    switch (type) {
    case TransitionType::Cut:
        return QStringLiteral("cut");
    case TransitionType::Fade:
        return QStringLiteral("fade");
    case TransitionType::FadeThroughBlack:
        return QStringLiteral("fade_black");
    case TransitionType::PushLeft:
        return QStringLiteral("push_left");
    case TransitionType::PushRight:
        return QStringLiteral("push_right");
    case TransitionType::PushUp:
        return QStringLiteral("push_up");
    case TransitionType::PushDown:
        return QStringLiteral("push_down");
    case TransitionType::CoverLeft:
        return QStringLiteral("cover_left");
    case TransitionType::CoverRight:
        return QStringLiteral("cover_right");
    case TransitionType::CoverUp:
        return QStringLiteral("cover_up");
    case TransitionType::CoverDown:
        return QStringLiteral("cover_down");
    case TransitionType::UncoverLeft:
        return QStringLiteral("uncover_left");
    case TransitionType::UncoverRight:
        return QStringLiteral("uncover_right");
    case TransitionType::UncoverUp:
        return QStringLiteral("uncover_up");
    case TransitionType::UncoverDown:
        return QStringLiteral("uncover_down");
    case TransitionType::ZoomIn:
        return QStringLiteral("zoom_in");
    case TransitionType::ZoomOut:
        return QStringLiteral("zoom_out");
    }
    return {};
}

std::optional<TransitionType> transitionTypeFromName(const QString& name)
{
    for (const TransitionType type : transitionTypes()) {
        if (transitionTypeName(type) == name) {
            return type;
        }
    }
    return std::nullopt;
}

const std::vector<TransitionType>& transitionTypes()
{
    static const std::vector<TransitionType> types = {
        TransitionType::Fade,        TransitionType::FadeThroughBlack, TransitionType::PushLeft,
        TransitionType::PushRight,   TransitionType::PushUp,           TransitionType::PushDown,
        TransitionType::CoverLeft,   TransitionType::CoverRight,       TransitionType::CoverUp,
        TransitionType::CoverDown,   TransitionType::UncoverLeft,      TransitionType::UncoverRight,
        TransitionType::UncoverUp,   TransitionType::UncoverDown,      TransitionType::ZoomIn,
        TransitionType::ZoomOut,     TransitionType::Cut};
    return types;
}

core::Result<void> validateTransitionSettings(const TransitionSettings& settings)
{
    if (settings.durationMs < kMinTransitionDurationMs ||
        settings.durationMs > kMaxTransitionDurationMs) {
        return core::makeError(core::ErrorCode::InvalidArgument, kModule,
                               QStringLiteral("Transition duration %1 ms is outside %2–%3 ms.")
                                   .arg(settings.durationMs)
                                   .arg(kMinTransitionDurationMs)
                                   .arg(kMaxTransitionDurationMs),
                               QStringLiteral("Choose a duration between %1 and %2 ms.")
                                   .arg(kMinTransitionDurationMs)
                                   .arg(kMaxTransitionDurationMs));
    }
    return {};
}

} // namespace fusion::application
