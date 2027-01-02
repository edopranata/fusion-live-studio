# CLAUDE.md — Instructions for AI-assisted development

Fusion Live Studio is a C++20 / Qt 6 / QML desktop live production application.
The master specification is [writing-block.md](writing-block.md) ("Master Technical Blueprint").
Its section 11 (AI Assistant Development Rules) is mandatory.

## Before any task

1. Read `docs/PROJECT_OVERVIEW.md`, `docs/ARCHITECTURE.md`, `docs/FEATURES.md`,
   `docs/DEVELOPMENT_ROADMAP.md` and `docs/PROGRESS_PLAN.md`.
2. Identify the current milestone in `docs/PROGRESS_PLAN.md`. Do not implement features
   from later milestones.
3. Inspect the existing code in the affected modules before changing it.

## Repository

| Path | Contents |
|---|---|
| `apps/desktop` | The desktop application (C++ project: everything in "Layout" below; paths there are relative to it) |
| `website` | Project website (Vue 3 + Vite) |
| `docs` | Documentation of the whole project; desktop paths in it are relative to `apps/desktop` |
| `apps/android` | *Fusion Live Camera*, the Android app (Kotlin, Compose): a phone films for a show as a remote guest of the desktop (WebRTC). See `docs/ANDROID.md` |
| `.github/workflows` | `desktop.yml` (CI of apps/desktop), `android.yml` (CI of apps/android), `release.yml` (tags `desktop-v*`), `pages.yml` (website) |

Each application has its own folder under `apps/`, its own workflow and tag prefix
(`desktop-v*`, `android-v*`). Android: `./gradlew assembleDebug testDebugUnitTest lintDebug`
in `apps/android` (JDK of Android Studio, `ANDROID_HOME`); the app's changelog is
`apps/android/CHANGELOG.md`.

## Build and test

Run in `apps/desktop`:

```bash
cmake --preset debug          # configure (Ninja, build/debug)
cmake --build --preset debug  # build
ctest --preset debug          # unit tests + desktop smoke test
```

App binary (macOS): `apps/desktop/build/debug/app/FusionLiveStudio.app/Contents/MacOS/FusionLiveStudio`.
`--screenshot <file.png> [project.flsproj]` renders the main window offscreen and exits;
use it with `QT_QPA_PLATFORM=offscreen` to check UI changes without a display;
`--screenshot-open settings[:page]` or `add-input` opens that dialog first;
`--screenshot-size 1366x768` sets the window's size (small screens).
Note: running the app writes to the real user settings and logs
(`~/Library/Preferences/FusionLiveStudio`, `~/Library/Application Support/FusionLiveStudio`).

## Layout (of `apps/desktop`)

