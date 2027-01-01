#include "application/input_definition.h"

#include "application/project.h"
#include "application/playlist.h"
#include "application/slideshow.h"
#include "application/text_input.h"

#include <QFileInfo>
#include <QUrl>

#include <algorithm>

namespace fusion::application {

using core::ErrorCode;
using core::makeError;

namespace {

constexpr auto kModule = "application.input";

} // namespace

QString inputTypeName(InputType type)
{
    switch (type) {
    case InputType::TestPattern:
        return QStringLiteral("test_pattern");
    case InputType::Camera:
        return QStringLiteral("camera");
    case InputType::VideoFile:
        return QStringLiteral("video_file");
    case InputType::Image:
        return QStringLiteral("image");
    case InputType::AudioDevice:
        return QStringLiteral("audio_device");
    case InputType::Replay:
        return QStringLiteral("replay");
    case InputType::Ndi:
        return QStringLiteral("ndi");
    case InputType::IpCamera:
        return QStringLiteral("ip_camera");
    case InputType::Browser:
        return QStringLiteral("browser");
    case InputType::Text:
        return QStringLiteral("text");
    case InputType::Window:
        return QStringLiteral("window");
    case InputType::Document:
        return QStringLiteral("document");
    case InputType::Slideshow:
        return QStringLiteral("slideshow");
    case InputType::Playlist:
        return QStringLiteral("playlist");
    case InputType::Visualizer:
        return QStringLiteral("visualizer");
    case InputType::RemoteGuest:
        return QStringLiteral("remote_guest");
    }
    return QStringLiteral("test_pattern");
}

std::optional<InputType> inputTypeFromName(const QString& name)
{
    for (const InputType type :
         {InputType::TestPattern, InputType::Camera, InputType::VideoFile, InputType::Image,
          InputType::AudioDevice, InputType::Replay, InputType::Ndi, InputType::IpCamera,
          InputType::Browser, InputType::Text, InputType::Window,
          InputType::Document, InputType::Slideshow, InputType::Playlist, InputType::Visualizer,
          InputType::RemoteGuest}) {
        if (inputTypeName(type) == name) {
            return type;
        }
    }
    return std::nullopt;
}

core::Result<void> validateInputDefinition(const InputDefinition& input)
{
    if (input.id.isNull()) {
        return makeError(ErrorCode::InvalidArgument, kModule, QStringLiteral("Input id is missing."));
    }
    const QString name = input.name.trimmed();
    if (name.isEmpty()) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Input name must not be empty."),
                         QStringLiteral("Enter a name for the input."));
    }
    if (name.size() > kMaxInputNameLength) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Input name is longer than %1 characters.")
                             .arg(kMaxInputNameLength));
    }

    const auto requireString = [&](const char* key, const QString& what) -> core::Result<void> {
        if (input.settings.value(QLatin1String(key)).toString().trimmed().isEmpty()) {
            return makeError(ErrorCode::InvalidArgument, kModule,
                             QStringLiteral("Input '%1' has no %2.").arg(name, what));
        }
        return {};
    };

    if (auto audio = validateChannelAudio(input.audio); !audio) {
        return audio;
    }

    switch (input.type) {
    case InputType::TestPattern:
    case InputType::Replay:
    case InputType::Visualizer:
        return {};
    case InputType::AudioDevice:
        if (input.settings.value(QLatin1String(input_settings::kDeviceId)).toString().isEmpty() &&
            input.settings.value(QLatin1String(input_settings::kDeviceName)).toString().isEmpty()) {
            return makeError(ErrorCode::InvalidArgument, kModule,
                             QStringLiteral("Audio input '%1' has no device.").arg(name),
                             QStringLiteral("Choose a microphone or audio interface for this input."));
        }
        return {};
    case InputType::Camera:
        if (input.settings.value(QLatin1String(input_settings::kDeviceId)).toString().isEmpty() &&
            input.settings.value(QLatin1String(input_settings::kDeviceName)).toString().isEmpty()) {
            return makeError(ErrorCode::InvalidArgument, kModule,
                             QStringLiteral("Camera input '%1' has no device.").arg(name),
                             QStringLiteral("Choose a camera for this input."));
        }
        return {};
    case InputType::VideoFile:
        return requireString(input_settings::kFilePath, QStringLiteral("video file"));
    case InputType::Image:
        return requireString(input_settings::kFilePath, QStringLiteral("image file"));
    case InputType::Document:
        return requireString(input_settings::kFilePath, QStringLiteral("document"));
    case InputType::Slideshow:
        if (slideshowSlides(input).empty()) {
            return makeError(ErrorCode::InvalidArgument, kModule,
                             QStringLiteral("Slideshow '%1' has no pictures.").arg(name),
                             QStringLiteral("Add at least one picture to the slideshow."));
        }
        return {};
    case InputType::Playlist:
        if (playlistTracks(input).isEmpty()) {
            return makeError(ErrorCode::InvalidArgument, kModule,
                             QStringLiteral("Playlist '%1' has no sound files.").arg(name),
                             QStringLiteral("Add at least one sound file to the playlist."));
        }
        return {};
    case InputType::Ndi:
        return requireString(input_settings::kNdiName, QStringLiteral("NDI source"));
    case InputType::RemoteGuest:
        return requireString(input_settings::kGuestToken, QStringLiteral("guest link"));
    case InputType::IpCamera: {
        const QUrl url(input.settings.value(QLatin1String(input_settings::kUrl)).toString().trimmed());
        const QString scheme = url.scheme().toLower();
        if (!url.isValid() || url.host().isEmpty() || (scheme != QStringLiteral("rtsp") && scheme != QStringLiteral("rtsps"))) {
            return makeError(ErrorCode::InvalidArgument, kModule,
                             QStringLiteral("IP camera '%1' has no valid RTSP address.").arg(name),
                             QStringLiteral("Enter an address like rtsp://192.168.1.20:554/stream."));
        }
        if (!url.userInfo().isEmpty()) {
            // Credentials in the URL would end up in the project file and the log.
            return makeError(ErrorCode::InvalidArgument, kModule,
                             QStringLiteral("The address of IP camera '%1' contains a user name or password.").arg(name),
                             QStringLiteral("Remove them from the address and enter them in the user name and password fields."));
        }
        return {};
    }
    case InputType::Text:
        return validateTextSettings(input);
    case InputType::Window:
        if (auto app = requireString(input_settings::kWindowApp, QStringLiteral("application")); !app) {
            return app;
        }
        return requireString(input_settings::kWindowTitle, QStringLiteral("window"));
    case InputType::Browser: {
        const QUrl url(input.settings.value(QLatin1String(input_settings::kUrl)).toString().trimmed());
        const QString scheme = url.scheme().toLower();
        const bool web = (scheme == QStringLiteral("http") || scheme == QStringLiteral("https")) && !url.host().isEmpty();
        const bool file = scheme == QStringLiteral("file") && !url.path().isEmpty();
        if (!url.isValid() || (!web && !file)) {
            return makeError(ErrorCode::InvalidArgument, kModule,
                             QStringLiteral("Browser input '%1' has no valid address.").arg(name),
                             QStringLiteral("Enter an address like https://example.com/overlay, or choose a local HTML file."));
        }
        if (!url.userInfo().isEmpty()) {
            return makeError(ErrorCode::InvalidArgument, kModule,
                             QStringLiteral("The address of browser input '%1' contains a user name or password.").arg(name),
                             QStringLiteral("Remove them from the address: it is stored in the project file."));
        }
        const auto inRange = [&](const char* key, int low, int high, bool zeroAllowed) {
            const QJsonValue value = input.settings.value(QLatin1String(key));
            if (value.isUndefined()) {
                return true;
            }
            const int number = value.toInt(-1);
            return (zeroAllowed && number == 0) || (number >= low && number <= high);
        };
        if (!inRange(input_settings::kPageWidth, kMinPageSize, kMaxPageWidth, true) ||
            !inRange(input_settings::kPageHeight, kMinPageSize, kMaxPageHeight, true)) {
            return makeError(ErrorCode::InvalidArgument, kModule,
                             QStringLiteral("Browser input '%1' has an invalid page size.").arg(name),
                             QStringLiteral("Use %1–%2 × %1–%3 pixels, or 0 for the project size.")
                                 .arg(kMinPageSize).arg(kMaxPageWidth).arg(kMaxPageHeight));
        }
        if (!inRange(input_settings::kPageFps, 1, kMaxPageFps, false)) {
            return makeError(ErrorCode::InvalidArgument, kModule,
                             QStringLiteral("Browser input '%1' has an invalid frame rate.").arg(name),
                             QStringLiteral("Use 1–%1 frames per second.").arg(kMaxPageFps));
        }
        if (input.settings.value(QLatin1String(input_settings::kCustomCss)).toString().size() > kMaxCustomCssLength) {
            return makeError(ErrorCode::InvalidArgument, kModule,
                             QStringLiteral("The CSS of browser input '%1' is longer than %2 characters.")
                                 .arg(name).arg(kMaxCustomCssLength));
        }
        return {};
    }
    }
    return {};
}

