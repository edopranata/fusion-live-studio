# Architecture

This document describes the architecture **as implemented**, plus the planned layers from
the master specification. Planned parts are marked *(planned)*.

Paths in this document are relative to the desktop application, `apps/desktop/` in the
repository (`src/core` is `apps/desktop/src/core`, `app` is `apps/desktop/app`).

## Layers

```text
app                   PRESENTATION   QML views, view models (fusion::ui)
src/application       APPLICATION    ProjectManager, project + input definitions, transition
                                     settings, serializer (planned: Scene, Recording,
                                     Streaming, Automation managers)
src/inputs            APPLICATION    InputSource abstraction, InputManager (runtime inputs)
src/switcher          APPLICATION    Switcher (Preview/Program, cut, auto), ProgramOutput
                                     abstraction, frame-rate monitoring
src/scenes            APPLICATION    SceneSource abstraction, SceneManager (runs the scenes
                                     in use)
src/audio             APPLICATION    AudioEngine abstraction, MixState (AFV, solo), AudioMixer
src/playback          APPLICATION    PlaybackDirector (clip auto play / auto pause on air)
src/output            APPLICATION    OutputSink abstraction (one encoder pipeline), Remuxer
                                     abstraction, TimestampMapper
src/streaming         APPLICATION    StreamingManager, StreamConnection (destinations, keys, reconnection, stats)
src/recording         APPLICATION    RecordingManager (file naming, disk space, ISO files,
                                     MP4 copies)
src/replay            APPLICATION    ReplayManager (rolling program buffer, IN/OUT, clips)
src/storage           STORAGE        SQLite via Qt SQL, schema migrations
src/core              CORE           Result/Error, logging, application settings,
                                     SecretStore, ResourceMonitor
                                     (planned: event system, device registry)
src/video, …          ENGINE         (planned) video/render/composite/encode
integrations/gstreamer INTEGRATION  GStreamer pipelines, frame conversion, device monitors,
                                     sample hubs, program output and scene compositors,
                                     audio engine, output (encoder) pipelines, remuxer
integrations/keychain INTEGRATION    SecretStore on the OS credential store (QtKeychain)
src/ptz               APPLICATION    PtzAdapter abstraction (one per protocol), PtzManager
integrations/ptz      INTEGRATION    ONVIF adapter (SOAP over HTTP), WS-Discovery
src/midi              APPLICATION    MIDI messages, mappings to actions, learn mode (MidiController)
integrations/midi     INTEGRATION    MIDI input ports: CoreMIDI (macOS), winmm (Windows)
src/guest             APPLICATION    Remote guests: HTTPS guest server (page, offers), links, certificate
integrations/…        INTEGRATION    NDI (in gstreamer, M7d)
```

Dependency direction: `core ← storage ← application ← inputs, switcher ← scenes, audio, playback ← integrations/gstreamer ← app`;
`application ← output ← streaming, recording ← integrations/gstreamer, app`;
`output, inputs ← replay ← app`;
`application ← ptz ← integrations/ptz ← app`;
`core ← integrations/keychain ← app`.
`playback` depends on `inputs` and `switcher`.
`audio` depends on `switcher` (AFV follows Program) and `application`, not on `inputs`
or `scenes`.
`inputs` and `switcher` both depend only on `application` and `core`, not on each other;
`scenes` depends on both (a scene source is an `InputSource`, and the `SceneManager`
follows the `Switcher`).
The inputs module defines `InputSourceFactory` and the switcher module defines
`ProgramOutput`; the GStreamer integration implements both and the application wires
them in `main.cpp` (dependency inversion), so `InputManager` and `Switcher` are tested
with fakes and the media backend can be replaced. A lower layer never
includes a higher one. Each layer is a static library (`fusion_core`, `fusion_storage`,
`fusion_application`) so it can be tested on its own.

### Presentation rules

- QML contains layout and presentation only. It calls `Q_INVOKABLE` methods and reads
  properties on view models; it never accesses SQL, files or (later) GStreamer.
- View models (`app/viewmodels`) adapt application services to QML. They are
  registered with `QML_ELEMENT` / `QML_UNCREATABLE` and passed to `Main.qml` as required
  initial properties, so dependencies stay explicit (no context-property globals).
- The dark theme lives in the `Theme` singleton. Controls use the Qt Quick Controls
  *Basic* style, which allows full colour customization.

## Implemented components (Milestone 1)

| Component | File(s) | Responsibility |
|---|---|---|
| `core::Error`, `core::Result<T>` | `src/core/error.h`, `result.h` | Structured errors (code, module, description, severity, recovery) and value-or-error returns |
| Logging | `src/core/logging.*` | Qt message handler writing to console and a rotating log file (`<AppData>/logs`, last 20 kept); redacts secrets; categories `fusion.core/storage/application/ui` |
| `core::AppSettings` | `src/core/app_settings.*` | Application settings (recent projects, last folder, default video format) as JSON in `<AppConfig>/settings.json`, written atomically |
| `storage::Database` | `src/storage/database.*` | RAII SQLite connection, transactions, foreign keys on |
| Migrations | `src/storage/migrations.*`, `database/migrations/*.sql` | Versioned schema upgrades, each in a transaction; refuses files from newer versions |
| Project model | `src/application/project.*` | `Project`, `ProjectSettings`, `VideoFormat`, rational `FrameRate`, validation |
| Repository | `src/application/project_repository.*` | Maps `Project` to the `projects` table |
| Serializer | `src/application/project_serializer.*` | Portable JSON configuration export/import |
| `ProjectManager` | `src/application/project_manager.*` | Create / open / save / save as / close, dirty tracking, signals |
| `ProjectViewModel` | `app/viewmodels/project_view_model.*` | QML-facing project API, recent projects, error reporting |

## Video input engine (Milestone 2)

| Component | File(s) | Responsibility |
|---|---|---|
| `InputDefinition` | `src/application/input_definition.*` | Persistent input description (type, name, JSON settings, enabled); part of `Project` |
| `InputSource` | `src/inputs/input_source.*` | Runtime source: status (stopped/starting/running/disconnected/error), last frame, fan-out to `QVideoSink`s |
| `InputManager` | `src/inputs/input_manager.*` | Reconciles running sources with the project's inputs (create/start, stop/destroy, recreate on settings change) |
| `GstInputSource` | `integrations/gstreamer/gst_input_source.*` | Pipeline per type: test pattern, camera, video file (playbin, loop), image (imagefreeze) |
| Frame converter | `integrations/gstreamer/gst_frame_converter.*` | appsink sample → `QVideoFrame` (NV12/I420/BGRA/…, stride-aware, colorimetry) |
| `DeviceMonitor` | `integrations/gstreamer/device_monitor.*` | Device discovery and hot-plug via `GstDeviceMonitor` |
| `InputListModel` | `app/viewmodels/input_list_model.*` | QML model, tile sink registry, tally roles |

### Video path

```text
source ─▶ (capsfilter) ─▶ videoconvert ─▶ capsfilter{NV12,I420,BGRA,…} ─▶ appsink
                                                     │ streaming thread: copy into QVideoFrame
                                                     ▼
                              Bridge (newest frame only) ──queued──▶ InputSource (UI thread)
                                                                        │ implicitly shared
                                                       QVideoSink(s): tiles, Preview monitor
```

- One CPU copy per frame (appsink buffer → `QVideoFrame`), done on the streaming thread.
  Fan-out to several views shares the same frame. Qt renders YUV formats on the GPU.
- Back-pressure: appsink keeps at most 2 buffers and drops; the bridge keeps only the
  newest undelivered frame, so a busy UI drops frames instead of building latency.
- Camera capture caps are chosen explicitly (project size, then 1080p, 720p; project
  rate, then lower common rates) because devices may list portrait modes first.

### Pipeline threading

