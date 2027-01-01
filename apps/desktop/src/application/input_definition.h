#pragma once

#include "application/audio_settings.h"
#include "core/result.h"

#include <QJsonObject>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QUuid>

#include <optional>
#include <vector>
#include <utility>

namespace fusion::application {

// Kinds of input sources. Stored by name (see inputTypeName), never by number.
enum class InputType {
    TestPattern,
    Camera,
    VideoFile,
    Image,
    AudioDevice, // microphone or audio interface (no video)
    Replay,      // instant replay: plays clips cut from the rolling program buffer
    Ndi,         // NDI source on the network (video and audio)
    IpCamera,    // network camera over RTSP (video and audio)
    Browser,     // web page (URL or local HTML file) rendered by Qt WebEngine (video)
    Text,        // ticker, news box, timer… (see text_input.h), rendered like a browser input
    Window,      // window of another application, captured also while covered (video and audio)
    Document,    // PDF: one page is the picture, chosen by the operator (video)
    Slideshow,   // pictures one after the other with transitions (video; see slideshow.h)
    Playlist,    // sound files one after the other (audio, picture from the sound; see playlist.h)
    Visualizer,  // picture of the sound of a mixer bus (video only; transparent if wanted)
    RemoteGuest, // a guest's camera and microphone from a browser (WebRTC; video and audio)
};

[[nodiscard]] QString inputTypeName(InputType type);
[[nodiscard]] std::optional<InputType> inputTypeFromName(const QString& name);

// Keys used in InputDefinition::settings.
namespace input_settings {
inline constexpr auto kDeviceId = "device_id";     // Camera, AudioDevice: stable platform device id
inline constexpr auto kDeviceName = "device_name"; // Camera, AudioDevice: display name (fallback match)
inline constexpr auto kAudioDeviceId = "audio_device_id";     // Camera: sound from this audio input (id); none when empty
inline constexpr auto kAudioDeviceName = "audio_device_name"; // Camera: display name of that audio input (fallback match)
inline constexpr auto kFilePath = "file_path";     // VideoFile, Image, Document
inline constexpr auto kLoop = "loop";              // VideoFile, Slideshow, Playlist: bool, default true
inline constexpr auto kAutoPlay = "auto_play";     // VideoFile: bool, default true; play when on air
inline constexpr auto kAutoPause = "auto_pause";   // VideoFile: bool, default true; pause and rewind off air
inline constexpr auto kPattern = "pattern";        // TestPattern: GStreamer pattern nick
inline constexpr auto kNdiName = "ndi_name";       // Ndi: source name, "MACHINE (Source)"
inline constexpr auto kUrl = "url";                // IpCamera: rtsp:// or rtsps:// URL without credentials;
                                                   // Browser: http://, https:// or file:// URL
inline constexpr auto kPicture = "picture"; // inputs with video: object, see picture_placement.h
inline constexpr auto kPictureDelay = "picture_delay_ms"; // live video sources: ms, see pictureDelayMs()
inline constexpr auto kSoundLate = "sound_late_ms"; // live sources with sound: ms, see soundLateMs()
inline constexpr auto kLayerPosition = "layer_position"; // inputs with video: see LayerPosition
inline constexpr auto kPageWidth = "page_width";   // Browser: page width in pixels, 0 = project width
inline constexpr auto kPageHeight = "page_height"; // Browser: page height in pixels, 0 = project height
inline constexpr auto kPageFps = "page_fps";       // Browser, Text: frames per second, default 30
inline constexpr auto kTransparent = "transparent"; // Browser, Visualizer: bool, clear the background (overlays), default false
inline constexpr auto kGuestToken = "guest_token";  // RemoteGuest: secret part of the guest link (guest::makeGuestToken)
inline constexpr auto kGuestQuality = "guest_quality"; // RemoteGuest: "480p", "720p" (default) or "1080p"
inline constexpr auto kAudioBus = "audio_bus";      // Visualizer: name of the AudioBus it shows, default master
inline constexpr auto kCustomCss = "custom_css";   // Browser: CSS added to the page
inline constexpr auto kPageAudio = "page_audio";   // Browser: bool, the page's sound as a mixer channel, default false
inline constexpr auto kUsername = "username";      // IpCamera: user name (password in the credential store)
inline constexpr auto kWindowApp = "window_app";     // Window: bundle id of the application
inline constexpr auto kWindowTitle = "window_title"; // Window: title when it was chosen
inline constexpr auto kWindowAudio = "window_audio"; // Window: bool, the application's sound, default true
inline constexpr auto kWindowCursor = "window_cursor"; // Window: bool, the mouse pointer in the picture, default false
inline constexpr auto kPage = "page";              // Document: page shown, from 1
inline constexpr auto kTone = "tone";              // TestPattern: bool, 1 kHz test tone, default false
inline constexpr auto kIsoRecord = "iso_record";   // Camera, VideoFile, TestPattern: bool, default false
inline constexpr auto kBufferSeconds = "buffer_seconds"; // Replay: length of the rolling buffer
inline constexpr auto kReplaySeconds = "replay_seconds"; // Replay: length of an instant replay
inline constexpr auto kReturnAfterReplay = "return_after_replay"; // Replay: bool, default true; Program goes back to the source it came from when a replay ends
inline constexpr auto kMini = "mini"; // any input: bool, shown small in the Inputs panel (done), default false
inline constexpr auto kSoundPicture = "sound_picture"; // Playlist, sound-only VideoFile: name of a SoundPicture
} // namespace input_settings

// Persistent description of an input source. Runtime state (status, frames) lives in
// the inputs module, not here.
struct InputDefinition {
    QUuid id;
    QString name;
    InputType type = InputType::TestPattern;
    QJsonObject settings;
    bool enabled = true;
    // Mixer channel; only used when the input has audio (see hasAudio).
    ChannelAudio audio;