QString layerPositionName(LayerPosition position)
{
    switch (position) {
    case LayerPosition::Auto: return QStringLiteral("auto");
    case LayerPosition::Full: return QStringLiteral("full");
    case LayerPosition::TopLeft: return QStringLiteral("top-left");
    case LayerPosition::TopRight: return QStringLiteral("top-right");
    case LayerPosition::BottomLeft: return QStringLiteral("bottom-left");
    case LayerPosition::BottomRight: return QStringLiteral("bottom-right");
    }
    return {};
}

std::optional<LayerPosition> layerPositionFromName(const QString& name)
{
    for (const LayerPosition position : {LayerPosition::Auto, LayerPosition::Full, LayerPosition::TopLeft,
                                         LayerPosition::TopRight, LayerPosition::BottomLeft, LayerPosition::BottomRight}) {
        if (layerPositionName(position) == name) {
            return position;
        }
    }
    return std::nullopt;
}

LayerPosition layerPosition(const InputDefinition& input)
{
    return layerPositionFromName(input.settings.value(QLatin1String(input_settings::kLayerPosition)).toString())
        .value_or(LayerPosition::Auto);
}

QSize browserPageSize(const InputDefinition& input, const VideoFormat& format)
{
    const int width = input.settings.value(QLatin1String(input_settings::kPageWidth)).toInt(0);
    const int height = input.settings.value(QLatin1String(input_settings::kPageHeight)).toInt(0);
    return {width > 0 ? std::clamp(width, kMinPageSize, kMaxPageWidth) : format.width,
            height > 0 ? std::clamp(height, kMinPageSize, kMaxPageHeight) : format.height};
}