All state changes (PLAYING, NULL) and seeks run on one `core::SerialExecutor`
("fusion-pipelines"), owned by `GstInputSourceFactory`. It is serial because GStreamer's own
`gst_element_call_async` uses a thread pool, which could reorder a start and a following
stop. Bus messages are taken with a sync handler on the streaming thread and forwarded to
the UI thread; no GLib main loop is required. Each pipeline run has its own `Bridge`; on
teardown the bridge's owner is cleared under its mutex, so late callbacks are dropped.
At exit `InputManager::shutdown()` stops all pipelines synchronously.

### Errors and hot-plug

- Missing file, missing GStreamer element or a pipeline error → status `error` with the
  message; the user can Reconnect.
- Camera not present at start or unplugged → status `disconnected`; when the device
  monitor reports it again, the source restarts by itself.
- Video files loop by default (setting `loop`); otherwise the source stops at the end.
- Audio from video files is decoded and discarded in sync until the audio engine (M5).

## Live switcher (Milestone 3)

| Component | File(s) | Responsibility |
|---|---|---|
| `TransitionSettings` | `src/application/transition_settings.*` | AUTO transition type (cut/fade) and duration (100–10000 ms); part of `Project` |
| `Switcher` | `src/switcher/switcher.*` | Preview and Program state, `cut()`, `autoTransition()`, swap after switching, starts/stops the output with the project |
| `ProgramState`, `transitionProgress` | `src/switcher/program_state.*` | What Program shows: program input, or a transition (from, to, start time, duration) |
| `ProgramOutput` | `src/switcher/program_output.*` | Abstract program renderer: status, sinks, measured vs. target frame rate, health |
| `FrameRateMeter` | `src/switcher/frame_rate_meter.*` | Frame rate from a frame counter; health threshold 90 % of target |
| `SampleHub` | `integrations/gstreamer/sample_hub.*` | Raw input samples to the program pipeline (streaming threads), last sample per input |
| `GstProgramOutput` | `integrations/gstreamer/gst_program_output.*` | Compositor pipeline that renders Program at the project format |
| `SwitcherViewModel` | `app/viewmodels/switcher_view_model.*` | CUT/AUTO, transition settings, Preview/Program monitors, output status and fps |

### Program pipeline

```text
videotestsrc black (live) ─ capsfilter (W×H@fps) ────────────────┐ zorder 0, alpha 1
appsrc slot 0 ─ videoconvert ─ videoscale (letterbox) ─ caps W×H ─┤ zorder 1
appsrc slot 1 ─ videoconvert ─ videoscale (letterbox) ─ caps W×H ─┤ zorder 2
                         compositor ─ caps W×H@fps ─ videoconvert ─ appsink → Program monitor
```

- The live black source makes the compositor produce frames at the project rate whether
  or not an input is on Program. The compositor is created with `force-live`
  (GStreamer ≥ 1.22): without it, a failed latency query at startup can leave it in
  non-live mode, where it waits for data on the empty program slots and renders nothing.
- Watchdog: when a running output renders no frame for 3 seconds, `ProgramOutput`
  logs a warning and calls `recover()`, which rebuilds the pipeline.
- Input appsinks publish every sample to the `SampleHub` on their streaming thread; the
  hub forwards it to the program output, which pushes it into the slot the input is
  routed to (shared memory, new metadata). The UI thread is not involved.
- Only the program input (during a transition: both inputs) is routed to a slot, so idle
  inputs cost no compositing work.
- A fade is described by start time and duration (`ProgramState`). In the compositor's
  `samples-selected` callback, before each output frame is blended, the output computes
  the progress and sets pad alpha. The new input sits on the upper slot with alpha `p`,
  or the old input on the upper slot with alpha `1 − p`, which gives a true dissolve.
- Each slot assignment bumps a generation number written into the buffer offset; a slot
  is visible only when the compositor holds a buffer of the current generation. After a
  cut, the previous program input stays visible until the new input's first buffer has
  arrived, so a switch shows neither a stale frame of another input nor a black gap
  (`SwitchNeverShowsStaleInput`, `CutHasNoBlackGap`).
- The output counts frames at its appsink. `ProgramOutput` turns the count into a
  frame rate once per second, and logs a warning (and marks the output unhealthy) after
  two consecutive seconds below 90 % of the target rate.

## Scenes and compositing (Milestone 4)

| Component | File(s) | Responsibility |
|---|---|---|
| `SceneDefinition`, `SceneItem`, `ChromaKey`, layout presets | `src/application/scene_definition.*` | Scene with ordered layers (bottom → top); geometry in canvas fractions, crop in source fractions; validation |
| `ProjectManager` scene operations | `src/application/project_manager.*` | add, update, duplicate, move, remove; removing an input removes its layers |
| `SceneSource`, `SceneSourceFactory` | `src/scenes/scene_source.h` | Runtime scene: an `InputSource` whose definition can change while it runs |
| `SceneManager` | `src/scenes/scene_manager.*` | Runs a source for each scene on Preview, on Program or in a running transition; forwards edits; recreates sources on format change |
| `GstSceneSource`, `GstSceneSourceFactory` | `integrations/gstreamer/gst_scene_source.*` | Compositor pipeline per running scene |
| `AppSettingsModel` | `app/viewmodels/app_settings_model.*` | Application page of the Settings window: window at start, open the last project, interface size, output folder |
| `ClockModel` | `app/viewmodels/clock_model.*` | Clock of the header and the countdown to the start of the show (`HeaderClock.qml`) |
| `SnapshotModel` | `app/viewmodels/snapshot_model.*` | Snapshot of Program as PNG beside the recordings (button on the Program monitor) |
| `StorageModel` | `app/viewmodels/storage_model.*` | Cache and Logs dialog: sizes, clearing the cache (converted presentations, fonts), deleting old logs |
| `SceneListModel` | `app/viewmodels/scene_list_model.*` | Scenes panel: list, tally, add/rename/duplicate/move/remove, Preview, Cut |
| `SceneEditorModel` | `app/viewmodels/scene_editor_model.*` | Layers of the scene on Preview (top first) and all layer properties |

A scene is a switcher source like an input (vMix model): it is put on Preview, edited
there, and switched to Program with CUT or AUTO. Scene and input ids share one id space
(`ProjectManager` rejects a scene id used by an input), so `Switcher`, `ProgramState`
and `GstProgramOutput` treat both the same way.

### Scene pipeline

```text
videotestsrc black (live) ─ capsfilter (W×H@fps) ─────────────┐ zorder 0
appsrc (layer 1) ─ videoconvert ─ videocrop [─ alpha] ────────┤ zorder 1   pad: xpos, ypos,
appsrc (layer n) ─ videoconvert ─ videocrop [─ alpha] ────────┤ zorder n   width, height, alpha
          compositor ─ caps W×H@fps ─ videoconvert ─ appsink ─┬─ SampleHub (scene id) → Program
                                                              └─ QVideoSink → Preview monitor
```

- Only scenes in use run (`SceneManager`); an idle scene costs nothing. A scene starts
  when it is selected and shows its layers at once from the hub's last samples.
- The `SampleHub` has several consumers: the program output and each running scene. A
  running scene publishes its composite under the scene id, so Program takes a scene
  exactly like an input (including fades and the no-stale-frame rule).
- Live edits: position, size, opacity, visibility (pad properties), crop (`videocrop`,
  converted to pixels from the source size) and chroma key (`alpha`, methods green/blue/
  custom, similarity = angle, smoothness = noise level) are set on the running pipeline.
  Adding, removing or reordering layers, and switching a chroma key on or off, rebuild
  it (`isStructuralChange`).
- Pixel format: compositors (program and scenes) blend in NV12 (`kCompositeFormat`), the
  format test patterns are generated in, decoders usually deliver and the Qt appsinks
  accept first, so a frame is normally never converted. Layers with alpha (texts,
  transparent pages, chroma-keyed layers) are not compositor branches; they are drawn onto
  the finished frames (see the browser input section, `OverlayPicture`).
  Measured before this rule (compositor format left open, it picked AYUV and every
  frame was converted back on one thread): 1080p60 PiP scene on Program 20 fps at
  4.6 cores; after: 60 fps at 1.1 cores (`PerformanceTest`, see TESTING_STRATEGY).
  `videoconvert` elements use 4 threads for the conversions that remain.
