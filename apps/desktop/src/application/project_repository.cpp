#include "application/project_repository.h"

#include "application/text_input.h"
#include "core/logging.h"
#include "storage/database.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <algorithm>

namespace fusion::application {

using core::ErrorCode;
using core::makeError;
using core::Result;

namespace {

constexpr auto kModule = "application.project_repository";

QString toStorageTimestamp(const QDateTime& dateTime)
{
    return dateTime.toUTC().toString(Qt::ISODateWithMs);
}

QDateTime fromStorageTimestamp(const QString& text)
{
    QDateTime dateTime = QDateTime::fromString(text, Qt::ISODateWithMs);
    return dateTime.isValid() ? dateTime.toUTC() : QDateTime();
}

void bindProjectFields(QSqlQuery& query, const Project& project)
{
    const ProjectSettings& s = project.settings;
    query.bindValue(QStringLiteral(":name"), s.name);
    query.bindValue(QStringLiteral(":width"), s.video.width);
    query.bindValue(QStringLiteral(":height"), s.video.height);
    query.bindValue(QStringLiteral(":fps_num"), s.video.frameRate.numerator);
    query.bindValue(QStringLiteral(":fps_den"), s.video.frameRate.denominator);
    query.bindValue(QStringLiteral(":sample_rate"), s.audioSampleRate);
    query.bindValue(QStringLiteral(":transition_type"), transitionTypeName(project.transition.type));
    query.bindValue(QStringLiteral(":transition_ms"), project.transition.durationMs);
    query.bindValue(QStringLiteral(":modified_at"), toStorageTimestamp(project.modifiedAt));
    query.bindValue(QStringLiteral(":id"), project.id.toString(QUuid::WithoutBraces));
}

core::Error fromNewerVersion(const QString& description)
{
    return makeError(ErrorCode::InvalidData, kModule, description,
                     QStringLiteral("The project was made with a newer version of Fusion Live Studio. "
                                    "Update the application to open it."));
}

core::Error invalidProject(const QString& description)
{
    return makeError(ErrorCode::InvalidData, kModule, description,
                     QStringLiteral("The project file is damaged. Restore it from a backup."));
}

QString projectIdText(const Project& project)
{
    return project.id.toString(QUuid::WithoutBraces);
}

QString routesText(const ChannelAudio& audio)
{
    QStringList names;
    for (AudioBus bus : kAudioBuses) {
        if (audio.routes[static_cast<std::size_t>(busIndex(bus))]) {
            names.append(audioBusName(bus));
        }
    }
    // An empty text, not a null one: a channel routed nowhere (M, A and B off) was saved as
    // NULL, which the column refuses (user's log 2026-12-31: "Recovery copy not written: NOT
    // NULL constraint failed: inputs.audio_routes" every 30 s, and saving would fail the same).
    const QString text = names.join(QLatin1Char(','));
    return text.isNull() ? QStringLiteral("") : text;
}

bool readRoutes(const QString& text, ChannelAudio& audio)
{
    audio.routes.fill(false);
    for (const QString& name : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const auto bus = audioBusFromName(name.trimmed());
        if (!bus) {
            return false;
        }
        audio.routes[static_cast<std::size_t>(busIndex(*bus))] = true;
    }
    return true;
}

constexpr auto kEqFilter = "eq";
constexpr auto kCompressorFilter = "compressor";
constexpr auto kGateFilter = "gate";
// Not a filter, but stored like one: older versions ignore the kind and play both sides.
constexpr auto kChannelsFilter = "channels";

// Filter rows of the inputs (only filters that differ from the defaults). Must run inside
// the caller's transaction, after writeInputs (rows of removed inputs are deleted with
// them by the foreign key).
Result<void> writeAudioFilters(storage::Database& database, const Project& project)
{
    QSqlQuery insert(database.connection());
    insert.prepare(QStringLiteral(
        "INSERT INTO audio_filters (id, input_id, kind, enabled, settings) VALUES (?, ?, ?, ?, ?)"));
    const auto write = [&](const InputDefinition& input, const char* kind, bool enabled,
                           const QJsonObject& settings) -> Result<void> {
        insert.addBindValue(QUuid::createUuidV5(input.id, QLatin1String(kind))
                                .toString(QUuid::WithoutBraces));
        insert.addBindValue(input.id.toString(QUuid::WithoutBraces));
        insert.addBindValue(QLatin1String(kind));
        insert.addBindValue(enabled ? 1 : 0);
        insert.addBindValue(QString::fromUtf8(QJsonDocument(settings).toJson(QJsonDocument::Compact)));
        if (!insert.exec()) {
            return storage::makeDatabaseError(
                QStringLiteral("Cannot save the audio filters of '%1'").arg(input.name),
                insert.lastError());
        }
        return {};
    };
    for (const InputDefinition& input : project.inputs) {
        const ChannelAudio& audio = input.audio;
        if (audio.eq != EqualizerSettings{}) {
            if (auto r = write(input, kEqFilter, audio.eq.enabled,
                               {{QStringLiteral("low_db"), audio.eq.lowDb},
                                {QStringLiteral("mid_db"), audio.eq.midDb},
                                {QStringLiteral("high_db"), audio.eq.highDb}});
                !r) {
                return r;
            }
        }
        if (audio.compressor != CompressorSettings{}) {
            if (auto r = write(input, kCompressorFilter, audio.compressor.enabled,
                               {{QStringLiteral("threshold_db"), audio.compressor.thresholdDb},
                                {QStringLiteral("ratio"), audio.compressor.ratio},
                                {QStringLiteral("makeup_db"), audio.compressor.makeupDb}});
                !r) {
                return r;
            }
        }
        if (audio.gate != GateSettings{}) {
            if (auto r = write(input, kGateFilter, audio.gate.enabled,
                               {{QStringLiteral("threshold_db"), audio.gate.thresholdDb}});
                !r) {
                return r;
            }
        }
        if (audio.channels != InputChannels::Stereo) {
            if (auto r = write(input, kChannelsFilter, true,
                               {{QStringLiteral("mode"), inputChannelsName(audio.channels)}});
                !r) {
                return r;
            }
        }
    }
    return {};
}

// Applies the filter rows to the inputs read before (defaults for inputs without rows).
Result<void> readAudioFilters(storage::Database& database, std::vector<InputDefinition>& inputs)
{
    for (InputDefinition& input : inputs) {
        QSqlQuery query(database.connection());
        query.prepare(QStringLiteral(
            "SELECT kind, enabled, settings FROM audio_filters WHERE input_id = ?"));
        query.addBindValue(input.id.toString(QUuid::WithoutBraces));
        if (!query.exec()) {
            return storage::makeDatabaseError(QStringLiteral("Cannot read audio filters"),
                                              query.lastError());
        }
        while (query.next()) {
            const QString kind = query.value(0).toString();
            const bool enabled = query.value(1).toInt() != 0;
            const QJsonObject s = QJsonDocument::fromJson(query.value(2).toString().toUtf8()).object();
            if (kind == QLatin1String(kEqFilter)) {
                input.audio.eq = {enabled, s.value(QStringLiteral("low_db")).toDouble(),
                                  s.value(QStringLiteral("mid_db")).toDouble(),
                                  s.value(QStringLiteral("high_db")).toDouble()};
            } else if (kind == QLatin1String(kCompressorFilter)) {
                const CompressorSettings defaults;
                input.audio.compressor = {
                    enabled, s.value(QStringLiteral("threshold_db")).toDouble(defaults.thresholdDb),
                    s.value(QStringLiteral("ratio")).toDouble(defaults.ratio),
                    s.value(QStringLiteral("makeup_db")).toDouble(defaults.makeupDb)};
            } else if (kind == QLatin1String(kGateFilter)) {
                input.audio.gate = {enabled, s.value(QStringLiteral("threshold_db"))
                                                 .toDouble(GateSettings{}.thresholdDb)};
            } else if (kind == QLatin1String(kChannelsFilter)) {
                // A mode from a newer version plays both sides.
                input.audio.channels =
                    inputChannelsFromName(s.value(QStringLiteral("mode")).toString())
                        .value_or(InputChannels::Stereo);
            }
            // Unknown kinds come from newer versions: ignored.
        }
        if (auto valid = validateInputDefinition(input); !valid && !isTextFromNewerVersion(input)) {
            return invalidProject(QStringLiteral("Input '%1' has invalid audio filters: %2")
                                      .arg(input.name, valid.error().description));
        }
    }
    return {};
}

// Replaces all input rows of the project. Must run inside the caller's transaction.
Result<void> writeInputs(storage::Database& database, const Project& project)
{
    QSqlQuery remove(database.connection());
    remove.prepare(QStringLiteral("DELETE FROM inputs WHERE project_id = ?"));
    remove.addBindValue(projectIdText(project));
    if (!remove.exec()) {
        return storage::makeDatabaseError(QStringLiteral("Cannot clear inputs"), remove.lastError());
    }

    QSqlQuery insert(database.connection());
    insert.prepare(QStringLiteral(
        "INSERT INTO inputs (id, project_id, name, type, settings, enabled, sort_order, "
        "audio_volume, audio_gain_db, audio_muted, audio_follow_video, audio_pan, "
        "audio_delay_ms, audio_routes) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    int order = 0;
    for (const InputDefinition& input : project.inputs) {
        insert.addBindValue(input.id.toString(QUuid::WithoutBraces));
        insert.addBindValue(projectIdText(project));
        insert.addBindValue(input.name);
        insert.addBindValue(inputTypeName(input.type));
        insert.addBindValue(
            QString::fromUtf8(QJsonDocument(input.settings).toJson(QJsonDocument::Compact)));
        insert.addBindValue(input.enabled ? 1 : 0);
        insert.addBindValue(order++);
        insert.addBindValue(input.audio.volume);
        insert.addBindValue(input.audio.gainDb);
        insert.addBindValue(input.audio.muted ? 1 : 0);
        insert.addBindValue(input.audio.followsVideo ? 1 : 0);
        insert.addBindValue(input.audio.pan);
        insert.addBindValue(input.audio.delayMs);
        insert.addBindValue(routesText(input.audio));
        if (!insert.exec()) {
            return storage::makeDatabaseError(
                QStringLiteral("Cannot save input '%1'").arg(input.name), insert.lastError());
        }
    }
    return writeAudioFilters(database, project);
}

Result<std::vector<InputDefinition>> readInputs(storage::Database& database, const QUuid& projectId)
{
    QSqlQuery query(database.connection());
    query.prepare(QStringLiteral("SELECT id, name, type, settings, enabled, audio_volume, "
                                 "audio_gain_db, audio_muted, audio_follow_video, audio_pan, "
                                 "audio_delay_ms, audio_routes FROM inputs "
                                 "WHERE project_id = ? ORDER BY sort_order, rowid"));
    query.addBindValue(projectId.toString(QUuid::WithoutBraces));
    if (!query.exec()) {
        return storage::makeDatabaseError(QStringLiteral("Cannot read inputs"), query.lastError());
    }

    std::vector<InputDefinition> inputs;
    while (query.next()) {
        InputDefinition input;
        input.id = QUuid::fromString(query.value(0).toString());
        input.name = query.value(1).toString();
        const auto type = inputTypeFromName(query.value(2).toString());
        if (!type) {
            return fromNewerVersion(QStringLiteral("Input '%1' has a type this version does not know ('%2').")
                                        .arg(input.name, query.value(2).toString()));
        }
        input.type = *type;
        QJsonParseError parseError;
        const QJsonDocument settings =
            QJsonDocument::fromJson(query.value(3).toString().toUtf8(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !settings.isObject()) {
            return invalidProject(
                QStringLiteral("Input '%1' has invalid settings.").arg(input.name));
        }
        input.settings = settings.object();
        input.enabled = query.value(4).toInt() != 0;
        input.audio.volume = query.value(5).toDouble();
        input.audio.gainDb = query.value(6).toDouble();
        input.audio.muted = query.value(7).toInt() != 0;
        input.audio.followsVideo = query.value(8).toInt() != 0;
        input.audio.pan = query.value(9).toDouble();
        input.audio.delayMs = query.value(10).toInt();
        if (!readRoutes(query.value(11).toString(), input.audio)) {
            return invalidProject(QStringLiteral("Input '%1' is routed to an unknown audio bus.")
                                      .arg(input.name));
        }
        if (auto valid = validateInputDefinition(input); !valid) {
            // A text kind of a newer version (e.g. credits in an older version): kept as it is,
            // so saving the project does not lose it; the input says it needs a newer version.
            if (!isTextFromNewerVersion(input)) {
                return invalidProject(QStringLiteral("Input '%1' is invalid: %2")
                                          .arg(input.name, valid.error().description));
            }
            qCWarning(lcStorage).noquote() << "Input" << input.name << "is a text kind of a newer version:"
                                           << input.settings.value(QStringLiteral("kind")).toString();
        }
        inputs.push_back(std::move(input));
    }
    if (auto filters = readAudioFilters(database, inputs); !filters) {
        return filters.error();
    }
    return inputs;
}

// Writes the bus rows (master, A, B). Must run inside the caller's transaction.
Result<void> writeAudioBuses(storage::Database& database, const Project& project)
{
    QSqlQuery remove(database.connection());
    remove.prepare(QStringLiteral("DELETE FROM audio_buses WHERE project_id = ?"));
    remove.addBindValue(projectIdText(project));
    if (!remove.exec()) {
        return storage::makeDatabaseError(QStringLiteral("Cannot clear audio buses"),
                                          remove.lastError());
    }
    QSqlQuery insert(database.connection());
    insert.prepare(QStringLiteral("INSERT INTO audio_buses (id, project_id, kind, name, volume, "
                                  "muted, limiter) VALUES (?, ?, ?, ?, ?, ?, ?)"));
    for (AudioBus bus : kAudioBuses) {
        const BusAudio& audio = busAudio(project, bus);
        // Ids are derived from the project id, so they are stable across saves (the master
        // id predates the auxiliary buses).
        const QString idName = bus == AudioBus::Master
                                   ? QStringLiteral("master-bus")
                                   : QStringLiteral("%1-bus").arg(audioBusName(bus));
        insert.addBindValue(QUuid::createUuidV5(project.id, idName).toString(QUuid::WithoutBraces));
        insert.addBindValue(projectIdText(project));
        insert.addBindValue(audioBusName(bus));
        insert.addBindValue(audioBusLabel(bus));
        insert.addBindValue(audio.volume);
        insert.addBindValue(audio.muted ? 1 : 0);
        insert.addBindValue(audio.limiter ? 1 : 0);
        if (!insert.exec()) {
            return storage::makeDatabaseError(
                QStringLiteral("Cannot save the audio bus '%1'").arg(audioBusLabel(bus)),
                insert.lastError());
        }
    }
    return {};
}

// Bus settings; defaults for buses without a row (files from older schema versions).
Result<void> readAudioBuses(storage::Database& database, Project& project)
{
    QSqlQuery query(database.connection());
    query.prepare(QStringLiteral(
        "SELECT kind, volume, muted, limiter FROM audio_buses WHERE project_id = ?"));
    query.addBindValue(projectIdText(project));
    if (!query.exec()) {
        return storage::makeDatabaseError(QStringLiteral("Cannot read audio buses"),
                                          query.lastError());
    }
    while (query.next()) {
        const auto bus = audioBusFromName(query.value(0).toString());
        if (!bus) {
            continue; // a kind from a newer version
        }
        BusAudio audio;
        audio.volume = query.value(1).toDouble();
        audio.muted = query.value(2).toInt() != 0;
        audio.limiter = query.value(3).toInt() != 0;
        if (auto valid = validateBusAudio(audio); !valid) {
            return invalidProject(QStringLiteral("The audio bus '%1' is invalid: %2")
                                      .arg(audioBusLabel(*bus), valid.error().description));
        }
        busAudio(project, *bus) = audio;
    }
    return {};
}

// Id of the main stream profile row (stable across saves).
QUuid mainStreamProfileId(const QUuid& projectId)
{
    return QUuid::createUuidV5(projectId, QStringLiteral("stream-profile"));
}

// Writes the stream and recording profile rows. Must run inside the caller's transaction.
// The stream key is not part of the profile and is never written here.
Result<void> writeOutputProfiles(storage::Database& database, const Project& project)
{
    for (const auto* table : {"stream_profiles", "recording_profiles"}) {
        QSqlQuery remove(database.connection());
        remove.prepare(QStringLiteral("DELETE FROM %1 WHERE project_id = ?").arg(QLatin1String(table)));
        remove.addBindValue(projectIdText(project));
        if (!remove.exec()) {
            return storage::makeDatabaseError(QStringLiteral("Cannot clear output profiles"),
                                              remove.lastError());
        }
    }
    QSqlQuery insertStream(database.connection());
    insertStream.prepare(QStringLiteral(
        "INSERT INTO stream_profiles (id, project_id, name, protocol, server_url, "
        "video_bitrate_kbps, audio_bitrate_kbps, encoder, keyframe_interval_s, audio_bus, "
        "enabled, sort_order) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    const auto writeStream = [&](const QUuid& id, const QString& name, const StreamSettings& stream,
                                 bool enabled, int order) -> Result<void> {
        insertStream.addBindValue(id.toString(QUuid::WithoutBraces));
        insertStream.addBindValue(projectIdText(project));
        insertStream.addBindValue(name);
        insertStream.addBindValue(streamProtocolName(stream.protocol));
        // A null QString would be bound as SQL NULL; the column is NOT NULL.
        insertStream.addBindValue(stream.serverUrl.isNull() ? QStringLiteral("") : stream.serverUrl);
        insertStream.addBindValue(stream.videoBitrateKbps);
        insertStream.addBindValue(stream.audioBitrateKbps);
        insertStream.addBindValue(videoEncoderChoiceName(stream.encoder));
        insertStream.addBindValue(stream.keyframeIntervalSec);
        insertStream.addBindValue(audioBusName(stream.audioBus));
        insertStream.addBindValue(enabled ? 1 : 0);
        insertStream.addBindValue(order);
        if (!insertStream.exec()) {
            return storage::makeDatabaseError(
                QStringLiteral("Cannot save the stream profile '%1'").arg(name), insertStream.lastError());
        }
        return {};
    };
    // The main destination keeps its id (derived from the project id) and order 0.
    if (auto main = writeStream(mainStreamProfileId(project.id), QStringLiteral("Stream"),
                                project.outputs.stream, true, 0);
        !main) {
        return main;
    }
    int order = 1;
    for (const StreamDestination& destination : project.outputs.extraStreams) {
        if (auto extra = writeStream(destination.id, destination.name, destination.settings,
                                     destination.enabled, order++);
            !extra) {
            return extra;
        }
    }

    const RecordingSettings& recording = project.outputs.recording;
    QSqlQuery insertRecording(database.connection());
    insertRecording.prepare(QStringLiteral(
        "INSERT INTO recording_profiles (id, project_id, name, format, directory, "
        "video_bitrate_kbps, audio_bitrate_kbps, encoder, convert_to_mp4, audio_bus) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    insertRecording.addBindValue(QUuid::createUuidV5(project.id, QStringLiteral("recording-profile"))
                                     .toString(QUuid::WithoutBraces));
    insertRecording.addBindValue(projectIdText(project));
    insertRecording.addBindValue(QStringLiteral("Recording"));
    insertRecording.addBindValue(recordingFormatName(recording.format));
    insertRecording.addBindValue(recording.directory.isNull() ? QStringLiteral("") : recording.directory);
    insertRecording.addBindValue(recording.videoBitrateKbps);
    insertRecording.addBindValue(recording.audioBitrateKbps);
    insertRecording.addBindValue(videoEncoderChoiceName(recording.encoder));
    insertRecording.addBindValue(recording.convertToMp4 ? 1 : 0);
    insertRecording.addBindValue(audioBusName(recording.audioBus));
    if (!insertRecording.exec()) {
        return storage::makeDatabaseError(QStringLiteral("Cannot save the recording profile"),
                                          insertRecording.lastError());
    }
    return {};
}

// Output profiles; defaults when the project has no rows (files from schema 5 and older).
Result<OutputSettings> readOutputProfiles(storage::Database& database, const QUuid& projectId)
{
    OutputSettings outputs;
    const QString id = projectId.toString(QUuid::WithoutBraces);

    QSqlQuery stream(database.connection());
    stream.prepare(QStringLiteral(
        "SELECT id, name, enabled, protocol, server_url, video_bitrate_kbps, audio_bitrate_kbps, "
        "encoder, keyframe_interval_s, audio_bus FROM stream_profiles WHERE project_id = ? "
        "ORDER BY sort_order, rowid"));
    stream.addBindValue(id);
    if (!stream.exec()) {
        return storage::makeDatabaseError(QStringLiteral("Cannot read the stream profile"),
                                          stream.lastError());
    }
    // The main destination is the row with the id derived from the project id (files write
    // it so); if no row has it, the first row. Any other row is an additional destination.
    const QUuid mainId = mainStreamProfileId(projectId);
    bool haveMain = false;
    std::vector<StreamDestination> rows;
    while (stream.next()) {
        const auto protocol = streamProtocolFromName(stream.value(3).toString());
        const auto encoder = videoEncoderChoiceFromName(stream.value(7).toString());
        const auto bus = audioBusFromName(stream.value(9).toString());
        if (!protocol || !encoder || !bus) {
            return invalidProject(
                QStringLiteral("A stream profile has an unknown protocol, encoder or audio bus."));
        }
        StreamSettings settings;
        settings.protocol = *protocol;
        settings.serverUrl = stream.value(4).toString();
        settings.videoBitrateKbps = stream.value(5).toInt();
        settings.audioBitrateKbps = stream.value(6).toInt();
        settings.encoder = *encoder;
        settings.keyframeIntervalSec = stream.value(8).toInt();
        settings.audioBus = *bus;
        const QUuid rowId = QUuid::fromString(stream.value(0).toString());
        if (rowId == mainId && !haveMain) {
            outputs.stream = settings;
            haveMain = true;
            continue;
        }
        StreamDestination destination;
        destination.id = rowId;
        destination.name = stream.value(1).toString();
        destination.enabled = stream.value(2).toInt() != 0;
        destination.settings = settings;
        rows.push_back(destination);
    }
    if (!haveMain && !rows.empty()) {
        outputs.stream = rows.front().settings;
        rows.erase(rows.begin());
    }
    outputs.extraStreams = std::move(rows);

    QSqlQuery recording(database.connection());
    recording.prepare(QStringLiteral(
        "SELECT format, directory, video_bitrate_kbps, audio_bitrate_kbps, encoder, convert_to_mp4, "
        "audio_bus FROM recording_profiles WHERE project_id = ? LIMIT 1"));
    recording.addBindValue(id);
    if (!recording.exec()) {
        return storage::makeDatabaseError(QStringLiteral("Cannot read the recording profile"),
                                          recording.lastError());
    }
    if (recording.next()) {
        const auto format = recordingFormatFromName(recording.value(0).toString());
        const auto encoder = videoEncoderChoiceFromName(recording.value(4).toString());
        if (!format || !encoder) {
            return invalidProject(QStringLiteral("The recording profile has an unknown format or encoder."));
        }
        outputs.recording.format = *format;
        outputs.recording.directory = recording.value(1).toString();
        outputs.recording.videoBitrateKbps = recording.value(2).toInt();
        outputs.recording.audioBitrateKbps = recording.value(3).toInt();
        outputs.recording.encoder = *encoder;
        outputs.recording.convertToMp4 = recording.value(5).toInt() != 0;
        const auto bus = audioBusFromName(recording.value(6).toString());
        if (!bus) {
            return invalidProject(QStringLiteral("The recording profile uses an unknown audio bus."));
        }
        outputs.recording.audioBus = *bus;
    }

    if (auto valid = validateOutputSettings(outputs); !valid) {
        return invalidProject(QStringLiteral("The output profiles are invalid: %1")
                                  .arg(valid.error().description));
    }
    return outputs;
}

// Replaces all scene rows of the project. Must run inside the caller's transaction.
Result<void> writeScenes(storage::Database& database, const Project& project)
{
    QSqlQuery remove(database.connection());
    remove.prepare(QStringLiteral("DELETE FROM scenes WHERE project_id = ?"));
    remove.addBindValue(projectIdText(project));
    if (!remove.exec()) {
        return storage::makeDatabaseError(QStringLiteral("Cannot clear scenes"), remove.lastError());
    }

    QSqlQuery insertScene(database.connection());
    insertScene.prepare(QStringLiteral(
        "INSERT INTO scenes (id, project_id, name, sort_order) VALUES (?, ?, ?, ?)"));
    QSqlQuery insertItem(database.connection());
    insertItem.prepare(QStringLiteral(
        "INSERT INTO scene_items (id, scene_id, source_id, z_order, x, y, width, height, "
        "opacity, crop_left, crop_top, crop_right, crop_bottom, visible, chroma_key) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));

    int sceneOrder = 0;
    for (const SceneDefinition& scene : project.scenes) {
        const QString sceneId = scene.id.toString(QUuid::WithoutBraces);
        insertScene.addBindValue(sceneId);
        insertScene.addBindValue(projectIdText(project));
        insertScene.addBindValue(scene.name);
        insertScene.addBindValue(sceneOrder++);
        if (!insertScene.exec()) {
            return storage::makeDatabaseError(
                QStringLiteral("Cannot save scene '%1'").arg(scene.name), insertScene.lastError());
        }
        int z = 0;
        for (const SceneItem& item : scene.items) {
            insertItem.addBindValue(item.id.toString(QUuid::WithoutBraces));
            insertItem.addBindValue(sceneId);
            insertItem.addBindValue(item.sourceId.toString(QUuid::WithoutBraces));
            insertItem.addBindValue(z++);
            for (const double value : {item.x, item.y, item.width, item.height, item.opacity,
                                       item.cropLeft, item.cropTop, item.cropRight,
                                       item.cropBottom}) {
                insertItem.addBindValue(value);
            }
            insertItem.addBindValue(item.visible ? 1 : 0);
            insertItem.addBindValue(QString::fromUtf8(
                QJsonDocument(chromaKeyToJson(item.chromaKey)).toJson(QJsonDocument::Compact)));
            if (!insertItem.exec()) {
                return storage::makeDatabaseError(
                    QStringLiteral("Cannot save a layer of scene '%1'").arg(scene.name),
                    insertItem.lastError());
            }
        }
    }
    return {};
}

Result<std::vector<SceneDefinition>> readScenes(storage::Database& database,
                                                const QUuid& projectId)
{
    QSqlQuery scenesQuery(database.connection());
    scenesQuery.prepare(QStringLiteral("SELECT id, name FROM scenes WHERE project_id = ? "
                                       "ORDER BY sort_order, rowid"));
    scenesQuery.addBindValue(projectId.toString(QUuid::WithoutBraces));
    if (!scenesQuery.exec()) {
        return storage::makeDatabaseError(QStringLiteral("Cannot read scenes"),
                                          scenesQuery.lastError());
    }

    std::vector<SceneDefinition> scenes;
    while (scenesQuery.next()) {
        SceneDefinition scene;
        scene.id = QUuid::fromString(scenesQuery.value(0).toString());
        scene.name = scenesQuery.value(1).toString();

        QSqlQuery items(database.connection());
        items.prepare(QStringLiteral(
            "SELECT id, source_id, x, y, width, height, opacity, crop_left, crop_top, "
            "crop_right, crop_bottom, visible, chroma_key FROM scene_items WHERE scene_id = ? "
            "ORDER BY z_order, rowid"));
        items.addBindValue(scene.id.toString(QUuid::WithoutBraces));
        if (!items.exec()) {
            return storage::makeDatabaseError(QStringLiteral("Cannot read scene layers"),
                                              items.lastError());
        }
        while (items.next()) {
            SceneItem item;
            item.id = QUuid::fromString(items.value(0).toString());
            item.sourceId = QUuid::fromString(items.value(1).toString());
            item.x = items.value(2).toDouble();
            item.y = items.value(3).toDouble();
            item.width = items.value(4).toDouble();
            item.height = items.value(5).toDouble();
            item.opacity = items.value(6).toDouble();
            item.cropLeft = items.value(7).toDouble();
            item.cropTop = items.value(8).toDouble();
            item.cropRight = items.value(9).toDouble();
            item.cropBottom = items.value(10).toDouble();
            item.visible = items.value(11).toInt() != 0;
            QJsonParseError parseError;
            const QJsonDocument key =
                QJsonDocument::fromJson(items.value(12).toString().toUtf8(), &parseError);
            const auto chromaKey = parseError.error == QJsonParseError::NoError && key.isObject()
                                       ? chromaKeyFromJson(key.object())
                                       : std::nullopt;
            if (!chromaKey) {
                return invalidProject(
                    QStringLiteral("A layer of scene '%1' has invalid keying.").arg(scene.name));
            }
            item.chromaKey = *chromaKey;
            scene.items.push_back(std::move(item));
        }
        if (auto valid = validateSceneDefinition(scene); !valid) {
            return invalidProject(QStringLiteral("Scene '%1' is invalid: %2")
                                      .arg(scene.name, valid.error().description));
        }
        scenes.push_back(std::move(scene));
    }
    return scenes;
}

// Writes the PTZ camera rows. Must run inside the caller's transaction. Passwords are not
// part of the definition and are never written here.
Result<void> writePtzCameras(storage::Database& database, const Project& project)
{
    QSqlQuery remove(database.connection());
    remove.prepare(QStringLiteral("DELETE FROM ptz_cameras WHERE project_id = ?"));
    remove.addBindValue(projectIdText(project));
    if (!remove.exec()) {
        return storage::makeDatabaseError(QStringLiteral("Cannot clear PTZ cameras"),
                                          remove.lastError());
    }
    QSqlQuery insert(database.connection());
    insert.prepare(QStringLiteral(
        "INSERT INTO ptz_cameras (id, project_id, name, protocol, address, username, input_id, "
        "pan_tilt_speed, zoom_speed, sort_order) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    int order = 0;
    for (const PtzCameraDefinition& camera : project.ptzCameras) {
        insert.addBindValue(camera.id.toString(QUuid::WithoutBraces));
        insert.addBindValue(projectIdText(project));
        insert.addBindValue(camera.name);
        insert.addBindValue(ptzProtocolName(camera.protocol));
        insert.addBindValue(camera.address);
        insert.addBindValue(camera.username);
        insert.addBindValue(camera.inputId.isNull()
                                ? QVariant(QMetaType::fromType<QString>())
                                : QVariant(camera.inputId.toString(QUuid::WithoutBraces)));
        insert.addBindValue(camera.panTiltSpeed);
        insert.addBindValue(camera.zoomSpeed);
        insert.addBindValue(order++);
        if (!insert.exec()) {
            return storage::makeDatabaseError(
                QStringLiteral("Cannot save PTZ camera '%1'").arg(camera.name), insert.lastError());
        }
    }
    return {};
}

// Writes the groups of the Inputs panel and their members. Must run inside the caller's
// transaction, after writeInputs (members refer to the input rows).
Result<void> writeInputGroups(storage::Database& database, const Project& project)
{
    QSqlQuery remove(database.connection());
    remove.prepare(QStringLiteral("DELETE FROM input_groups WHERE project_id = ?"));
    remove.addBindValue(projectIdText(project));
    if (!remove.exec()) {
        return storage::makeDatabaseError(QStringLiteral("Cannot clear input groups"),
                                          remove.lastError());
    }
    QSqlQuery insert(database.connection());
    insert.prepare(QStringLiteral(
        "INSERT INTO input_groups (id, project_id, name, sort_order) VALUES (?, ?, ?, ?)"));
    QSqlQuery member(database.connection());
    member.prepare(QStringLiteral(
        "INSERT INTO input_group_members (group_id, input_id) VALUES (?, ?)"));
    int order = 0;
    for (const InputGroup& group : project.inputGroups) {
        const QString groupId = group.id.toString(QUuid::WithoutBraces);
        insert.addBindValue(groupId);
        insert.addBindValue(projectIdText(project));
        insert.addBindValue(group.name);
        insert.addBindValue(order++);
        if (!insert.exec()) {
            return storage::makeDatabaseError(
                QStringLiteral("Cannot save input group '%1'").arg(group.name), insert.lastError());
        }
        for (const QUuid& inputId : group.inputIds) {
            member.addBindValue(groupId);
            member.addBindValue(inputId.toString(QUuid::WithoutBraces));
            if (!member.exec()) {
                return storage::makeDatabaseError(
                    QStringLiteral("Cannot save input group '%1'").arg(group.name), member.lastError());
            }
        }
    }
    return {};
}

// Writes the layers to restore. Must run inside the caller's transaction, after writeInputs.
Result<void> writeProgramLayers(storage::Database& database, const Project& project)
{
    QSqlQuery remove(database.connection());
    remove.prepare(QStringLiteral("DELETE FROM program_layers WHERE project_id = ?"));
    remove.addBindValue(projectIdText(project));
    if (!remove.exec()) {
        return storage::makeDatabaseError(QStringLiteral("Cannot clear program layers"),
                                          remove.lastError());
    }
    QSqlQuery insert(database.connection());
    insert.prepare(QStringLiteral(
        "INSERT INTO program_layers (project_id, layer, input_id) VALUES (?, ?, ?)"));
    for (const SavedLayer& saved : project.programLayers) {
        insert.addBindValue(projectIdText(project));
        insert.addBindValue(saved.layer);
        insert.addBindValue(saved.inputId.toString(QUuid::WithoutBraces));
        if (!insert.exec()) {
            return storage::makeDatabaseError(
                QStringLiteral("Cannot save program layer %1").arg(saved.layer), insert.lastError());
        }
    }
    return {};
}

// Layers of inputs that are no longer in the project, or out of range, are left out.
Result<std::vector<SavedLayer>> readProgramLayers(storage::Database& database, const Project& project)
{
    QSqlQuery query(database.connection());
    query.prepare(QStringLiteral(
        "SELECT layer, input_id FROM program_layers WHERE project_id = ? ORDER BY layer"));
    query.addBindValue(projectIdText(project));
    if (!query.exec()) {
        return storage::makeDatabaseError(QStringLiteral("Cannot read program layers"),
                                          query.lastError());
    }
    std::vector<SavedLayer> layers;
    while (query.next()) {
        SavedLayer saved{query.value(0).toInt(), QUuid::fromString(query.value(1).toString())};
        if (isValidSavedLayer(project, layers, saved)) {
            layers.push_back(saved);
        }
    }
    return layers;
}

Result<std::vector<InputGroup>> readInputGroups(storage::Database& database, const Project& project)
{
    QSqlQuery query(database.connection());
    query.prepare(QStringLiteral(
        "SELECT id, name FROM input_groups WHERE project_id = ? ORDER BY sort_order, rowid"));
    query.addBindValue(projectIdText(project));
    if (!query.exec()) {
        return storage::makeDatabaseError(QStringLiteral("Cannot read input groups"),
                                          query.lastError());
    }
    std::vector<InputGroup> groups;
    while (query.next()) {
        InputGroup group;
        group.id = QUuid::fromString(query.value(0).toString());
        group.name = query.value(1).toString();
        if (auto valid = validateInputGroup(group); !valid) {
            return invalidProject(QStringLiteral("Input group '%1' is invalid: %2")
                                      .arg(group.name, valid.error().description));
        }
        groups.push_back(std::move(group));
    }
    QSqlQuery members(database.connection());
    members.prepare(QStringLiteral("SELECT input_id FROM input_group_members WHERE group_id = ? "
                                   "ORDER BY rowid"));
    for (InputGroup& group : groups) {
        members.addBindValue(group.id.toString(QUuid::WithoutBraces));
        if (!members.exec()) {
            return storage::makeDatabaseError(QStringLiteral("Cannot read input groups"),
                                              members.lastError());
        }
        while (members.next()) {
            const QUuid inputId = QUuid::fromString(members.value(0).toString());
            const bool known = std::any_of(project.inputs.begin(), project.inputs.end(),
                                           [&](const InputDefinition& input) { return input.id == inputId; });
            if (known) {
                group.inputIds.push_back(inputId);
            }
        }
    }
    return groups;
}

Result<std::vector<PtzCameraDefinition>> readPtzCameras(storage::Database& database,
                                                        const Project& project)
{
    QSqlQuery query(database.connection());
    query.prepare(QStringLiteral(
        "SELECT id, name, protocol, address, username, input_id, pan_tilt_speed, zoom_speed "
        "FROM ptz_cameras WHERE project_id = ? ORDER BY sort_order, rowid"));
    query.addBindValue(projectIdText(project));
    if (!query.exec()) {
        return storage::makeDatabaseError(QStringLiteral("Cannot read PTZ cameras"),
                                          query.lastError());
    }
    std::vector<PtzCameraDefinition> cameras;
    while (query.next()) {
        PtzCameraDefinition camera;
        camera.id = QUuid::fromString(query.value(0).toString());
        camera.name = query.value(1).toString();
        const auto protocol = ptzProtocolFromName(query.value(2).toString());
        if (!protocol) {
            return invalidProject(QStringLiteral("PTZ camera '%1' has unknown protocol '%2'.")
                                      .arg(camera.name, query.value(2).toString()));
        }
        camera.protocol = *protocol;
        camera.address = query.value(3).toString();
        camera.username = query.value(4).toString();
        if (!query.value(5).isNull()) {
            camera.inputId = QUuid::fromString(query.value(5).toString());
        }
        // A link to an input that no longer exists is dropped, not an error.
        const bool linked = std::any_of(project.inputs.begin(), project.inputs.end(),
                                        [&](const InputDefinition& input) {
                                            return input.id == camera.inputId;
                                        });
        if (!linked) {
            camera.inputId = QUuid();
        }
        camera.panTiltSpeed = query.value(6).toInt();
        camera.zoomSpeed = query.value(7).toInt();
        if (auto valid = validatePtzCamera(camera); !valid) {
            return invalidProject(QStringLiteral("PTZ camera '%1' is invalid: %2")
                                      .arg(camera.name, valid.error().description));
        }
        cameras.push_back(std::move(camera));
    }
    return cameras;
}

} // namespace

Result<void> insertProject(storage::Database& database, const Project& project)
{
    QSqlQuery query(database.connection());
    query.prepare(QStringLiteral(
        "INSERT INTO projects (id, name, video_width, video_height, frame_rate_num, "
        "frame_rate_den, audio_sample_rate, transition_type, transition_duration_ms, created_at, "
        "modified_at) "
        "VALUES (:id, :name, :width, :height, :fps_num, :fps_den, :sample_rate, :transition_type, "
        ":transition_ms, :created_at, :modified_at)"));
    bindProjectFields(query, project);
    query.bindValue(QStringLiteral(":created_at"), toStorageTimestamp(project.createdAt));
    if (!query.exec()) {
        return storage::makeDatabaseError(QStringLiteral("Cannot insert project"),
                                          query.lastError());
    }
    if (auto inputs = writeInputs(database, project); !inputs) {
        return inputs;
    }
    if (auto buses = writeAudioBuses(database, project); !buses) {
        return buses;
    }
    if (auto outputs = writeOutputProfiles(database, project); !outputs) {
        return outputs;
    }
    if (auto cameras = writePtzCameras(database, project); !cameras) {
        return cameras;
    }
    if (auto groups = writeInputGroups(database, project); !groups) {
        return groups;
    }
    if (auto layers = writeProgramLayers(database, project); !layers) {
        return layers;
    }
    return writeScenes(database, project);
}

Result<void> updateProject(storage::Database& database, const Project& project)
{
    QSqlQuery query(database.connection());
    query.prepare(QStringLiteral(
        "UPDATE projects SET name = :name, video_width = :width, video_height = :height, "
        "frame_rate_num = :fps_num, frame_rate_den = :fps_den, "
        "audio_sample_rate = :sample_rate, transition_type = :transition_type, "
        "transition_duration_ms = :transition_ms, modified_at = :modified_at WHERE id = :id"));
    bindProjectFields(query, project);
    if (!query.exec()) {
        return storage::makeDatabaseError(QStringLiteral("Cannot update project"),
                                          query.lastError());
    }
    if (query.numRowsAffected() != 1) {
        return makeError(ErrorCode::NotFound, kModule,
                         QStringLiteral("Project %1 does not exist in '%2'.")
                             .arg(project.id.toString(QUuid::WithoutBraces), database.filePath()),
                         QStringLiteral("Use Save As to write the project to a new file."));
    }
    if (auto inputs = writeInputs(database, project); !inputs) {
        return inputs;
    }
    if (auto buses = writeAudioBuses(database, project); !buses) {
        return buses;
    }
    if (auto outputs = writeOutputProfiles(database, project); !outputs) {
        return outputs;
    }
    if (auto cameras = writePtzCameras(database, project); !cameras) {
        return cameras;
    }
    if (auto groups = writeInputGroups(database, project); !groups) {
        return groups;
    }
    if (auto layers = writeProgramLayers(database, project); !layers) {
        return layers;
    }
    return writeScenes(database, project);
}

Result<Project> loadProject(storage::Database& database)
{
    QSqlQuery query(database.connection());
    if (!query.exec(QStringLiteral(
            "SELECT id, name, video_width, video_height, frame_rate_num, frame_rate_den, "
            "audio_sample_rate, created_at, modified_at, transition_type, transition_duration_ms "
            "FROM projects LIMIT 2"))) {
        return storage::makeDatabaseError(QStringLiteral("Cannot read project"), query.lastError());
    }
    if (!query.next()) {
        return invalidProject(QStringLiteral("The project file contains no project."));
    }

    Project project;
    project.id = QUuid::fromString(query.value(0).toString());
    project.settings.name = query.value(1).toString();
    project.settings.video.width = query.value(2).toInt();
    project.settings.video.height = query.value(3).toInt();
    project.settings.video.frameRate.numerator = query.value(4).toInt();
    project.settings.video.frameRate.denominator = query.value(5).toInt();
    project.settings.audioSampleRate = query.value(6).toInt();
    project.createdAt = fromStorageTimestamp(query.value(7).toString());
    project.modifiedAt = fromStorageTimestamp(query.value(8).toString());
    const auto transitionType = transitionTypeFromName(query.value(9).toString());
    if (!transitionType) {
        return invalidProject(QStringLiteral("The project has an unknown transition type '%1'.")
                                  .arg(query.value(9).toString()));
    }
    project.transition.type = *transitionType;
    project.transition.durationMs = query.value(10).toInt();

    if (query.next()) {
        return invalidProject(QStringLiteral("The project file contains more than one project."));
    }
    if (project.id.isNull()) {
        return invalidProject(QStringLiteral("The project id is invalid."));
    }
    if (!project.createdAt.isValid() || !project.modifiedAt.isValid()) {
        return invalidProject(QStringLiteral("The project timestamps are invalid."));
    }
    if (auto valid = validateProjectSettings(project.settings); !valid) {
        return invalidProject(
            QStringLiteral("The project settings are invalid: %1").arg(valid.error().description));
    }

    if (auto valid = validateTransitionSettings(project.transition); !valid) {
        return invalidProject(
            QStringLiteral("The transition settings are invalid: %1").arg(valid.error().description));
    }

    auto inputs = readInputs(database, project.id);
    if (!inputs) {
        return inputs.error();
    }
    project.inputs = std::move(inputs).value();

    auto scenes = readScenes(database, project.id);
    if (!scenes) {
        return scenes.error();
    }
    project.scenes = std::move(scenes).value();

    if (auto buses = readAudioBuses(database, project); !buses) {
        return buses.error();
    }

    auto outputs = readOutputProfiles(database, project.id);
    if (!outputs) {
        return outputs.error();
    }
    project.outputs = std::move(outputs).value();

    auto cameras = readPtzCameras(database, project);
    if (!cameras) {
        return cameras.error();
    }
    project.ptzCameras = std::move(cameras).value();
    auto groups = readInputGroups(database, project);
    if (!groups) {
        return groups.error();
    }
    project.inputGroups = std::move(groups).value();
    auto layers = readProgramLayers(database, project);
    if (!layers) {
        return layers.error();
    }
    project.programLayers = std::move(layers).value();
    return project;
}

} // namespace fusion::application
