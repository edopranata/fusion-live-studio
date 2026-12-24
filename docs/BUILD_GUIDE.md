# Build Guide

The desktop application lives in `apps/desktop/` of the repository: run the commands of
this guide there (`cd apps/desktop`), and read the paths relative to it.

## Requirements

| Tool | Minimum | Notes |
|---|---|---|
| C++20 compiler | Apple clang 15 / GCC 12 / MSVC 19.36 | |
| CMake | 3.25 | presets v6 |
| Ninja | 1.10 | |
| Qt | 6.5 | Core, Gui, Qml, Quick, QuickControls2, Sql, Multimedia, Test |
| GoogleTest | 1.12 | Optional; fetched automatically if missing |
| GStreamer + pkg-config | 1.20 | core, app, video dev files; plugins base + good |
| FFmpeg | — | Used through GStreamer's gst-libav (AAC encoder); the `ffmpeg` tool also runs the RTMP integration test |
| QtKeychain | 0.15+ | Stream keys in the OS keychain; optional (`-DFUSION_FETCH_QTKEYCHAIN=ON` builds it from source; without it keys last one session) |

## macOS (Apple Silicon)

```bash
xcode-select --install                     # Command Line Tools, if missing
brew install cmake ninja pkg-config qt gstreamer googletest qtkeychain ffmpeg
scripts/setup/check_environment.sh         # verifies tools and GStreamer elements
```

Full Xcode is not needed until virtual camera (system extension), signing and packaging.

## Linux (Ubuntu 24.04, verified in CI scripts)

Qt ≥ 6.5 is required; Ubuntu 24.04 ships 6.4, so Qt comes from the official Qt archives via
aqtinstall. The CI scripts do the whole setup and can be run on a machine or in a container:

```bash
scripts/ci/linux_install_deps.sh 6.8.3 ~/Qt     # apt packages + Qt 6.8.3 (x86_64 or arm64)
scripts/ci/linux_build_and_test.sh 6.8.3 ~/Qt   # configure (-Werror), build, ctest offscreen
```

Local check without a Linux machine: `docker run --rm -it -v "$PWD":/src ubuntu:24.04` and
run both scripts from a copy of `/src`. Qt Multimedia's FFmpeg backend needs `libxrandr2`
even when rendering offscreen; without it `QVideoSink` reports "Not available".

## Windows 10/11 (x64, MSVC; built in CI)

Needs: Visual Studio 2022 (Community is enough) with "Desktop development with C++", Git,
and Python 3. pkg-config comes with GStreamer and Ninja with Visual Studio; when one is
missing, the script installs it with Chocolatey or winget. The CI scripts do the rest and
can be run on a PC, in PowerShell (the GStreamer installer asks for administrator rights):

```powershell
git clone https://github.com/<owner>/fusion-live-studio.git
cd fusion-live-studio\apps\desktop
scripts\ci\windows_install_deps.ps1        # Qt 6.8.3 (C:\Qt), GStreamer 1.28.9 (C:\gstreamer), pkg-config, Ninja
```

Then, in a "x64 Native Tools Command Prompt for VS 2022" started with `pwsh` (or
`powershell`):

```powershell
scripts\ci\windows_build_and_test.ps1      # configure, build, ctest (offscreen)
```

Run the app with GStreamer's and Qt's DLLs on the PATH (the script sets them only for itself):

```powershell
$env:PATH = "C:\gstreamer\1.0\msvc_x86_64\bin;C:\Qt\6.8.3\msvc2022_64\bin;$env:PATH"
build\debug\apps\desktop\FusionLiveStudio.exe
```

Not yet on Windows (macOS only for now): window capture input, output window above other
applications, "camera in use" detection, PowerPoint converter. See `docs/WINDOWS_PORT.md`.

## Build and test

```bash
cmake --preset debug            # or: release
cmake --build --preset debug
ctest --preset debug
```

Options: `-DFUSION_BUILD_TESTS=OFF`, `-DFUSION_WARNINGS_AS_ERRORS=ON`.

## Run

```bash
open build/debug/app/FusionLiveStudio.app                      # macOS
build/debug/app/FusionLiveStudio.app/Contents/MacOS/FusionLiveStudio show.flsproj
```

Command line:

| Argument | Effect |
|---|---|
| `[project]` | Open a project file at startup |
| `--screenshot <file.png>` | Render the main window to an image and exit |
| `--help`, `--version` | |

Headless rendering: `QT_QPA_PLATFORM=offscreen FusionLiveStudio --screenshot out.png`.

## Files written by the application (macOS)

| What | Location |
|---|---|
| Settings | `~/Library/Preferences/FusionLiveStudio/FusionLiveStudio/settings.json` |
| Logs (last 20) | `~/Library/Application Support/FusionLiveStudio/FusionLiveStudio/logs/` |

Verbose logging: `QT_LOGGING_RULES="fusion.*.debug=true"`; GStreamer: `GST_DEBUG=3`.

Camera access on macOS: the app bundle declares `NSCameraUsageDescription`; macOS asks
for permission on first use. When the binary is started from a terminal or VS Code, the
permission belongs to that terminal application.

## VS Code

Open the repository folder; accept the recommended extensions (CMake Tools, clangd, Qt).
CMake Tools uses the presets of `apps/desktop` (`cmake.sourceDirectory` in
`.vscode/settings.json`); clangd reads `apps/desktop/build/debug/compile_commands.json`.
