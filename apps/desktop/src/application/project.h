#pragma once

#include "application/audio_settings.h"
#include "application/input_definition.h"
#include "application/output_settings.h"
#include "application/ptz_camera.h"
#include "application/scene_definition.h"
#include "application/transition_settings.h"
#include "core/result.h"

#include <QDateTime>
#include <QString>
#include <QUuid>

#include <vector>

namespace fusion::application {

inline constexpr auto kProjectFileExtension = "flsproj";

// Rational frame rate so that NTSC rates (30000/1001) can be represented exactly.
struct FrameRate {
    int numerator = 30;
    int denominator = 1;

    [[nodiscard]] double toDouble() const
    {
        return denominator > 0 ? static_cast<double>(numerator) / denominator : 0.0;
    }
    bool operator==(const FrameRate&) const = default;
};

struct VideoFormat {
    int width = 1920;
    int height = 1080;
    FrameRate frameRate;

    bool operator==(const VideoFormat&) const = default;
};

struct ProjectSettings {
    QString name;
    VideoFormat video;
    int audioSampleRate = 48000;

    bool operator==(const ProjectSettings&) const = default;
};

// A tab of the Inputs panel ("All" is not one: it always shows every input). An input
// may be in several groups.
struct InputGroup {
    QUuid id;
    QString name;
    std::vector<QUuid> inputIds; // members, in no particular order

    bool operator==(const InputGroup&) const = default;
};
inline constexpr int kMaxInputGroupNameLength = 40;
[[nodiscard]] core::Result<void> validateInputGroup(const InputGroup& group);

// Layers over Program, numbered from 1 (the lowest).
inline constexpr int kProgramLayerCount = 8;
// An input the operator put on a layer over Program. The project keeps them so that one
// click shows them again (Restore Layers); opening a project shows no layer by itself.
struct SavedLayer {
    int layer = 1; // 1 to kProgramLayerCount
    QUuid inputId;

    bool operator==(const SavedLayer&) const = default;
};

struct Project {
    QUuid id;
    ProjectSettings settings;
    // Input sources in display order.
    std::vector<InputDefinition> inputs;
    // Scenes in display order.
    std::vector<SceneDefinition> scenes;
    // Transition for the switcher's AUTO command.
    TransitionSettings transition;
    // Buses of the audio mixer: master, A and B (Milestone 7c).
    MasterAudio masterAudio;
    BusAudio busA;
    BusAudio busB;
    // Streaming and recording profiles (stream key excluded).
    OutputSettings outputs;
    // PTZ cameras in display order (passwords excluded; Milestone 7e).
    std::vector<PtzCameraDefinition> ptzCameras;
    // Groups of the Inputs panel, in tab order.
    std::vector<InputGroup> inputGroups;
    // Layers to restore, by layer number; at most one per layer and per input.
    std::vector<SavedLayer> programLayers;
    QDateTime createdAt;
    QDateTime modifiedAt;

    bool operator==(const Project&) const = default;
};

// True when the layer can join the others: a layer number in range, an input of the
// project with a picture, and neither the layer nor the input taken already.
[[nodiscard]] bool isValidSavedLayer(const Project& project, const std::vector<SavedLayer>& others,
                                     const SavedLayer& layer);

// Settings of one bus of the project.
[[nodiscard]] inline const BusAudio& busAudio(const Project& project, AudioBus bus)
{
    switch (bus) {
    case AudioBus::A: return project.busA;
    case AudioBus::B: return project.busB;
    case AudioBus::Master: break;
    }
    return project.masterAudio;
}
[[nodiscard]] inline BusAudio& busAudio(Project& project, AudioBus bus)
{
    return const_cast<BusAudio&>(busAudio(static_cast<const Project&>(project), bus));
}

// Limits accepted for project settings.
inline constexpr int kMinVideoDimension = 16;
inline constexpr int kMaxVideoWidth = 7680;
inline constexpr int kMaxVideoHeight = 4320;
inline constexpr double kMinFrameRate = 1.0;
inline constexpr double kMaxFrameRate = 240.0;
inline constexpr int kMaxProjectNameLength = 200;

[[nodiscard]] core::Result<void> validateProjectSettings(const ProjectSettings& settings);

// Creates a new project with a fresh id and current timestamps.
[[nodiscard]] Project makeProject(const ProjectSettings& settings);

// Inputs seen and heard when the source is on Program: the input itself, or for a scene
// the inputs of its visible layers with non-zero opacity (each once). Null source: none.
// Used for audio-follows-video and clip auto play.
[[nodiscard]] std::vector<QUuid> onAirInputs(const Project& project, const QUuid& sourceId);

} // namespace fusion::application