    bool operator==(const InputDefinition&) const = default;
};

// True if the input produces audio: video files (if the file has a sound track), audio
// devices, and test patterns with the test tone on.
[[nodiscard]] bool hasAudio(const InputDefinition& input);
// Whether the input produces video: it can be switched to Preview/Program and used as a
// scene layer. Audio inputs (microphones) cannot.
[[nodiscard]] bool hasVideo(const InputDefinition& input);
// Whether the input is a clip with a transport (play, pause, seek): video files, the
// replay input, credits rolls and slideshows. Cameras, test patterns, images and audio inputs are
// always live.
[[nodiscard]] bool hasPlayback(const InputDefinition& input);
// Of those, the ones whose pipeline plays a file (paused and sought in GStreamer); a credits
// roll is moved by its page, a slideshow by its renderer.
[[nodiscard]] bool playsFile(const InputDefinition& input);

// The picture made from the sound of a playlist or a sound-only clip (a file without video).
enum class SoundPicture {
    LedBars,    // spectrum in lit segments, green to red, like an equalizer display (default)
    Bars,       // spectrum in smooth bars with falling peaks
    MirrorBars, // spectrum bars mirrored up and down from the middle
    Dots,       // spectrum in glowing dots, purple to blue, with a reflection
    Circle,     // spectrum around a circle
    NeonWaves,  // glowing curves that swing with the low, middle and high sound
    Waves,      // spectrum in colour, with trails
};
[[nodiscard]] QString soundPictureName(SoundPicture picture);
[[nodiscard]] std::optional<SoundPicture> soundPictureFromName(const QString& name);
// Every picture, in the order the menus list them.
[[nodiscard]] const std::vector<SoundPicture>& soundPictures();
// Whether the input's picture is made from its sound (a playlist, or a clip whose file is a
// sound file), and which one.
[[nodiscard]] bool showsSoundPicture(const InputDefinition& input);
[[nodiscard]] SoundPicture soundPicture(const InputDefinition& input);
// The mixer bus a visualizer shows (Master when not set or unknown).
[[nodiscard]] AudioBus visualizerBus(const InputDefinition& input);
// The picture a remote guest's camera sends (setting guest_quality): its height and the
// most bits per second the guest's browser uses for it.
struct GuestVideo {
    int height = 720;
    int maxBitrate = 2'500'000;
    bool operator==(const GuestVideo&) const = default;
};
[[nodiscard]] GuestVideo guestVideo(const InputDefinition& input);
// The values of guest_quality, lowest first.
[[nodiscard]] const QStringList& guestQualities();
// Playback options of a clip (settings with defaults).
[[nodiscard]] bool loops(const InputDefinition& input);
[[nodiscard]] bool autoPlays(const InputDefinition& input);
[[nodiscard]] bool autoPauses(const InputDefinition& input);
// Replay input: Program goes back to the source before the replay when the replay has played
// to its end (default true). False for other inputs.
[[nodiscard]] bool returnsAfterReplay(const InputDefinition& input);
// Delay of a live source's picture, and of its sound with it, so that sources that arrive
// at different times (a USB camera ahead of an IP camera) line up: live video sources only
// (cameras, IP cameras, NDI, captured windows, test patterns); 0 for the others.
inline constexpr int kMaxPictureDelayMs = 500;
[[nodiscard]] bool canDelayPicture(const InputDefinition& input);
// The setting, within 0..kMaxPictureDelayMs; 0 where it does not apply.
[[nodiscard]] int pictureDelayMs(const InputDefinition& input);
// How much later than its picture a source's sound arrives (a camera whose microphone is
// slower than its picture): its picture alone is held back by that much, so they meet
// again. Live sources with sound (cameras, IP cameras, NDI); 0 for the others.
inline constexpr int kMaxSoundLateMs = 500;
[[nodiscard]] bool canSetSoundLate(const InputDefinition& input);
// The setting, within 0..kMaxSoundLateMs; 0 where it does not apply.
[[nodiscard]] int soundLateMs(const InputDefinition& input);
// The whole hold of the picture: pictureDelayMs() + soundLateMs().
[[nodiscard]] int pictureHoldMs(const InputDefinition& input);
// How unevenly a source's sound may arrive and still be heard without breaks: the mix plays
// its sound that much later and continues it across late blocks up to that much. A browser
// input's page sound comes in blocks through the page's console messages, handled on the
// UI thread between its frames: often a block or two late, then several at once (2027-01-01,
// a YouTube video on Windows broke 11 to 28 times in 10 s with the mix's usual 25 ms).
// 0 for the others: they arrive evenly and keep the mix's short latency.
inline constexpr int kPageSoundJitterMs = 100;
[[nodiscard]] int soundJitterMs(const InputDefinition& input);
// Whether a source's sound comes over the network (NDI, an IP camera, a remote guest): its
// blocks often come a block late. With the audio engine's low latency it keeps the
// allowance of the normal one, while local sound is played sooner.
[[nodiscard]] bool soundComesOverNetwork(const InputDefinition& input);
// Whether two inputs are of the same camera (its device id, or its name where no id was
// stored). They share the camera while running (one opens it, the others follow) and so
// its timing: a delay set on one of them is set on all.
[[nodiscard]] bool sameCamera(const InputDefinition& a, const InputDefinition& b);

// Whether the input can be recorded to its own file (ISO recording): live video sources
// and clips, not images or the replay input.
[[nodiscard]] bool canRecordIso(const InputDefinition& input);
[[nodiscard]] bool recordsIso(const InputDefinition& input);

// Replay input options (settings with defaults, clamped to the limits).
inline constexpr int kDefaultReplayBufferSeconds = 60;
inline constexpr int kMinReplayBufferSeconds = 10;
inline constexpr int kMaxReplayBufferSeconds = 600;
inline constexpr int kDefaultReplaySeconds = 8;
inline constexpr int kMinReplaySeconds = 2;
inline constexpr int kMaxReplaySeconds = 60;
[[nodiscard]] int replayBufferSeconds(const InputDefinition& input);
[[nodiscard]] int replaySeconds(const InputDefinition& input);

inline constexpr int kMaxInputNameLength = 100;

[[nodiscard]] core::Result<void> validateInputDefinition(const InputDefinition& input);

// Sound-only media file (MP3, WAV, AAC/M4A, FLAC, Ogg, Opus, AIFF), by its extension. Such
// files are played by a clip input (InputType::VideoFile) with a picture made from the sound.
[[nodiscard]] bool isAudioFile(const QString& path);

// Extensions (lower case, without the dot) of the files that can be added as inputs. The
// file dialogs offer them; dropped files are told apart by them.
[[nodiscard]] const QStringList& videoFileExtensions();
[[nodiscard]] const QStringList& audioFileExtensions();
[[nodiscard]] const QStringList& imageFileExtensions();
[[nodiscard]] const QStringList& documentFileExtensions();
// A presentation (PPTX), which is converted to a PDF before it is shown.
[[nodiscard]] bool isPresentationFile(const QString& path);
// The kind of input that plays or shows the file, by its extension; none if unsupported.
[[nodiscard]] std::optional<InputType> inputTypeForFile(const QString& path);

// Document input: the page shown, from 1 (the document may have fewer pages).
[[nodiscard]] int documentPage(const InputDefinition& input);
// Text that names a page of a file in an image address (image://document/<key>), and back.
// The page is 0 if the key is not valid.
[[nodiscard]] QString documentPageKey(const QString& path, int page);
[[nodiscard]] std::pair<QString, int> documentPageFromKey(const QString& key);

// Creates a definition with a fresh id. Audio devices and sound-only files (music for a
// backsound) default to always on (AFV off); everything else follows video.
[[nodiscard]] InputDefinition makeInputDefinition(InputType type, const QString& name,
                                                  const QJsonObject& settings = {});

// Which sides of a sound card's stereo input new audio inputs take. A stereo input such as
// "In 1/2" carries two jacks: the first on the left, the second on the right.
enum class AudioInputSides {
    Stereo, // one input with both sides
    Left,   // one input: the first jack only, heard on both sides
    Right,  // one input: the second jack only, heard on both sides
    Both,   // two inputs, the first jack and the second jack (two microphones)
};
[[nodiscard]] QString audioInputSidesName(AudioInputSides sides); // stereo, left, right, both
[[nodiscard]] std::optional<AudioInputSides> audioInputSidesFromName(const QString& name);
// The new inputs of an audio device: one, or one per jack, named "Input 1 · <device>" and
// "Input 2 · <device>" when they take one side (names are made unique when added).
[[nodiscard]] std::vector<InputDefinition> makeAudioInputs(const QString& deviceId,
                                                           const QString& deviceName,
                                                           AudioInputSides sides);

// Where an input appears when it is on a Program layer (see switcher::ProgramState).
enum class LayerPosition {
    Auto, // as on Preview: where the input's picture placement puts it
    Full, // the others keep the crop only
    TopLeft,
    TopRight,
    BottomLeft,
    BottomRight,
};
[[nodiscard]] QString layerPositionName(LayerPosition position);
[[nodiscard]] std::optional<LayerPosition> layerPositionFromName(const QString& name);
[[nodiscard]] LayerPosition layerPosition(const InputDefinition& input);

// Browser input options (settings with defaults, clamped to the limits).
inline constexpr int kDefaultPageFps = 30;
inline constexpr int kMaxPageFps = 60;
inline constexpr int kMinPageSize = 16;
inline constexpr int kMaxPageWidth = 3840;
inline constexpr int kMaxPageHeight = 2160;
inline constexpr int kMaxCustomCssLength = 20000;
struct VideoFormat;
// Page size: the input's size, or the project format's where it is 0.
[[nodiscard]] QSize browserPageSize(const InputDefinition& input, const VideoFormat& format);
[[nodiscard]] int browserFps(const InputDefinition& input);
// Whether the input's frames carry per-pixel alpha (a transparent browser page), so
// scenes blend it with transparency.
[[nodiscard]] bool hasAlpha(const InputDefinition& input);
// Browser URL for logs: scheme and host only (overlay URLs often carry access tokens).
[[nodiscard]] QString browserUrlForLog(const QString& url);

// Whether a window with this title is the one chosen earlier. Titles change from meeting to
// meeting: "Meeting join | Monday" also finds "Meeting join | Tuesday" (the part before the
// first " | "). Nothing looser: another window of the same application, a chat for example,
// must never go on air by accident.
[[nodiscard]] bool matchesWindowTitle(const QString& chosen, const QString& title);

// Credential store account of an IP camera input's password.
[[nodiscard]] QString inputPasswordAccount(const QUuid& inputId);

} // namespace fusion::application