int browserFps(const InputDefinition& input)
{
    return std::clamp(input.settings.value(QLatin1String(input_settings::kPageFps)).toInt(kDefaultPageFps),
                      1, kMaxPageFps);
}

bool hasAlpha(const InputDefinition& input)
{
    return input.type == InputType::Text ||
           ((input.type == InputType::Browser || input.type == InputType::Visualizer) &&
            input.settings.value(QLatin1String(input_settings::kTransparent)).toBool(false));
}

QString browserUrlForLog(const QString& url)
{
    const QUrl parsed(url.trimmed());
    if (parsed.scheme() == QStringLiteral("file")) {
        return QStringLiteral("file://…/") + parsed.fileName();
    }
    return parsed.scheme() + QStringLiteral("://") + parsed.host() + QStringLiteral("/…");
}

InputDefinition makeInputDefinition(InputType type, const QString& name,
                                    const QJsonObject& settings)
{
    InputDefinition input;
    input.id = QUuid::createUuid();
    input.name = name.trimmed();
    input.type = type;
    input.settings = settings;
    const bool soundOnlyFile =
        type == InputType::VideoFile &&
        isAudioFile(settings.value(QLatin1String(input_settings::kFilePath)).toString());
    // Sound without a picture of its own (a microphone, music) does not follow Program.
    input.audio.followsVideo = type != InputType::AudioDevice && type != InputType::Playlist && !soundOnlyFile;
    return input;
}

QString audioInputSidesName(AudioInputSides sides)
{
    switch (sides) {
    case AudioInputSides::Left: return QStringLiteral("left");
    case AudioInputSides::Right: return QStringLiteral("right");
    case AudioInputSides::Both: return QStringLiteral("both");
    case AudioInputSides::Stereo: break;
    }
    return QStringLiteral("stereo");
}

