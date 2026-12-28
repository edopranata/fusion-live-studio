# Packaging

How to make an installer of Fusion Live Studio: a disk image for macOS and an installer for
Windows; Linux follows (see "Other platforms"). Releases build both on CI
(`docs/RELEASING.md`).

## macOS: disk image

Paths are relative to `apps/desktop/`, the desktop application in the repository.

```bash
scripts/packaging/macos/package.sh            # release build, then the package
scripts/packaging/macos/package.sh --skip-build  # package build/release as it is
```

Result: `dist/FusionLiveStudio-<version>-macOS-arm64.dmg` (`dist/` is not in git). The
disk image holds the application and a link to Applications.

Needs Xcode command line tools, Homebrew with the formulas of the
[build guide](BUILD_GUIDE.md) (Qt, GStreamer, QtKeychain), `macdeployqt` (comes with Qt) and
Python 3 (standard library only).

### What the script does

1. Builds the release (`cmake --preset release`, warnings as errors).
2. Copies the application to `dist/work` and runs `macdeployqt` for Qt, its plugins and the
   QML modules of `app/qml` and of `scripts/packaging/qml_imports` (modules
   that C++ code loads from QML strings, e.g. Qt WebEngine for browser and text inputs: add
   an import there when C++ starts loading a new QML module), and adds Qt's `offscreen` platform (for
   `--screenshot` and checks of the package). Messages that `macdeployqt` "cannot resolve rpath" of
   Qt modules the application does not use (Virtual Keyboard, Qt 3D…) are harmless.
3. Copies every Homebrew GStreamer plugin to `Contents/PlugIns/gstreamer`, except the GTK
   and Python ones, and the plugin scanner to `Contents/Helpers`.
4. Copies GIO's GnuTLS module to `Contents/PlugIns/gio-modules` and the Mozilla CA
   certificates to `Contents/Resources/certs/cert.pem`, for RTMPS.
5. `bundle_dylibs.py` copies every library these files load from Homebrew into
   `Contents/Frameworks`, loads them through `@rpath`, and fails if any file still points
   outside the bundle and the system. Qt frameworks that a file still loads from Homebrew
   (the Qt WebEngine helper process) are pointed at the bundled copy, and macdeployqt's
   `@executable_path/../Frameworks/` names become `@rpath/` (the helper process has its own
   executable). Every `@rpath` name must resolve through the file's own rpaths. Qt plugins
   whose modules macdeployqt did not copy (virtual keyboard, Qt 3D, Timeline,
   StateMachine: not used) are removed with their QML module folders.
6. Copies the license texts to `Contents/Resources/licenses`.
7. Signs ad hoc (`codesign --sign -`) and makes the disk image (`hdiutil`, UDZO).

### At run time

`initializeGStreamer()` (`integrations/gstreamer/gst_runtime.cpp`) sees the package layout
(`Contents/PlugIns/gstreamer` next to the executable) and, before `gst_init`, sets:

| Variable | Value |
|---|---|
| `GST_PLUGIN_SYSTEM_PATH_1_0` | `Contents/PlugIns/gstreamer` (only the bundled plugins) |
| `GST_PLUGIN_SCANNER_1_0` | `Contents/Helpers/gst-plugin-scanner` |
| `GST_REGISTRY_1_0` | `registry.bin` in the application's cache folder |
| `GIO_MODULE_DIR` | `Contents/PlugIns/gio-modules` |

After `gst_init` it makes the bundled `cert.pem` GIO's default TLS database: Homebrew's
GnuTLS looks for certificates at a fixed Homebrew path, which other Macs do not have.
The log says "Using the GStreamer of the application package". A build run from
`build/` does none of this.

### Checking a package

Copy the application out of the disk image to a scratch folder and run it with the
offscreen platform, a scratch home (see `CLAUDE.md`) and `--screenshot <file.png>
<project>`; while it runs, `lsof -p <pid>` (and of its `QtWebEngineProcess` children) must
list no library under `/opt/homebrew`. Use a project with a text or browser input: those
start Qt WebEngine's helper processes. Checked on 2026-12-14 (version 0.1.0): inputs, audio
levels and the replay buffer (encoder) worked, GnuTLS loaded from the package; text inputs
loaded their pages; 407 libraries of the app and its helpers, none from Homebrew. On a Mac
without Homebrew and with a real RTMPS destination: needs a check.

### Limits

- **Apple Silicon, and the macOS version Homebrew built for.** Homebrew's libraries are
  built for the macOS of the build machine (`otool -l … | grep minos`: 27.0 on 2026-12-14);
  the package does not start on older macOS. For older Macs build against the official GStreamer framework and the
  Qt online installer, which target older macOS versions.
- **Ad hoc signature, no notarization.** macOS blocks the first start of an application
  downloaded from the internet ("Apple could not verify …"). Allow it once in System
  Settings › Privacy & Security › *Open Anyway* (steps in the README); since macOS 15,
  right-click › Open no longer does this. A Developer ID certificate (paid Apple Developer
  Program) and `notarytool` remove the step.
- **Permissions** (camera, microphone, screen recording, automation) are asked again for the
  package, as it is a different application from the build in `build/`.