| Path | Contents |
|---|---|
| `src/core` | Error/Result types, logging, application settings, resource use, health log line, `ShutdownWatchdog`, pre-flight rules (`evaluatePreflight`: facts in, check items out; gathered by `ui::PreflightModel`), countdown to the show (`countdown.h`; shown by `ui::ClockModel`), folder sizes and clean-up (`folder_usage.h`; cache and logs, `ui::StorageModel`), `LagStats` ("Timing of …" log lines; measured by `media::sampleLag`), `describeBuild` (first log line: version, build number, commit; the commit comes from `cmake/build_info.cmake` at every build) |
| `src/storage` | SQLite access (Qt SQL), migrations |
| `src/application` | Project and input definitions (slideshow: `slideshow.h`; audio playlist: `playlist.h`, `PlaylistCursor`), repository, serializer, ProjectManager, `ProjectRecovery` (autosave: recovery copies of unsaved changes, offered after a crash) |
| `src/inputs` | Runtime input abstraction (`InputSource`), `InputManager` |
| `src/switcher` | `Switcher` (Preview/Program, cut, auto), `ProgramOutput` abstraction, fps monitoring |
| `src/scenes` | `SceneSource` abstraction, `SceneManager` (runs scenes on Preview/Program/transition) |
| `src/audio` | `AudioEngine` abstraction, `MixState` (gains, AFV, solo, buses, routing), `AudioMixer`, channel DSP (`channel_dsp`: gate, EQ, compressor, pan, limiter), `StreamMixer` (sound blocks of several streams of one source, e.g. a page's frames), `DriftCompensator` (follows an IP camera's sound clock by resampling), `AacRtpTimestamps` (evens out AAC RTP timestamps before the depayloader), `LoudnessMeter` (EBU R128 LUFS of the master) |
| `src/playback` | `PlaybackDirector`: clips (video files) auto play on air, pause and rewind off air |
| `src/output` | `OutputSink` (one encoder pipeline: stream, recording or replay buffer), `Remuxer`, `TimestampMapper` |
| `src/streaming` | `StreamingManager`: stream destinations (main + up to 4, keys via `core::SecretStore`), combined status; `StreamConnection` (one destination: reconnection, statistics); `NdiOutput` (program as an NDI source) |
| `src/recording` | `RecordingManager`: file naming, disk-space checks, ISO files per input, MP4 copies |
| `src/replay` | `ReplayManager`: rolling program buffer (segments on disk), IN/OUT, replay clips, speed |
| `src/ptz` | `PtzAdapter` (one per protocol), `PtzManager`: PTZ cameras of the project, passwords from `core::SecretStore`, selection follows Preview |
| `integrations/ptz` | ONVIF: `OnvifPtzAdapter` (SOAP over HTTP, WS-Security digest), `OnvifDiscovery` (WS-Discovery), `onvif_soap` helpers |
| `integrations/browser` | Optional (Qt WebEngine): `WebPageRenderer` renders a browser input's page, or a text input's template (`text_page.html`), in a hidden window; implements `media::PageRenderer`. With `page_audio`, `page_sound.js` captures the page's sound inside the page (the page stays muted; an AudioWorklet, served at `fusion-sound://page/tap.js`, a scheme exempt from CSP, and a Worker where the site allows one, else the main thread) and sends it to `PageSoundServer` (a minimal WebSocket server on 127.0.0.1 with a random token, its own thread), or as console messages (UI thread) where the site's CSP refuses the socket. Never log page addresses in full (`application::browserUrlForLog`) |
| `integrations/document` | Optional (Qt PDF): `DocumentRenderer` draws the page of a document input on the documents' thread; implements `media::PageRenderer`. `DocumentThumbnailProvider`: small pictures for the page bar. `PresentationConverter`: PPTX to PDF by `WebSlideProgram` (pptx-renderer in `third_party/`, in a hidden web page) or PowerPoint (application setting `slide_converter`); do not start PowerPoint from tests or scripts (`FUSION_TEST_PPTX`) without asking the user |
| `integrations/slideshow` | `SlideshowRenderer` (implements `media::PageRenderer`) shows a slideshow input's pictures with transitions on the slideshows' thread; transport through `textCommand`/`textSeek`/`pageCommand`. `slide_pictures` (scaling, transitions), `SlideThumbnailProvider` (`image://slide/`: a picture placed as on air, for the dialog's preview and list). Settings and timeline in `application/slideshow.h` |
| `integrations/power` | `DisplaySleepInhibitor`: no screensaver or display sleep while the app runs (IOKit / Win32 / D-Bus); `keepFullSpeedInBackground`: no power throttling (EcoQoS) on Windows |
| `integrations/capture` | Window capture input (implements `media::WindowCaptureSystem`): macOS `ScreenCaptureKit`; Windows `WindowsCapture` (Windows Graphics Capture through GStreamer's `d3d11screencapturesrc`, sound through `wasapi2src` process loopback; its tests capture a window of the test process). `keepAboveApplications` (output window above other apps; macOS and Windows). Do not call the macOS ones from tests or scripts: macOS asks the user for screen recording |
| `src/midi` | MIDI controller: `parseMessages` (bytes to note/control messages), `MidiMapper` (mappings to `MidiCommand`, learn), `MidiController` (port of this machine, opened again when it comes back; messages from the MIDI thread through a `Bridge`). Mappings and port in the application settings (`midi`), not in projects. Commands are carried out in `app/main.cpp` |
| `integrations/virtualcam` | Windows 11 only. Virtual camera "Fusion Live Studio": `fusion_vcam.dll`, a Media Foundation media source (COM, `source/`) that Windows' camera service (Frame Server, its own account and process) loads; plain Win32, static C++ runtime, no Qt or GStreamer. `vcam_shared` (shared memory, NV12 scaling) is used by both sides; `media::VirtualCamera` (`integrations/gstreamer/virtual_camera`) registers the camera for the session and writes Program into the memory while an application shows it. The installer registers the DLL (regsvr32, admin); for a dev build register `build/debug/fusion_vcam.dll` once, only with the user's consent (UAC prompt). Its tests load the DLL into the test process without registering it |
| `integrations/midi` | `makeSystemMidiInput`: CoreMIDI (macOS), winmm (Windows), none elsewhere. Tests make their own CoreMIDI virtual source |
| `src/guest` | Remote guests: `GuestServer` (HTTPS, Qt `QSslServer`, only while a remote guest input runs; guest page `guest_page.html`, offers by POST, non-trickle; the return feed on the offer's payload types, `guest_offer`), `GuestEndpoint` (implemented by `GstInputSource`), links (`guest_token`, never logged in full), self-signed certificate (OpenSSL, optional), the link as a QR code (`guest_link_qr`, Nayuki's qrcodegen in `third_party/qrcodegen`; QML type `QrCode`). The media are received in `integrations/gstreamer/webrtc_guest` (`webrtcbin`, optional: `FUSION_HAS_WEBRTC`). Tests run on the loopback address only (`setBindAddress`); never open a guest link on the user's network from tests |
| `integrations/keychain` | `KeychainSecretStore` (QtKeychain): stream keys in the OS credential store |
| `integrations/gstreamer` | GStreamer runtime (inside the macOS package it uses the bundled plugins, scanner, GIO TLS module and CA certificates), pipelines per input type, frame conversion, `DeviceMonitor` (cameras, audio in/out), `SampleHub` (multi-consumer; one for video, one for audio), `GstProgramOutput` and `GstSceneSource` (compositors), `ProgramLayers` (layers 1–8 over Program), `GstAudioEngine` (audiomixer), `GstOutputSink` (encoders, muxers, RTMP/SRT/file/segment sinks, NDI), `GstRemuxer`, `gst_ndi` (NDI runtime check; NDI inputs, discovery and output use the gst-plugin-ndi elements), `sound_picture` (element `fusionsoundpicture`, a GstAudioVisualizer registered by the app: the picture of a playlist's, sound-only clip's or visualizer input's sound, `application::SoundPicture`, BGRx or transparent BGRA; drawn by `SoundPictureDrawer` with QPainter; the visualizer input takes its bus from the audio hub) |
| `app` | Executable, view models (`viewmodels/`), QML (`qml/`), `HealthLogger` (health line every 30 s), `IconProvider` (Lucide icons from `resources/icons/lucide`, any colour; `Icon.qml`), `SingleInstance` (one application per user and data folder: a second start hands its project over and ends; not for `--screenshot` and the endurance test) |
| `database/migrations` | Numbered SQL migrations, embedded as Qt resources |
| `tests/unit` | GoogleTest suites, mirroring `src/` |
| `scripts/packaging` | Installers and releases (`docs/RELEASING.md`: work branches + pull requests, SemVer tags `desktop-v*` → `.github/workflows/release.yml`, notes by `release_notes.py`): `macos/package.sh` (release build, macdeployqt, GStreamer plugins, `bundle_dylibs.py`, ad hoc signature, DMG in `dist/`). See `docs/PACKAGING.md`; the package contains GPL parts (x264, FFmpeg), compatible with the project's GPL-3.0-or-later |
| `../../website` | Project website (Vue 3 + Vite, English and Indonesian in `src/i18n.js`), GitHub Pages via `.github/workflows/pages.yml` (public repository only). `npm install`, `npm run dev`; the repository URL comes from `VITE_REPO_URL` (set by the workflow), never write an account name into the site. Screenshots: from a demo project with neutral names, never from the user's projects |
| `scripts/endurance` | Endurance test: `prepare.sh`, `run.sh` (encoder measurement, then hours of the release build offscreen, driven by `app/endurance_driver.cpp` under `FUSION_ENDURANCE`), `report.sh`, `sync.py`. Needs ffmpeg (test tool only) |

Other directories under `src/`, `integrations/`, `ai/` are placeholders for later milestones.

Tests: `fusion_unit_tests` (no GStreamer) and `fusion_integration_tests` (real pipelines;
camera test needs `FUSION_TEST_CAMERA=1`; NDI loopback needs the NDI runtime and `FUSION_TEST_NDI=1`, as it announces a source on the network; the IP camera loopback needs gst-rtsp-server (optional, else skipped); 1080p60 performance measurements need
`FUSION_PERF=1`). Compositors blend in NV12 (`kCompositeFormat`): leaving a pixel format
open makes GStreamer convert every frame. Inputs publish audio as F32 stereo to the audio
hub; the audio engine publishes each bus there under `application::audioBusHubId()` (the master under `GstAudioEngine::masterBusId()`, the same id).
Monitoring is on by default: running the app with a project plays its audio on the
user's speakers/headphones. The program output publishes frames to the video hub under
`GstProgramOutput::programId()`; encoders take program video and master audio from the hubs. Before running the app with a project, set
`audio_monitor.enabled` to false in the (backed-up) settings.json, and restore it after.
Run the app only with a copy of a user project that has a new project id (update
`projects.id` and every `project_id`): with the original id the app reads the user's
stream key, and macOS asks for keychain access on the user's screen.
To leave the user's settings and logs alone, run with `CFFIXED_USER_HOME` and `HOME` set to a
scratch folder (macOS) that has its own settings.json; the user's app may be running.
Web pages: check the real graphics path with `QT_QPA_PLATFORM=minimal QT_QUICK_BACKEND=rhi
QSG_RHI_BACKEND=metal` on the integration tests (ctest `browser_metal_tests` and `text_metal_tests`), not on the app.
Do not combine the offscreen platform with `QSG_RHI_BACKEND=metal` for the app: it crashes,
and macOS shows the user a crash report.
The offscreen platform renders video as black;
use the native platform to check video visually.

## Rules that are easy to miss

- Layering: `core` ← `storage` ← `application` ← `inputs`, `switcher` ← `scenes`, `audio`, `playback` ← `integrations/gstreamer` ← `app`;
  `application` ← `output` ← `streaming`, `recording` ← `integrations/gstreamer`, `app`;
  `output`, `inputs` ← `replay` ← `app`; `application` ← `ptz` ← `integrations/ptz` ← `app`; `core` ← `midi` ← `integrations/midi` ← `app`; `core` ← `guest` ← `integrations/gstreamer`, `app`. Lower layers never include
  higher ones. QML talks only to view models; no SQL, file or GStreamer access from QML.
- Errors: return `core::Result<T>` with a `core::Error` (code, module, description, severity,
  recovery suggestion). Never ignore an error silently; log with the module's category
  (`lcCore`, `lcStorage`, `lcApplication`, `lcUi`).
- Never log stream keys or credentials. Stream keys live only in `core::SecretStore`
  (OS keychain); pass `OutputConfig::displayTarget` (redacted) to logs, never `target`. The log handler redacts common patterns
  (`core::logging::redactSecrets`), but do not rely on it: do not log secrets at all.
- Schema changes: add a new file `database/migrations/NNNN_name.sql`, register it in
  `src/storage/migrations.cpp` and in `src/storage/CMakeLists.txt`. Never edit an
  applied migration. Update `docs/DATABASE_SCHEMA.md`.
- GStreamer: never change pipeline state on the UI thread; post to the pipeline
  `SerialExecutor`. Callbacks from streaming threads go through the source's `Bridge`
  (mutex-guarded owner pointer) and are delivered with queued invocations.
- New QML files: add to `FUSION_QML_FILES` in `apps/desktop/app/CMakeLists.txt`.
- Naming: files snake_case, classes PascalCase, functions/variables camelCase,
  constants kPascalCase, members `m_` prefix, namespaces `fusion::<module>`.
- Each change: build, run `ctest`, update `docs/CHANGELOG.md` and `docs/PROGRESS_PLAN.md`.
  A feature is done only when it builds, tests pass and acceptance criteria are met;
  mark hardware-dependent work as "needs hardware validation".
- Platform-specific code: everything used only on one OS (variables, functions, constants,
  includes, lambdas) goes inside the same platform check as its use (`#ifdef _WIN32`,
  `#ifdef __APPLE__`, `#ifdef __linux__`), or into a platform file (`.mm`, `_win.cpp`); in the
  other branch, mark parameters with `Q_UNUSED`. The macOS CI job builds with
  `FUSION_WARNINGS_AS_ERRORS=ON` (clang `-Werror`): code that is unused on macOS stops the
  build there, though MSVC and GCC accept it (PR #62: `g_exitCode`, used only on Windows).
  Work done on one computer is built on the other platforms only by CI: before asking to
  merge, all three CI jobs must have built it.
- Before adding a dependency, document purpose, license and platform support in
  `docs/TECH_STACK.md`, and list it in `THIRD_PARTY.md` (the project is to become open source).