std::optional<AudioInputSides> audioInputSidesFromName(const QString& name)
{
    for (AudioInputSides sides : {AudioInputSides::Stereo, AudioInputSides::Left,
                                  AudioInputSides::Right, AudioInputSides::Both}) {
        if (name == audioInputSidesName(sides)) {
            return sides;
        }
    }
    return std::nullopt;
}

std::vector<InputDefinition> makeAudioInputs(const QString& deviceId, const QString& deviceName,
                                             AudioInputSides sides)
{
    const QJsonObject settings{{QLatin1String(input_settings::kDeviceId), deviceId},
                               {QLatin1String(input_settings::kDeviceName), deviceName}};
    const auto oneSide = [&](InputChannels channels, int jack) {
        InputDefinition input = makeInputDefinition(
            InputType::AudioDevice, QStringLiteral("Input %1 \u00B7 %2").arg(jack).arg(deviceName),
            settings);
        input.audio.channels = channels;
        return input;
    };
    switch (sides) {
    case AudioInputSides::Left: return {oneSide(InputChannels::Left, 1)};
    case AudioInputSides::Right: return {oneSide(InputChannels::Right, 2)};
    case AudioInputSides::Both:
        return {oneSide(InputChannels::Left, 1), oneSide(InputChannels::Right, 2)};
    case AudioInputSides::Stereo: break;
    }
    return {makeInputDefinition(InputType::AudioDevice, deviceName, settings)};
}

const QStringList& videoFileExtensions()
{
    static const QStringList extensions = QStringLiteral("mp4 mov m4v mkv avi webm mxf ts").split(u' ');
    return extensions;
}

const QStringList& audioFileExtensions()
{
    static const QStringList extensions =
        QStringLiteral("mp3 wav m4a aac flac ogg oga opus aif aiff wma").split(u' ');
    return extensions;
}

const QStringList& imageFileExtensions()
{
    static const QStringList extensions = QStringLiteral("png jpg jpeg bmp gif tif tiff webp").split(u' ');
    return extensions;
}

const QStringList& documentFileExtensions()
{
    static const QStringList extensions = QStringLiteral("pdf pptx ppt").split(u' ');
    return extensions;
}

bool isPresentationFile(const QString& path)
{
    const QString extension = QFileInfo(path).suffix().toLower();
    return extension == QStringLiteral("pptx") || extension == QStringLiteral("ppt");
}

bool isAudioFile(const QString& path)
{
    return audioFileExtensions().contains(QFileInfo(path).suffix().toLower());
}

std::optional<InputType> inputTypeForFile(const QString& path)
{
    const QString extension = QFileInfo(path).suffix().toLower();
    if (videoFileExtensions().contains(extension) || audioFileExtensions().contains(extension)) {
        return InputType::VideoFile;
    }
    if (imageFileExtensions().contains(extension)) {
        return InputType::Image;
    }
    if (documentFileExtensions().contains(extension)) {
        return InputType::Document;
    }
    return std::nullopt;
}

int documentPage(const InputDefinition& input)
{
    return std::max(1, input.settings.value(QLatin1String(input_settings::kPage)).toInt(1));
}