- A layer keeps its aspect ratio inside its box (compositor pad `sizing-policy`).
- When the same scene is on Preview and Program, one pipeline feeds both monitors, so an
  edit on Preview is also on air. This matches the vMix model; editing a copy is done
  with "Duplicate".
- `Switcher::swapTo` changes Preview and Program before emitting either signal, so the
  `SceneManager` never sees a moment in which a scene that stays in use is in neither
  place (it would restart the scene).

## Audio engine (Milestone 5)

| Component | File(s) | Responsibility |
|---|---|---|
| `ChannelAudio`, `MasterAudio` | `src/application/audio_settings.*` | Fader, trim, mute, AFV per input; master fader and mute; dB helpers; validation |
| `ProjectManager::updateInputAudio`, `updateMasterAudio` | `src/application/project_manager.*` | Mixer changes mark the project dirty and emit `audioChanged()` (not `inputsChanged()`, so a fader never restarts an input) |
| `MixState`, `afvFactor`, `masterFactor`, `monitorFactor`, `onAirInputs` | `src/audio/mix_state.*` | What the engine mixes, described like `ProgramState`: gains, on-air inputs and a running AFV fade by its timing |
| `AudioEngine` | `src/audio/audio_engine.*` | Abstract engine: start at a rate, set state and monitor, levels |
| `AudioMixer` | `src/audio/audio_mixer.*` | Builds the `MixState` from the project, the switcher and the operator's solo and monitor choices; starts/stops the engine with the project |
| `GstAudioEngine` | `integrations/gstreamer/gst_audio_engine.*` | GStreamer audiomixer pipeline (master and monitor) |
| `DeviceMonitor` (kinds camera, audio input, audio output) | `integrations/gstreamer/device_monitor.*` | Device discovery and hot-plug for cameras, microphones and monitor outputs |
| `AudioMixerModel` | `app/viewmodels/audio_mixer_model.*` | Channel strips, master, monitor; polls meters at 20 Hz |

Channels exist for inputs with audio (`application::hasAudio`): video files, audio
inputs and test patterns with the test tone on. Audio inputs (microphones) have no video
(`hasVideo`): the switcher refuses them and scenes cannot show them; they are always on
by default (AFV off), while video sources follow video.

Audio-follows-video: a channel with AFV is heard while its input is on Program, directly
or as a visible layer (opacity > 0) of the Program scene. During AUTO the `MixState`
carries the fade (from/to input sets, start, duration) and the engine computes the
factor per 10 ms block, so the audio fade follows the video fade without the UI thread.
CUT switches audio at once.

Solo is pre-fader listen on the monitor only: with any channel soloed the monitor hears
just the soloed channels at their trim; the master (what will be streamed) never
changes. The monitor otherwise hears the master mix after the master fader.

### Audio path

```text
input pipeline ─ audioconvert ─ audioresample ─ F32 stereo ─ appsink ─ audio SampleHub
                                                                          │ (input id)
audiotestsrc silence (live) ───────────────────────────────────────┐      ▼
appsrc (channel) ─ audioconvert ─ audioresample ─ caps (rate) ─ level ─┬─ master audiomixer
                                                                        │   ─ caps ─ volume
                                                                        │   ─ level ─ appsink
                                                                        │   → audio SampleHub
                                                                        │     (masterBusId)
                                                                        └─ queue ─ monitor
                               audiomixer ─ volume ─ audioconvert ─ audioresample ─ sink
```

- Inputs publish interleaved F32 stereo at their native rate to a second `SampleHub`
  (owned by `GstInputSourceFactory` next to the video hub); the engine resamples to the
  project rate. Video files decode audio in sync with video (synced appsink); live
  sources (microphone, test tone) are not synced.
- The engine stamps each block with the pipeline running time on arrival and keeps
  blocks of a channel continuous while they stay within 30 ms of that time (no clicks
  from arrival jitter). Video is stamped on arrival too, so both paths share one time
  base. Measured input-to-master latency: 1–9 ms (`InputAudioReachesMasterWithLowLatency`).
