# Development Roadmap

Development is milestone-based. A milestone starts only when the previous one meets its
acceptance criteria. Current status is tracked in [PROGRESS_PLAN.md](PROGRESS_PLAN.md).

## M0: Development environment
Compiler, Qt 6, GStreamer, FFmpeg, CMake, Ninja, VS Code, repository, documentation.
**Deliverables:** working environment, buildable Qt application, basic CI.

## M1: Application foundation
Bootstrap, Qt/QML integration, main window, settings, logging, SQLite, project and
configuration management.
**Acceptance:** app launches; main window renders; project can be created, saved and
reopened; settings persist after restart.

## M2: Video input engine
GStreamer integration, camera discovery and input, video file input, image input,
preview, device disconnect handling.
**Acceptance:** camera opens; file plays; multiple sources managed; input errors handled;
UI stays responsive.
*Note:* Homebrew GStreamer has no `qml6glsink`. Plan: `appsink` → Qt Quick texture
(or GStreamer GL sharing), to be decided in the M2 design.

## M3: Live switcher
Preview and program monitors, input switching, cut, fade, transition duration, shortcuts.
**Acceptance:** preview/program independent; cut and fade reliable; no UI freeze; output
frame rate monitored.

## M4: Scenes and compositing
Scenes, scene items, layers, position/scale, picture-in-picture, overlay, chroma key.
**Acceptance:** multiple sources composited; layer order works; scene switching works;
transforms persist.

## M5: Audio engine
Capture, mixer, master bus, meters, mute/solo, volume, A/V sync.
**Acceptance:** multiple inputs; levels shown; A/V in sync; no blocking in audio callbacks.

## M6: Streaming and recording
Encoding integration, RTMP, SRT, recording profiles, MP4, MKV, monitoring, hardware
encoding.
**Acceptance:** stream starts/stops; recording starts/stops and plays back; errors logged;
resource usage monitored.

## M7: Advanced broadcasting
NDI, PTZ, instant replay, slow motion, ISO recording, virtual camera, remote guest, MIDI,
advanced audio routing.
**Acceptance:** each integration tested independently; unsupported hardware reported
clearly; resource limits respected.

## M8: AI production
Auto director, speaker detection, subtitles, background removal, scene recommendation,
highlights.
**Acceptance:** AI independent of the critical pipeline; AI failure never stops
broadcasting; AI can be disabled.

## M9: Optimization and release
Profiling (memory, CPU, GPU), long-duration tests, device compatibility, cross-platform
builds, installers, release docs.
**Acceptance:** no known critical leaks; no critical A/V sync issues; stable long runs;
verified platform support.

Inputs asked by the user during M9 (2026-12-25): an image slideshow (pictures one after
the other, with transitions and a time per picture), then an audio playlist (sound files
one after the other), each as its own input type.
