# Windows port

Where Fusion Live Studio stands on Windows 10/11 (x64), and what is left. Status words as
in `PROGRESS_PLAN.md`. Build steps: `BUILD_GUIDE.md`.

## Builds and tests

| Item | Status |
|---|---|
| CI job (GitHub Actions `windows-2022`, MSVC 2022, Qt 6.8.3, GStreamer 1.28.9 official installer, QtKeychain from source) | Done (green since 2026-12-14) |
| Unit and integration tests on Windows | Done in CI: 550 tests with Qt WebEngine and Qt PDF (since 2026-12-14); 14 web page tests left out (below) |
| Warnings as errors (`/W4 /WX`) | Not yet: the CI job builds with warnings allowed until MSVC's warnings are cleaned up |
| App started on a real Windows PC | Started from the installer on the user's laptop (2026-12-15); further checks open |

## Open findings from CI

| Finding | Status |
|---|---|
| After an SRT stream the process ended with 0xc0000409 (fast fail) on exit; the stream itself worked. Cause: a stopped output never freed its pipeline (the pipeline's bus handler and pad probes held the output's shared state, which holds the pipeline), so `srtsink` and its SRT socket were still open when the process ended and libsrt aborted. The handlers now hold the shared state weakly; GStreamer's leak tracer shows no objects left after the output tests. The SRT test runs on Windows again | Fixed (2026-12-22, found on the user's laptop). The audio engine keeps the same reference loop (one audio pipeline left per rebuild): to be fixed after the open audio pull requests |
| Web pages (browser and text inputs) on the CI runner: Chromium has no GPU there ("Failed to create shared context") and draws pages without transparency; 14 page tests are left out in Windows CI (list in `.github/workflows/desktop.yml`). SwiftShader made it worse (25 failures) | Needs a check on a PC with a graphics card: transparent ticker, lower third and clock over video. Run the left-out tests there on the real graphics path, without a window: `QT_QPA_PLATFORM=minimal`, `QT_QUICK_BACKEND=rhi`, `QSG_RHI_BACKEND=d3d11`, then `fusion_integration_tests --gtest_filter=BrowserInputTest.*:TextInputTest.*` (2026-12-22, RTX 4070 laptop: the text and Credits page tests pass) 2027-01-01: `fusion_integration_tests` picks that path itself for page tests where a graphics card is found (`test_main.cpp`), so `ctest` passes them on such a PC (all but `ClicksForwardedFromAnotherWindowReachThePage`) |
| IP camera picture flashed green for 1-2 seconds on the user's laptop: damaged H.264 frames after lost or late RTP packets, which the Windows decoders show (VideoToolbox on macOS hides them). The depayloader now waits for a keyframe and requests one; the decoder discards corrupted frames | Fixed; checked on the user's laptop (2026-12-15): no green frames |
| Fullscreen output opened on the laptop's own display although the external display was chosen (the log named the right display). The window was moved by x, y, width and height one at a time from QML; now one `setGeometry` from C++ with the screen set first, and a check half a second later that logs where the window is and places it again if needed | Fixed; checked on the user's laptop with an external display (2026-12-16) |
| Timers fire up to a tick (about 15 ms) early: the switcher now waits out the rest of a transition (`Switcher::onTransitionTimer`) | Fixed |

## Already written for Windows

| Area | Code | Status |
|---|---|---|
| CPU and memory of the process | `src/core/resource_monitor.cpp` (`GetProcessTimes`, `GetProcessMemoryInfo`) | Builds in CI; needs a check |
| No screensaver / display sleep | `integrations/power/display_sleep_inhibitor.cpp` (`SetThreadExecutionState`) | Needs a check |
| NDI runtime | `integrations/gstreamer/gst_ndi.cpp` (`NDI_RUNTIME_DIR_V6`) | Needs a PC with NDI Tools |
| Stream keys | QtKeychain → Windows Credential Manager | Needs a check |
| Network totals in the status bar | `core::networkTotals`: `GetIfTable2` (iphlpapi), hardware interfaces without their filter layers | Test runs in CI; needs a check against Task Manager |
| Output window above other applications | `integrations/capture/window_level_win.cpp`: `SetWindowPos(HWND_TOPMOST)` | Needs a check with a meeting application on a second display |
| Window capture input with the application's sound | `integrations/capture/windows_capture.cpp`: window list with `EnumWindows`; picture with Windows Graphics Capture (`d3d11screencapturesrc`, client area, NV12 on the graphics card); sound with WASAPI process loopback (`wasapi2src`) | Picture tested with a window of the test process (`WindowsCaptureTest`, 2026-12-22; `CapturesTheWindowUntilItCloses` is left out on the CI runner, where Windows Graphics Capture fails) and checked by the user with Teams; sound: works with a test process; the new Microsoft Teams app gives process loopback silence only (known; also in OBS), so the form tells to take its output device as an audio input |
| Hardware encoders | `GstOutputSink` tries `nvh264enc`, `qsvh264enc`, `amfh264enc`, `mfh264enc`, then `x264enc` | Needs hardware (NVIDIA, Intel, AMD) |
| Cameras, microphones, speakers | GStreamer's device providers (`mfvideosrc`, WASAPI) through `DeviceMonitor`; the element comes from the device | Needs a check with real devices |

## Still macOS only

| Feature | macOS code | Windows plan |
|---|---|---|
| "Camera in use by another application" | `integrations/gstreamer/device_in_use.mm` | Not essential; maybe the capability access manager registry keys |
| Polled device lists | `DeviceMonitor` polls `avfdeviceprovider` / `osxaudiodeviceprovider` | Check whether the Windows providers report plug in / out by themselves |
| PowerPoint converter | `integrations/document/powerpoint.cpp` (AppleScript) | PowerPoint COM automation (`Presentation.SaveAs` PDF); the built-in converter works everywhere |
| Development build signing | `apps/desktop/app/CMakeLists.txt` (`codesign` on macOS) | Not needed for development |

## Installer

`apps/desktop/scripts/packaging/windows` (Inno Setup, `docs/PACKAGING.md`): Qt with Qt
WebEngine and Qt PDF, GStreamer runtime and plugins, Visual C++ runtime; built and checked
offscreen on CI, attached to releases. Not signed (SmartScreen asks once). Needs a check on
a real PC: start, cameras, microphones, a recording, a stream.

## Deferred M7 parts (to be built on Windows first)

Virtual camera, remote guest and MIDI controller (decided 2026-12-12, see
`PROGRESS_PLAN.md`). MIDI and the remote guest were built on the Mac on 2026-12-25; the
virtual camera on Windows on 2026-12-26 ("M7o" in `PROGRESS_PLAN.md`).

## Order of work

1. CI job green (build and tests).
2. Installer built on CI (done first, 2026-12-14: the user tries the app without a
   development setup).
3. The user runs the app on a Windows PC (Windows 11, laptop with an NVIDIA RTX 4070 Laptop
   GPU and an AMD Ryzen 9): start, cameras, microphones, a recording (NVENC), a stream;
   findings go into this file.
4. Window capture (written 2026-12-22; network totals and output on top: written 2026-12-14; all need a check).
5. The deferred M7 parts.
