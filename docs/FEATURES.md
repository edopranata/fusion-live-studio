# Features

Status values: **Done** (built, tested, acceptance criteria met) · **Partial** ·
**Planned** · **Needs hardware validation**.

Full requirement lists per module are in the master specification
([writing-block.md](../writing-block.md), section 4). This table tracks status.

| Module | Milestone | Status | Notes |
|---|---|---|---|
| Application shell (main window, dark theme, menus, status bar) | M1 | Done | Panels are resizable (SplitView); docking is planned |
| Project management (new, open, save, save as, close, recent) | M1 | Done | `*.flsproj` SQLite file; unsaved-changes prompt |
| Project settings (name, resolution, frame rate) | M1 | Done | Presets 720p/1080p/2160p, 24–60 fps in UI; model supports rational rates |
| Configuration export (JSON) | M1 | Done | Import exists in code, no UI yet |
| Application settings persistence | M1 | Done | Recent projects, last folder, default format |
| One application at a time: a second start brings the open window to the front (and opens a project file given to it) | M9 | Implemented (needs a check on Windows) | Local socket per user and data folder |
| Android camera app (*Fusion Live Camera*, `apps/android`): a phone films for the show as a remote guest (WebRTC), with ON AIR and the show's picture and sound | A1 | Implemented (needs a check with a phone) | Guest link pasted or shared from a chat; host certificate trusted on first use and pinned; landscape; see `docs/ANDROID.md` |
| Logging | M1 | Done | File + console, rotation, secret redaction |
| Inputs: test pattern, video file (loop), image | M2 | Done | GStreamer pipelines; live thumbnails |
| Inputs: camera | M2 | Done (built-in camera; USB cameras on Windows) | Discovery, capture-format choice, hot-plug reconnect. Windows: a USB-C camera, Cam Link and OBSBOT Tiny 2 with its microphone checked (2026-12-16, 2026-12-23); unplug/replug needs hardware validation |
| Input management (add, remove, rename, enable/disable, reconnect, status) | M2 | Done | Saved in the project |
| Clip playback: paused first frame, play/pause/restart/seek, remaining time, loop, audio on/off | M5b | Done | Transport bar under Preview and under Program (M7b), compact controls on tiles |
| Clip auto play on air, pause and rewind off air (per clip) | M5b | Done | Inputs and scene layers; live sources always run |
| Preview monitor showing a selected input | M2 | Done | Click a tile or press 1–9 |
| Inputs: capture of a whole screen | M7+ | Planned | Windows: see M7j |
| Live Switcher: Preview/Program, CUT, AUTO fade, T-bar, transition duration, shortcuts | M3 | Done | Program rendered by a GStreamer compositor at project format; Enter = Cut, Space = Auto, 1–9 = Preview; tally on tiles; T-bar fades by hand (M9) |
| Program output frame-rate monitoring | M3 | Done | Measured vs. target fps in the status bar; warning after 2 s below 90 % |
| Transitions: wipe, stinger | M3+ | Planned | |
| Multiview (Preview, Program, every input; labels, tally, audio meters, status) | M7b | Done (external display needs hardware validation) | *View* menu; layouts Standard and Grid; fullscreen on a chosen display or in a window |
| Keep the display awake (no screensaver or display sleep while the app runs) | M7b | Done on macOS (checked with `pmset -g assertions`); Windows and Linux need validation | On by default; *View › Keep Display Awake* |
| Fullscreen Program output on an external display or projector | M7b | Done (external display needs hardware validation) | Chosen per display in *View*; Esc closes; closes itself when the display is unplugged |
| Scenes: switchable like inputs (Preview/Program, CUT, AUTO) | M4 | Done | vMix model; Scenes panel: new, rename, duplicate, reorder, remove; double-click = Cut |
| Scene layers: order, position/size, opacity, visibility, crop | M4 | Done | Scene editor panel; drag/resize on the Preview monitor; changes apply live |
| Layout presets: full, 4 × picture-in-picture, left/right half | M4 | Done | |
| Chroma key per layer (green, blue, custom colour; similarity, smoothness) | M4 | Done | GStreamer `alpha` |
| Nested scenes, layer rotation | M4+ | Planned | |
| Audio sources: video file audio, audio input (microphone / interface), test tone | M5 | Done (mic: checked on Windows with a camera's USB microphone and a mono microphone, 2026-12-23; more devices need hardware validation) | Audio inputs are mixed, not switched (no Preview/Program, no scene layer) |
| Sound-only files as clips (MP3, WAV, AAC/M4A, FLAC, Ogg, Opus, AIFF) for a backsound | M7f follow-up | Done (checked by the user 2026-12-12) | *Add Input › Video / Audio File…*; picture made from the sound (wavescope, else goom); AFV off when added, so the music is heard while another source is on Program; playback controls and loop as for clips; the AFV button on the clip controls shows "AFV · NOT HEARD" when a playing clip is off air with AFV on |
| Audio mixer: fader, trim, mute, solo, audio-follows-video, master fader and mute | M5 | Done | Settings saved in the project; solo is live and only affects the monitor |
| Audio meters (channels post-fader, master) | M5 | Done | Peak, about 20 updates per second |
| Audio monitoring (headphones/speakers, device choice) | M5 | Done (checked by ear with Bluetooth headphones) | On by default (system default output); a machine setting, not part of the project |
| Audio buses: Master, Bus A, Bus B (fader, mute, limiter, meters); per-channel routing | M7c | Done | Stream and recording each choose a bus; the monitor hears a chosen bus |
| Channel processing: input channels (stereo, left or right only), noise gate, 3-band EQ, compressor, pan, delay 0–500 ms | M7c | Done (input channels: checked with a USB sound card, 2026-12-31) | FX dialog per channel, or *Add Input › Audio › Channels* (one jack, or two inputs for two microphones); settings saved in the project |
| Noise suppression, echo cancellation | Later | Planned | Needs a DSP library (decision D13) |
| Graphics, overlays, title designer | M4+, M7h | Partly: overlays in scenes, text inputs (M7h); scoreboard and own templates planned | |
| Streaming (RTMP, RTMPS, SRT): server, key, bitrates, encoder, keyframe interval | M6 | Done (automated against local SRT and RTMP servers; a real service needs a check) | Key in the OS keychain, never in the project or the log; reconnects after a loss (2–30 s) |
| Streaming statistics: live time, bitrate, dropped frames, reconnects | M6 | Done | Top bar and status bar |
| Warning when outputs lose frames (recording with ISO, stream, replay buffer) | M9 | Done | Top bar, while frames are lost and 10 s after; needs a check in the native app |
| Recording (MKV default, MP4): folder, bitrates, encoder, time, file size, free space | M6 | Done | MKV survives interruptions; never overwrites; stops before the disk is full |
| Hardware encoding (VideoToolbox; NVENC, Quick Sync, AMF, VA, Media Foundation where installed) with x264 fallback | M6 | Done on macOS (VideoToolbox) and Windows (NVENC: `nvh264enc` on an RTX laptop, recording at 20 Mbps, 2026-12-23); other encoders need hardware validation | Separate encoder per output |
| Resource monitoring (CPU, memory of the app) | M6 | Done | Status bar, every 2 s; CPU as a share of all cores ("8% of 14 cores"), the tooltip also gives % of one core |
| ISO recording (cameras, clips, test patterns; own file per input) | M7a | Done | Chosen per input in Output Settings; same recording settings |
| MP4 copy of MKV recordings (remux, no new encoding) | M7a | Done | Option in Output Settings; the MKV is kept |
| Instant replay: rolling program buffer, IN/OUT, replay last n seconds, clip list; back to the previous source when a replay ends | M7a | Done | Replay input (one per project); buffer 10–600 s on disk; the return can be turned off in the Replay panel |
| Slow motion (75 %, 50 %, 25 %) | M7a | Done | Audio muted below 100 % |
| Multiple stream destinations (main + up to 4; own encoder, key, reconnection and statistics each) | M7f | Implemented (user check with real services pending) | Output Settings › Additional Destinations; STREAM starts all enabled; stop or restart one in the Stop Streaming dialog |
| NDI input (video and audio of a source on the network), discovery, reconnection | M7d | Implemented (needs NDI runtime for validation) | *Add Input › NDI Source*; discovery starts only when that menu opens; without the NDI runtime the menu says what to install and offers *Get NDI Runtime* (NDI's download) |
| NDI output (Program video and master audio, uncompressed) | M7d | Done (macOS: in Teams through NDI Virtual Camera; Windows: NDI Studio Monitor) | NDI button in the header; name in Output Settings (machine setting); off at every start; *Get NDI Runtime* there without the runtime. Checked on Windows (2026-12-24): Program picture and sound received in NDI Studio Monitor on a Mac, with the NDI 6 Runtime |
| IP camera input (RTSP): video and audio, password in the system keychain, reconnection | M7e | Implemented (needs hardware validation) | *Add Input › IP Camera (RTSP)…*, or from the PTZ camera's ONVIF stream address |
| PTZ control over ONVIF: discovery, pan/tilt/zoom, focus, auto focus, home, speeds, camera presets | M7e | Implemented; checked with a real camera (2026-12-14) | Separate PTZ Controller window (View menu, header button, PTZ button on the camera input's tile, keyboard); pan / tilt as arrow buttons or joystick (home from the joystick); PTZ bar (joystick, zoom, presets) under Preview and Program for a camera's input; follows the input on Preview; VISCA over IP later |
| PTZ camera picture settings (ONVIF imaging): image, white balance, exposure, backlight, WDR, day/night | M7e | Implemented (needs the user's check) | *Picture* page of the PTZ Controller; only what the camera offers; stored in the camera |
| Browser input (web page or HTML file): size, frame rate, transparency, extra CSS, reload, control window (mouse, keyboard) | M7g | Implemented (needs a check in the native app) | *Add Input › Browser (Web Page)…*; Qt WebEngine; page sound muted; overlay in scenes |
| Keys for web presentations: buttons in *Control Page* and under Preview/Program; clicker (Page Down/Up) to the page or document on Program; page full screen allowed | M9 | Implemented (needs a check in the native app with real presentation sites and a clicker) | `PageKeysModel`, `inputs::pressPageKey` |
| Program layers 1–8 over Program, from the input tiles; position; fade | M7i | Implemented (needs a check in the native app) | Not saved; in stream, recording, replay and NDI |
| Window capture input (a window of another application, also while covered) with the application's sound | M7j | Implemented on macOS (picture checked by the user with Teams; sound needs a check) and on Windows (Windows Graphics Capture; picture checked by the user with Teams on 2026-12-22; sound: not from the new Teams app, which gives process loopback silence only; the form says how to take it from its output device) | *Add Input › Window of Another App…*; on macOS needs the screen recording permission; the window must not be minimized; the mouse pointer is left out unless chosen |
| Picture of an input: fit, fill, stretch, free box by dragging on Preview, crop | M7k | Done (checked by the user 2026-12-12) | On Preview, Program and Program layers; not in scene layers, tiles and ISO files |
| Style of an input's picture: border (width, colour), round corners, shadow, opacity, mirror | M9 | Done (needs a check in the native app) | Same places as the picture; the shadow only shows over other pictures (Program layers); arrow keys move the picture while adjusting |
| Application settings: window at start (windowed, maximized, fullscreen), open the last project | M7k | Done (checked by the user 2026-12-12) | *Settings › Application Settings…*; machine setting `start`, fullscreen by default |
| Interface size (80–150 %), countdown to the start of the show beside the clock, Help › Open Logs Folder | M9 | Done (tried by the user 2026-12-14) | Size changes at once, pictures sent out unchanged; countdown: click the clock |
| Output folder (default Movies/Fusion Live Studio), Program snapshot (PNG), cache and logs (size, clear, delete old logs) | M9 | Done (tried by the user 2026-12-14) | *Application Settings*, *Snapshot* on the Program monitor, *Settings › Cache and Logs…* |
| Fullscreen output stays above other applications | M7j | Implemented on macOS (external display needs hardware validation) | On by default; *View › Keep Fullscreen Output on Top* |
| Text inputs: ticker, highlight, lower third, plain text, timer, countdown, clock; picture or video background with opacity; nine positions or dragged to any place; live editing | M7h | Implemented (needs a check in the native app) | *Add Input › Text*; needs Qt WebEngine; drawn at 30 fps |
| Credits roll: names rolling up over the closing video (transparent), rich text editor, headings and role — name columns; rolls on air (Program, layer or scene), speed and time left under the monitors | M9 | Implemented (needs a check in the native app) | *Add Input › Text › Credits*; a text input with a clip's transport |
| Add inputs by dropping files on the Inputs panel | M7l | Needs a check in the native app | Video, audio and image files, several at once |
| Inputs: PDF, with clickable pages | M7l | Implemented (checked on Windows by the user, 2026-12-23) | *Add Input › PDF or PowerPoint…* or drop; page bar under Preview and Program; needs Qt PDF; no password-protected files |
| Inputs: PowerPoint (.pptx), with clickable slides | M7l | Implemented (checked by the user) | Built-in converter (needs Qt WebEngine) or Microsoft PowerPoint (macOS, with license), chosen in the application settings; no animations |
| PowerPoint: missing fonts downloaded (free ones), replaced ones named | M7l | Implemented (checked by the user) | Google Fonts; can be switched off; Microsoft's own fonts are never downloaded |
| MIDI controller: one port per machine (also virtual ports: IAC Driver, loopMIDI), learn mode for CUT, AUTO, Preview 1–9, master and channel 1–8 faders and mutes; opened again when it is plugged in later | M7 | Implemented (needs a check with a controller or a virtual port) | *Settings › MIDI Controller*; macOS (CoreMIDI) and Windows (winmm); not on Linux yet; mappings kept per machine |
| Remote guest, part 1 (local network): a guest joins from a browser by a link with camera and microphone; a source like a camera (Preview, Program, mixer channel with mute, ISO recording); disconnect; the input waits for the guest again | M7 | Implemented (needs a check with a phone or a second computer) | *Add Input › Network › Remote Guest*; the guest confirms the self-signed certificate once; internet guests come later |
| Remote guest, part 2: the guest sees Program and hears the mix-minus (master without their own sound), ON AIR mark, camera and microphone choice on the guest page (also during the call), the guest's camera quality chosen by the host (480p, 720p, 1080p), several guests at once | M7 | Implemented (needs a check with a phone) | Return picture 640 pixels wide (VP8, 0.8 Mbit/s), sound Opus 64 kbit/s; headphones keep the show's sound out of the guest's microphone (the browser's echo cancellation helps) |
| Virtual camera | M7o | Windows 11: implemented 2026-12-26, seen in Teams (dev build); installer check pending. macOS, Linux: not built | CAMERA button in the header: Program as the camera "Fusion Live Studio" (1080p or 720p, 30 or 60 fps, chosen by the other application), picture only. macOS virtual camera needs a paid Apple Developer account and Xcode (use the NDI output with NDI Virtual Camera) |
| Image slideshow: pictures one after the other (files or a whole folder, in order or shuffled), time per picture (default or its own), place in the frame per picture with a preview (fit, fill, stretch, box, crop; or the default), transitions (cut, fade, fade through black, push, wipe, zoom, random) and their time, loop | M9 | Implemented (needs a check in the native app) | *Add Input › Image Slideshow*; plays on air and pauses off air like a clip; previous/next picture on the tile, under the monitors and in the tile menu |
| Audio playlist: sound files one after the other without a gap (files or a whole folder), loop, shuffle; previous/next file and the file's name on the tile and under the monitors; missing files skipped | M9 | Implemented (needs a check in the native app) | *Add Input › Audio Playlist*; picture made from the sound (seven styles, see below); does not follow Program by default (a backsound); changes apply while it plays |
| Pictures of the sound (playlist, sound-only clip): LED bars, bars, mirror bars, dots, circle, neon waves, waves; in the program's shape | M9 | Implemented (needs a check in the native app) | Playlist dialog and tile menu *Sound Picture*; changes while it plays |
| Audio visualizer input: picture of a mixer bus's sound (Master, Bus A, Bus B) in the seven sound picture styles; transparent background for layers and scenes | M9 | Implemented (needs a check in the native app) | *Add Input › Other › Audio Visualizer*; no sound of its own |
| Automation (macros, scheduling) | M7+ | Planned | |
| AI production assistant | M8 | Planned | Optional; must never block the video pipeline |
