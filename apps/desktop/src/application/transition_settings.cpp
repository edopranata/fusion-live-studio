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
    }
    return {};
}

std::optional<TransitionType> transitionTypeFromName(const QString& name)
{
    for (const TransitionType type : {TransitionType::Cut, TransitionType::Fade}) {
        if (transitionTypeName(type) == name) {
            return type;
        }
    }
    return std::nullopt;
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
