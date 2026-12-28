# Platform Test Status

Last updated: 2026-12-24

What has been tried by a person on a real computer with real devices, per platform, and
what is only covered by automated tests so far. Automated tests (`ctest`) run on every
change in CI on all three platforms; this page is about the checks they cannot make. How
to check the open points on a Mac: `REHEARSAL_CHECKLIST.md`. Windows details:
`WINDOWS_PORT.md`.

## Legend

| Icon | Meaning |
|---|---|
| 🟢 | Works: tried by a person on a real computer with real devices |
| 🟡 | Not tried yet by a person: built, and automated tests pass (or no test can check it); needs a check |
| 🔴 | Problem found on this platform: open, or a fix waits for a check (see the note) |
| ⚪ | Not available on this platform (not built yet, or not planned) |

Linux: the application is built and tested in CI (Ubuntu 24.04) only; it has never been
started by a person, and there is no Linux package yet.

## Package and start

| Feature | Mac | Windows | Linux | Note |
|---|---|---|---|---|
| Package installs and the app starts | 🟢 | 🟢 | ⚪ | macOS disk image; Windows installer (2026-12-15); Linux AppImage deferred |
| Application icon (bundle, executable, installer, window) | 🟡 | 🟡 | 🟡 | PR #6; seen in the macOS debug bundle only |
| Open a project, last project at start, window mode | 🟢 | 🟡 | 🟡 | Windows: opening a project works; the start settings not tried yet |
| Recovery copy after a crash (autosave) | 🟢 | 🟡 | 🟡 | |
| Long run (hours) | 🟢 | 🟢 | 🟡 | Mac: endurance test; Windows: about 90 min with 3 IP cameras, Program steady at 30 fps, RAM steady |

## Inputs

