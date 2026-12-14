#pragma once

#include "application/project.h"
#include "application/scene_definition.h"
#include "inputs/input_source.h"

#include <memory>

namespace fusion::scenes {

// Runtime counterpart of a SceneDefinition: composites the scene's layers into video
// frames. A scene source is an InputSource, so monitors attach to it like to an input.
class SceneSource : public inputs::InputSource {
    Q_OBJECT

public:
    using InputSource::InputSource;

    // Applies a changed definition of the same scene. Layer properties (position, size,
    // opacity, crop, visibility, chroma key) apply to the running composite; adding,
    // removing or reordering layers may rebuild it.
    virtual void update(const application::SceneDefinition& scene) = 0;
};

// Creates runtime scene sources. Implemented by the media integration; tests use fakes.
class SceneSourceFactory {
public:
    virtual ~SceneSourceFactory() = default;

    // Returns a stopped source. Never returns null.
    [[nodiscard]] virtual std::unique_ptr<SceneSource>
    create(const application::SceneDefinition& scene, const application::VideoFormat& format) = 0;
};

} // namespace fusion::scenes
