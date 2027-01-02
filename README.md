# Fusion Live Studio

Desktop software for live video production: switch cameras, videos, slides and graphics,
mix the sound, stream to several platforms at once and record, on one computer.
Built with C++20, Qt 6 / QML, GStreamer and FFmpeg.

![Main window: Preview and Program, transitions, inputs and audio mixer](website/src/assets/screenshot.webp)

> **Status:** early release (0.6). Used for real shows on macOS (Apple Silicon). Windows and
> Linux build and pass the tests in CI; Windows has an installer and is being tried at shows
> (see [docs/WINDOWS_PORT.md](docs/WINDOWS_PORT.md)). Per-feature status:
> [docs/FEATURES.md](docs/FEATURES.md).

## Features

- **Switching:** Preview / Program with CUT, AUTO and T-bar; scenes with layers
  (picture-in-picture, chroma key, crop); eight overlay layers over Program; multiview and
  full-screen output; MIDI controller (macOS, Windows).
- **Inputs:** cameras and capture devices, IP cameras (RTSP) with PTZ control (ONVIF), NDI in
  and out, video and sound files, images, web pages, PDF and PowerPoint slides, text
  graphics (ticker, lower third, clock, countdown, credits), image slideshows, audio
  playlists, audio visualizer, window capture (macOS, Windows), remote guests on the local
  network (by a link or its QR code).
- **Sound:** mixer with audio-follows-video, solo, buses; gate, EQ, compressor, pan, delay;
  limiters; loudness meter (LUFS); monitoring.
- **Output:** up to five stream destinations (RTMP, RTMPS, SRT) with reconnection; recording
  in MKV or MP4, ISO files per input; instant replay with slow motion; hardware encoders;
  Program as a virtual camera in Teams, Zoom and browsers (Windows 11).
- **Show safety:** pre-flight check, autosave and crash recovery, countdown, frame-loss
  warnings, stream keys in the system keychain.

## Download

Packages are on the [Releases](../../releases) page. macOS: Apple Silicon, macOS 26 or
newer; copy the application from the disk image to *Applications*.

The package is not notarized by Apple yet, so macOS blocks its first start ("Apple could
not verify …"). Do not move it to the Trash; allow it once:

1. Open the application once; macOS says it was "Not Opened": click **Done**.
2. Open **System Settings › Privacy & Security**, scroll to *Security* and click
   **Open Anyway** next to "Fusion Live Studio" (shown for about an hour after the try).
3. Confirm with **Open Anyway** and your password. Later starts open normally.

Windows 10 (1809) or 11, x64 (from 0.2.0): run the *Setup* file. It is not
signed yet, so SmartScreen may say it protected your PC: click **More info**, then
**Run anyway**.

See [docs/PACKAGING.md](docs/PACKAGING.md).

## Build from source

```bash
# macOS
brew install cmake ninja pkg-config qt gstreamer libnice-gstreamer googletest qtkeychain
cd apps/desktop
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
open build/debug/app/FusionLiveStudio.app
```

Windows, Linux and details: [docs/BUILD_GUIDE.md](docs/BUILD_GUIDE.md).

## Repository layout

| Path | Contents |
|---|---|
| [apps/desktop/](apps/desktop/) | The application for macOS, Windows and Linux (C++20, Qt 6, GStreamer): sources, tests, scripts |
| [website/](website/) | The project website (Vue 3 + Vite, GitHub Pages) |
| [docs/](docs/) | Documentation of the whole project |

Further applications (e.g. an Android app that sends its screen to the desktop
application) get their own folder under `apps/`.

## Documentation

| Document | Purpose |
|---|---|
| [PROJECT_OVERVIEW](docs/PROJECT_OVERVIEW.md) | Product vision and scope |
| [ARCHITECTURE](docs/ARCHITECTURE.md) | Layers, modules, threading, design decisions |
| [FEATURES](docs/FEATURES.md) | Features and their status |
| [BUILD_GUIDE](docs/BUILD_GUIDE.md) | Build and run instructions |
| [PACKAGING](docs/PACKAGING.md) | Installers |
| [RELEASING](docs/RELEASING.md) | Branches, versions and how to make a release |
| [WINDOWS_PORT](docs/WINDOWS_PORT.md) | Windows status and remaining work |
| [TECH_STACK](docs/TECH_STACK.md) | Technologies, versions and licenses |
| [THIRD_PARTY](THIRD_PARTY.md) | All third-party software and its licenses |
| [DATABASE_SCHEMA](docs/DATABASE_SCHEMA.md) | Project file format and JSON configuration |
| [DEVELOPMENT_ROADMAP](docs/DEVELOPMENT_ROADMAP.md) | Milestones and acceptance criteria |
| [CODING_STANDARDS](docs/CODING_STANDARDS.md) | Code rules |
| [TESTING_STRATEGY](docs/TESTING_STRATEGY.md) | What and how we test |
| [CHANGELOG](docs/CHANGELOG.md) | Changes |
| [PROGRESS_PLAN](docs/PROGRESS_PLAN.md) | Current status per milestone |

## License

Fusion Live Studio is free software: you can redistribute it and/or modify it under the
terms of the GNU General Public License as published by the Free Software Foundation,
either version 3 of the License, or (at your option) any later version. See
[LICENSE](LICENSE). Third-party components keep their own licenses
([THIRD_PARTY.md](THIRD_PARTY.md)).

NDI® is a registered trademark of Vizrt NDI AB.
