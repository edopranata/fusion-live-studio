#pragma once

#include "application/input_definition.h"
#include "application/project.h"

#include <memory>

namespace fusion::inputs {

class InputSource;

// Creates runtime sources for input definitions. Implemented by the media integration
// (integrations/gstreamer); tests provide fakes.
class InputSourceFactory {
public:
    virtual ~InputSourceFactory() = default;

    // Returns a stopped source. Never returns null: a source that cannot work reports
    // the problem through its status once started.
    [[nodiscard]] virtual std::unique_ptr<InputSource>
    create(const application::InputDefinition& input, const application::VideoFormat& format) = 0;
};

} // namespace fusion::inputs