- A channel whose sound stops coming for more than 30 ms (`kStallThreshold`: a failing
  NDI source, a remote guest's muted microphone) is filled with silence up to the
  present on every output block (`onMixTick`, a probe on the master's silence source),
  and its sound continues the silence when it comes back. Without it the mixers
  (`ignore-inactive-pads`: a pad that delivered once is waited for) waited their whole
  latency (40 ms) for it on every block, and the master left the mixer ~50 ms late.
  The log notes "Audio of input … stopped coming" once per stop.
- Gains are the mixer pads' `volume`, set for every output block in the master
  mixer's `samples-selected` callback from the shared `MixState` (mutex-protected,
  updated by `setState` without rebuilding). Channel set, sample rate and monitor
  on/off or device changes rebuild the pipeline (a short gap in the audio).
- `level` elements post every 50 ms; the bus sync handler stores the values on the
  streaming thread, so meters never wait for the UI. Channel meters are measured before
  the pad volume and reported post-fader, pre-AFV (an off-air channel still shows its
  level). Meters fall back to silence after 300 ms without a report.
- The master mix is published to the audio hub under `GstAudioEngine::masterBusId()`;
  Milestone 6 encoders take audio from there.
- A failing monitor device does not stop the master: the engine rebuilds without the
  monitor and reports "Monitor output unavailable".
- audiomixer pad volume is limited to 10 (+20 dB), so trim + fader above +20 dB is
  clipped to +20 dB.

## Clip playback (Milestone 5b)

| Component | File(s) | Responsibility |
|---|---|---|
| `hasPlayback`, `loops`, `autoPlays`, `autoPauses` | `src/application/input_definition.*` | Which inputs are clips (video files) and their options (`loop`, `auto_play`, `auto_pause` in the input settings JSON, default true) |
| `onAirInputs` | `src/application/project.*` | Inputs seen and heard when a source is on Program (shared by AFV and auto play) |
| `InputSource` transport | `src/inputs/input_source.*` | `play`, `pause`, `seek`, `rewind`, `PlaybackState` (playing, ended, position, duration), `playbackChanged`; `updateDefinition` applies options without a restart |
| `PlaybackDirector` | `src/playback/playback_director.*` | Plays clips that go on air, pauses and rewinds clips that go off air. An opened project (`ProjectManager::projectOpened`) starts with new sources and an empty Program, so every clip is stopped |
| `GstInputSource` (video file) | `integrations/gstreamer/gst_input_source.*` | Starts in PAUSED; preroll frames are published like frames; play/pause/seek on the pipeline executor; position queried at 5 Hz while playing |
| `PlaybackControlModel`, `clip_controls` | `app/viewmodels/` | Transport of the clip on Preview; shared clip actions |

Decisions chosen with the user (2026-12-11, decision D10): auto play on by default,
pause and rewind when off air, controls under Preview and on tiles, scene layers follow
the same rule. "On air" includes both sides of an AUTO transition, so the incoming clip
starts with the fade and the outgoing clip stops when the fade ends. A clip that is not
on air stays where the operator left it, so Play under Preview rehearses it; going on
air does not restart it. A paused clip's last frame stays in the sample hub, so Program
and scenes keep showing it.

## Streaming and recording (Milestone 6)

| Component | File(s) | Responsibility |
|---|---|---|
| `OutputSettings` | `src/application/output_settings.*` | Stream profile (protocol, server URL, bitrates, encoder, keyframe interval) and recording profile (format, folder, bitrates, encoder); validation; target URL with the key; redacted URL for logs |
| `SecretStore` | `src/core/secret_store.*`, `integrations/keychain/` | Stream keys in the OS credential store (`KeychainSecretStore`, QtKeychain); `MemorySecretStore` for tests and builds without QtKeychain |
| `OutputSink` | `src/output/output_sink.*` | One encoder pipeline: start, stop (finishes the file or connection), stats (bytes, frames, dropped frames, encoder) |
| `TimestampMapper` | `src/output/timestamp_mapper.*` | Maps program/master timestamps into the encoder pipeline's running time |
| `StreamConnection` | `src/streaming/stream_connection.*` | One stream destination (M7f): Offline → Connecting → Live; Reconnecting with 2, 4, 8, 16, 30 s delays after a loss; Error if the first connection fails; bitrate per second |
| `StreamingManager` | `src/streaming/streaming_manager.*` | Coordinates the destinations (main + up to 4 additional, one `StreamConnection` and encoder pipeline each): start/stop all or one, keys per destination, combined status (live while any is live; sums of bitrate, dropped frames, reconnects) |
| `RecordingManager` | `src/recording/recording_manager.*` | File name from project name and time (never overwrites), 1 GB free to start, stops below 256 MB free |
| `GstOutputSink` | `integrations/gstreamer/gst_output_sink.*` | The GStreamer encoder pipeline (below) |
| `ResourceMonitor` | `src/core/resource_monitor.*` | Process CPU (% of one core) and resident memory every 2 s |
| `OutputViewModel`, `OutputSettingsPage.qml`, `OutputButton.qml` | `app/` | STREAM / REC buttons with time and size, statistics and CPU/RAM in the status bar (CPU as a share of all cores, "8% of 14 cores"; the health log line keeps % of one core), Outputs page of the Settings window |

### Output path

```text
GstProgramOutput appsink ──publish(programId)──► video SampleHub ──► GstOutputSink (stream)
GstAudioEngine master appsink ──publish(masterBusId)──► audio SampleHub ──► GstOutputSink (recording)

appsrc (video) ─ queue ─ videoconvert ─ videoscale ─ caps ─ H.264 encoder ─ h264parse ─ queue ─┐
appsrc (audio) ─ convert ─ resample ─ caps ─┐                                                    ├ mux ─ sink
audiotestsrc (silence, live) ────────────── audiomixer ─ convert ─ AAC ─ aacparse ─ queue ─────┘
```

FLV → `rtmp2sink` (RTMP, RTMPS), MPEG-TS → `srtsink` (SRT, key as `streamid`),
Matroska / MP4 → `filesink`. Each output has its own pipeline and encoder (decision
D11), so the stream and the recording can use different bitrates and one failing does
not affect the other. The program and master samples are pushed from the producers'
streaming threads; their timestamps are mapped into the encoder's running time
(anchored at the first arrival, source spacing kept, re-anchored after a drift of more
than 100 ms, never backwards). The silent live source keeps the audio track continuous
while the audio engine rebuilds. Stopping sends end-of-stream through the pipeline so
MP4 gets its index and Matroska its cues; the application finishes a recording before
it quits. A probe on the mixer output ends the audio at the stop time, because
GStreamer 1.24's audiomixer with `force-live` never forwards end-of-stream. Video frames are dropped (and counted) when about one second is queued, for
example on a slow network.

Encoders: `Auto` uses the first available hardware H.264 encoder (`vtenc_h264_hw`,
`nvh264enc`, `qsvh264enc`, `amfh264enc`, `vah264enc`, `vaapih264enc`, `mfh264enc`), else
x264; `Hardware` fails if there is none; `Software` uses x264 (`tune=zerolatency`,
`speed-preset=veryfast`). AAC: `avenc_aac` (gst-libav), else `fdkaacenc`, `voaacenc`.
Measured A/V alignment of recordings: audio and video tracks start and end within
30 ms of each other (`OutputSinkTest.RecordsPlayable*`).

Stream keys: stored per project under the account `stream-key/<project id>` in the OS
credential store; the dialog can replace or remove the key but never shows it. The target
URL with the key exists only in the encoder configuration; logs and error messages use
the redacted server URL, and GStreamer error texts have the target URL replaced before
they are logged or shown. The log handler additionally redacts RTMP keys and
`streamid=` / `passphrase=` parameters.

## Instant replay, ISO recording, MP4 copies (Milestone 7a)

| Component | Location | Role |
|---|---|---|
| `ReplayManager` | `src/replay/replay_manager.*` | Rolling program buffer, IN/OUT marks, instant replay, cut clips, speed |
| `Remuxer` | `src/output/remuxer.h` | Abstraction: new container without encoding again |
| `GstRemuxer` | `integrations/gstreamer/gst_remuxer.*` | filesrc ─ parsebin ─ queue ─ parser ─ matroskamux / mp4mux ─ filesink |
| `ReplayViewModel`, `ReplayPanel.qml` | `app` | Replay panel (buffer, IN/OUT, REPLAY LAST n s, speed, clips, Preview/Take) |

**Replay.** The project gets a replay input (`InputType::Replay`, one per project, added
from *Add Input › Instant Replay*). While it exists and is enabled, `ReplayManager` runs
an `OutputSink` with `Container::SegmentedTs`: the program video and master audio are
encoded (hardware H.264, keyframe every second, recording bitrate) into 2-second MPEG-TS
files by `splitmuxsink`, which deletes the oldest so the buffer holds the replay input's
buffer length (10–600 s, default 60). `splitmuxsink` reports each new file with the
running time of its first frame; `OutputSink::runningTimeNs()` gives "now" in the same
time base, so IN and OUT are running times. The muxer is not reset between files, so
consecutive segments are parts of one stream and can be joined byte by byte.

Cutting (IN/OUT, or *REPLAY LAST n s*, n = 2–60, default 8): one second after OUT (so
the encoder has written it) the segments that overlap the range are joined and remuxed
into one Matroska clip in the work folder, and the range in the clip is computed from
the first segment's start. The clip is loaded into the replay input
(`InputSource::loadReplay`): the input plays the range with a GStreamer seek
(start, stop, rate), so slow motion (75/50/25 %) is the pipeline's playback rate, and
its audio is not published below normal speed. The replay input is a clip
(`hasPlayback`), so it waits paused on the IN frame and plays when it goes on air
(`PlaybackDirector`), like any clip; *Take* puts it on Preview and runs AUTO.

Storage: the buffer and clips live in `<cache>/replay/<process id>/`, emptied when the
buffer starts, when the project closes and at exit; at most 20 clips are kept.

**ISO recording.** `OutputConfig` has source ids: null means program video / master
audio, otherwise an input's samples from the hubs (inputs publish there already). When
recording starts, every input with the `iso_record` option (cameras, clips, test patterns)
gets its own `OutputSink` and file "`<recording> - <input>.mkv`" with the recording
settings; inputs without audio get the silent track. An ISO failure is reported and
does not stop the program recording; the recording is finished when every file is.

**MP4 copies.** With *MP4 copy* on (Matroska only), each finished file is remuxed to MP4
next to it on the remux thread; the MKV is kept.

## Fullscreen output and multiview (Milestone 7b)

| Component | Location | Role |
|---|---|---|
| `DisplayOutputModel` | `app/viewmodels/display_output_model.*` | Connected displays, chosen display, content (program / multiview), multiview layout; persisted in `AppSettings` (`display_output`); closes when its display is removed |
| `OutputWindow.qml` | `app/qml/components` | Second top-level window: fullscreen on the chosen `QScreen`, or a normal window; Esc closes |
| `MultiviewView.qml`, `MultiviewTile.qml` | `app/qml/components` | Preview, Program and input tiles with label, tally border, audio meter and status; layouts Standard and Grid |

The output window shows the same frames as the main window: `SwitcherViewModel` keeps a
list of extra Preview and Program `QVideoSink`s (`addPreviewSink`, `addProgramSink`) and
moves the Preview sinks with the Preview source; input tiles attach through
`InputListModel::attachSink`, which already took several sinks per input. No pipeline is
added: the frames already arrive on the UI thread, and the content is only loaded while
the window is open. Audio meters read `AudioMixerModel::peakOf()` on
`channelLevelsChanged` (Program: the master meter). Nothing opens at start; the choice
of content and layout is remembered.

`power::DisplaySleepInhibitor` (`integrations/power`) keeps the display awake while the
application runs (macOS IOKit assertion, Windows `SetThreadExecutionState`, Linux D-Bus
screensaver inhibit). `DisplayOutputModel` switches it with the `keep_display_awake`
machine setting (on by default). Closing the main window closes the output window and
quits the application.

## Audio routing and channel processing (Milestone 7c)

| Component | Location | Role |
|---|---|---|
| `AudioBus`, `BusAudio`, routing and filter settings | `src/application/audio_settings.*` | Buses Master, Bus A, Bus B (fader, mute, limiter); per channel pan, delay (0–500 ms), routes and the gate, 3-band EQ and compressor settings, with validation and stable names/hub ids |
| `ChannelProcessor`, `Limiter`, `Biquad` | `src/audio/channel_dsp.*` | Custom DSP on interleaved F32 stereo: noise gate → EQ (low shelf 120 Hz, peak 1 kHz, high shelf 8 kHz, ±15 dB) → compressor → balance pan; bus limiter at −1 dBFS |
| `MixState` (bus gains, routes, limiters, monitor bus) | `src/audio/mix_state.*` | `busFactor` (0 when a channel is not routed to the bus) and `monitorFactor` for the chosen monitor bus |
| `GstAudioEngine` | `integrations/gstreamer/gst_audio_engine.*` | One audiomixer per bus; each channel is teed to every bus; processing and limiter run as pad probes |
| `AudioMixerModel`, `AudioMixerPanel.qml`, `ChannelFxDialog.qml` | `app` | Pan, routing buttons (MS/A/B), FX dialog, Bus A/B strips, limiter toggles, "Hear" (monitor bus) |

Each bus is published to the audio hub under `application::audioBusHubId(bus)`; the
master keeps the old `masterBusId()`. The stream and the recording each choose a bus
(`StreamSettings::audioBus`, `RecordingSettings::audioBus`; Output Settings). ISO files
and the replay buffer keep the master. The monitor hears one bus (machine setting
`audio_monitor.source`) or the solo channels; it is taken before the bus limiter.
Channel processing runs on the audio streaming thread; settings are read from the shared
state per block, so a change in the FX dialog does not rebuild the pipeline. Channel
delay shifts the channel's timestamps (lip-sync correction for a camera ahead of its
audio).

