#pragma once

#include "application/audio_settings.h"
#include "core/result.h"

#include <QString>
#include <QUuid>

#include <optional>
#include <vector>

namespace fusion::application {

// Streaming and recording settings of a project (Milestone 6). The stream key is not part
// of these settings: it is kept in the operating system's credential store and never
// written to the project file or the log.

enum class StreamProtocol { Rtmp, Rtmps, Srt };

// Which H.264 encoder an output uses. Auto prefers the platform hardware encoder and
// falls back to x264 (software) when none is available.
enum class VideoEncoderChoice { Auto, Hardware, Software };

enum class RecordingFormat { Mkv, Mp4 };

struct StreamSettings {
    StreamProtocol protocol = StreamProtocol::Rtmp;
    // rtmp://host/app, rtmps://host/app or srt://host:port, without the stream key.
    QString serverUrl;
    int videoBitrateKbps = 6000;
    int audioBitrateKbps = 160;
    VideoEncoderChoice encoder = VideoEncoderChoice::Auto;
    int keyframeIntervalSec = 2;
    // Audio of the stream: the master bus or an auxiliary bus (Milestone 7c).
    AudioBus audioBus = AudioBus::Master;

    bool operator==(const StreamSettings&) const = default;
};

struct RecordingSettings {
    RecordingFormat format = RecordingFormat::Mkv;
    // Folder for recordings; empty means the user's Movies/Videos folder.
    QString directory;
    int videoBitrateKbps = 20000;
    int audioBitrateKbps = 192;
    VideoEncoderChoice encoder = VideoEncoderChoice::Auto;
    // Matroska only: write an MP4 copy (no new encoding) when a recording is finished.
    bool convertToMp4 = false;
    // Audio of the program recording (ISO files keep their input's audio).
    AudioBus audioBus = AudioBus::Master;

    bool operator==(const RecordingSettings&) const = default;
};

// An additional stream destination (Milestone 7f): its own server, key, encoder pipeline
// and reconnection, sent at the same time as the main stream. The key is kept in the
// credential store under streamKeyAccount(project id, destination id).
struct StreamDestination {
    QUuid id;
    QString name;
    bool enabled = true;
    StreamSettings settings;

    bool operator==(const StreamDestination&) const = default;
};

inline constexpr int kMaxExtraStreams = 4;
inline constexpr int kMaxStreamNameLength = 50;

struct OutputSettings {
    // The main stream destination ("Main"; its key: streamKeyAccount(project id)).
    StreamSettings stream;
    // Additional destinations, in the order shown.
    std::vector<StreamDestination> extraStreams;
    RecordingSettings recording;

    bool operator==(const OutputSettings&) const = default;
};

inline constexpr int kMinVideoBitrateKbps = 500;
inline constexpr int kMaxVideoBitrateKbps = 100000;
inline constexpr int kMinAudioBitrateKbps = 64;
inline constexpr int kMaxAudioBitrateKbps = 320;
inline constexpr int kMinKeyframeIntervalSec = 1;
inline constexpr int kMaxKeyframeIntervalSec = 10;

[[nodiscard]] QString streamProtocolName(StreamProtocol protocol);
[[nodiscard]] std::optional<StreamProtocol> streamProtocolFromName(const QString& name);
[[nodiscard]] QString videoEncoderChoiceName(VideoEncoderChoice encoder);
[[nodiscard]] std::optional<VideoEncoderChoice> videoEncoderChoiceFromName(const QString& name);
[[nodiscard]] QString recordingFormatName(RecordingFormat format);
[[nodiscard]] std::optional<RecordingFormat> recordingFormatFromName(const QString& name);
// File name extension of the format, without the dot.
[[nodiscard]] QString recordingExtension(RecordingFormat format);

// URL scheme expected for the protocol ("rtmp", "rtmps", "srt").
[[nodiscard]] QString streamScheme(StreamProtocol protocol);

// Host and TCP port of an RTMP or RTMPS server, for a connection test before going live
// (1935 and 443 when the address names none). Nothing for SRT (UDP) or an address
// without a host.
struct StreamServerAddress {
    QString host;
    quint16 port = 0;
    bool operator==(const StreamServerAddress&) const = default;
};
[[nodiscard]] std::optional<StreamServerAddress> streamServerAddress(const StreamSettings& settings);

// An empty server URL is valid (streaming not configured yet).
[[nodiscard]] core::Result<void> validateStreamSettings(const StreamSettings& settings);
[[nodiscard]] core::Result<void> validateRecordingSettings(const RecordingSettings& settings);
[[nodiscard]] core::Result<void> validateOutputSettings(const OutputSettings& settings);

// Each destination has an id, a name of 1–kMaxStreamNameLength characters and valid
// settings; ids are unique; at most kMaxExtraStreams.
[[nodiscard]] core::Result<void> validateStreamDestination(const StreamDestination& destination);

// Credential store account of a stream key: the main destination without a destination
// id ("stream-key/<project>"), additional ones with it ("stream-key/<project>/<id>").
[[nodiscard]] QString streamKeyAccount(const QUuid& projectId, const QUuid& destinationId = {});

// URL the stream is sent to: for RTMP(S) the key is appended as the last path segment,
// for SRT it is passed as the streamid parameter. Contains the secret: never log it.
[[nodiscard]] QString streamTargetUrl(const StreamSettings& settings, const QString& streamKey);

// Server URL safe for logs and the UI: scheme, host, port and path, without user
// information or query parameters.
[[nodiscard]] QString redactedServerUrl(const QString& serverUrl);

} // namespace fusion::application