- **NDI** is not shipped: users install the NDI runtime themselves (see `THIRD_PARTY.md`);
  *Get NDI Runtime* in the app opens NDI's download.
- **Size:** disk image about 250 MB; the application about 600 MB unpacked (libraries
  400 MB, mostly Qt WebEngine and what the GStreamer plugins need; plugins 180 MB).

### Licenses: before any public release

The package contains Homebrew's x264 (GPL-2.0-or-later) and a GPL build of FFmpeg (in
gst-libav): **the package as a whole falls under the GPL**. Fusion Live Studio is
GPL-3.0-or-later (decided 2026-12-14), which is compatible with both, so they may stay. A
release must still say where the sources of the LGPL, MPL and GPL parts are (for example,
links in the release notes to the source releases of Qt, GStreamer, x264 and FFmpeg of the
versions in the package). See `THIRD_PARTY.md`, "What this
means for a release".

### Releases

Releases are built on CI from a tag (`docs/RELEASING.md`, `.github/workflows/release.yml`;
pull requests that change the packaging build the packages too, as artifacts of the run):
the same script on GitHub's macOS runner, whose Homebrew targets the runner's macOS version, so that package also
runs on older macOS than a package built on the development Mac.

## Windows: installer

Paths are relative to `apps/desktop/`. In an MSVC developer shell (x64 Native Tools), after
`scripts/ci/windows_install_deps.ps1` (Qt with WebEngine and PDF, GStreamer) and with
Inno Setup 6:

```powershell
scripts\packaging\windows\package.ps1              # release build, then the installer
scripts\packaging\windows\package.ps1 -SkipBuild   # package build\release as it is
```

Result: `dist\FusionLiveStudio-<version>-Windows-x64-Setup.exe`. It installs into Program
Files (or, if the user chooses, for the current user only) with a Start menu entry and an
uninstaller.

### What the script does

1. Builds the release (`cmake --preset release`, without tests).
2. Copies the executable and the virtual camera's component `fusion_vcam.dll` to
   `dist\work` and runs `windeployqt` with the QML modules of
   `app/qml` and `scripts/packaging/qml_imports` (as on macOS); adds Qt's `offscreen` platform.
3. Copies GStreamer's DLLs next to the executable (Windows finds a plugin's DLLs in the
   application folder; Qt's own copies are kept), the plugins to `lib\gstreamer-1.0` (not the
   GTK, Python and Qt ones), `gst-plugin-scanner.exe`, the GIO modules (`lib\gio\modules`,
   TLS for RTMPS) and `etc\ssl\certs\ca-certificates.crt`. `gst_runtime.cpp` points
   GStreamer and GIO at them when it finds `lib\gstreamer-1.0` beside the executable.
4. Copies the Visual C++ runtime DLLs app-local, and the licenses (`licenses\`).
5. Checks the folder (`check_package.ps1`): started offscreen with `--screenshot` and a PATH
   of only Windows, the log must say "Using the GStreamer of the application package", the
   GStreamer registry must hold the plugins and the screenshot must exist. The same script
   checks an installed copy: `check_package.ps1 -Folder "C:\Program Files\Fusion Live Studio"`.
   It also checks that `fusion_vcam.dll` needs no DLL of Qt, GStreamer or the Visual C++
   runtime (it runs in Windows' camera service).
6. Makes the installer (`fusion_live_studio.iss`). An update replaces the `lib` and `qml`
   folders, so no plugin of an older version stays. An installation for all users
   registers `fusion_vcam.dll` (Inno Setup `regserver`: the class of the media source under
   `HKLM\Software\Classes\CLSID`), the uninstaller removes the registration. While an
   application uses the camera, Windows' camera service holds the file; it is then replaced
   or deleted at the next restart.

### Limits

- **Not signed.** Windows SmartScreen may say it protected the PC: *More info › Run
  anyway*. A code signing certificate removes this.
- **NDI** is not shipped. When no NDI 6 runtime is installed (`NDI_RUNTIME_DIR_V6`), the
  installer offers the task *Download and install the NDI Runtime* (unchecked): Inno Setup's
  download page fetches NDI's own installer from `https://ndi.link/NDIRedistV6` and runs it
  (not silent: it shows NDI's license and asks for elevation). A failed download only shows a
  message; the installation goes on.
- **Virtual camera** only for an installation for all users on Windows 11. A per-user
  installation cannot register it (machine registry); the CAMERA button then explains how to
  get it.
- **Hardware encoders** come from the GStreamer plugins (`nvh264enc`, `qsvh264enc`,
  `amfh264enc`, `mfh264enc`); they need the graphics card's driver. Without one, x264.

## Application icon

The icon's source is `app/resources/icon/fusion_live_studio.svg`. After a change, run
`scripts/packaging/make_icons.sh` (macOS: needs `rsvg-convert` from librsvg, `iconutil` and
`python3`) and commit the generated files next to it: `FusionLiveStudio.icns` (bundle icon,
`MACOSX_BUNDLE_ICON_FILE`), `FusionLiveStudio.ico` (Windows executable through
`app/resources/fusion_live_studio.rc`, and the installer's `SetupIconFile`) and
`fusion_live_studio_256.png` (window icon, `:/icon/` in the Qt resources).

## Other platforms

- **Linux:** AppImage or Flatpak. Not written yet.
