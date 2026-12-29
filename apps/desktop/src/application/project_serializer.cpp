#include "application/project_serializer.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

namespace fusion::application {

using core::ErrorCode;
using core::makeError;
using core::Result;

namespace {

constexpr auto kModule = "application.project_serializer";

core::Error invalidJson(const QString& description)
{
    return makeError(ErrorCode::InvalidData, kModule, description);
}

} // namespace

QJsonObject projectToJson(const Project& project)
{
    const ProjectSettings& s = project.settings;

    QJsonObject resolution;
    resolution.insert(QStringLiteral("width"), s.video.width);
    resolution.insert(QStringLiteral("height"), s.video.height);

    QJsonObject frameRate;
    frameRate.insert(QStringLiteral("numerator"), s.video.frameRate.numerator);
    frameRate.insert(QStringLiteral("denominator"), s.video.frameRate.denominator);

    QJsonObject projectObject;
    projectObject.insert(QStringLiteral("id"), project.id.toString(QUuid::WithoutBraces));
    projectObject.insert(QStringLiteral("name"), s.name);
    projectObject.insert(QStringLiteral("resolution"), resolution);
    projectObject.insert(QStringLiteral("fps"), s.video.frameRate.toDouble());
    projectObject.insert(QStringLiteral("frame_rate"), frameRate);
    projectObject.insert(QStringLiteral("created_at"),
                         project.createdAt.toUTC().toString(Qt::ISODateWithMs));
    projectObject.insert(QStringLiteral("modified_at"),
                         project.modifiedAt.toUTC().toString(Qt::ISODateWithMs));

    QJsonObject audio;
    audio.insert(QStringLiteral("sample_rate"), s.audioSampleRate);
    audio.insert(QStringLiteral("master_bus"), QStringLiteral("master"));
    for (AudioBus bus : kAudioBuses) {
        const BusAudio& busSettings = busAudio(project, bus);
        audio.insert(audioBusName(bus),
                     QJsonObject{{QStringLiteral("volume"), busSettings.volume},
                                 {QStringLiteral("muted"), busSettings.muted},
                                 {QStringLiteral("limiter"), busSettings.limiter}});
    }

    QJsonObject root;
    root.insert(QStringLiteral("format"), QLatin1String(kProjectJsonFormat));
    root.insert(QStringLiteral("format_version"), kProjectJsonFormatVersion);
    root.insert(QStringLiteral("project"), projectObject);
    root.insert(QStringLiteral("audio"), audio);

    // Output profiles. Stream keys are never exported.
    const auto streamJson = [](const StreamSettings& stream) {
        return QJsonObject{{QStringLiteral("protocol"), streamProtocolName(stream.protocol)},
                           {QStringLiteral("server_url"), redactedServerUrl(stream.serverUrl)},
                           {QStringLiteral("video_bitrate_kbps"), stream.videoBitrateKbps},
                           {QStringLiteral("audio_bitrate_kbps"), stream.audioBitrateKbps},
                           {QStringLiteral("encoder"), videoEncoderChoiceName(stream.encoder)},
                           {QStringLiteral("keyframe_interval_s"), stream.keyframeIntervalSec},
                           {QStringLiteral("audio_bus"), audioBusName(stream.audioBus)}};
    };
    QJsonArray extraStreams;
    for (const StreamDestination& destination : project.outputs.extraStreams) {
        QJsonObject item = streamJson(destination.settings);
        item.insert(QStringLiteral("id"), destination.id.toString(QUuid::WithoutBraces));
        item.insert(QStringLiteral("name"), destination.name);
        item.insert(QStringLiteral("enabled"), destination.enabled);
        extraStreams.append(item);
    }
    const RecordingSettings& recording = project.outputs.recording;
    root.insert(QStringLiteral("outputs"),
                QJsonObject{
                    {QStringLiteral("stream"), streamJson(project.outputs.stream)},
                    {QStringLiteral("extra_streams"), extraStreams},
                    {QStringLiteral("recording"),
                     QJsonObject{{QStringLiteral("format"), recordingFormatName(recording.format)},
                                 {QStringLiteral("directory"), recording.directory},
                                 {QStringLiteral("video_bitrate_kbps"), recording.videoBitrateKbps},
                                 {QStringLiteral("audio_bitrate_kbps"), recording.audioBitrateKbps},
                                 {QStringLiteral("encoder"), videoEncoderChoiceName(recording.encoder)},
                                 {QStringLiteral("convert_to_mp4"), recording.convertToMp4},
                                 {QStringLiteral("audio_bus"), audioBusName(recording.audioBus)}}}});

    QJsonArray inputs;
    for (const InputDefinition& input : project.inputs) {
        QJsonObject item;
        item.insert(QStringLiteral("id"), input.id.toString(QUuid::WithoutBraces));
        item.insert(QStringLiteral("name"), input.name);
        item.insert(QStringLiteral("type"), inputTypeName(input.type));
        item.insert(QStringLiteral("enabled"), input.enabled);
        item.insert(QStringLiteral("settings"), input.settings);
        const ChannelAudio& a = input.audio;
        QJsonArray routes;
        for (AudioBus bus : kAudioBuses) {
            if (a.routes[static_cast<std::size_t>(busIndex(bus))]) {
                routes.append(audioBusName(bus));
            }
        }
        item.insert(
            QStringLiteral("audio"),
            QJsonObject{{QStringLiteral("volume"), a.volume},
                        {QStringLiteral("gain_db"), a.gainDb},
                        {QStringLiteral("muted"), a.muted},
                        {QStringLiteral("follows_video"), a.followsVideo},
                        {QStringLiteral("pan"), a.pan},
                        {QStringLiteral("delay_ms"), a.delayMs},
                        {QStringLiteral("routes"), routes},
                        {QStringLiteral("channels"), inputChannelsName(a.channels)},
                        {QStringLiteral("eq"),
                         QJsonObject{{QStringLiteral("enabled"), a.eq.enabled},
                                     {QStringLiteral("low_db"), a.eq.lowDb},
                                     {QStringLiteral("mid_db"), a.eq.midDb},
                                     {QStringLiteral("high_db"), a.eq.highDb}}},
                        {QStringLiteral("compressor"),
                         QJsonObject{{QStringLiteral("enabled"), a.compressor.enabled},
                                     {QStringLiteral("threshold_db"), a.compressor.thresholdDb},
                                     {QStringLiteral("ratio"), a.compressor.ratio},
                                     {QStringLiteral("makeup_db"), a.compressor.makeupDb}}},
                        {QStringLiteral("gate"),
                         QJsonObject{{QStringLiteral("enabled"), a.gate.enabled},
                                     {QStringLiteral("threshold_db"), a.gate.thresholdDb}}}});
        inputs.append(item);
    }
    root.insert(QStringLiteral("inputs"), inputs);

    QJsonArray scenes;
    for (const SceneDefinition& scene : project.scenes) {
        QJsonArray items;
        for (const SceneItem& item : scene.items) {
            items.append(QJsonObject{
                {QStringLiteral("id"), item.id.toString(QUuid::WithoutBraces)},
                {QStringLiteral("source_id"), item.sourceId.toString(QUuid::WithoutBraces)},
                {QStringLiteral("x"), item.x},
                {QStringLiteral("y"), item.y},
                {QStringLiteral("width"), item.width},
                {QStringLiteral("height"), item.height},
                {QStringLiteral("opacity"), item.opacity},
                {QStringLiteral("crop"),
                 QJsonObject{{QStringLiteral("left"), item.cropLeft},
                             {QStringLiteral("top"), item.cropTop},
                             {QStringLiteral("right"), item.cropRight},
                             {QStringLiteral("bottom"), item.cropBottom}}},
                {QStringLiteral("visible"), item.visible},
                {QStringLiteral("chroma_key"), chromaKeyToJson(item.chromaKey)}});
        }
        scenes.append(QJsonObject{{QStringLiteral("id"), scene.id.toString(QUuid::WithoutBraces)},
                                  {QStringLiteral("name"), scene.name},
                                  {QStringLiteral("items"), items}});
    }
    root.insert(QStringLiteral("scenes"), scenes);

    // PTZ cameras without passwords (they stay in the OS credential store).
    QJsonArray cameras;
    for (const PtzCameraDefinition& camera : project.ptzCameras) {
        QJsonObject item{{QStringLiteral("id"), camera.id.toString(QUuid::WithoutBraces)},
                         {QStringLiteral("name"), camera.name},
                         {QStringLiteral("protocol"), ptzProtocolName(camera.protocol)},
                         {QStringLiteral("address"), camera.address},
                         {QStringLiteral("username"), camera.username},
                         {QStringLiteral("pan_tilt_speed"), camera.panTiltSpeed},
                         {QStringLiteral("zoom_speed"), camera.zoomSpeed}};
        if (!camera.inputId.isNull()) {
            item.insert(QStringLiteral("input_id"), camera.inputId.toString(QUuid::WithoutBraces));
        }
        cameras.append(item);
    }
    root.insert(QStringLiteral("ptz_cameras"), cameras);

    QJsonArray groups;
    for (const InputGroup& group : project.inputGroups) {
        QJsonArray members;
        for (const QUuid& inputId : group.inputIds) {
            members.append(inputId.toString(QUuid::WithoutBraces));
        }
        groups.append(QJsonObject{{QStringLiteral("id"), group.id.toString(QUuid::WithoutBraces)},
                                  {QStringLiteral("name"), group.name},
                                  {QStringLiteral("inputs"), members}});
    }
    root.insert(QStringLiteral("input_groups"), groups);

    QJsonArray layers;
    for (const SavedLayer& saved : project.programLayers) {
        layers.append(QJsonObject{{QStringLiteral("layer"), saved.layer},
                                  {QStringLiteral("input_id"), saved.inputId.toString(QUuid::WithoutBraces)}});
    }
    root.insert(QStringLiteral("program_layers"), layers);

    QJsonObject transition;
    transition.insert(QStringLiteral("type"), transitionTypeName(project.transition.type));
    transition.insert(QStringLiteral("duration_ms"), project.transition.durationMs);
    root.insert(QStringLiteral("transition"), transition);
    return root;
}

Result<ProjectSettings> projectSettingsFromJson(const QJsonObject& root)
{
    if (root.contains(QStringLiteral("format_version")) &&
        root.value(QStringLiteral("format_version")).toInt() > kProjectJsonFormatVersion) {
        return makeError(ErrorCode::UnsupportedVersion, kModule,
                         QStringLiteral("The configuration uses a newer format version."),
                         QStringLiteral("Use a newer version of Fusion Live Studio."));
    }

    const QJsonValue projectValue = root.value(QStringLiteral("project"));
    if (!projectValue.isObject()) {
        return invalidJson(QStringLiteral("Missing \"project\" object."));
    }
    const QJsonObject project = projectValue.toObject();

    ProjectSettings settings;
    const QJsonValue name = project.value(QStringLiteral("name"));
    if (!name.isString()) {
        return invalidJson(QStringLiteral("Missing or invalid \"project.name\"."));
    }
    settings.name = name.toString();

    const QJsonObject resolution = project.value(QStringLiteral("resolution")).toObject();
    settings.video.width = resolution.value(QStringLiteral("width")).toInt(-1);
    settings.video.height = resolution.value(QStringLiteral("height")).toInt(-1);
    if (settings.video.width < 0 || settings.video.height < 0) {
        return invalidJson(QStringLiteral("Missing or invalid \"project.resolution\"."));
    }

    const QJsonValue frameRateValue = project.value(QStringLiteral("frame_rate"));
    if (frameRateValue.isObject()) {
        const QJsonObject frameRate = frameRateValue.toObject();
        settings.video.frameRate.numerator =
            frameRate.value(QStringLiteral("numerator")).toInt(-1);
        settings.video.frameRate.denominator =
            frameRate.value(QStringLiteral("denominator")).toInt(-1);
    } else {
        // toInt() rejects non-integral values such as 29.97, which require frame_rate.
        settings.video.frameRate = FrameRate{project.value(QStringLiteral("fps")).toInt(-1), 1};
    }
    if (settings.video.frameRate.numerator < 0 || settings.video.frameRate.denominator < 0) {
        return invalidJson(QStringLiteral(
            "Missing or invalid frame rate (\"project.frame_rate\" or integer \"project.fps\")."));
    }

    settings.audioSampleRate = root.value(QStringLiteral("audio"))
                                   .toObject()
                                   .value(QStringLiteral("sample_rate"))
                                   .toInt(settings.audioSampleRate);

    if (auto valid = validateProjectSettings(settings); !valid) {
        return valid.error();
    }
    settings.name = settings.name.trimmed();
    return settings;
}

Result<void> exportProjectJson(const Project& project, const QString& filePath)
{
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        return makeError(ErrorCode::IoError, kModule,
                         QStringLiteral("Cannot write '%1': %2").arg(filePath, file.errorString()));
    }
    file.write(QJsonDocument(projectToJson(project)).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        return makeError(ErrorCode::IoError, kModule,
                         QStringLiteral("Cannot save '%1': %2").arg(filePath, file.errorString()));
    }
    return {};
}

} // namespace fusion::application
