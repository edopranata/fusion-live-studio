# FUSION LIVE STUDIO
## Master Technical Blueprint & AI Development Specification

**Document Version:** 1.1.0 (2026-12-14)  
**Project Status:** In development: version 0.6.1 prepared as a pre-release (2027-01-02) after 0.6.0 (2027-01-02), 0.5.0 (2027-01-01), 0.4.0 (2026-12-28), 0.3.0 (2026-12-25), 0.2.0 (2026-12-16) and 0.1.0 (2026-12-14); Milestone 9 in progress  
**License:** GPL-3.0-or-later  
**Project Type:** Desktop Live Production & Broadcasting Software  
**Development Approach:** AI-Assisted Development  
**Primary AI Assistant:** Claude Code  
**Primary Language:** C++20  
**UI Framework:** Qt 6 + QML

This document is the specification the project was started from (version 1.0.0). Version
1.1.0 keeps the specification and records where the project went another way: the
directory layout, the role of FFmpeg, the database tables, the license and the milestone
status. What is built, and how, is described in `docs/ARCHITECTURE.md`, `docs/FEATURES.md`
and `docs/PROGRESS_PLAN.md`; where they differ from this document, they describe the
current state.

---

# 1. PROJECT OVERVIEW

## 1.1 Project Vision

Fusion Live Studio is a professional desktop application for live video production,
broadcasting, streaming and recording.

It is developed as independent software that brings together the main capabilities of:

- Live production software such as vMix: video switching, replay, recording, audio mixing and broadcasting.
- Streaming software such as OBS Studio: scene management, browser sources, filters, plugins, virtual camera and extensibility.
- Own features: AI production assistant, automation, advanced device management and remote control.

The long-term goal is an application with production capabilities close to vMix and OBS
Studio, with a modular architecture and cross-platform support. No code, branding or assets
of those products are used (section 11.5).

## 1.2 Target Platform

- macOS
- Windows
- Linux

First development platform: macOS on Apple Silicon.

Next validation platforms: Windows and Linux (both build and pass their tests in CI;
Windows status in `docs/WINDOWS_PORT.md`).

## 1.3 Target Use

- Live streaming.
- Seminars and conferences.
- Webinars.
- Event production.
- Event and community broadcasting.
- Concert production.
- Multi-camera production.
- Online broadcasting.
- Recording and video production.

## 1.4 Target Resolution

Initial development:
- 1920x1080
- 30 FPS
- 60 FPS

Advanced target:
- 3840x2160 (4K)
- 30 FPS
- 60 FPS

Architecture must support configurable resolution and frame rate.

4K60 is a target capability, not an assumption that every hardware configuration can sustain it.

---

# 2. TECHNOLOGY STACK

## 2.1 Core Technologies

