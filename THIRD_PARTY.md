# Third-party software

Everything Fusion Live Studio uses that others made, with its license. Checked against the
build files, the linked libraries and `gst-inspect-1.0` on 2026-12-12 (macOS, Homebrew).
Purpose, platforms and reasons are in [docs/TECH_STACK.md](docs/TECH_STACK.md).

Fusion Live Studio itself is licensed under the GNU General Public License, version 3 or
(at your option) any later version (`LICENSE`, decided 2026-12-14).

This is an overview for developers, not legal advice. Versions are those of the development
machine; each installer needs its own check.

## In this repository

The only code of others in the source tree.

| Component | Version | License | Where |
|---|---|---|---|
| [QR Code generator library](https://github.com/nayuki/QR-Code-generator) (C++) | 1.8.0 | MIT | `third_party/qrcodegen` |
| [pptx-renderer](https://github.com/aiden0z/pptx-renderer) | 1.4.0 | Apache-2.0 | `third_party/pptx-renderer` |
| ↳ [JSZip](https://github.com/Stuk/jszip), with [pako](https://github.com/nodeca/pako) | 3.10.1 | MIT (JSZip: MIT or GPL-3.0) | inside `pptx-renderer.js` |
| ↳ [Apache ECharts](https://github.com/apache/echarts), with [ZRender](https://github.com/ecomfe/zrender) | as bundled | Apache-2.0; BSD-3-Clause | inside `pptx-renderer.js` |
| ↳ [mtx-decompressor](https://github.com/ChristopherVR/mtx-decompressor) | 1.4.2 | MPL-2.0 | inside `pptx-renderer.js` |
| ↳ ECMA-376 shape definitions | 5th edition | Ecma text copyright policy | inside `pptx-renderer.js` |
| Sample presentation from pptx-renderer | – | Apache-2.0 | `tests/data/slides.pptx` (tests only) |
| [Lucide](https://lucide.dev) icons (only those in use) | 1.96.0 | ISC; icons derived from [Feather](https://feathericons.com): MIT | `apps/desktop/app/resources/icons/lucide` (license text in `LICENSE` there) |

License texts: `third_party/pptx-renderer/LICENSE`, `THIRD_PARTY_NOTICES.md`, `licenses/`.

## Linked libraries

Not in this repository; installed on the build machine and linked dynamically.

| Component | Version | License | Used for | Required |
|---|---|---|---|---|
| [Qt 6](https://www.qt.io): Core, Gui, Network, OpenGL, Qml, Quick, Quick Controls 2, Sql, Multimedia, Svg | 6.12.1 (minimum 6.5) | LGPL-3.0 (or GPL, commercial) | application, user interface, project files, PTZ | yes |
| Qt WebEngine, WebChannel, Positioning | 6.140.0 | LGPL-3.0; contains Chromium (BSD-3-Clause, LGPL-2.1, MPL and others) | browser and text inputs, PowerPoint slides | no |
| Qt PDF | 6.140.0 | LGPL-3.0; contains PDFium (BSD-3-Clause, Apache-2.0) | PDF and PowerPoint inputs | no |
| Qt D-Bus | with Qt | LGPL-3.0 | Linux: no screensaver | no |
| SQLite (inside Qt Sql) | with Qt | Public domain | project files | yes |
| [GStreamer](https://gstreamer.freedesktop.org): core, base, app, video, audio | 1.28.9 (minimum 1.20) | LGPL-2.1-or-later | all video and audio | yes |
| [GLib, GObject](https://gitlab.gnome.org/GNOME/glib), gettext (libintl) | 2.90.2 | LGPL-2.1-or-later | needed by GStreamer | yes |
| GIO (part of GLib), [glib-networking](https://gitlab.gnome.org/GNOME/glib-networking) with [GnuTLS](https://gnutls.org) | with GLib; GnuTLS 3.8 | LGPL-2.1-or-later | TLS of RTMPS streams; the macOS package sets the CA certificates through GIO | macOS package |
| [Mozilla CA certificates](https://curl.se/docs/caextract.html) (`cert.pem`) | from Homebrew `ca-certificates` | MPL-2.0 | trusted certificates for RTMPS, inside the macOS package | macOS package |
| GStreamer WebRTC and SDP libraries (gst-plugins-bad, gst-plugins-base) | 1.28.9 | LGPL-2.1-or-later | remote guests | no |
| [OpenSSL](https://www.openssl.org) (libcrypto) | 3 or later (4.1.1 on the Mac) | Apache-2.0 | the guest server's certificate | no |
| [QtKeychain](https://github.com/frankosterfeld/qtkeychain) | 0.18.0 (0.15.0 when built from source) | BSD-3-Clause | stream keys and camera passwords | no |

## GStreamer plugins

Loaded at run time. "Optional" ones are used only where they are installed.

| Package | Plugins and elements used | License |
|---|---|---|
| gstreamer, gst-plugins-base | queue, filesink, appsrc, appsink, playbin, decodebin, uridecodebin, compositor, videoconvert, videoscale, videotestsrc, audioconvert, audioresample, audiomixer, audiotestsrc, volume; the pbutils library (base class of the app's sound picture element) | LGPL |
| gst-plugins-good | alpha, level, videocrop, imagefreeze, autoaudiosink, osxaudiosrc/-sink, aacparse, matroskamux, mp4mux, flvmux, splitmuxsink, rtspsrc; avimux, jpegenc (tests) | LGPL |
| gst-plugins-bad | h264parse, h265parse, mpegtsmux, rtmp2sink, wavescope, avfvideosrc, vtenc_h264_hw; srtsink (with [libsrt](https://github.com/Haivision/srt), MPL-2.0) | LGPL |
| gst-plugins-bad, optional encoders | mfh264enc, amfh264enc, nvh264enc, qsvh264enc, vah264enc, voaacenc (Apache-2.0 library), fdkaacenc (Fraunhofer FDK license) | LGPL plugins |
| gst-plugins-ugly, optional | **x264enc** with [x264](https://www.videolan.org/developers/x264.html) | **GPL-2.0-or-later** |
| gst-libav | avenc_aac with [FFmpeg](https://ffmpeg.org) | LGPL plugin; FFmpeg LGPL-2.1-or-later, **Homebrew's build GPL-3.0-or-later** |
| gst-plugins-bad, gst-plugins-good, remote guests | webrtcbin, dtlssrtpdec/-enc, srtpdec/-enc, rtpvp8depay, vp8dec (libvpx, BSD-3-Clause), opusdec (libopus, BSD-3-Clause), rtpmanager | LGPL plugins |
| [libnice](https://libnice.freedesktop.org) GStreamer plugin (`libnice-gstreamer` on macOS) | nicesrc, nicesink (ICE of webrtcbin) | LGPL-2.1 or MPL-1.1 |
| [gst-plugin-ndi](https://gitlab.freedesktop.org/gstreamer/gst-plugins-rs), optional | ndisrc, ndisrcdemux, ndisink, ndisinkcombiner, ndideviceprovider | MPL-2.0 |

## Software and services of the user (never shipped, not linked by the application)

| Component | License | Used for |
|---|---|---|
| NDI runtime (Vizrt NDI AB) | Proprietary | NDI input and output; loaded by gst-plugin-ndi. Not shipped: the Windows installer can download NDI's own runtime installer from ndi.video, and the application links to NDI's download. NDI® is a registered trademark of Vizrt NDI AB |
| [Google Fonts](https://fonts.google.com) | OFL-1.1, Apache-2.0 or UFL-1.0, per font | fonts missing for a presentation, downloaded to the user's computer; only the free catalog |
| Microsoft PowerPoint | Proprietary | optional converter for PowerPoint files (macOS) |

System parts of macOS (IOKit, AppKit, AVFoundation, Foundation, ScreenCaptureKit, CoreMedia, CoreVideo, CoreGraphics,
CoreFoundation, VideoToolbox, Keychain), Windows and Linux desktops carry no obligations.

## Only for building and testing

| Component | License |
|---|---|
| CMake; Ninja; pkg-config | BSD-3-Clause; Apache-2.0; GPL-2.0-or-later |
| [GoogleTest](https://github.com/google/googletest) 1.18.0 (1.17.0 when fetched), Qt Test | BSD-3-Clause; LGPL-3.0 |
| gst-rtsp-server (one test) | LGPL |
| [aqtinstall](https://github.com/miurahr/aqtinstall), actions/checkout, actions/cache (CI) | MIT |
| Website (`website/`, built by CI, not part of the application): [Vue](https://vuejs.org) 3.5, [Vite](https://vite.dev) 8, @vitejs/plugin-vue 6 | MIT |
| actions/setup-node, actions/configure-pages, actions/upload-pages-artifact, actions/deploy-pages (website CI) | MIT |
| [Chocolatey](https://chocolatey.org) with pkgconfiglite, Ninja (Windows CI, when missing) | Apache-2.0; GPL-2.0-or-later; Apache-2.0 |
| GStreamer official Windows installer (MSVC, runtime and development files) | LGPL-2.1-or-later, plugins as listed above |
| [Inno Setup](https://jrsoftware.org/isinfo.php) 6 (builds the Windows installer; its setup program is part of the installer) | Inno Setup License (free, also for commercial use) |
| actions/upload-artifact, actions/download-artifact (release CI) | MIT |

## Inside the Windows installer only

| Component | License |
|---|---|
| Qt 6.8.3 official MSVC binaries (the modules above, Qt WebEngine and Qt PDF included) | LGPL-3.0 |
| GStreamer 1.28.9 official MSVC binaries: its DLLs, plugins (GTK, Python and Qt plugins left out), plugin scanner, GIO modules and CA certificates; they include x264 (GPL-2.0-or-later) and FFmpeg's libraries | LGPL-2.1-or-later; GPL parts as listed above |
| Microsoft Visual C++ runtime (app-local DLLs from Visual Studio 2022) | Microsoft Visual C++ Redistributable license (redistributable files) |

## Inside the Android app only (Fusion Live Camera, `apps/android`)

| Component | Use | License |
|---|---|---|
| Kotlin standard library, kotlinx.coroutines | Language runtime | Apache-2.0 |
| AndroidX: Jetpack Compose (UI, Material 3), Activity, Lifecycle, Core | User interface | Apache-2.0 |
| [stream-webrtc-android](https://github.com/GetStream/webrtc-android) 1.3.10 | WebRTC call to the desktop (camera, encoders, Opus, echo cancellation) | Apache-2.0; the libwebrtc inside: BSD-3-Clause with patent grant, including libvpx and Opus (BSD-3-Clause), BoringSSL (OpenSSL / ISC) and other permissive parts |
| [OkHttp](https://square.github.io/okhttp/) 5.5.1 with Okio | HTTPS requests to the guest server | Apache-2.0 |
| AndroidX CameraX 1.7.0 (camera2, lifecycle, view) | Camera picture for scanning the QR code of a guest link | Apache-2.0 |
| [ZXing](https://github.com/zxing/zxing) core 3.6.0 | Reading the QR code of a guest link | Apache-2.0 |
| [Lucide](https://lucide.dev) "video" icon (launcher icon, redrawn as a vector) | Icon | ISC |

Only for building and testing the Android app: Gradle and its wrapper (Apache-2.0), the
Android Gradle Plugin and Android SDK tools (Apache-2.0; the SDK under the Android Software
Development Kit License Agreement), JUnit 4 (EPL-1.0), org.json (public domain), and in CI
actions/setup-java (MIT), android-actions/setup-android (MIT), gradle/actions (MIT).

## What this means for a release

- **Source only:** keep `third_party/pptx-renderer` and `third_party/qrcodegen` with their license files.
- **Installers** must also carry the license texts of everything they contain, name the
  versions, and say where the source of the LGPL, MPL and GPL parts is to be found. Qt and
  GStreamer stay separate libraries, so users can replace them.
- **x264 and a GPL build of FFmpeg** put the whole installer under the GPL. Fusion Live
  Studio is GPL-3.0-or-later, which is compatible with both (x264: GPL-2.0-or-later;
  Homebrew's FFmpeg: GPL-3.0-or-later), so they may stay in the installer; its release must
  still offer their sources.
- **H.264, HEVC and AAC** can need patent licenses, whatever the software license.

## Adding something

Add it here and in `docs/TECH_STACK.md` in the same change.
