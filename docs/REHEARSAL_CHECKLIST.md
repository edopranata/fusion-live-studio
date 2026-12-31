# Rehearsal Checklist

Last updated: 2026-12-14

One rehearsal in the native app, with the real devices, to close the points that tests and
offscreen runs cannot check. Each point says what to do and what should happen. The order
follows a show: set up, inputs, switching, sound, outputs, then load and shutdown.

**How to use it**

- Run the app from `build/debug` as usual, with a copy of the show project.
- Mark each point: `[x]` works, `[!]` problem (write the time and what you saw).
- After the rehearsal, *Help › Open Logs Folder* and keep the log file of the session: the
  times you noted lead to the cause.
- Points marked *(optional)* need something you may not have (a second computer, a license).

Plan about 2 hours, plus the long run at the end if you want it.

Status of every feature per platform (Mac, Windows, Linux): `PLATFORM_TEST_STATUS.md`.

## 1. Set up

- [ ] **Power and hubs.** Mac on its charger, Low Power Mode off. One capture device per USB
  hub (or a powered hub). Two devices on one bus-powered hub dropped off USB on 2026-12-13.
- [ ] **Logs folder.** *Help › Open Logs Folder* opens Finder at the log files.
- [ ] **Opened project starts stopped.** With a clip playing on Preview or Program, open the
  same project file again (*File › Open Recent*): every clip is stopped.

## 2. Inputs

- [ ] **Cam Link 4K, plugged in after the start.** With the app running, plug in the Cam Link
  (the laptop sending 1080p, Cam Link straight into the Mac). *Add Input › Camera ›
  Refresh*: it is listed; add it with sound. Picture and sound arrive (meter moves).
- [ ] **Vention HDMI capture.** Add it with sound. Picture arrives; if 1080p gives no
  picture, the input steps down to a smaller mode by itself. Sound from the HDMI source
  is heard.
- [ ] **Camera unplugged and back.** Put a camera on Program, pull its USB cable for a few
  seconds, plug it in again. The input comes back by itself within about 10 seconds, and
  it is the same camera, not the MacBook camera.
- [ ] **Camera in use elsewhere.** Open the camera in FaceTime or Teams. In *Add Input ›
  Camera* it shows "in use by another app". Close FaceTime: an input waiting for it
  starts.
- [ ] **Microphone.** Add a microphone (USB or built in). Its meter moves and you hear it on
  the monitor.
- [ ] **Files dropped from Finder.** Drop a picture, a video, a PDF and a text file on the
  Inputs panel: each becomes an input of the right kind.
- [ ] **PDF page bar.** On a PDF input: the page bar shows "page / pages"; pointing at a page
  number shows its small picture; a click goes there at once, also on Program.
- [ ] **Browser input in the native app.** Add a web page with animations. The hidden page
  window never shows on screen; the page keeps moving while the app is in the background;
  the picture is sharp (Retina); the rest of the app stays smooth. Change pages a few
  times: no white page, no crash.
- [ ] **Web presentation and clicker.** Sign in to Google Slides, Canva or PowerPoint for the
  web in a browser input (*Control Page*). The page keys under Preview/Program turn
  slides; the clicker's Page Down / Page Up turns the slides of the page on Program.
- [ ] **Window capture sound.** Capture a window of an application that plays sound
  (YouTube in a browser, a Teams call): its sound reaches the mixer.
- [ ] **Texts and green screen.** Lower third and ticker with your real texts over a camera;
  a camera with chroma key in front of a real green screen. Program stays at 60 fps (status
  bar) and the CPU figure stays reasonable.
- [ ] **Picture style.** Give an input round corners and a shadow: both show on Preview and
  Program (the offscreen check cannot draw them).