## Design decisions

**D1: A project file is a single SQLite database (`*.flsproj`).**
The specification requires SQLite for project metadata and JSON for portable
configuration. One self-contained file per project makes backup, copy and "Save As"
trivial and gives transactional writes. JSON is used for export (and later import) of
the configuration, not as the primary store.

**D2: The open project is held in memory; the file is written on save.**
This matches desktop document semantics (dirty flag, unsaved-changes prompt) and keeps
the database out of the hot path of live production. New files (create, save-as) are
written to a temporary file next to the target and moved into place with an atomic rename,
so an existing project is never left half-written. Saving an existing file updates it
inside one SQLite transaction.

**D3: Migrations are embedded SQL files.**
Numbered `.sql` files in `database/migrations/` are compiled into the binary as Qt
resources. `schema_migrations` records applied versions. A file is only migrated if it
already has `schema_migrations`, so foreign SQLite files are never modified.

**D4: Application settings are JSON, not SQLite or QSettings.**
Settings are small and human-inspectable; JSON follows the specification's
"Configuration: JSON" choice and works the same on all platforms.

**D6: Video into QML via appsink + `QVideoSink` (Qt Multimedia).**
Homebrew GStreamer has no `qml6glsink`, and that sink requires Qt Quick on OpenGL, which
is deprecated on macOS. appsink + `QVideoSink` works with every Qt RHI backend (Metal,
D3D, Vulkan, OpenGL) and on every platform. Cost: one CPU copy per frame.

**D7: Program output is rendered by a GStreamer compositor, not by the UI.**
The program signal is what Milestone 6 streams and records, so it must exist outside the
UI and keep its frame rate when the UI is busy. The GStreamer `compositor` (gst-plugins-
base) does scaling, format conversion and alpha blending, and its layers are the basis
for scenes in Milestone 4. It blends on the CPU; a GPU path (e.g. `glvideomixer` or
platform compositors) can replace it behind `ProgramOutput` if measurements require.

**D8: A scene is a switcher source with its own compositor pipeline.**
Chosen with the user (2026-12-11) over "Program is always a scene" (OBS model): scenes
sit next to inputs and can go to Preview/Program, CUT and FADE (vMix model), and the
Milestone 3 switcher stays unchanged. Each running scene composites in its own
pipeline and publishes the result like an input. Cost: a scene on Program is composited
twice (scene, then program output). Measured at 1080p60 the second pass is small
(1-layer scene on Program 70 % of one core vs. 66 % for an input), so it is kept. Nested scenes and rotation are
later work.

