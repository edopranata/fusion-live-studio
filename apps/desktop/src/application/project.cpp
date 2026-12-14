#include "application/project.h"

#include <algorithm>
#include <array>

namespace fusion::application {

using core::ErrorCode;
using core::makeError;

namespace {

constexpr auto kModule = "application.project";
constexpr std::array kSupportedSampleRates = {44100, 48000, 96000};

} // namespace

core::Result<void> validateInputGroup(const InputGroup& group)
{
    const QString name = group.name.trimmed();
    if (name.isEmpty()) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("A group needs a name."), QStringLiteral("Enter a name."));
    }
    if (name.size() > kMaxInputGroupNameLength) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Group name is longer than %1 characters.")
                             .arg(kMaxInputGroupNameLength));
    }
    return {};
}

bool isValidSavedLayer(const Project& project, const std::vector<SavedLayer>& others,
                       const SavedLayer& layer)
{
    if (layer.layer < 1 || layer.layer > kProgramLayerCount) {
        return false;
    }
    const auto input = std::find_if(project.inputs.begin(), project.inputs.end(),
                                    [&](const InputDefinition& candidate) { return candidate.id == layer.inputId; });
    if (input == project.inputs.end() || !hasVideo(*input)) {
        return false;
    }
    return std::none_of(others.begin(), others.end(), [&](const SavedLayer& other) {
        return other.layer == layer.layer || other.inputId == layer.inputId;
    });
}

core::Result<void> validateProjectSettings(const ProjectSettings& settings)
{
    const QString name = settings.name.trimmed();
    if (name.isEmpty()) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Project name must not be empty."),
                         QStringLiteral("Enter a project name."));
    }
    if (name.size() > kMaxProjectNameLength) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Project name is longer than %1 characters.")
                             .arg(kMaxProjectNameLength));
    }

    const VideoFormat& video = settings.video;
    if (video.width < kMinVideoDimension || video.width > kMaxVideoWidth ||
        video.height < kMinVideoDimension || video.height > kMaxVideoHeight) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Resolution %1x%2 is outside the supported range "
                                        "(%3x%3 to %4x%5).")
                             .arg(video.width)
                             .arg(video.height)
                             .arg(kMinVideoDimension)
                             .arg(kMaxVideoWidth)
                             .arg(kMaxVideoHeight));
    }
    if (video.width % 2 != 0 || video.height % 2 != 0) {
        // Required by 4:2:0 chroma subsampling used by common encoders.
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Resolution %1x%2 must have even width and height.")
                             .arg(video.width)
                             .arg(video.height));
    }

    const FrameRate& rate = video.frameRate;
    if (rate.numerator <= 0 || rate.denominator <= 0 || rate.toDouble() < kMinFrameRate ||
        rate.toDouble() > kMaxFrameRate) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Frame rate %1/%2 is outside the supported range "
                                        "(%3 to %4 fps).")
                             .arg(rate.numerator)
                             .arg(rate.denominator)
                             .arg(kMinFrameRate)
                             .arg(kMaxFrameRate));
    }

    bool sampleRateSupported = false;
    for (const int supported : kSupportedSampleRates) {
        sampleRateSupported = sampleRateSupported || supported == settings.audioSampleRate;
    }
    if (!sampleRateSupported) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Audio sample rate %1 Hz is not supported "
                                        "(use 44100, 48000 or 96000).")
                             .arg(settings.audioSampleRate));
    }
    return {};
}

Project makeProject(const ProjectSettings& settings)
{
    // QDateTime has millisecond precision, matching what is persisted, so a saved
    // and reloaded project compares equal.
    const QDateTime now = QDateTime::currentDateTimeUtc();

    Project project;
    project.id = QUuid::createUuid();
    project.settings = settings;
    project.settings.name = settings.name.trimmed();
    project.createdAt = now;
    project.modifiedAt = now;
    return project;
}

std::vector<QUuid> onAirInputs(const application::Project& project, const QUuid& sourceId)
{
    if (sourceId.isNull()) {
        return {};
    }
    for (const auto& input : project.inputs) {
        if (input.id == sourceId) {
            return {sourceId};
        }
    }
    std::vector<QUuid> inputs;
    for (const auto& scene : project.scenes) {
        if (scene.id != sourceId) {
            continue;
        }
        for (const auto& item : scene.items) {
            if (item.visible && item.opacity > 0.0 && std::find(inputs.begin(), inputs.end(), item.sourceId) == inputs.end()) {
                inputs.push_back(item.sourceId);
            }
        }
    }
    return inputs;
}

} // namespace fusion::application
