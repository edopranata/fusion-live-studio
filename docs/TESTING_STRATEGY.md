# Testing Strategy

Run everything with `ctest --preset debug` in `apps/desktop/`; paths below are relative to it.

## Unit tests (`tests/unit`, GoogleTest)

One executable, `fusion_unit_tests`, with suites mirroring `src/`. Each test case is
registered with CTest individually. Tests use `QTemporaryDir` and never touch user files.

| Area | Suites |
|---|---|
| core | `Result`, `Error`, `Logging` (redaction, file output), `AppSettingsTest` |
| storage | `Database`, `SqlSplitter`, `BuiltInMigrations`, `MigrationsTest` |
| application | `ProjectSettings`, `Project`, `FrameRate`, `ProjectSerializer`, `ProjectManagerTest`, `InputDefinition`, `InputsPersistence` |
| application (audio) | `ChannelAudio`, `AudioSettingsTest` (persistence, dirty/notify, validation, export, audio inputs not allowed as layers), `AudioMigration` (schema 4 → 5) |
| inputs | `InputManagerTest` (fake source factory) |
| playback | `PlaybackDirectorTest` (fake clips: wait off air, CUT plays/rewinds, AUTO plays at start and pauses at end, clips in the Program scene, options off, live sources untouched, options without restart, restarted clip on air plays again) |
| output, streaming, recording | `TimestampMapper` (anchoring, re-anchoring, never backwards), `OutputSettings` (validation, target URL with key, redaction, persistence, export without key, schema 5 → 6), `StreamingManagerTest` (fake sink: key from the secret store, SRT/MPEG-TS, missing server, error before live, reconnection and cancel, bitrate, project close, shutdown, **key never logged**), `RecordingManagerTest` (folder and format, file name, no overwrite, free space at start and while recording, failure, shutdown) |
| core (resources) | `ResourceMonitor` (process CPU time and memory, busy loop ≈ 100 % of a core) |
| audio | `MixState` (on-air inputs of inputs and scenes, AFV fade factors, master/monitor/solo factors), `AudioMixerTest` (fake engine: channels, settings, AFV with scenes and AUTO, solo, monitor, close) |

Covered behaviour includes: create/save/reopen round trips, save-as, atomic replace,
recreation of a deleted file, rejection of missing, non-database, foreign-SQLite and
corrupt project files, migration ordering, rollback and version checks, settings
persistence and corruption handling.

## Smoke test

`desktop_smoke_test` starts the real application with the offscreen platform, renders the
main window to an image and exits. It fails on QML errors, critical log messages or a
missing window. It reads (but does not write) the user's real application settings.

## Integration tests (`tests/integration`, `fusion_integration_tests`)

Real GStreamer pipelines, CTest label `integration`: frame conversion (NV12 strides,
unsupported formats), test pattern at project format, video file playback to the end and
looping (clip generated at test time with jpegenc/avimux), image input, missing and
corrupt files, rapid start/stop, several sources through `InputManager`.

Clip transport (`GstInputsTest`): a clip starts paused on its first frame and reports
its duration, plays and holds its last frame without loop (Play restarts it), pause
stops frames, seek while paused shows the new frame, options change without restart.

`AudioEngineTest` runs the real audiomixer pipeline with a `fakesink` monitor (no sound
is played): master runs without channels, test tone reaches master and channel meters,
mute, AFV on/off air and AFV fade timing, master fader (−20 dB ± 2), monitor branch on
and off, master keeps running while the UI thread is blocked for 500 ms, input-to-master
latency (< 120 ms, measured 1–9 ms), channel-set and sample-rate rebuilds.

`OutputSinkTest` runs the real encoder pipeline fed with a live test pattern and tone
through the hubs: MKV and MP4 recordings (hardware encoder) and an x264 recording are
decoded to the end with video and audio and a duration over 1.5 s; audio and video
tracks start and end within 100 ms (measured < 30 ms); SRT streaming to a local
`srtsrc` listener; RTMP streaming to `ffmpeg -listen 1` (skipped without ffmpeg);
a refused RTMP connection fails with an error that does not contain the stream key.

`GstInputsTest.CameraCaptureNeedsHardware` runs only with `FUSION_TEST_CAMERA=1` and needs
camera permission for the terminal/IDE running it.

NDI (`NdiTest`): without the NDI runtime the tests check the error paths (input, output,
discovery) and that the NDI device provider stays out of the camera/microphone monitors.
`NdiTest.LoopbackSendsAndReceivesVideoAndAudio` needs the NDI runtime and
`FUSION_TEST_NDI=1`, because it announces an NDI source on the local network: it sends a
test pattern with tone as NDI, finds it by discovery and receives video and audio with an
NDI input.

IP cameras (`IpCameraTest`): a local gst-rtsp-server (optional test dependency; the
tests that need it are skipped without it) serves a test pattern with tone behind basic
authentication; the input must receive video and audio with the password from the
credential store, and a wrong password or an unreachable address must leave it
Disconnected without showing credentials.

PTZ (`OnvifSoap`, `OnvifAdapter`, `OnvifDiscovery`, `PtzManagerTest`, unit tests): a fake
ONVIF camera (`QTcpServer` on localhost, clock 1 h ahead, checks every WS-Security
digest) and a fake WS-Discovery responder (UDP on localhost). Real cameras need hardware
validation.

App runs with a copy of a user project: give the copy a new project id first (update
`projects.id` and every `project_id`), or the app reads the user's stream key and macOS
asks for keychain access.

Video renders black under `QT_QPA_PLATFORM=offscreen`; visual checks of video need the
native platform (`FusionLiveStudio --screenshot out.png project.flsproj`).

## Performance tests (`tests/performance`), from M2

CPU, GPU and RAM use, frame rate and drops, audio and video latency, sync drift, pipeline
recovery time.

Implemented so far: `PerformanceTest` in `tests/integration/test_performance.cpp`
(skipped unless `FUSION_PERF=1`). It runs 1080p60 scenarios (inputs only, input on
Program, scenes with one layer, PiP, chroma key) and prints the program output frame
rate and the process CPU use; it reports, it does not fail.

```bash
FUSION_PERF=1 build/debug/tests/fusion_integration_tests --gtest_filter='Performance*'
```

## Hardware tests (manual, recorded in PROGRESS_PLAN.md)

USB webcam, USB HDMI capture card, external microphone, multiple cameras, audio interface,
GPU encoders, NDI devices. Results must distinguish hardware limits from software issues.

## Manual UI checks

Dialog flows (new/open/save/unsaved-changes) are not automated yet. Verify them manually
after UI changes; add Qt Quick Test coverage when the UI grows.