**D9: Audio is mixed by a GStreamer audiomixer driven by a described `MixState`.**
Chosen with the user (2026-12-11): sources are video-file audio, audio inputs and the
test tone; each channel has an AFV switch; there is one master bus; monitoring is
optional, on by default to the system default output (first off; changed at the
user's request after the native check). Like the program output (D7), the master mix exists
outside the UI for streaming and recording. The UI never touches audio buffers: it
publishes a `MixState`, and gains (including AFV fades) are evaluated per block on the
mixer thread. More buses, filters and per-channel delay are later work (M7 "advanced
audio routing").

**D10: Clips wait paused; going on air plays them (vMix AutoPlay).**
A clip that played from the moment it was opened would be halfway through when cut to
Program, and would decode for nothing. Clips therefore open paused and a separate
`PlaybackDirector` (not the switcher, which knows nothing about clips) starts and stops
them from the on-air set. Options are per clip in the input settings, so no migration
was needed.

**D11: Stream keys in the OS keychain; MKV by default; one encoder per output; hardware
encoding with x264 fallback.**
Chosen with the user (2026-12-11). A key in the project file would travel with every
copy of the project, so keys go to the credential store via QtKeychain (BSD-2-Clause).
MKV stays playable when recording is interrupted (crash, power loss); MP4 is offered
for compatibility. Separate encoders let the recording use a higher bitrate than the
stream (the specification asks to avoid *unnecessary* duplicate encoders; this one is
intended) and isolate failures. Hardware encoders keep the CPU free for compositing;
x264 (GPL) is only a fallback and must be reviewed before a commercial release.

**D12: Replay buffer on disk as encoded segments; replay as an input.**
Chosen with the user (2026-12-11) over raw frames in memory: 1080p60 raw is about
180 MB/s, so a memory buffer would hold seconds, while encoded segments hold minutes in
little memory. Cost: a third hardware encoder while the replay input exists, and about
one second (the settle time plus remux) between OUT and a playable clip. Making replay
an input (vMix model) means it uses the switcher, transitions, scenes, AFV and clip
auto-play without new paths.

**D13: Channel filters are our own DSP, not GStreamer filter elements.**
`audiodynamic` works per sample without an envelope (audible distortion on a
compressor), and `webrtcdsp` (noise suppression, echo cancel) is not in the GStreamer
build used here. Gate, EQ, compressor and limiter are a few hundred lines of standard
biquad and envelope code, run in a pad probe and are unit-tested offline. Noise
suppression stays open until a suitable library is chosen (license and platform review
in `TECH_STACK.md` first).

**D14: Browser inputs use Qt WebEngine, not the system web view.** Qt WebView
(WKWebView / WebView2) only shows a native window and delivers no video frames. Qt
WebEngine is the same on every platform, keeps transparency, and can be grabbed at video
rate. The page lives in a `QQuickWindow` that is never
shown, rendered by a `QQuickRenderControl` (needs `Qt6::GuiPrivate` for QRhi: build against
the Qt version that ships). Costs: installer size, and one
render and read-back per frame on the UI thread.

**D15: Program layers are blended into finished program frames on the CPU.**
The program compositor blends in NV12, without per-pixel alpha; switching it to AYUV costs
CPU for every frame and rebuilding it interrupts the program. `ProgramLayers` runs in a pad
probe before the program's appsink: each layer frame is converted once, cut to its visible
part, and blended with `GstVideoOverlayComposition`. Without layers it does nothing.

**D16: A meeting that takes the second display is captured, not moved away.**
Microsoft Teams "Optimize for room" puts its gallery on the external display by itself.
Alternatives: a virtual display (macOS has no public interface for one; needs another
product or a dummy plug) and NDI from Teams (an administrator must allow it). ScreenCaptureKit
delivers a window also while it is covered, so the output stays on top and the gallery is an
input like any other. Cost: macOS only, a permission, and the window must not be minimized.

**D5: `Result<T>` instead of exceptions.**
C++20 has no `std::expected`. `core::Result<T>` provides explicit, structured error
propagation, which the specification requires ("handle errors explicitly"). It can be
replaced by `std::expected` when the project moves to C++23.

## Threading

Current state: UI and project file operations run on the UI thread (files are small).
This includes the recovery copies of `application::ProjectRecovery` (autosave): while the
project has unsaved changes, the project in memory is written to
`<app data>/recovery/<project id>.flsproj` (with a `.json` note of the project's file and
the time) every 15 s to 5 min (application settings `autosave`); a few milliseconds each.
The project's own file changes only on save. The copy is deleted on save or "Don't Save";
one left by a crash is offered (restore or discard) when the project is opened again, if
it is newer than the file.
Media pipelines run on GStreamer streaming threads; their state changes on the serial
pipeline executor; camera discovery on a thread-pool thread (see Video input engine).

Planned model (from the specification): dedicated execution contexts for UI, video
pipeline management, audio processing, encoding/recording, device discovery,
network/streaming and background tasks. When project files grow (scenes, inputs,
media references), `ProjectManager` file operations move to a background worker with
results delivered by signals; the `Result`-based API is designed so this does not change
callers' error handling. `storage::Database` instances must stay on the thread that
opened them (Qt SQL requirement).

## NDI input and output (Milestone 7d)

| Component | Location | Role |
|---|---|---|
| `ndiAvailability`, `prepareNdiRuntime`, `excludeNdiFromDeviceMonitors` | `integrations/gstreamer/gst_ndi.*` | The NDI runtime is the user's install (NDI Tools); availability = the GStreamer NDI elements exist and the runtime library loads (checked once). The error names what to install |
| `InputType::Ndi` (`ndi_name`) | `src/application/input_definition.*` | Input with video and audio, AFV on, ISO-recordable |
| `GstInputSource::buildNdi` | `integrations/gstreamer/gst_input_source.*` | `ndisrc ! ndisrcdemux`, video and audio branches with small leaky queues to the usual appsinks; a source that is not found or stops sending makes the input Disconnected and it retries every 3 s |
| `DeviceMonitor::Kind::NdiSource` | `integrations/gstreamer/device_monitor.*` | NDI discovery through `ndideviceprovider`, used directly |
| `Container::Ndi` in `GstOutputSink` | `integrations/gstreamer/gst_output_sink.*` | Program video (NV12, no conversion) and the mixed audio (F32) into `ndisinkcombiner ! ndisink`; no encoder |
| `streaming::NdiOutput` | `src/streaming/ndi_output.*` | Starts/stops the NDI sink for the open project; restarts on a video format or name change; stops when the project closes |
| `NdiOutputModel`, `InputListModel` (NDI) | `app/viewmodels` | NDI button, name in Output Settings, *Add Input › NDI Source* |

The NDI device provider's sources are classed `Source/Audio/Video/Network`, which also
matches the camera and microphone monitors. Its rank is set to `GST_RANK_NONE` after
`gst_init`, so `GstDeviceMonitor` ignores it, and the NDI monitor uses the provider
directly. NDI discovery browses the local network (macOS may ask for local-network
access), so it starts only when the user opens *Add Input › NDI Source*. NDI inputs need
no discovery: `ndisrc` looks the source up by name.

## Remote guest (Milestone 7n, parts 1 and 2: local network)

| Component | Location | Role |
|---|---|---|
| `GuestServer`, `GuestEndpoint` | `src/guest/guest_server.*` | HTTPS on port 7443 (`remote_guest.port`), listening only while a remote guest input runs. `GET /guest/<token>`: the guest page; `POST …/offer` {sdp, name} → {sdp, session, video: {height, maxBitrate}}; `GET …/status?session=` → {live, onAir, replaced} (replaced: another device opened the link and took the call); `POST …/leave`. Minimal HTTP/1.1 (`http_request.*`), one request per connection |
| `makeSelfSignedPem` | `src/guest/self_signed_certificate.*` | ECDSA P-256 certificate for a year (OpenSSL), kept in `<app data>/guest/certificate.pem` (0600) and made again 30 days before it expires |
| `guest_page.html` | `src/guest` (Qt resource) | `getUserMedia`, `RTCPeerConnection` (sendrecv, VP8 and Opus first), waits for ICE gathering, posts the offer, polls the status every second (ON AIR), plays the show from the host, camera and microphone choice (`replaceTrack`, no new offer), the host's camera quality by `applyConstraints` and `maxBitrate`, Leave |
| `readGuestOffer` | `src/guest/guest_offer.*` | The offer's payload types of VP8 and Opus and whether the guest takes them back (sendrecv/recvonly): webrtcbin's answer sends only on a payload type of the offer |
| `InputType::RemoteGuest` (`guest_token`) | `src/application/input_definition.*` | Video and audio, ISO-recordable |
| Outputs | `GstAudioEngine` | The master's level ends in a tee (`master-tee`: the appsink to the hub, and the master output); the monitor's mixer and volume end in `monitor-tee`. An output device is a branch behind its tee (leaky queue ! [volume] ! convert ! resample ! sink, `master-out-*`, `monitor-out-*`): `refreshOutput` takes it out (tee pad released first) and opens it again on the executor while the mix runs (started before the tee feeds it, sink not asynchronous). A probe on the tee pad drops buffers once the branch's queue stopped, so a failing device cannot stop the mix before its branch is gone. Opened or failed: application messages on the bus. The pipeline uses the system clock, not a device's; only a pipeline that does not start is built again without the output |
| `GstInputSource` (remote guest), `webrtc_guest.*` | `integrations/gstreamer` | Registers the token while it runs (Disconnected: waiting). An offer builds `webrtcbin` (max-bundle, receive only) with a `decodebin` per stream into the IP camera's branches; `answerGuestOffer` runs on the pipeline executor and answers with all candidates. The guest's sound passes the IP camera's drift probe (`DriftCompensator` before the audio appsink): it follows the computer's clock, so a phone's sample clock that runs fast or slow does not make the mix restart it every few seconds. webrtcbin's RTP manager (`rtpbin`) is watched as rtspsrc's: its jitter buffers give the packets lost or too late for the log, and lost sound becomes gap events. Connection states come as application messages on the bus: Failed ends the call, Disconnected after 10 s. Return feed (part 2), linked before the offer is set: Program from the video hub (`GstProgramOutput::programId()`) ! videoscale ! videorate (≤ 30 fps) ! 640 wide I420 ! vp8enc (realtime, CBR 0.8 Mbit/s) ! rtpvp8pay, and the guest's mix-minus from the audio hub (`application::mixMinusHubId`) ! opusenc (perfect timestamps) ! rtpopuspay, each into webrtcbin on the offer's payload type. The hub samples keep their own spacing, mapped into the input's running time by an `output::TimestampMapper` (as the encoders do): stamped on arrival, blocks that came together got one time and the browser dropped the doubled Opus packets. The return payloaders have a fixed SSRC in their caps (written into the answer: with NACK, webrtcbin announces an RTX group, and without it the primary SSRC was 0). NACK (`do-nack`) is set on every new transceiver (as before, also for GStreamer 1.24, where the offer's sections get transceivers of their own) and taken off once the offer is read on the transceivers of its audio m-lines. `setOnAir` (from the `PlaybackDirector`) answers the page's status |
| Mix-minus | `audio/mix_state.*`, `GstAudioEngine` | `MixState::mixMinus`: the remote guest inputs (from `AudioMixer`). Per guest a mixer fed from every channel's tee but its own, pad volume `mixMinusFactor` (as in the master, with the master fader), published to the audio hub; a guest added or removed joins or leaves the running mix (`updateMixMinus`: a new mixer starts at its first sound, its silence at the running time; branches of the channels' tees start before the tee feeds them) |
| `InputListModel` (remote guest), `RemoteGuestDialog.qml` | `app` | Links with Copy, status, *Disconnect Guest* |

No STUN or TURN server yet: guests on the same network only (host candidates). Tests
bind the server to the loopback address and limit ICE to 127.0.0.1
(`add-local-ip-address`), so nothing leaves the computer.

## Picture of an input (Milestone 7k)

`application::PicturePlacement` (input setting `picture`) says how an input fills the screen;
`pictureGeometry` turns it into source and canvas fractions for both places that show it:

- Program: `Switcher::state()` lists the placements of the inputs on air
  (`ProgramState::placed`). `PicturePlacer` draws such an input onto a canvas of the
  program's size with one `GstVideoConverter` call before its appsrc, so bars stay opaque in a
  fade. An input without a placement takes the former path and costs nothing more.
- Preview: `PlacedVideo.qml` places and clips the `VideoOutput` (GPU only), with
  `PictureEditorModel::placement`. A drag moves Preview at every step and is stored at most
  30 times a second.

- Program layers: `ProgramLayer::placement`, used by `ProgramLayers` unless the input has a
  layer position of its own (a corner). Outside its box a layer is transparent, not black.

The input's pipeline does not know its placement; changing it restarts nothing.

## Window capture and output on top (Milestone 7j)

`GstInputSource` knows the interfaces `media::WindowCaptureSystem` and `WindowCapturer`
(`window_capture.h`); `capture::ScreenCaptureKit` (`integrations/capture`, Objective-C++)
implements them on macOS, `capture::WindowsCapture` on Windows, wired in `main.cpp`:

    window → ScreenCaptureKit (NV12 up to the project size, 30 fps at most; F32 48 kHz sound) → capture
    thread → two appsrc → appsinks → video hub, audio hub

On Windows the capturer runs two GStreamer pipelines of its own and hands their samples to
the same handlers:

    d3d11screencapturesrc (Windows Graphics Capture, the window's client area) → d3d11convert
    (NV12 BT.709, fitted into the project size with borders) → d3d11download → appsink
    wasapi2src (process loopback of the window's program and its children) → F32 48 kHz → appsink

- A window is stored as the program's file name (`ms-teams.exe`) and title; the list leaves
  out tool windows, cloaked windows (other virtual desktops) and Fusion's own windows.
- The capturer checks the window every second: closed → `failed` (the input waits for it),
  resized → new caps on the size filter. State changes run on its own `SerialExecutor`.
- Without sound (older Windows, an error) the picture goes on. Windows asks no permission.

- Pictures come only when the window changes, so the last one is repeated twice a second.
- The two appsinks are not `async`: with preroll the picture would wait for the first sound.
- Only `listWindows` (the user opens the dialog) may trigger the permission prompt. An input
  of an opened project checks the permission and reports an error status instead.
- A window is stored as bundle id and title (`matchesWindowTitle`); window numbers do not
  survive a restart of the application.
- `OutputWindow.qml` covers the display with a frameless window and
  `capture::keepAboveApplications` sets its level. Native fullscreen would be a space of its
  own, which macOS leaves when another application opens a window on that display. On the
  main window's display the output uses native fullscreen as before.
- macOS ties the permission to the program's signature. Development builds are signed ad hoc
  with a requirement on the bundle id (`app/CMakeLists.txt`); with the linker's
  signature, which names the hash, every build lost the permission.

## Program layers (Milestone 7i)

`Switcher` holds the input of each layer (`toggleLayer`, `layersChanged`) and hands them
with their position to the output in `ProgramState::layers`. `ProgramLayers`
(`integrations/gstreamer`, decision D15) draws them, so monitor, encoders, replay and NDI all
show them. `AudioMixer` and `PlaybackDirector` count layer inputs as on air.

## Browser input (Milestone 7g)

`WebPageRenderer` (`integrations/browser`, optional) implements `media::PageRenderer`;
`GstInputSource` only knows that interface and gets it through
`GstInputSourceFactory::setPageRendererFactory` (wired in `main.cpp`):

    page (Chromium processes) → QQuickWindow, never shown → texture read back at the input's rate (UI
    thread) → appsrc (BGRA) → videoconvert → videoscale → appsink → SampleHub

- Transparent pages stay BGRA on the hub; opaque ones are converted to NV12.
  `GstSceneSource` asks `AlphaSources` whether a layer has alpha. From the first such layer
  up, layers are not compositor branches: they are drawn onto the scene's finished NV12
  frames (`OverlayPicture`: converted to AYUV once per input frame, cut to the visible part,
  blended in layer order), as Program layers are. A chroma-keyed layer is drawn the same
  way after its own keyer branch (appsrc → videoconvert → alpha → appsink, AYUV); scenes
  always blend in NV12. `SceneManager::refresh` re-checks running scenes when an input is replaced.
- On high-density screens the window is smaller and the page zoomed out, so a frame has
  the page size in device pixels.
- `PageSurface` renders the page's window through a `QQuickRenderControl` into a texture and
  reads it back; the window never becomes one of the system. The graphics device lives as
  long as the page. `QQuickWindow::grabWindow` must not be used for this: on a window that is
  not exposed it builds a new device per call (white pages, CPU load, a crash in Qt
  WebEngine). It remains only for the software renderer.
- `PageSurface` draws and reads back on the UI thread and delivers on a thread of its own:
  un-premultiplying, the conversion to NV12 and the push into the appsrc run there, where
  `PageRenderer::frameReady` is emitted. `stop()` returns only when no picture is on its way.
  Drawing must stay on the UI thread: Qt WebEngine gives textures back only on the thread of
  the graphics device or through a window on screen, and leaks them otherwise.
- Testing: with the platform named "offscreen", Qt WebEngine skips pictures of its Metal path.
  The platform "minimal" shows no window either and does not (`browser_metal_tests`, `text_metal_tests`).
- Control: `BrowserControlWindow.qml` shows the input's frames; `PageControlItem` scales
  mouse, wheel and key events to page pixels and sends them through
  `InputSource::interact` to the hidden window, with a pointing device of their own (the
  control window still holds the system mouse's grab). The frames come from the page, so
  neither the cursor nor the control window's size reaches Preview or Program.
- Text inputs (M7h) use the same renderer with the template `text_page.html`:
  `application::textSettings` completes and checks the options, `updateText` hands them to
  the running page, `InputSource::textCommand` starts, pauses, shows and hides. The page
  reports in its title whether the picture moves; a still one is grabbed once a second.
  Timer state lives in the page only, so an opened project starts stopped.
- Limits: page sound is muted; on Program directly, transparent parts are black. The page
  address (which may hold an access key) is in the project file and the JSON export.

## Document input (Milestone 7l)

`DocumentRenderer` (`integrations/document`, optional: Qt PDF) implements the same
`media::PageRenderer` as web pages; `GstInputSourceFactory::setDocumentRendererFactory` wires it
in `main.cpp`:

    page number → documents' thread (QPdfDocument) → appsrc (BGRA) → videoconvert → appsink → SampleHub

- All documents are drawn on one thread of their own (PDFium is not thread-safe), never on the
  UI thread. Of rapid choices only the last page is drawn. The last pages are kept, and the
  neighbours of the shown page are drawn ahead. A still page is sent again every 500 ms.
- The page is the input setting `page` (from 1). Every way to change it goes through
  `ProjectManager::updateInput` and `InputSource::updateDefinition`, which does not restart the
  pipeline. The number of pages arrives in `inputs::PlaybackState::pageCount`.
- `DocumentControlModel` (one each for Preview and Program) feeds `DocumentBar.qml`, which takes
  the place of the clip controls. Small pictures come from `image://document/<page>/<path>`
  (`DocumentThumbnailProvider`), drawn on the same thread.
- Presentations: `PresentationConverter` hands a copy of the file to the chosen `SlideProgram` on a
  thread of its own and keeps the PDF in `slides/` of the application data, named after program,
  path, size and time of change; PDFs not shown for 90 days are removed. A failed conversion is
  repeated only by `reload()`, so nothing is tried again and again during a production.
  - `WebSlideProgram` (default): pptx-renderer (`third_party`) draws the slides in a
    `QWebEnginePage` without a window, which prints them to PDF. The page lives on the UI thread,
    the converter's thread waits. Presentations come from others: the page may only load its own
    resources (`OwnFilesOnly`), and archive sizes are limited.
  - Fonts: after drawing once, the page names the fonts its text asks for and the computer does not
    have; `OpenFonts` looks them up in Google Fonts (UI thread, `QNetworkAccessManager`; the page
    itself has no network), keeps them in `fonts/` of the application data, and the page draws
    again with them. Google also answers for proprietary names (Calibri, Georgia) with originals
    licensed to itself: only files below `fonts.gstatic.com/s/`, the free catalog, are taken.
    The page is never on a screen: no animation frames, and `Image.decode()` never answers; both
    are replaced in `slides_page.html`. Fonts that stay replaced are named in a notice next to the PDF, shown as the input's message.
  - `powerPoint()`: AppleScript through `osascript`; only the copy is opened and closed.
- Two monitors showing the same input show the same page: changing it on Preview changes Program.

## IP cameras and PTZ control (Milestone 7e)

| Component | Location | Role |
|---|---|---|
| `InputType::IpCamera` (`url`, `username`) | `src/application/input_definition.*` | RTSP input with video and audio; the URL may not contain credentials; password account `inputPasswordAccount(id)` |
| `GstInputSource::buildIpCamera` | `integrations/gstreamer/gst_input_source.*` | Reads the password from the `SecretStore` before each start, then `uridecodebin` (→ `rtspsrc`: latency 200 ms, drop on latency, user-id/user-pw in `source-setup`); video and audio pads to the usual tails through leaky queues. Errors: Disconnected, retry every 3 s (like NDI) |
| `PtzCameraDefinition`, `ProjectManager` PTZ CRUD | `src/application/ptz_camera.*`, `project_manager.*` | Cameras of the project (migration 0009); `ptzCamerasChanged`; removing an input clears links |
| `ptz::PtzAdapter`, `PtzAdapterFactory` | `src/ptz/ptz_adapter.*` | One adapter per protocol (writing-block 4.11): connect, continuous move (−1..1), stop, focus, auto focus, presets, home; state, capabilities, presets, stream URL |
| `ptz::PtzManager` | `src/ptz/ptz_manager.*` | One adapter per camera of the open project, connected with the password from the credential store (`ptzPasswordAccount`); reconnects on address/user change; commands go to the selected camera, scaled by its speeds; selection follows the Preview input link |
| `OnvifPtzAdapter`, `onvif_soap` | `integrations/ptz` | SOAP 1.2 over `QNetworkAccessManager`; WS-Security UsernameToken digest with the camera's clock offset (GetSystemDateAndTime), HTTP digest answered too; GetCapabilities → GetProfiles (first profile with PTZ) → GetStreamUri (credentials stripped) → GetPresets. One continuous move in flight; a newer one replaces a waiting one |
| `OnvifDiscovery` | `integrations/ptz/onvif_discovery.*` | WS-Discovery Probe (NetworkVideoTransmitter) to 239.255.255.250:3702, collects ProbeMatches until a timeout |
| `PtzViewModel`, `PtzControllerWindow.qml`, `PtzCameraDialog.qml`, `IpCameraDialog.qml` | `app` | Separate non-modal PTZ window; add/edit dialog with discovery; adding a camera can add its ONVIF stream as a linked IP camera input |

Passwords live only in the OS credential store and in memory while a request or pipeline
needs them; they are not logged (requests are never logged, URLs carry no credentials).
VISCA over IP would be a second `PtzAdapter`.

## Diagnostics: health log and shutdown watchdog

Added after a user report (2026-12-12): the application slowed down after a few minutes,
and the log showed two runs whose shutdown stopped at "Finishing output replay buffer"
(their replay folders were still in the cache), followed by a run that was slow before
anything was on air.

- **Health log** (`ui::HealthLogger`, `app/health_logger.*`; line format in
  `core::formatHealthReport`): every 30 s one `Health:` line with the process CPU (% of
  one core, averaged over the interval), resident memory, the Program frame rate against
  its target, the main window's render rate (`frameSwapped`), and per running source the
  frames leaving its pipeline (`SampleHub::publishCounts()`) and the frames shown in the
  UI (`InputSource::frameCount()`). A slow pipeline and a slow display can be told apart.
- **Shutdown watchdog** (`core::ShutdownWatchdog`): `main()` announces each shutdown step
  with a budget (recording 15 s, others 8 s, destructors 10 s). A step that overruns its
  budget is logged as critical ("Shutdown hung in step …") and the process ends with
  `std::_Exit`, so it cannot keep running without a window. The watchdog's thread starts
  only at shutdown.
- **Stale replay folders**: at start, `ReplayManager::removeStaleWorkDirectories` removes
  the cache folders (`replay/<pid>`) of processes that no longer run
  (`core::isProcessRunning`).

## Known limitations

- The SQL migration splitter does not understand `;` or `--` inside string literals
  or trigger bodies.
- The cause of the shutdown hang in the replay buffer (seen twice, native app with a
  stream or a fullscreen output) is not found yet; the watchdog ends such a process and
  the health log should show the next slowdown. Lag after a few minutes with a scene of
  two clips and a fullscreen output was not reproduced offscreen.
- NDI: validated only without the runtime (error paths); sending and receiving need the
  NDI runtime (loopback test `NdiTest.LoopbackSendsAndReceivesVideoAndAudio` with
  `FUSION_TEST_NDI=1`). No NDI tally, PTZ over NDI, or NDI|HX; one NDI output (Program).
- One open project at a time; one display output window (Program or multiview).
- Display output is drawn by Qt Quick on the UI thread with the main window; it is
  not a separate GStreamer video sink, so its latency follows the UI (about one frame).
- Inputs cannot be reordered yet. Preview and Program selection are live state and are
  not saved; a reopened project starts with Program black.
- When the program input stops (disabled, unplugged, playback finished), Program keeps
  its last frame until another input is switched in.
- Transitions: cut and fade only; wipe and stinger are later work.
- Scenes: no nested scenes (a layer is an input), no rotation, no per-layer border or
  shadow; a layer is scaled with its aspect ratio kept. Scene thumbnails are not shown
  in the Scenes panel (idle scenes do not run).
- Offscreen rendering (`QT_QPA_PLATFORM=offscreen`) shows video as black.
- Audio: three buses (Master, A, B), no user-defined buses; no noise suppression or
  echo cancellation (decision D13). The monitor hears a bus before its limiter. Channel
  meters are measured after processing but before the channel delay. Adding or removing
  a channel rebuilds the mixer (short gap).
- JSON import (creating a project from a configuration file) is implemented in the
  serializer but not yet exposed in the UI.
- Replay: the buffer records the program only (no multi-camera replay); one replay
  input per project; no replay playlists; slow motion has no audio. A replay whose IN
  is at the very start of the buffer can lose its first segment if the buffer rotates
  while the clip is being cut.
- ISO files use the recording settings; one encoder per ISO input adds CPU/GPU load.
- Output: up to five stream destinations (one encoder each, no shared encoding) and one recording at a time; no adaptive bitrate; output resolution and
  frame rate are the project's; no remux of MKV to MP4 in the app yet. Settings changes
  apply at the next start. A/V offset between the program video and the master audio
  upstream of the encoders (about one program frame) is not compensated.