| Component | Technology |
|---|---|
| Programming Language | C++20 |
| Desktop Framework | Qt 6 |
| UI Framework | QML |
| Multimedia Pipeline | GStreamer |
| Media Processing | FFmpeg (through GStreamer's gst-libav) |
| GPU Rendering | Native GPU APIs / Qt RHI |
| Database | SQLite |
| Database Access | Qt SQL |
| Configuration | JSON |
| Networking | Qt Network |
| Build System | CMake |
| Build Generator | Ninja |
| Testing | GoogleTest / Qt Test |
| Documentation | Markdown |
| AI Development | Claude Code |
| IDE | Visual Studio Code |

## 2.2 Technology Principles

1. Use C++20 as the primary language.
2. Use Qt 6 and QML for desktop interface development.
3. Use GStreamer as the primary multimedia pipeline.
4. Use FFmpeg for media processing and encoding where appropriate (as built: through GStreamer only, see 2.3).
5. Avoid implementing video codecs from scratch.
6. Use GPU acceleration where supported.
7. Separate UI logic from multimedia processing.
8. Use asynchronous processing for expensive operations.
9. Avoid blocking the main UI thread.
10. Design all modules for cross-platform compatibility.

## 2.3 Multimedia Integration

GStreamer responsibilities:

- Video capture.
- Audio capture.
- Media decoding.
- Video pipeline.
- Audio pipeline.
- Media source management.
- Streaming pipeline.
- Pipeline synchronization.

FFmpeg responsibilities (planned in 1.0.0):

- Video encoding.
- Audio encoding.
- Media transcoding.
- Recording formats.
- Media inspection.
- Advanced media processing.

As built: encoding, muxing and recording run in GStreamer pipelines as well, so one
pipeline model covers capture to output. Video is encoded by the platform's hardware
encoder (VideoToolbox on macOS) with x264 as the fallback; FFmpeg is used only through
GStreamer's gst-libav (AAC audio encoding, some decoders) and is not linked directly.

Avoid unnecessarily running multiple decoders or encoders for the same stream.

Use clear ownership of media buffers and timestamps.

---

# 3. SYSTEM ARCHITECTURE

## 3.1 Architecture Overview

The application must use a modular layered architecture. The overview below is the
target; the layers and modules as built, and their dependency rules, are in
`docs/ARCHITECTURE.md`.

```text
FUSION LIVE STUDIO
│
├── PRESENTATION LAYER
│   ├── Qt 6
│   ├── QML
│   ├── UI Components
│   ├── ViewModels
│   └── Application Windows
│
├── APPLICATION LAYER
│   ├── Project Manager
│   ├── Scene Manager
│   ├── Input Manager
│   ├── Switcher Manager
│   ├── Transition Manager
│   ├── Recording Manager
│   ├── Streaming Manager
│   └── Automation Manager
│
├── CORE LAYER
│   ├── Application State
│   ├── Event System
│   ├── Configuration
│   ├── Logging
│   ├── Device Registry
│   └── Resource Management
│
├── MULTIMEDIA ENGINE
│   ├── Video Engine
│   ├── Audio Engine
│   ├── Rendering Engine
│   ├── Compositing Engine
│   ├── Encoding Engine
│   ├── Recording Engine
│   └── Replay Engine
│
├── INTEGRATION LAYER
│   ├── GStreamer
│   ├── FFmpeg
│   ├── NDI
│   ├── PTZ
│   ├── MIDI
│   ├── Capture Cards
│   └── Streaming Platforms
│
└── STORAGE LAYER
    ├── SQLite
    ├── Project Files
    ├── Media Assets
    ├── Configuration
    └── Logs
```

## 3.2 Architecture Rules

- UI must not directly control GStreamer pipeline internals.
- UI communicates with application services through defined interfaces.
- Multimedia processing must run independently of UI rendering.
- Each engine module must have clearly defined responsibilities.
- Inter-module communication should use typed events and interfaces.
- Avoid global mutable state.
- Avoid unnecessary dependencies between modules.
- Every long-running operation must support error reporting and cancellation where appropriate.
- All external device integrations must be isolated behind adapters.

## 3.3 Threading Model

Use dedicated execution contexts for:

1. UI thread.
2. Video pipeline management.
3. Audio processing.
4. Encoding and recording.
5. Device discovery.
6. Network and streaming operations.
7. Background tasks.

Do not perform blocking media operations on the UI thread.

Audio processing must avoid unpredictable allocations and blocking operations in real-time callbacks.

Use bounded queues where necessary.

---

# 4. APPLICATION MODULES

The application consists of the following functional modules. The status of each
requirement (done, partial, planned, needs hardware validation) is tracked in
`docs/FEATURES.md`.

## 4.1 Input Manager

Responsibilities:

- Camera input.
- USB capture card input.
- Video file input.
- Image input.
- Audio input.
- Screen capture.
- Window capture.
- Browser source.
- NDI input.
- Network video input.

Requirements:

- Add input.
- Remove input.
- Rename input.
- Configure input.
- Preview input.
- Enable/disable input.
- Detect disconnected devices.
- Reconnect devices.
- Display input status.

Input types must use a common abstraction.

## 4.2 Scene Manager

Responsibilities:

- Create scenes.
- Rename scenes.
- Delete scenes.
- Duplicate scenes.
- Reorder scenes.
- Add scene items.
- Remove scene items.
- Nest scenes.
- Save scene configurations.

Scene items must support:

- Position.
- Width.
- Height.
- Rotation.
- Opacity.
- Crop.
- Visibility.
- Z-order.
- Transform.

## 4.3 Live Switcher

Core functionality:

- Preview monitor.
- Program monitor.
- Cut transition.
- Auto transition.
- Fade transition.
- Wipe transition.
- Stinger transition.
- Configurable transition duration.
- Input switching.
- Keyboard shortcuts.

Preview and Program must be separate application states.

Program output must not change until a switching command is executed.

## 4.4 Multiview

Requirements:

- Multiple input previews.
- Program preview.
- Preview monitor.
- Configurable layout.
- Input labels.
- Audio activity indicators.
- Connection status.
- Customizable monitoring layout.

## 4.5 Audio Mixer

Requirements:

- Multiple audio inputs.
- Master bus.
- Independent audio buses.
- Volume control.
- Mute.
- Solo.
- Gain.
- Audio meters.
- Audio monitoring.
- Audio routing.
- Synchronization with video.

Advanced features:

- Equalizer.
- Compressor.
- Limiter.
- Noise suppression.
- Noise gate.
- Audio delay.
- Audio filters.

## 4.6 Graphics and Overlay

Requirements:

- Image overlay.
- Text overlay.
- Lower thirds.
- Logo overlay.
- Scrolling ticker.
- Animated graphics.
- Scoreboard.
- Chroma key.
- Alpha transparency.
- Picture-in-Picture.

## 4.7 Title Designer

Requirements:

- Text editor.
- Font selection.
- Font size.
- Font color.
- Background.
- Alignment.
- Animation.
- Templates.
- Lower third templates.
- Live title updates.

## 4.8 Streaming Engine

Initial protocols:

- RTMP.
- RTMPS.
- SRT.

Requirements:

- Streaming profile.
- Server URL.
- Stream key.
- Resolution.
- Frame rate.
- Video bitrate.
- Audio bitrate.
- Encoder selection.
- Start streaming.
- Stop streaming.
- Connection status.
- Dropped frame statistics.
- Reconnection strategy.

Advanced:

- Multiple streaming destinations.
- Independent output profiles.
- Adaptive bitrate where supported.

Never expose stream keys in logs.

## 4.9 Recording Engine

Requirements:

- Program recording.
- Audio recording.
- Recording profiles.
- MP4 and MKV output.
- Configurable recording location.
- Recording duration.
- File size monitoring.
- Recording status.

Advanced:

- ISO recording.
- Independent camera recording.
- Multi-track audio recording.

## 4.10 Instant Replay

Requirements:

- Continuous rolling buffer.
- Replay selection.
- Replay duration.
- Slow motion.
- Playback speed.
- Replay transition to Program.
- Replay storage management.

Advanced:

- Multi-camera replay.
- Replay playlists.
- Highlight generation.

Replay implementation must consider memory consumption, disk buffering, timestamp preservation, and audio-video synchronization.

## 4.11 PTZ Controller

Requirements:

- Camera discovery.
- Camera connection.
- Pan.
- Tilt.
- Zoom.
- Focus.
- Presets.
- Speed configuration.

Protocol support must be implemented through separate adapters.

## 4.12 Remote Guest

Requirements:

- Remote video guest.
- Remote audio.
- Guest preview.
- Guest mute.
- Guest disconnect.
- Guest selection for Program.

WebRTC integration is an advanced milestone.

Status: in parts since 2026-12-25. Part 1 (local network: guest page by a link, picture and
sound as an input, disconnect) is implemented, and so is part 2 (2026-12-26: the guest sees
Program and hears a mix-minus, ON AIR on the guest page, camera and microphone choice, the
guest's camera quality chosen by the host, several guests at once); guests over the
internet (TURN/relay server) follow.

## 4.13 Automation

Requirements:

- Macro creation.
- Macro execution.
- Keyboard shortcuts.
- Scene scheduling.
- Playlist management.
- Automated transitions.
- Recording automation.
- Streaming automation.

## 4.14 Virtual Camera

Provide a virtual camera output through platform-specific integrations.

Requirements:

- Program output.
- Configurable resolution.
- Configurable FPS.
- Start/stop virtual camera.
- Device status.

Virtual camera implementation must use native platform integration where required.

Status: the native virtual camera is deferred and will be developed on Windows first. On
macOS, Program can already be used as a camera through the NDI output and NDI's own
virtual camera (NDI Tools).

## 4.15 AI Production Assistant

AI capabilities:

- AI Auto Director.
- Camera activity detection.
- Speaker detection.
- Automatic subtitle generation.
- Scene recommendations.
- Background removal.
- Highlight suggestions.
- Automated production workflow.

AI processing must remain optional and must never block the primary video pipeline.

---

# 5. DATABASE DESIGN

Use SQLite for project and application metadata.

## 5.1 Tables

Each project is one SQLite file (`*.flsproj`). Tables as built (details in
`docs/DATABASE_SCHEMA.md`):

| Table | Description |
|---|---|
| projects | Project information, format, transition settings |
| inputs | Input source definitions (settings as JSON per input type) |
| input_groups, input_group_members | Groups (tabs) of the Inputs panel |
| scenes | Scene definitions |
| scene_items | Scene layers |
| audio_buses | Audio bus definitions and channel routing |
| audio_filters | Channel processing settings (gate, EQ, compressor, delay) |
| stream_profiles | Stream destinations (keys are kept in the OS credential store, never in the file) |
| recording_profiles | Recording settings |
| program_layers | Program layers 1–8 kept with the project |
| ptz_cameras | PTZ cameras (passwords in the OS credential store) |

Planned in 1.0.0 and not built as tables: transitions (stored in `projects`), replay
profiles (replay settings are input settings), output and device profiles (application
settings, per machine), MIDI mappings (application settings, per machine), titles (text inputs), macros, shortcuts and plugins
(their features are not built yet).

## 5.2 Database Rules

- Use foreign keys.
- Use transactions.
- Use migrations.
- Add indexes where appropriate.
- Store large video files outside SQLite.
- Store media references as file paths or managed asset identifiers.
- Support project backup and restore.
- Validate project data before loading.

## 5.3 Project Configuration

Use JSON for portable project configuration. As built, a project's configuration is
exported as JSON (`File › Export Configuration`); application settings, which belong to
the machine, are kept in `settings.json`. The example below is illustrative.

Example:

```json
{
  "project": {
    "name": "Live Production",
    "resolution": {
      "width": 1920,
      "height": 1080
    },
    "fps": 60
  },
  "switcher": {
    "preview_input": "camera_01",
    "program_input": "camera_02",
    "transition": "fade",
    "transition_duration_ms": 500
  },
  "audio": {
    "sample_rate": 48000,
    "master_bus": "master"
  },
  "outputs": {
    "streaming": false,
    "recording": false,
    "virtual_camera": false
  }
}
```

---

# 6. PROJECT DIRECTORY STRUCTURE

Use a modular CMake project. The repository holds one folder per application under
`apps/`, so that further applications (for example an Android app that sends its screen to
the desktop application) can join it.

```text
fusion-live-studio/
│
├── CLAUDE.md
├── README.md
├── LICENSE
├── THIRD_PARTY.md
├── writing-block.md
│
├── apps/
│   └── desktop/                 # the desktop application (CMake project)
│       ├── CMakeLists.txt
│       ├── CMakePresets.json
│       ├── app/                 # executable: main.cpp, view models, QML, assets
│       ├── src/                 # core, storage, application, inputs, switcher, scenes,
│       │                        # audio, playback, output, streaming, recording, replay, ptz
│       ├── integrations/        # gstreamer, browser, document, capture, keychain, power, ptz
│       ├── database/
│       │   └── migrations/
│       ├── tests/               # unit and integration tests (GoogleTest)
│       ├── third_party/
│       ├── plugins/             # placeholder
│       ├── ai/                  # placeholder: director, subtitles, vision
│       └── scripts/             # setup, ci, packaging, endurance
│
├── website/                     # project website (Vue 3 + Vite, GitHub Pages)
│
├── docs/
│   ├── PROJECT_OVERVIEW.md
│   ├── ARCHITECTURE.md
│   ├── TECH_STACK.md
│   ├── FEATURES.md
│   ├── DATABASE_SCHEMA.md
│   ├── DEVELOPMENT_ROADMAP.md
│   ├── CODING_STANDARDS.md
│   ├── TESTING_STRATEGY.md
│   ├── BUILD_GUIDE.md
│   ├── PACKAGING.md
│   ├── RELEASING.md
│   ├── WINDOWS_PORT.md
│   ├── REHEARSAL_CHECKLIST.md
│   ├── CHANGELOG.md
│   └── PROGRESS_PLAN.md
│
└── .github/workflows/           # desktop.yml (CI), release.yml, pages.yml
```

Planned in 1.0.0 and not created: `src/video`, `rendering`, `compositing`, `transitions`,
`automation`, `devices`, `networking` (their work is done by `integrations/gstreamer`,
`switcher` and `scenes`), and `integrations/ffmpeg`, `ndi`, `midi`, `capture_cards` (NDI and
capture devices go through GStreamer; MIDI is deferred).

The exact directory structure may evolve, but all architectural changes must be documented.

---

# 7. UI DESIGN SPECIFICATION

## 7.1 Design Direction

Create a professional dark-themed broadcasting interface.

Design references:

- vMix.
- OBS Studio.
- Professional hardware video switchers.
- Broadcast control rooms.

Avoid copying proprietary branding or copyrighted assets.

## 7.2 Main Workspace

The main workspace must contain:

1. Top navigation bar.
2. Preview monitor.
3. Program monitor.
4. Input panel.
5. Transition control panel.
6. Multiview panel.
7. Audio mixer.
8. Streaming status.
9. Recording status.
10. Bottom status bar.

## 7.3 UI Requirements

- Resizable panels.
- Dockable panels where supported.
- Configurable workspace.
- Keyboard shortcuts.
- Dark theme.
- Responsive layout.
- High-DPI support.
- Clear device status.
- Clear streaming and recording status.

The UI must remain responsive during video processing.

---

# 8. DEVELOPMENT ROADMAP

Development must be milestone-based.

Do not attempt to implement the complete application in one development task.

Status on 2026-12-14 (details in `docs/PROGRESS_PLAN.md`):

| Milestone | Status |
|---|---|
| M0 Development environment | Done |
| M1 Application foundation | Done |
| M2 Video input engine | Done |
| M3 Live switcher | Done |
| M4 Scene and compositing | Done |
| M5 Audio engine | Done (more microphones need hardware validation) |
| M6 Streaming and recording | Done |
| M7 Advanced broadcasting | NDI, PTZ (ONVIF), instant replay, slow motion, ISO recording, advanced audio routing: implemented, partly needing hardware validation. Added on the way: multiple stream destinations, fullscreen output and multiview, browser, text, window capture and document inputs. Virtual camera: deferred, to be developed on Windows first. MIDI controller (2026-12-25) and remote guest part 1, local network (2026-12-25): implemented on the Mac |
| M8 AI production | Not started |
| M9 Optimization and release | In progress: endurance tests, macOS package, Windows installer, Windows and Linux CI, public releases 0.1.0 and 0.2.0 |

## MILESTONE 0: Development Environment

Tasks:

- Install C++ compiler.
- Install Qt 6.
- Install GStreamer.
- Install FFmpeg.
- Install CMake.
- Install Ninja.
- Configure VSCode.
- Configure Claude Code.
- Create repository.
- Create project documentation.

Deliverables:

- Working development environment.
- Buildable Qt application.
- Basic CI configuration.

## MILESTONE 1: Application Foundation

Tasks:

- Application bootstrap.
- Qt/QML integration.
- Main window.
- Application settings.
- Logging.
- SQLite integration.
- Project management.
- Configuration management.

Acceptance criteria:

- Application launches successfully.
- Main window renders correctly.
- Project can be created and saved.
- Project can be reopened.
- Settings persist after restart.

## MILESTONE 2: Video Input Engine

Tasks:

- GStreamer integration.
- Camera discovery.
- Camera input.
- Video file input.
- Image input.
- Video preview.
- Device disconnect handling.

Acceptance criteria:

- Camera can be opened.
- Video file can be played.
- Multiple sources can be managed.
- Input errors are handled.
- UI remains responsive.

## MILESTONE 3: Live Switcher

Tasks:

- Preview monitor.
- Program monitor.
- Input switching.
- Cut transition.
- Fade transition.
- Transition duration.
- Keyboard shortcuts.

Acceptance criteria:

- Preview and Program are independent.
- Cut works reliably.
- Fade works reliably.
- Switching does not freeze the UI.
- Output frame rate is monitored.

## MILESTONE 4: Scene and Compositing

Tasks:

- Scene management.
- Scene items.
- Layer management.
- Position and scale.
- Picture-in-Picture.
- Overlay.
- Chroma key.

Acceptance criteria:

- Multiple video sources can be composited.
- Layer ordering works.
- Scene switching works.
- Transforms persist.

## MILESTONE 5: Audio Engine

Tasks:

- Audio capture.
- Audio mixer.
- Master bus.
- Audio meters.
- Mute and solo.
- Volume control.
- Audio-video synchronization.

Acceptance criteria:

- Multiple audio inputs work.
- Audio levels are displayed.
- Audio remains synchronized with video.
- No blocking operations occur in audio callbacks.

## MILESTONE 6: Streaming and Recording

Tasks:

- FFmpeg/GStreamer encoding integration.
- RTMP output.
- SRT output.
- Recording profiles.
- MP4 recording.
- MKV recording.
- Streaming monitoring.
- Hardware encoding.

Acceptance criteria:

- Live stream starts and stops correctly.
- Recording can be started and stopped.
- Recording files can be played.
- Errors are logged.
- Resource usage is monitored.

## MILESTONE 7: Advanced Broadcasting

Tasks:

- NDI.
- PTZ.
- Instant Replay.
- Slow Motion.
- ISO Recording.
- Virtual Camera.
- Remote Guest.
- MIDI Controller.
- Advanced audio routing.

Acceptance criteria:

- Each integration has independent tests.
- Unsupported hardware is reported clearly.
- Resource limits are respected.

## MILESTONE 8: AI Production

Tasks:

- AI Auto Director.
- Speaker detection.
- Automatic subtitle.
- Background removal.
- Scene recommendation.
- Highlight generation.

Acceptance criteria:

- AI tasks run independently of the critical video pipeline.
- AI failure does not stop broadcasting.
- AI processing can be disabled.

## MILESTONE 9: Optimization and Release

Tasks:

- Memory profiling.
- CPU profiling.
- GPU profiling.
- Long-duration streaming tests.
- Device compatibility tests.
- Cross-platform builds.
- Installer.
- Packaging.
- Release documentation.

Acceptance criteria:

- No known critical memory leaks.
- No critical audio-video synchronization issues.
- Stable long-duration recording and streaming.
- Verified platform-specific feature support.

---

# 9. CODING STANDARDS

## 9.1 General Rules

- Follow modern C++20 practices.
- Use RAII.
- Prefer smart pointers.
- Avoid raw owning pointers.
- Use const correctness.
- Use explicit interfaces.
- Avoid unnecessary inheritance.
- Prefer composition where appropriate.
- Handle errors explicitly.
- Avoid silent failures.
- Use meaningful naming conventions.

## 9.2 Naming Convention

| Element | Convention |
|---|---|
| Classes | PascalCase |
| Functions | camelCase |
| Variables | camelCase |
| Constants | kPascalCase |
| Namespaces | lowercase |
| Files | snake_case |
| QML components | PascalCase |

## 9.3 Architecture Rules

- No multimedia processing inside QML.
- No GStreamer pipeline construction inside UI components.
- No direct database access from QML.
- Use service interfaces.
- Use dependency injection where appropriate.
- Avoid circular dependencies.
- Keep modules independently testable.

## 9.4 Performance Rules

- Never block the UI thread.
- Avoid unnecessary buffer copies.
- Reuse media buffers where safe.
- Prefer bounded queues.
- Monitor pipeline latency.
- Monitor frame drops.
- Monitor memory consumption.
- Monitor GPU utilization.
- Respect audio real-time constraints.

## 9.5 Error Handling

Use structured error reporting.

Errors must contain:

- Error code.
- Module name.
- Description.
- Severity.
- Recovery suggestion where possible.

Never silently ignore multimedia errors.

---

# 10. TESTING STRATEGY

## 10.1 Unit Testing

Test:

- Project Manager.
- Scene Manager.
- Input Manager.
- Transition Manager.
- Configuration.
- Audio routing.
- Recording profiles.

## 10.2 Integration Testing

Test:

- GStreamer integration.
- FFmpeg integration (through GStreamer).
- Camera input.
- Video playback.
- Audio capture.
- Video switching.
- Streaming.
- Recording.

## 10.3 Performance Testing

Measure:

- CPU usage.
- GPU usage.
- RAM usage.
- Video frame rate.
- Frame drops.
- Audio latency.
- Video latency.
- Synchronization drift.
- Pipeline recovery time.

## 10.4 Hardware Testing

Test with:

- USB webcam.
- USB HDMI capture card.
- External microphone.
- Multiple cameras.
- External audio interface.
- Supported GPU encoders.
- NDI devices where available.

Testing must distinguish between hardware capabilities and software limitations.

---

# 11. AI ASSISTANT DEVELOPMENT RULES

This section is mandatory for Claude Code.

## 11.1 Initial Instructions

Before implementing any feature:

1. Read CLAUDE.md.
2. Read docs/PROJECT_OVERVIEW.md.
3. Read docs/ARCHITECTURE.md.
4. Read docs/FEATURES.md.
5. Read docs/DEVELOPMENT_ROADMAP.md.
6. Read docs/PROGRESS_PLAN.md.
7. Review existing source code.
8. Identify the current milestone.
9. Identify dependencies.
10. Prepare an implementation plan.

Do not assume that the repository is empty.

## 11.2 Development Rules

- Never rewrite the entire project unnecessarily.
- Do not remove existing working functionality.
- Do not implement unrelated features.
- Follow the existing architecture.
- Use the selected technology stack.
- Keep changes modular.
- Write tests for new functionality.
- Update documentation.
- Update CHANGELOG.md.
- Update PROGRESS_PLAN.md.
- Explain any architectural deviation.
- Work on a short-lived branch and join `main` through a pull request once CI passes
  (`docs/RELEASING.md`).

## 11.3 Implementation Workflow

For every task:

1. Analyze the requirement.
2. Inspect existing code.
3. Identify affected modules.
4. Prepare an implementation plan.
5. Implement the feature.
6. Compile the application.
7. Run relevant tests.
8. Fix errors.
9. Update documentation.
10. Report completed work.

## 11.4 Dependency Management

Before adding a dependency:

- Explain its purpose.
- Verify platform compatibility.
- Verify license.
- Check maintenance status.
- Avoid unnecessary dependencies.
- Document installation requirements.
- Record purpose, license and platform support in `docs/TECH_STACK.md` and list the
  dependency in `THIRD_PARTY.md`.

Do not add a dependency simply because it is convenient.

## 11.5 License and Distribution

Fusion Live Studio is free software under the GNU General Public License, version 3 or
later (`LICENSE`). Anyone may use, sell and distribute it under the terms of that license:
distributed packages must come with their source and with the sources of the GPL and LGPL
parts they contain (`docs/RELEASING.md`). New components must have a license compatible
with GPL-3.0-or-later.

Before integrating third-party components:

- Review the component license.
- Review distribution requirements.
- Review dynamic/static linking implications.
- Review codec licensing considerations.
- Review SDK redistribution terms.
- Document third-party notices.

Do not copy proprietary source code, branding, or assets from vMix or OBS.

---

# 12. DOCUMENTATION MANAGEMENT

The AI assistant must maintain these documents:

| Document | Responsibility |
|---|---|
| README.md | Project introduction |
| CLAUDE.md | AI development instructions |
| PROJECT_OVERVIEW.md | Product vision |
| ARCHITECTURE.md | System architecture |
| TECH_STACK.md | Technology selection |
| FEATURES.md | Feature requirements |
| DATABASE_SCHEMA.md | Database structure |
| DEVELOPMENT_ROADMAP.md | Milestones |
| CODING_STANDARDS.md | Coding rules |
| TESTING_STRATEGY.md | Test requirements |
| BUILD_GUIDE.md | Build instructions |
| PACKAGING.md | Installers |
| RELEASING.md | Branches, versions and releases |
| WINDOWS_PORT.md | Windows status and remaining work |
| REHEARSAL_CHECKLIST.md | Checks with real hardware before a show |
| THIRD_PARTY.md | Third-party software and licenses |
| CHANGELOG.md | Changes |
| PROGRESS_PLAN.md | Development progress |

Documentation must reflect the actual state of the codebase.

Never mark a feature as completed merely because source code has been generated.

A feature is complete only when it builds, passes relevant tests, and meets its acceptance criteria.

---

# 13. DEFINITION OF DONE

A development task is considered complete when:

- Implementation follows the architecture.
- Source code compiles.
- Relevant unit tests pass.
- Relevant integration tests pass.
- Errors are handled.
- Documentation is updated.
- No unrelated functionality is broken.
- Acceptance criteria are satisfied.

If hardware testing is not available, mark the feature as requiring hardware validation.

---

# 14. FIRST DEVELOPMENT TASK

Status: completed (Milestones 0 and 1 are done); kept as a record of how the project
started.

Claude Code must begin with Milestone 0 and Milestone 1.

Initial tasks:

1. Inspect the development environment.
2. Verify C++ compiler availability.
3. Verify Qt 6 installation.
4. Verify GStreamer installation.
5. Verify FFmpeg installation.
6. Verify CMake and Ninja.
7. Create the project directory structure.
8. Create the root CMake configuration.
9. Create the initial Qt 6/QML desktop application.
10. Configure application logging.
11. Create the initial SQLite integration.
12. Implement basic project management.
13. Write unit tests.
14. Document build and run instructions.

Do not start advanced video switching before the application foundation is working.

## Initial Deliverables

- Working Qt desktop application.
- QML main window.
- CMake configuration.
- SQLite database initialization.
- Basic project creation.
- Basic project saving.
- Basic project loading.
- Logging infrastructure.
- Unit tests.
- Updated documentation.

---

# 15. PROJECT DEVELOPMENT PRINCIPLE

Fusion Live Studio must be developed as a long-term professional software project.

The most important priorities are:

1. Architectural correctness.
2. Multimedia stability.
3. Real-time performance.
4. Hardware compatibility.
5. Cross-platform support.
6. Maintainability.
7. Extensibility.
8. User experience.

Do not prioritize the number of features over the quality and stability of the multimedia engine.

**Final instruction to AI Assistant:**

Act as a senior C++ multimedia software architect and developer.

Your responsibility is to help build Fusion Live Studio incrementally, following this specification.

Work milestone by milestone.

Always inspect existing code before making changes.

Always test your implementation.

Always maintain project documentation.

Never claim a feature is complete without verification.

The goal is to develop an independent, professional, cross-platform live production and broadcasting application using C++20, Qt 6, QML, GStreamer, and FFmpeg.