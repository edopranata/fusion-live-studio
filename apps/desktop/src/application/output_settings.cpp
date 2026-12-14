#include "application/output_settings.h"

#include <QUrl>
#include <QUrlQuery>

#include <array>
#include <utility>

namespace fusion::application {

namespace {

constexpr auto kModule = "application.output";

core::Error invalid(const QString& description, const QString& suggestion)
{
    return core::makeError(core::ErrorCode::InvalidArgument, kModule, description, suggestion);
}

template <typename Enum, std::size_t N>
std::optional<Enum> fromName(const std::array<Enum, N>& values, QString (*nameOf)(Enum),
                             const QString& name)
{
    for (const Enum value : values) {
        if (nameOf(value) == name) {
            return value;
        }
    }
    return std::nullopt;
}

core::Result<void> validateBitrates(int videoKbps, int audioKbps)
{
    if (videoKbps < kMinVideoBitrateKbps || videoKbps > kMaxVideoBitrateKbps) {
        return invalid(QStringLiteral("Video bitrate %1 kbps is outside %2–%3 kbps.")
                           .arg(videoKbps)
                           .arg(kMinVideoBitrateKbps)
                           .arg(kMaxVideoBitrateKbps),
                       QStringLiteral("Choose a video bitrate between %1 and %2 kbps.")
                           .arg(kMinVideoBitrateKbps)
                           .arg(kMaxVideoBitrateKbps));
    }
    if (audioKbps < kMinAudioBitrateKbps || audioKbps > kMaxAudioBitrateKbps) {
        return invalid(QStringLiteral("Audio bitrate %1 kbps is outside %2–%3 kbps.")
                           .arg(audioKbps)
                           .arg(kMinAudioBitrateKbps)
                           .arg(kMaxAudioBitrateKbps),
                       QStringLiteral("Choose an audio bitrate between %1 and %2 kbps.")
                           .arg(kMinAudioBitrateKbps)
                           .arg(kMaxAudioBitrateKbps));
    }
    return {};
}

} // namespace

QString streamProtocolName(StreamProtocol protocol)
{
    switch (protocol) {
    case StreamProtocol::Rtmp:
        return QStringLiteral("rtmp");
    case StreamProtocol::Rtmps:
        return QStringLiteral("rtmps");
    case StreamProtocol::Srt:
        return QStringLiteral("srt");
    }
    return {};
}

std::optional<StreamProtocol> streamProtocolFromName(const QString& name)
{
    return fromName(std::array{StreamProtocol::Rtmp, StreamProtocol::Rtmps, StreamProtocol::Srt},
                    &streamProtocolName, name);
}

QString videoEncoderChoiceName(VideoEncoderChoice encoder)
{
    switch (encoder) {
    case VideoEncoderChoice::Auto:
        return QStringLiteral("auto");
    case VideoEncoderChoice::Hardware:
        return QStringLiteral("hardware");
    case VideoEncoderChoice::Software:
        return QStringLiteral("x264");
    }
    return {};
}

std::optional<VideoEncoderChoice> videoEncoderChoiceFromName(const QString& name)
{
    return fromName(std::array{VideoEncoderChoice::Auto, VideoEncoderChoice::Hardware,
                               VideoEncoderChoice::Software},
                    &videoEncoderChoiceName, name);
}

QString recordingFormatName(RecordingFormat format)
{
    switch (format) {
    case RecordingFormat::Mkv:
        return QStringLiteral("mkv");
    case RecordingFormat::Mp4:
        return QStringLiteral("mp4");
    }
    return {};
}

std::optional<RecordingFormat> recordingFormatFromName(const QString& name)
{
    return fromName(std::array{RecordingFormat::Mkv, RecordingFormat::Mp4}, &recordingFormatName,
                    name);
}

QString recordingExtension(RecordingFormat format)
{
    return recordingFormatName(format);
}

QString streamScheme(StreamProtocol protocol)
{
    return streamProtocolName(protocol);
}

std::optional<StreamServerAddress> streamServerAddress(const StreamSettings& settings)
{
    if (settings.protocol == StreamProtocol::Srt) {
        return std::nullopt;
    }
    const QUrl url(settings.serverUrl.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty()) {
        return std::nullopt;
    }
    const int defaultPort = settings.protocol == StreamProtocol::Rtmps ? 443 : 1935;
    return StreamServerAddress{url.host(), static_cast<quint16>(url.port(defaultPort))};
}

core::Result<void> validateStreamSettings(const StreamSettings& settings)
{
    const QString server = settings.serverUrl.trimmed();
    if (!server.isEmpty()) {
        const QUrl url(server, QUrl::StrictMode);
        if (!url.isValid() || url.host().isEmpty()) {
            return invalid(QStringLiteral("The stream server URL is not a valid URL."),
                           QStringLiteral("Enter the server URL given by the streaming service, "
                                          "for example rtmp://live.example.com/app."));
        }
        if (url.scheme().toLower() != streamScheme(settings.protocol)) {
            return invalid(QStringLiteral("The stream server URL does not start with %1://.")
                               .arg(streamScheme(settings.protocol)),
                           QStringLiteral("Choose the protocol that matches the server URL."));
        }
        if (settings.protocol == StreamProtocol::Srt && url.port() <= 0) {
            return invalid(QStringLiteral("The SRT server URL has no port."),
                           QStringLiteral("Enter the URL as srt://host:port."));
        }
    }
    if (auto bitrates = validateBitrates(settings.videoBitrateKbps, settings.audioBitrateKbps);
        !bitrates) {
        return bitrates;
    }
    if (settings.keyframeIntervalSec < kMinKeyframeIntervalSec ||
        settings.keyframeIntervalSec > kMaxKeyframeIntervalSec) {
        return invalid(QStringLiteral("Keyframe interval %1 s is outside %2–%3 s.")
                           .arg(settings.keyframeIntervalSec)
                           .arg(kMinKeyframeIntervalSec)
                           .arg(kMaxKeyframeIntervalSec),
                       QStringLiteral("Most services expect a keyframe every 2 seconds."));
    }
    return {};
}

core::Result<void> validateRecordingSettings(const RecordingSettings& settings)
{
    return validateBitrates(settings.videoBitrateKbps, settings.audioBitrateKbps);
}

core::Result<void> validateStreamDestination(const StreamDestination& destination)
{
    if (destination.id.isNull()) {
        return invalid(QStringLiteral("A stream destination has no id."), {});
    }
    const QString name = destination.name.trimmed();
    if (name.isEmpty() || name.size() > kMaxStreamNameLength) {
        return invalid(QStringLiteral("A stream destination needs a name of 1 to %1 characters.")
                           .arg(kMaxStreamNameLength),
                       QStringLiteral("Enter a name such as \"Facebook\"."));
    }
    if (auto settings = validateStreamSettings(destination.settings); !settings) {
        return invalid(QStringLiteral("Stream destination '%1': %2").arg(name, settings.error().description),
                       settings.error().recoverySuggestion);
    }
    return {};
}

core::Result<void> validateOutputSettings(const OutputSettings& settings)
{
    if (auto stream = validateStreamSettings(settings.stream); !stream) {
        return stream;
    }
    if (settings.extraStreams.size() > static_cast<std::size_t>(kMaxExtraStreams)) {
        return invalid(QStringLiteral("At most %1 additional stream destinations are supported.")
                           .arg(kMaxExtraStreams),
                       QStringLiteral("Remove a destination first."));
    }
    for (std::size_t i = 0; i < settings.extraStreams.size(); ++i) {
        const StreamDestination& destination = settings.extraStreams[i];
        if (auto valid = validateStreamDestination(destination); !valid) {
            return valid;
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (settings.extraStreams[j].id == destination.id) {
                return invalid(QStringLiteral("Two stream destinations have the same id."), {});
            }
        }
    }
    return validateRecordingSettings(settings.recording);
}

QString streamKeyAccount(const QUuid& projectId, const QUuid& destinationId)
{
    QString account = QStringLiteral("stream-key/") + projectId.toString(QUuid::WithoutBraces);
    if (!destinationId.isNull()) {
        account += QLatin1Char('/') + destinationId.toString(QUuid::WithoutBraces);
    }
    return account;
}

QString streamTargetUrl(const StreamSettings& settings, const QString& streamKey)
{
    QString server = settings.serverUrl.trimmed();
    const QString key = streamKey.trimmed();
    if (key.isEmpty()) {
        return server;
    }
    if (settings.protocol == StreamProtocol::Srt) {
        QUrl url(server);
        QUrlQuery query(url);
        query.removeAllQueryItems(QStringLiteral("streamid"));
        // QUrlQuery encodes the value (including '&' and '=') when the URL is built.
        query.addQueryItem(QStringLiteral("streamid"), key);
        url.setQuery(query);
        return url.toString(QUrl::FullyEncoded);
    }
    while (server.endsWith(QLatin1Char('/'))) {
        server.chop(1);
    }
    return server + QLatin1Char('/') + key;
}

QString redactedServerUrl(const QString& serverUrl)
{
    const QUrl url(serverUrl.trimmed());
    if (!url.isValid() || url.host().isEmpty()) {
        return QStringLiteral("(invalid URL)");
    }
    return url.adjusted(QUrl::RemoveUserInfo | QUrl::RemoveQuery | QUrl::RemoveFragment)
        .toString();
}

} // namespace fusion::application
