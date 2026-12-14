#pragma once

#include "core/result.h"

#include <QString>

#include <optional>

namespace fusion::application {

// Transition used by the switcher's AUTO command. CUT is always available separately.
enum class TransitionType {
    Cut,  // Instant switch.
    Fade, // Cross-dissolve from Program to Preview over the duration.
};

// Stored names (project file, exported JSON).
[[nodiscard]] QString transitionTypeName(TransitionType type);
[[nodiscard]] std::optional<TransitionType> transitionTypeFromName(const QString& name);

inline constexpr int kMinTransitionDurationMs = 100;
inline constexpr int kMaxTransitionDurationMs = 10000;
inline constexpr int kDefaultTransitionDurationMs = 1000;

struct TransitionSettings {
    TransitionType type = TransitionType::Fade;
    int durationMs = kDefaultTransitionDurationMs;

    bool operator==(const TransitionSettings&) const = default;
};

[[nodiscard]] core::Result<void> validateTransitionSettings(const TransitionSettings& settings);

} // namespace fusion::application
