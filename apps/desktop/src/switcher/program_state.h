#pragma once

#include "application/input_definition.h"
#include "application/picture_placement.h"
#include "application/project.h"
#include "application/transition_settings.h"

#include <QUuid>

#include <array>
#include <chrono>
#include <optional>
#include <vector>

namespace fusion::switcher {

using Clock = std::chrono::steady_clock;

// A transition in progress from one input to another on Program.
struct ActiveTransition {
    QUuid from; // null: transition from black
    QUuid to;
    application::TransitionType type = application::TransitionType::Fade;
    Clock::time_point start;
    std::chrono::milliseconds duration{0};
    // Set while the T-bar moves the transition by hand: its progress (0–1), in place of
    // start and duration.
    std::optional<double> position{};

    bool operator==(const ActiveTransition&) const = default;
};

// Layers lie over Program and stay there through cuts and transitions (a ticker, a logo).
// Layer 1 is the lowest. An empty layer has a null input.
inline constexpr int kLayerCount = application::kProgramLayerCount;
struct ProgramLayer {
    QUuid input;
    application::LayerPosition position = application::LayerPosition::Auto;
    application::PicturePlacement placement = {}; // of the input, as on Preview

    bool operator==(const ProgramLayer&) const = default;
};

// An input on Program whose picture is cropped, stretched or moved.
struct PlacedInput {
    QUuid input;
    application::PicturePlacement placement;

    bool operator==(const PlacedInput&) const = default;
};

// What the Program output must show. The output renders it on its own threads, so the
// transition is described by its start time and duration rather than by a progress value
// pushed from the UI thread: the output computes progress for every frame it renders.
struct ProgramState {
    QUuid program; // null: black
    std::optional<ActiveTransition> transition;
    std::array<ProgramLayer, kLayerCount> layers = {};
    // Of the inputs in program and transition; those not listed show their whole picture.
    std::vector<PlacedInput> placed = {};
    // Inputs frozen on air: Program (and its layers) keeps their last picture while the
    // inputs themselves go on running (Switcher::setHeld).
    std::vector<QUuid> held = {};

    bool operator==(const ProgramState&) const = default;
};

// Progress of the transition at time now, from 0.0 (only "from" visible) to 1.0 (only
// "to" visible). Linear; clamped to [0, 1].
[[nodiscard]] double transitionProgress(const ActiveTransition& transition, Clock::time_point now);

} // namespace fusion::switcher
