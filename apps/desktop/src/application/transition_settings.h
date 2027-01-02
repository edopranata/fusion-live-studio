#pragma once

#include "core/result.h"

#include <QString>

#include <optional>
#include <vector>

namespace fusion::application {

// Transition used by the switcher's AUTO command. CUT is always available separately.
// The movements are those of a slideshow's pictures (slideshow::composeSlides).
enum class TransitionType {
    Cut,              // Instant switch.
    Fade,             // Cross-dissolve from Program to Preview over the duration.
    FadeThroughBlack, // Program fades to black, then Preview comes up from black.
    PushLeft,         // Preview pushes Program out to the left.
    PushRight,
    PushUp,
    PushDown,
    CoverLeft, // Preview slides in to the left over Program, which stays.
    CoverRight,
    CoverUp,
    CoverDown,
    UncoverLeft, // Program slides out to the left, uncovering Preview, which stays.
    UncoverRight,
    UncoverUp,
    UncoverDown,
    ZoomIn,  // Preview grows from the middle over Program.
    ZoomOut, // Program shrinks into the middle and fades, uncovering Preview.
};

// Stored names (project file, exported JSON).
[[nodiscard]] QString transitionTypeName(TransitionType type);
[[nodiscard]] std::optional<TransitionType> transitionTypeFromName(const QString& name);
// Every type, in the order the switcher offers them (Cut last).
[[nodiscard]] const std::vector<TransitionType>& transitionTypes();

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