- [ ] **NDI input** *(optional: a second computer, or NDI Tools' Test Patterns)*. Add the
  NDI source: picture and sound arrive. Stop the source: the input says disconnected, and
  comes back by itself when the source runs again.

## 3. Switching, clips and replay

- [ ] **Clips.** On a video input: transport bar (play, pause, rewind, position), tile
  controls, LOOP, AUTO. CUT and AUTO with a clip: it plays on air and pauses off air.
  Hold the + / − of a stepper: the value repeats; typing a value works.
- [ ] **Replay.** In the Replay panel: IN and OUT, REPLAY LAST 8 s, the speeds (100 %, 75 %,
  50 %, 25 %), *Preview*, *Take* to Program.
- [ ] **ISO recording and MP4 copies.** Record with ISO files for two inputs: every file plays
  afterwards, and the MP4 copies are made.

## 4. Sound, by ear (headphones)

- [ ] **Channel filters.** On a microphone: gate, EQ, compressor (*FX*). Each change is heard.
- [ ] **Buses on a stream.** Send an input only to bus A, and the stream from bus A: a
  recording or the stream carries only that sound.
- [ ] **No break when inputs change.** Play music on Program; add and remove another input
  with sound. The music goes on without a gap.
- [ ] **An input that stops does not delay the others.** Play music (a playlist) on Program,
  next to an NDI input from another computer and a remote guest. Stop the NDI source (or
  quit Fusion on the other computer) and mute the guest's microphone for about 30 s, then
  bring both back. The music goes on without lag or a jump. In the log: "Audio of input …
  stopped coming" once per stop, and "Timing of the audio mix" stays at about 4 ms (it was
  about 50 ms while an input had stopped).
- [ ] **Own voice without delay** *(sound card with direct monitoring)*. Set up as in
  `AUDIO_MONITORING.md`: your voice is heard once and without delay, music from bus A in the
  headphones, the microphone in a recording.
- [ ] **Caller on a phone** *(phone on the sound card)*. Set up the mix-minus as in
  `AUDIO_MONITORING.md`: the caller hears you and the clips without their own voice, you hear
  the caller, and the caller is in a recording.
- [ ] **Picture and sound together.** Record a few seconds of a clap in front of a camera with
  its microphone. In the recording, the clap is heard when the hands meet.

## 5. Outputs

- [ ] **Fullscreen on the external display.** *FULLSCREEN*: Program fills the external
  display. With a Teams room window on the same display, the output stays above it. Esc
  closes it.
- [ ] **Display unplugged.** With the fullscreen output open, unplug the display: the output
  closes and the app says so.
- [ ] **YouTube bitrate.** Stream a still picture to YouTube for a minute: YouTube Studio shows
  no low-bitrate warning.
- [ ] **NDI output** *(optional)*. *NDI*: Program shows in NDI Studio Monitor (or as NDI
  Virtual Camera in Teams), with sound.
- [ ] **FRAMES LOST warning.** Load the Mac with many encoders at once (stream, REC, ISO files,
  replay buffer): if frames are lost, **FRAMES LOST** shows in the top bar, and goes away
  when the load is lower.

## 6. Load and shutdown

- [ ] **Closing while busy.** With a stream, a recording and the replay buffer running, quit
  the app. It closes within a few seconds (it asks first while live), and the recording
  file plays to its end.
- [ ] **Long run** *(optional, 2 hours or more)*. Stream (or record) a show-like setup: the
  status bar keeps 60 fps, *Network* stays steady, CPU and RAM do not keep rising. The log
  has a health line every 30 s to compare the start and the end.

## Already seen working

Used in the user's own shows and tries, so not repeated here: streaming to YouTube and
Facebook at once, Teams window input, Program as NDI Virtual Camera in Teams, IP camera with
PTZ and its sound, Program layers and Restore Layers, text inputs on air, multiview on a
second display, T-bar, pre-flight check, LUFS meter, interface size and countdown.

Not part of this rehearsal: Microsoft PowerPoint as the slide converter (needs a licensed
PowerPoint), and the parts deferred to Windows (virtual camera, remote guest, MIDI).
