# Technology Stack

## Components

| Component | Technology | Version in use (macOS dev) | Used since |
|---|---|---|---|
| Language | C++20 | Apple clang 21 | M0 |
| Desktop / UI | Qt 6 + QML (Qt Quick, Quick Controls Basic style) | 6.12.1 (minimum 6.5) | M1 |
| Video display | Qt Multimedia (`QVideoSink`, `QVideoFrame`, `VideoOutput` only) | 6.12.1 | M2 |
| Database | SQLite via Qt SQL (QSQLITE driver) | bundled with Qt | M1 |
| Configuration | JSON (Qt JSON) | — | M1 |
| Interface icons | [Lucide](https://lucide.dev) SVGs (`app/resources/icons/lucide`, only the icons in use), drawn by Qt Svg (`QSvgRenderer`) in an image provider (`app/icon_provider.*`) | Lucide 1.96.0, Qt Svg 6.12.1 | M9 |
| Build | CMake + Ninja | 4.5.1 / 1.13.2 (CMake minimum 3.25) | M0 |
| CI (Linux) | GitHub Actions, Ubuntu 24.04, GCC 13; Qt 6.8.3 installed with aqtinstall | — | M2 |
| CI (Windows) | GitHub Actions `windows-2022`, MSVC 2022 (environment by `scripts/ci/windows_msvc_env.ps1`: vswhere and `vcvars64.bat`); official GitHub actions on Node.js 24, website built with Node.js 24; Qt 6.8.3 with aqtinstall; GStreamer 1.28.9 official MSVC installer (`/TYPE=devel`); pkg-config from GStreamer, Ninja from Visual Studio, else Chocolatey or winget; QtKeychain built from source | — | M9 |
| Unit tests | GoogleTest (+ `QSignalSpy` from Qt Test) | 1.18.0 (fallback: fetches 1.17.0) | M1 |
| Web pages (browser input) | Qt WebEngine Quick (Chromium) | 6.140.0 (Homebrew); optional | M7g |
| PDF pages (document input) | Qt PDF (PDFium) | 6.140.0 (Homebrew); optional | M7l |
| Multimedia pipeline | GStreamer (core, app, video, audio, pbutils; via pkg-config) | 1.28.9 (minimum 1.20) | M2 (audio library: M5) |
| Media processing | FFmpeg | 9.0.2; used only through GStreamer's gst-libav (`avenc_aac`), not linked directly; the `ffmpeg` command-line tool also makes media for and checks the endurance test (`scripts/endurance`, not shipped) | M6 |
| Encoding / streaming | GStreamer elements: `vtenc_h264_hw` (macOS), `x264enc` (fallback), `avenc_aac`, `h264parse`, `aacparse`, `flvmux`, `mpegtsmux`, `matroskamux`, `mp4mux`, `rtmp2sink`, `srtsink`, `filesink` | 1.28.9 | M6 |
| Credential store | QtKeychain (macOS Keychain, Windows Credential Manager, Linux Secret Service / KWallet) | 0.18.0 (Homebrew); CI builds 0.15.0 from source | M6 |
| Display sleep prevention | macOS IOKit power assertion; Windows `SetThreadExecutionState`; Linux Qt D-Bus (`org.freedesktop.ScreenSaver`, GNOME session manager) | system / Qt | M7b |
| Website | Vue 3 + Vite in `website/`, published on GitHub Pages by `.github/workflows/pages.yml` (public repository only); texts in English and Indonesian (`website/src/i18n.js`) | Vue 3.5.47, Vite 8.4.3 | M9 |
| Android app (`apps/android`, Fusion Live Camera) | Kotlin, Jetpack Compose (Material 3), AndroidX Activity and Lifecycle; built with Gradle and the Android Gradle Plugin; minSdk 26 (Android 8), target 37 | Kotlin 2.5.0, Compose BOM 2026.09.00 (newer ones need compileSdk 37.1), AGP 9.5.3, Gradle 9.9.4 | A1 |
| Android WebRTC | [stream-webrtc-android](https://github.com/GetStream/webrtc-android) (prebuilt libwebrtc for Android: camera capture, VP8/H.264 hardware encoders, Opus, echo cancellation). Purpose: the guest call to the desktop's remote guest input. Maintained (GetStream, follows libwebrtc) | 1.3.10 | A1 |
| Android HTTP | [OkHttp](https://square.github.io/okhttp/) (with Okio): the guest server's requests over HTTPS with the pinned certificate | 5.5.1 | A1 |
| Android QR scanning | AndroidX CameraX (preview and image analysis of the back camera) and [ZXing](https://github.com/zxing/zxing) core (QR decoding in Java, no Google Play services; ML Kit was not taken: proprietary, needs Play services). Apache-2.0 both; all Android versions of the app | CameraX 1.7.0, ZXing 3.6.0 | A1 |
| Editor | VS Code (CMake Tools, clangd, Qt extensions) | — | M0 |

## Third-party licenses

Complete list with versions: [THIRD_PARTY.md](../THIRD_PARTY.md). The user plans to publish the
project as open source (2026-12-12); its own license is not chosen yet.

The application may be distributed commercially. Every dependency must be reviewed
before it is linked.

| Component | License | Notes for distribution |
|---|---|---|
| Qt 6 (Core, Gui, Qml, Quick, QuickControls2, Sql, Multimedia, Svg) | LGPL-3.0 (or commercial) | Link dynamically; ship Qt libraries replaceable by the user; include license text and source offer. |
| SQLite (inside Qt) | Public domain | No obligations. |
| Lucide icons | ISC; the icons derived from Feather: MIT | Purpose: the icons of the interface (buttons, tiles, menus), in place of text symbols that looked different on every system. Platforms: all (SVG files in the Qt resources, drawn by Qt Svg). Only the icons in use are copied, with the license text (`app/resources/icons/lucide/LICENSE`, shipped inside the application). Maintained (lucide-icons/lucide); taken from the `lucide-static` npm package. |
| GStreamer WebRTC (`webrtcbin`, gst-plugins-bad) with [libnice](https://libnice.freedesktop.org) (ICE) and the DTLS, SRTP, VPX and Opus plugins | LGPL-2.1+ (GStreamer); libnice LGPL-2.1 or MPL-1.1 | Link dynamically (the `gstreamer-webrtc-1.0` and `gstreamer-sdp-1.0` libraries). Purpose: remote guests (M7n). Platforms: macOS (`brew install libnice-gstreamer`: the plugin is a formula of its own), Windows (in the official GStreamer installer), Linux (`gstreamer1.0-nice`, `libgstreamer-plugins-bad1.0-dev`). Optional at build time (`FUSION_HAS_WEBRTC`): without it the remote guest input says that this build cannot receive guests. Maintained (GStreamer, libnice). |
| [OpenSSL](https://www.openssl.org) (libcrypto) | Apache-2.0 | Link dynamically. Purpose: the guest server's self-signed certificate (M7n). Already present: Qt's TLS backend and GStreamer's DTLS use it. Platforms: macOS (Homebrew), Windows, Linux (`libssl-dev`). Optional (`FUSION_HAS_OPENSSL`): without it remote guests cannot join. Maintained. |
| Media Foundation virtual camera (`MFCreateVirtualCamera`, Windows 11), Media Foundation (mfplat), WRL (Windows SDK headers) | System APIs | Part of the operating system and the Windows SDK; no obligations. Purpose: the virtual camera "Fusion Live Studio" (M7o): a media source DLL that Windows' camera service loads. Windows 10 has no such API (the camera is not offered there). Registering the DLL needs administrator rights (the installer). |
| CoreMIDI (macOS), winmm (Windows) | System frameworks | Part of the operating system; no obligations. Purpose: MIDI controller input (M7). No permission is asked. |
| IOKit, CoreFoundation (macOS), kernel32 (Windows) | System frameworks | Part of the operating system; no obligations. Purpose: keep the display awake during a production. |
| ScreenCaptureKit, AppKit, CoreMedia, CoreVideo, CoreGraphics (macOS 13 and later) | System frameworks | Part of the operating system; no obligations. Purpose: window capture input with sound, and the output window above other applications (M7j). Users must allow screen recording. |
| Windows Graphics Capture and WASAPI process loopback (Windows 10 1903 / 2004 and later), through GStreamer's `d3d11` and `wasapi2` plugins; dwmapi, version (Win32) | System APIs; the plugins are part of GStreamer (LGPL-2.1-or-later), already shipped | No new obligations. Purpose: window capture input with the application's sound on Windows (M7j). No permission is asked. |
| AVFoundation, Foundation (macOS) | System frameworks | Part of the operating system; no obligations. Purpose: whether a camera is open in another application, and a camera's place in the list GStreamer 1.28 opens cameras from (`device_in_use.mm`). Reads device state only; no camera is opened. |
| Qt D-Bus (Linux, optional) | LGPL-3.0 (part of Qt) | Same terms as the other Qt modules. Purpose: ask the desktop's screensaver service not to blank the display. Without it the app builds and warns that the display may sleep. |
| GoogleTest | BSD-3-Clause | Test-only; not distributed. |
| aqtinstall | MIT | CI-only tool that downloads official Qt binaries; not part of the application. Linux x86_64 and arm64. |
| GStreamer core/base/good | LGPL-2.1+ | Link dynamically. |
| GStreamer plugins used now | base: videotestsrc, videoconvert, videoscale, compositor, playbin, decodebin, appsrc, appsink, audiotestsrc, audioconvert, audioresample, audiomixer, volume; good: imagefreeze, videocrop, alpha, level, autoaudiosink, avfvideosrc and osxaudiosrc/osxaudiosink (macOS), jpegenc/avimux (tests only) | LGPL |
| GStreamer ugly/bad plugins | Mixed; some GPL, some patent-encumbered (e.g. x264enc is GPL) | Ship only reviewed plugins. Prefer hardware encoders (VideoToolbox, Media Foundation, VA-API/NVENC). |
| QtKeychain | BSD-3-Clause | Small library; link statically or dynamically; include the license text. Purpose: keep stream keys out of project files. Platforms: macOS, Windows, Linux (needs Secret Service or KWallet at runtime; `libsecret-1-dev` to build). Maintained (frankosterfeld/qtkeychain). Install: `brew install qtkeychain`; elsewhere `-DFUSION_FETCH_QTKEYCHAIN=ON` builds it from source. Without it the app keeps keys for the session only. |
| GStreamer bad/ugly/libav plugins used in M6 | bad: h264parse, mpegtsmux, rtmp2sink, srtsink, vtenc (applemedia); good: flvmux, matroskamux, mp4mux, aacparse; ugly: x264enc (GPL, fallback only); libav: avenc_aac (FFmpeg, LGPL build required) | Review before release; x264 must be dropped or licensed for a closed-source release. |
| GStreamer NDI plugin (gst-plugin-ndi, gst-plugins-rs) | MPL-2.0 | Purpose: NDI input, discovery and output (M7d): ndisrc, ndisrcdemux, ndisink, ndisinkcombiner, ndideviceprovider. Included in the Homebrew GStreamer; on Linux it may need a gst-plugins-rs build. It loads the NDI runtime at run time and does not contain NDI code. |
| NDI runtime (NDI SDK / NDI Tools, Vizrt NDI AB) | Proprietary (NDI SDK license) | **Not shipped and not linked**: the user installs NDI Tools or the NDI SDK (free, ndi.video); without it NDI features explain what to install and the rest of the app works. macOS (`/usr/local/lib/libndi.dylib`, named by its folder because dyld no longer searches `/usr/local/lib` for bare names, or the SDK folder; NDI Tools for Mac 6 keeps its library inside its applications, so the NDI SDK for Apple is needed, e.g. `brew install --cask libndi`), Windows (`NDI_RUNTIME_DIR_V6`), Linux (`libndi.so.6/5`). Before a release: review the NDI SDK license (redistribution, if the runtime is ever bundled) and the trademark rules ("NDI® is a registered trademark of Vizrt NDI AB" where NDI is named). |
| Qt WebEngine (WebEngineQuick; brings WebChannel, Positioning) | LGPL-3.0 / GPL (Qt part); Chromium: BSD-3-Clause and other licenses (LGPL-2.1, MPL…) | Purpose: render web pages into frames for browser inputs (M7g). Platforms: macOS, Windows (MSVC builds of Qt only), Linux. Optional: found with `OPTIONAL_COMPONENTS`. Ships with the installer: `macdeployqt` / `windeployqt` copy the library, the `QtWebEngineProcess` helper, resources and locales (roughly 150–200 MB, to be measured); the helper must be signed with the app on macOS. Include the Chromium license notices. H.264/AAC in pages needs a build with proprietary codecs (review licensing first). Security: pages run in Chromium's sandbox; update Qt WebEngine with its security releases. |
| Qt PDF (`Qt6::Pdf`) | LGPL-3.0 / GPL (Qt part); PDFium: BSD-3-Clause and Apache-2.0 | Purpose: draw the pages of a PDF for document inputs (M7l). Platforms: macOS, Windows, Linux. Optional: found with `OPTIONAL_COMPONENTS`. Comes from the Qt WebEngine sources but does not need WebEngine or Chromium's processes at run time. Include the PDFium license notices. Security: a PDF is parsed inside the app's own process; update Qt PDF with its security releases. |
| QR Code generator library 1.8.0 (Project Nayuki, `third_party/qrcodegen`, C++, built into the app) | MIT | Purpose: the remote guest link as a QR code (`guest::guestLinkQr`, drawn by the QML type `QrCode`). Two files, no dependencies, unchanged from upstream; include `LICENSE`. Platforms: all. Mature (since 2016) and small; Qt has no QR code of its own. Considered: libqrencode (LGPL-2.1, an extra library to ship). |
| pptx-renderer 1.4.0 (`third_party/pptx-renderer`, JavaScript, shipped as a Qt resource) | Apache-2.0; bundles JSZip (MIT), Apache ECharts (Apache-2.0), mtx-decompressor (MPL-2.0) and shape definitions of ECMA-376 | Purpose: draw PPTX slides for document inputs (M7l), inside Qt WebEngine; no Node.js at build or run time. Platforms: all with Qt WebEngine. Include `LICENSE`, `THIRD_PARTY_NOTICES.md` and `licenses/` with the installer. Young project (since February 2026): check updates with `SlideRendererTest`. Considered: LibreOffice (large separate installation), office2pdf (Rust; many open issues). |
| Google Fonts (service; fonts not shipped) | Fonts: OFL-1.1, Apache-2.0 or UFL-1.0 | Purpose: fonts that presentations need (M7l). Platforms: all. Optional: application setting `download_fonts`, on by default; without a connection other fonts are used. Sends font names and, as every request, the IP address: mention it in a privacy note before publishing. Only the free catalog is used (see ARCHITECTURE.md). |
| Microsoft PowerPoint (not shipped, not linked) | Proprietary; the user's own installation | Purpose: save presentations as PDF for document inputs (M7l). Platforms: macOS, by AppleScript (`/usr/bin/osascript`; permission *Automation*). Optional: the built-in converter is the default. |
| Qt Network (part of Qt) | LGPL-3.0 | Purpose: ONVIF (SOAP over HTTP) and WS-Discovery (UDP) for PTZ cameras (M7e); already a Qt module the app linked through Qt Multimedia. No further dependency: SOAP messages, WS-Security digest and XML parsing (`QXmlStreamReader`) are written in the app. |
| GStreamer rtspsrc (good), gst-rtsp-server (tests only) | LGPL-2.1+ | Purpose: IP camera input over RTSP (`uridecodebin` → `rtspsrc`, M7e). gst-rtsp-server is used only by an integration test (local RTSP server with authentication); optional: without it that test is skipped. Homebrew GStreamer includes it; Ubuntu: `libgstrtspserver-1.0-dev`. |
| FFmpeg | LGPL-2.1+ by default; GPL if built with `--enable-gpl` | The Homebrew build is GPL-3.0-or-later and includes libx264. A commercial release needs an LGPL build without GPL components. |
| GIO, glib-networking (GnuTLS module), Mozilla CA certificates (macOS package only) | LGPL-2.1+ (GIO, glib-networking, GnuTLS); MPL-2.0 (certificates) | Purpose: TLS for RTMPS in the macOS package (`scripts/packaging/macos`). Homebrew's GnuTLS reads its trust store from a fixed Homebrew path, which other Macs do not have; the package carries `cert.pem` and `gst_runtime.cpp` sets it as GIO's default TLS database (`gio-2.0` via pkg-config, already a dependency of GStreamer). Platforms: macOS; Windows and Linux use their GStreamer installation's TLS setup. |
| Vue, Vite, @vitejs/plugin-vue (website only) | MIT | Purpose: the project's website (GitHub Pages), built in CI; not part of the application or its installers. Platforms: any with Node.js 22+. Chosen by the user (2026-12-14), who works with Vue. |
| Inno Setup 6 (Windows installer) | Inno Setup License (free, also commercial) | Purpose: the Windows installer (`scripts/packaging/windows`), built on CI; the installer carries Inno's setup program. Platform: Windows (build), Windows 10 1809+ (installer). Maintained (Jordan Russell). Chosen over NSIS (more scripting) and MSIX (needs a signing certificate to install). |
| Microsoft Visual C++ runtime (Windows installer) | Microsoft redistributable license | Purpose: the C++ runtime the MSVC build needs, installed app-local beside the executable (no separate runtime installer, no administrator rights for it). |
| H.264 / HEVC / AAC | Patent licensing may apply | Review before release; OS-provided encoders can shift this burden. |

Reviewed (2026-12-24): NDI runtime download. NDI's SDK documentation (Software Distribution)
allows giving users a link to NDI's own download of its runtime; Fusion Live Studio only
links to it (installer task and *Get NDI Runtime*) and never ships it, which also keeps the
GPL package free of proprietary parts. Not yet reviewed (needed later): NDI SDK
redistribution (only if the runtime is ever bundled), MIDI library, AI model runtimes and model licenses.

Reviewed (2026-12-27): the Android app's libraries. stream-webrtc-android is Apache-2.0;
the libwebrtc inside it is BSD-3-Clause with Google's patent grant, and carries libvpx
(BSD-3-Clause), Opus (BSD-3-Clause), BoringSSL (OpenSSL/ISC) and others under permissive
licenses; AndroidX, Kotlin and OkHttp are Apache-2.0. All are compatible with
GPL-3.0-or-later. The NDI SDK is not used on Android (see A1 in `docs/PROGRESS_PLAN.md`).

## Adding a dependency

Document here and in [THIRD_PARTY.md](../THIRD_PARTY.md): purpose, license, platform support, maintenance status and install
steps. Do not add dependencies for convenience alone.