| Feature | Mac | Windows | Linux | Note |
|---|---|---|---|---|
| IP camera (RTSP) with its sound | 🟢 | 🟢 | 🟡 | Windows: green frames after lost packets fixed (PR #5), checked 2026-12-15 |
| IP camera back after a network drop (3 quick tries, then every 30 s; Reconnect) | 🟡 | 🟢 | 🟡 | Windows (2026-12-16, a PTZ camera): stream ended, 3 tries, offline every 30 s, Reconnect brought picture and PTZ back at once (log) |
| PTZ control (ONVIF) | 🟢 | 🟢 | 🟡 | Windows: the 3 cameras connect; moving them not reported yet |
| USB camera / capture device (Cam Link, HDMI capture) | 🟢 | 🟢 | 🟡 | Windows (2026-12-16): USB-C camera 30 fps and Cam Link with a picture, each listed once and opened with `mfvideosrc`; the Cam Link gave 14 fps, the limit of a USB 2 port for uncompressed 1080p (try a USB 3 port) |
| Several USB cameras at once (MJPEG, less USB bandwidth) | ⚪ | 🔴 | 🟡 | Windows (2026-12-17): the Cam Link stopped when a USB camera was added (both uncompressed); MJPEG waits for a check. macOS cameras are not opened as MJPEG |
| Delay per input (picture and its sound) | 🟢 | 🟡 | 🟡 | Mac (2026-12-16): the built-in camera at 500 ms showed movements about half a second late, at 30 fps (user, log); lining up a USB-C camera with an IP camera at 230 ms still to try; holding the delay buttons down opened the camera again at each step (sound broke for seconds): now changed live, waiting for a check |
| One camera in two inputs (shared, opened once) | 🟢 | 🔴 | 🟡 | Mac (2026-12-16): the built-in camera in two inputs, the second shares the first (log); Windows: the two inputs took the camera from each other; sharing waits for a check |
| Camera plugged in or out while the app runs | 🟢 | 🟢 | 🟡 | Mac (2026-12-16): a USB camera unplugged and plugged in came back by itself, its sound too (log); Windows: the camera came back at once (log) |
| Audio device (USB microphone) plugged in again while the app runs | 🟢 | 🔴 | 🟡 | Mac (2026-12-16): the camera's microphone came back with it (log); Windows: came back only after a restart or Refresh; fix waiting for a check |
| Monitor sound after a USB device is plugged in or out | 🟡 | 🔴 | 🟡 | Windows (2026-12-16): the monitor stopped until a restart; fix waiting for a check |
| Camera in use by another application | 🟡 | ⚪ | ⚪ | macOS only (`device_in_use.mm`) |
| Microphone / audio interface | 🟢 | 🟢 | 🟡 | Mac (2026-12-16): the MacBook microphone heard on both sides after PR #23 (was right only), monitored on Bluetooth headphones (their own delay of about 0.2 s); Windows (2026-12-23): the OBSBOT Tiny 2 microphone as the camera's sound, a mono microphone with equal L and R meters (PR #23 test build); the Realtek microphone and ASIO are listed |
| Video file (clip): play on air, pause off air, transport bar | 🟡 | 🟡 | 🟡 | |
| Picture input, files dropped on the Inputs panel | 🟡 | 🟡 | 🟡 | |
| PDF input and page bar | 🟢 | 🟢 | 🟡 | Windows (2026-12-23): pages on Program, changed from the page bar |
| PowerPoint (.pptx), built-in converter | 🟢 | 🟡 | 🟡 | Checked with the user's own files (2026-12-12) |
| Page change of PDF / PowerPoint with the project's fade | 🟢 | 🟡 | 🟡 | Mac (2026-12-17): checked by the user in the dev build |
| PowerPoint converter through Microsoft PowerPoint | 🟡 | ⚪ | ⚪ | macOS only (AppleScript); needs a licensed PowerPoint |
| Browser input (web page) | 🟢 | 🟡 | 🟡 | Windows CI has no GPU: 14 page tests left out there |
| Web presentation and clicker (Google Slides, Canva) | 🟡 | 🟡 | 🟡 | |
| Text input: lower third, ticker on air | 🟢 | 🟡 | 🟡 | Windows: the ticker runs (log), on air not reported yet |
| Ticker / text background transparency | 🟢 | 🟢 | 🟡 | Windows (2026-12-23): transparent background over the video, seen with the Credits input (PR #16 test build); Windows CI draws pages without transparency (no GPU) |
| Credits roll over the closing video (layer or scene), editor, speed, time left | 🟢 | 🟡 | 🟡 | Mac (2026-12-16): tried by the user in the dev build as a layer over a video, with the editor, colour band and a half-picture column; not released yet |
| Window capture (an application's window) | 🟢 | 🟡 | ⚪ | Teams window as an input; Windows (2026-12-22): Windows Graphics Capture, tested with a window of the test process; picture checked by the user with Teams |
| Sound of a captured window | 🟡 | 🟡 | ⚪ | Windows: WASAPI process loopback; works with a test process (2026-12-23); the new Microsoft Teams app gives process loopback silence only (also known from OBS; microsoft/Windows-classic-samples#414): its sound is taken from its output device as an audio input |
| Chroma key (green screen) | 🟡 | 🟡 | 🟡 | |
| Picture of an input: fit, fill, position, crop | 🟢 | 🟡 | 🟡 | |
| Round corners and shadow | 🟡 | 🟡 | 🟡 | The offscreen check cannot draw them |
| NDI input | 🟢 | 🟢 | 🟡 | Even sound over Wi-Fi (PR #59, 2026-12-26): Windows → Mac 11.5 min and Mac → Windows 10 min on Program, sound clean by ear, 2–3 breaks of 30 ms; needs the NDI runtime (NDI Tools) |

## Switching and production

| Feature | Mac | Windows | Linux | Note |
|---|---|---|---|---|
| Preview / Program, CUT, AUTO, transitions | 🟢 | 🟢 | 🟡 | Windows: auto fade in the log |
| T-bar | 🟢 | 🟡 | 🟡 | |
| Scenes and Program layers, Restore Layers | 🟢 | 🟡 | 🟡 | |
| Replay: IN / OUT, REPLAY LAST, speeds, Take | 🟢 | 🟡 | 🟡 | Mac (2026-12-17): a replay cut, loaded, played on air and paused off air (user, log); Windows (2026-12-23): replays cut and played on air, sound in step (PR #29 test build); speeds and Take not tried yet |
| Pre-flight check, countdown, interface size | 🟢 | 🟡 | 🟡 | |
| Keyboard shortcuts | 🟢 | 🟡 | 🟡 | |

## Sound

| Feature | Mac | Windows | Linux | Note |
|---|---|---|---|---|
| Mixer, meters, monitoring on speakers / headphones | 🟢 | 🟡 | 🟡 | Windows: the log shows monitoring on the default output; not reported by the user yet |
| LUFS meter (master) | 🟢 | 🟡 | 🟡 | |
| Master output on its own device, next to the monitor | 🟢 | 🟡 | 🟡 | Mac (2026-12-17): master out on the MacBook speakers and the monitor on Bluetooth headphones at the same time (user); the chosen devices were on the default output after a start until chosen again: fixed, waiting for a check |
| "Default output" follows the system's choice while running | 🟢 | 🟡 | 🟡 | Mac (2026-12-17): the master output on "Default output" moved between Bluetooth headphones and the MacBook speakers with the system's sound settings (log) |
| Channel filters: gate, EQ, compressor | 🟡 | 🟡 | 🟡 | Needs a check by ear |
| Buses A/B and routing to a stream or recording | 🟢 | 🟡 | 🟡 | Mac (2026-12-17): tried by the user |
| An input that stops sending (failing NDI source, muted guest) does not delay the mix | 🟢 | 🟡 | 🟡 | Fixed 2026-12-26 (`AudioEngineTest.InputThatStoppedSendingDoesNotDelayTheMix`). Mac (2026-12-26): a playlist on Program next to an NDI input from Windows and a remote guest on a phone; the NDI source failed and was tried again, stopped and came back, the guest muted the microphone: the master stayed at −1 to 8 ms (was 51 ms), the music went on smoothly (user, log) |
| Audio follows video (AFV), backsound files | 🟢 | 🟡 | 🟡 | |
| Picture and sound in sync in a recording (clap test) | 🟡 | 🟢 | 🟡 | Windows (2026-12-23): clap in step in the recording and in replays, also after the output was switched (PR #29 test build) |

## Outputs

| Feature | Mac | Windows | Linux | Note |
|---|---|---|---|---|
| Stream (RTMP) to YouTube / Facebook, several at once | 🟢 | 🟡 | 🟡 | |
| Stream key kept in the OS credential store | 🟢 | 🟡 | 🟡 | macOS Keychain; Windows Credential Manager; Linux Secret Service |
| SRT stream | 🟡 | 🟡 | 🟡 | Windows: the crash on exit after an SRT stream is fixed (2026-12-22: stopped outputs now free their pipeline); the SRT loopback test runs in Windows CI again |
| Recording to a file | 🟢 | 🟢 | 🟡 | Windows (2026-12-23): two recordings started and finished cleanly (MKV) |
| Hardware encoder | 🟢 | 🟢 | 🟡 | Mac: VideoToolbox; Windows: NVENC (`nvh264enc`, 20 Mbps recording) on the RTX laptop (2026-12-23, log) |
| ISO files per input, MP4 copies | 🟡 | 🟡 | 🟡 | |
| Fullscreen Program on the external display | 🟢 | 🟢 | 🟡 | Windows: opened on the laptop's display (2026-12-15); fixed, checked on the laptop with an external display (2026-12-16) |
| Multiview on a second display | 🟢 | 🟡 | 🟡 | |
| Output stays above other applications (Teams room window) | 🟡 | 🟡 | ⚪ | Not built for Linux |
| Display unplugged while the output is open | 🟡 | 🟡 | 🟡 | |
| NDI output (NDI Virtual Camera in Teams) | 🟢 | 🟢 | 🟡 | Windows (2026-12-24): Program 1080p60 with its sound (laptop microphone, a video file) seen and heard in NDI Studio Monitor on a Mac on the same network (NDI 6 Runtime) |
| FRAMES LOST warning under heavy load | 🟡 | 🟡 | 🟡 | |
| Closing while streaming and recording | 🟢 | 🟡 | 🟡 | Mac (2026-12-17): closed while recording; the file was finished and plays (13 s, log); streaming at the same time not tried yet |

## System

| Feature | Mac | Windows | Linux | Note |
|---|---|---|---|---|
| Display does not sleep, no screensaver while the app runs | 🟡 | 🟡 | 🟡 | IOKit / `SetThreadExecutionState` / D-Bus |
| CPU and RAM in the status bar and the health log line | 🟢 | 🟢 | 🟡 | Windows: health line in the log; not compared with Task Manager yet |
| Network upload / download in the status bar | 🟢 | 🟡 | 🟡 | Windows: compare with Task Manager while streaming |
| macOS first start: Privacy & Security › Open Anyway | 🟢 | ⚪ | ⚪ | |
| Windows SmartScreen on the unsigned installer | ⚪ | 🟢 | ⚪ | |

## Not built yet (all platforms)

| Feature | Mac | Windows | Linux | Note |
|---|---|---|---|---|
| Virtual camera | ⚪ | 🟡 | ⚪ | Windows 11, built 2026-12-26: a dev build's camera "Fusion Live Studio" was shown in Teams (component registered by hand); the installer's registration needs a check. macOS needs a paid Apple Developer account; Linux not built |
| Remote guest (local network) | 🟡 | 🟡 | 🟡 | Part 1 built 2026-12-25 on the Mac: tested with a GStreamer guest and with Chromium (Qt WebEngine, test devices) on this computer; needs a check with a phone or a second computer on the network. Windows and Linux: builds on CI |
| Remote guest: return feed (Program, mix-minus, ON AIR, device choice) | 🟡 | 🟡 | 🟡 | Part 2 built 2026-12-26 on the Mac: tested with GStreamer guests (two at once) and Chromium (Qt WebEngine) on this computer; needs a check with a phone (echo, front/back camera) |
| MIDI controller | 🟡 | 🟡 | ⚪ | Implemented 2026-12-25 (CoreMIDI, winmm); macOS tested with a virtual source; needs a check with a controller or a virtual port (IAC Driver, loopMIDI); not on Linux yet |
| AI features (M8) | ⚪ | ⚪ | ⚪ | Later milestone |

## Keeping this page current

When a check is done on a real computer, change the icon, add the date to the note, and
record the result in `PROGRESS_PLAN.md`. A problem found gets 🔴 and a note; once a fix is
checked on that platform it becomes 🟢.
