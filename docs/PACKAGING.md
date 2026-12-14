# Packaging

How to make an installer of Fusion Live Studio. Only macOS has a package script so far;
Windows and Linux follow (see "Other platforms").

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
   QML modules of `app/qml` and of `scripts/packaging/macos/qml_imports` (modules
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
- **NDI** is not shipped: users install the NDI runtime themselves (see `THIRD_PARTY.md`).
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

Releases are built on CI from a tag (`docs/RELEASING.md`): the same script on GitHub's
macOS runner, whose Homebrew targets the runner's macOS version, so that package also
runs on older macOS than a package built on the development Mac.

## Other platforms

- **Windows:** `windeployqt`, the official GStreamer MSVC runtime, an installer (NSIS,
  Inno Setup or MSIX). Not written yet.
- **Linux:** AppImage or Flatpak. Not written yet.