QString documentPageKey(const QString& path, int page)
{
    return QString::number(page) + u'/' +
           QString::fromLatin1(path.toUtf8().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

std::pair<QString, int> documentPageFromKey(const QString& key)
{
    const qsizetype slash = key.indexOf(u'/');
    const int page = key.first(std::max<qsizetype>(0, slash)).toInt();
    const QByteArray path = QByteArray::fromBase64(key.mid(slash + 1).toLatin1(), QByteArray::Base64UrlEncoding);
    if (slash < 1 || page < 1 || path.isEmpty()) {
        return {QString(), 0};
    }
    return {QString::fromUtf8(path), page};
}

bool hasAudio(const InputDefinition& input)
{
    switch (input.type) {
    case InputType::VideoFile:
    case InputType::AudioDevice:
    case InputType::Replay:
    case InputType::Ndi:
    case InputType::IpCamera:
    case InputType::Playlist:
    case InputType::RemoteGuest:
        return true;
    case InputType::TestPattern:
        return input.settings.value(QLatin1String(input_settings::kTone)).toBool(false);
    case InputType::Window:
        return input.settings.value(QLatin1String(input_settings::kWindowAudio)).toBool(true);
    case InputType::Camera:
        // A capture device or camera with a microphone: its sound comes from the paired
        // audio input.
        return !input.settings.value(QLatin1String(input_settings::kAudioDeviceId)).toString().isEmpty() ||
               !input.settings.value(QLatin1String(input_settings::kAudioDeviceName)).toString().isEmpty();
    case InputType::Browser:
        return input.settings.value(QLatin1String(input_settings::kPageAudio)).toBool(false);
    case InputType::Image:
    case InputType::Text:
    case InputType::Document:
    case InputType::Slideshow:
    case InputType::Visualizer: // shows a bus's sound: its own would come back into the mix
        return false;
    }
    return false;
}

bool hasVideo(const InputDefinition& input)
{
    return input.type != InputType::AudioDevice;
}

bool playsFile(const InputDefinition& input)
{
    return input.type == InputType::VideoFile || input.type == InputType::Replay || input.type == InputType::Playlist;
}

QString soundPictureName(SoundPicture picture)
{
    switch (picture) {
    case SoundPicture::LedBars: return QStringLiteral("led_bars");
    case SoundPicture::Bars: return QStringLiteral("bars");
    case SoundPicture::MirrorBars: return QStringLiteral("mirror_bars");
    case SoundPicture::Dots: return QStringLiteral("dots");
    case SoundPicture::Circle: return QStringLiteral("circle");
    case SoundPicture::NeonWaves: return QStringLiteral("neon_waves");
    case SoundPicture::Waves: return QStringLiteral("waves");
    }
    return QStringLiteral("led_bars");
}

std::optional<SoundPicture> soundPictureFromName(const QString& name)
{
    for (const SoundPicture picture : soundPictures()) {
        if (soundPictureName(picture) == name) {
            return picture;
        }
    }
    return std::nullopt;
}

const std::vector<SoundPicture>& soundPictures()
{
    static const std::vector<SoundPicture> all{SoundPicture::LedBars, SoundPicture::Bars,      SoundPicture::MirrorBars,
                                               SoundPicture::Dots,    SoundPicture::Circle,    SoundPicture::NeonWaves,
                                               SoundPicture::Waves};
    return all;
}

bool showsSoundPicture(const InputDefinition& input)
{
    return input.type == InputType::Playlist || input.type == InputType::Visualizer ||
           (input.type == InputType::VideoFile &&
            isAudioFile(input.settings.value(QLatin1String(input_settings::kFilePath)).toString()));
}

SoundPicture soundPicture(const InputDefinition& input)
{
    return soundPictureFromName(input.settings.value(QLatin1String(input_settings::kSoundPicture)).toString())
        .value_or(SoundPicture::LedBars);
}

AudioBus visualizerBus(const InputDefinition& input)
{
    return audioBusFromName(input.settings.value(QLatin1String(input_settings::kAudioBus)).toString())
        .value_or(AudioBus::Master);
}

GuestVideo guestVideo(const InputDefinition& input)
{
    const QString quality = input.settings.value(QLatin1String(input_settings::kGuestQuality)).toString();
    if (quality == QLatin1String("480p")) {
        return {480, 1'200'000};
    }
    if (quality == QLatin1String("1080p")) {
        return {1080, 4'500'000};
    }
    return {};
}

const QStringList& guestQualities()
{
    static const QStringList qualities{QStringLiteral("480p"), QStringLiteral("720p"), QStringLiteral("1080p")};
    return qualities;
}

bool hasPlayback(const InputDefinition& input)
{
    return playsFile(input) || isCredits(input) || input.type == InputType::Slideshow;
}

bool loops(const InputDefinition& input)
{
    return (input.type == InputType::VideoFile || input.type == InputType::Slideshow ||
            input.type == InputType::Playlist) &&
           input.settings.value(QLatin1String(input_settings::kLoop)).toBool(true);
}

bool autoPlays(const InputDefinition& input)
{
    return hasPlayback(input) &&
           input.settings.value(QLatin1String(input_settings::kAutoPlay)).toBool(true);
}

bool autoPauses(const InputDefinition& input)
{
    return hasPlayback(input) &&
           input.settings.value(QLatin1String(input_settings::kAutoPause)).toBool(true);
}

bool returnsAfterReplay(const InputDefinition& input)
{
    return input.type == InputType::Replay &&
           input.settings.value(QLatin1String(input_settings::kReturnAfterReplay)).toBool(true);
}

bool canDelayPicture(const InputDefinition& input)
{
    return input.type == InputType::Camera || input.type == InputType::IpCamera || input.type == InputType::Ndi ||
           input.type == InputType::Window || input.type == InputType::TestPattern;
}

int pictureDelayMs(const InputDefinition& input)
{
    if (!canDelayPicture(input)) {
        return 0;
    }
    return std::clamp(input.settings.value(QLatin1String(input_settings::kPictureDelay)).toInt(0), 0,
                      kMaxPictureDelayMs);
}

bool canSetSoundLate(const InputDefinition& input)
{
    return input.type == InputType::Camera || input.type == InputType::IpCamera || input.type == InputType::Ndi;
}

int soundLateMs(const InputDefinition& input)
{
    if (!canSetSoundLate(input)) {
        return 0;
    }
    return std::clamp(input.settings.value(QLatin1String(input_settings::kSoundLate)).toInt(0), 0, kMaxSoundLateMs);
}

int pictureHoldMs(const InputDefinition& input)
{
    return pictureDelayMs(input) + soundLateMs(input);
}

int soundJitterMs(const InputDefinition& input)
{
    return input.type == InputType::Browser && hasAudio(input) ? kPageSoundJitterMs : 0;
}

bool soundComesOverNetwork(const InputDefinition& input)
{
    return hasAudio(input) && (input.type == InputType::Ndi || input.type == InputType::IpCamera ||
                               input.type == InputType::RemoteGuest);
}

bool sameCamera(const InputDefinition& a, const InputDefinition& b)
{
    if (a.type != InputType::Camera || b.type != InputType::Camera) {
        return false;
    }
    const auto value = [](const InputDefinition& input, const char* key) {
        return input.settings.value(QLatin1String(key)).toString();
    };
    const QString idA = value(a, input_settings::kDeviceId);
    const QString idB = value(b, input_settings::kDeviceId);
    if (!idA.isEmpty() || !idB.isEmpty()) {
        return idA == idB;
    }
    const QString nameA = value(a, input_settings::kDeviceName);
    return !nameA.isEmpty() && nameA == value(b, input_settings::kDeviceName);
}

bool canRecordIso(const InputDefinition& input)
{
    return input.type == InputType::Camera || input.type == InputType::VideoFile ||
           input.type == InputType::TestPattern || input.type == InputType::Ndi ||
           input.type == InputType::IpCamera || input.type == InputType::Window ||
           input.type == InputType::RemoteGuest;
}

bool recordsIso(const InputDefinition& input)
{
    return canRecordIso(input) && input.enabled &&
           input.settings.value(QLatin1String(input_settings::kIsoRecord)).toBool(false);
}

int replayBufferSeconds(const InputDefinition& input)
{
    return std::clamp(input.settings.value(QLatin1String(input_settings::kBufferSeconds))
                          .toInt(kDefaultReplayBufferSeconds),
                      kMinReplayBufferSeconds, kMaxReplayBufferSeconds);
}

int replaySeconds(const InputDefinition& input)
{
    return std::clamp(input.settings.value(QLatin1String(input_settings::kReplaySeconds))
                          .toInt(kDefaultReplaySeconds),
                      kMinReplaySeconds, kMaxReplaySeconds);
}

bool matchesWindowTitle(const QString& chosen, const QString& title)
{
    if (chosen == title) {
        return !chosen.isEmpty();
    }
    const QString separator = QStringLiteral(" | ");
    const qsizetype end = chosen.indexOf(separator);
    return end > 0 && title.startsWith(chosen.first(end) + separator);
}

QString inputPasswordAccount(const QUuid& inputId)
{
    return QStringLiteral("camera-password/") + inputId.toString(QUuid::WithoutBraces);
}

} // namespace fusion::application
