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
        TransitionType::Fade,     TransitionType::FadeThroughBlack, TransitionType::PushLeft,
        TransitionType::PushRight, TransitionType::PushUp,          TransitionType::PushDown,
        TransitionType::ZoomIn,   TransitionType::ZoomOut,          TransitionType::Cut};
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
