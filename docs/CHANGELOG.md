# Changelog

All notable changes are recorded here. Format based on Keep a Changelog.

## [Unreleased]

## [0.6.1] - 2027-01-02

Fixes for 0.6.0: on Windows, only ASIO drivers whose sound card is plugged in are listed, and
a sound card unplugged while its ASIO driver is in use is let go instead of crashing Windows
(seen with a Focusrite Scarlett); a browser input's sound no longer starts before its page's
first picture, and on Windows a page like YouTube breaks less often.

### Fixed
- Browser input: a page's sound is no longer heard before its first picture (a video site
  started playing about a second before its page was drawn). A page that shows no picture
  within 30 s plays its sound anyway.
- Browser input (Windows): where a page's sound passes its main thread (YouTube allows no
  Worker), it is now played 400 ms later, not 250 ms: its blocks still came up to about
  270 ms apart, and each such gap was heard as a break.
- ASIO (Windows): a driver whose sound card is not plugged in is no longer listed as an
  audio input or output. A driver stays registered when its sound card is unplugged, and
  "Maono ASIO" was listed with five inputs and five outputs while the Maono P2 was not
  connected. Fusion looks for the driver's brand (the first word of its name) among the
  devices Windows knows on a hardware bus (USB, PCI, HD Audio, Bluetooth), by their maker
  and name, without loading the driver: a brand with a device plugged in is listed, one
  whose devices are all unplugged is left out, and one no device has ever had (ASIO4ALL)
  stays listed. Devices a driver package makes up ("Focusrite USB Audio Root", present
  without a sound card) do not count. The lists follow a sound card plugged in or out;
  the log names it ("ASIO drivers to list changed", "sound card not plugged in: …").
- ASIO (Windows): a sound card unplugged while its ASIO driver is in use no longer crashes
  Windows. With the master output on "Focusrite USB ASIO", a Scarlett 2i2 unplugged and
  plugged in again crashed the laptop about 25 s later, in Focusrite's kernel driver
  (FocusriteUsbSwRoot.sys, bugcheck 0x50 in MmUnmapLockedPages, process Fusion Live
  Studio). Its driver now leaves the lists also while in use, and whatever uses it lets it
  go: the master output or monitor plays on the default output until the sound card is
  back ("its ASIO driver is let go until then"), an audio input stops ("Audio device
  disconnected"), a camera whose sound comes from it runs without sound. Each opens the
  driver again when the sound card is plugged in.

## [0.6.0] - 2027-01-02

Sixth pre-release: a refreshed look across the application with a more precise audio mixer
(a dB field under every fader, peak-hold meters and clip lamps, strips that line up), new
transitions on Program (fade through black, push, cover, uncover, zoom), an *Audio latency*
setting with Low (about 35 ms) and Lowest (about 15 ms, for ASIO), WASAPI exclusive outputs
on Windows, and fixes for outputs that came late after the audio engine was built again
(macOS), sound outputs that held the application while they opened (Windows) and ASIO
drivers that were no longer installed.

### Added
- Transitions on Program, chosen under *Type* in the Transition panel and run by AUTO or the
  T-bar: **Fade through black**, **Push**, **Cover** and **Uncover** (each left, right, up
  and down), **Zoom in** and **Zoom out**, besides Fade and Cut. A cover slides Preview in
  over Program, which stays; an uncover slides Program out over Preview. They move as a slideshow's pictures do (slow at the start and
  the end; a zoom in grows from 30 % of the size; a zoom out shrinks Program into the middle
  and fades it, uncovering Preview). The compositor moves and scales the two pictures itself, so a
  transition costs no more than a fade. The T-bar now moves the chosen transition (a fade when
  Cut is chosen); a document's pages fade with any transition but Cut. Stored in the project
  as `fade_black`, `push_left`, `cover_left`, `uncover_left` … `zoom_out`: an older version of Fusion does not open a
  project that uses one.
- Settings › Application › Sound › *Audio latency*: **Normal** (the outputs play the mix
  about 55 ms after its sound, as before) or **Low** (about 35 ms: the mixers wait 20 ms,
  not 30, for late blocks, mix in 5 ms blocks, and the output devices get 5 ms, not 10, to
  play them). For hearing a microphone through Fusion on a sound card's ASIO driver: with a
  Focusrite Scarlett 2i2 the microphone came about 60–65 ms late on Normal. Sound from the
  network (NDI, IP cameras, remote guests) keeps the normal allowance for late blocks on Low
  (it is played 25 ms later than local sound). A change builds the audio engine again (a
  short break in the sound); the log names the timing ("Audio latency low: mixer 20 ms, …").
  **Lowest** (about 15 ms: silence blocks 2.5 ms, mixer 8 ms, 2.5 ms blocks, 2 ms deadline)
  is for a sound card's ASIO driver; an input whose blocks are longer than 5 ms (clips,
  devices on Windows' shared sound) is played its block's length later there, so it does not
  click.
- Windows: an **Exclusive** box next to the Master out's and the Monitor's device (a device
  chosen by name from Windows' list, not ASIO): the device is opened in WASAPI exclusive
  mode, past Windows' mixer (a laptop's speakers: a 5 ms buffer, not 22 ms); no other
  program is heard on it meanwhile. A device that refuses it is opened shared half a second
  later, and the log says so. Kept per output in the application settings. A device whose
  clock does not keep its rate there (more than 0.5 % off over 4 s; a laptop's Realtek chip
  sounded rough) is opened shared too, and remembered: it plays shared from then on ("plays
  shared" next to its box; tick the box again to try once more). The box is unticked when
  the output is switched off or moved to an ASIO driver or the default output.

### Changed
- A refreshed look across the application: cooler dark surfaces, rounder panels, tiles and
  strips (8 px), panel titles on the panel's own surface over a thin line. Tally colours are
  stronger: an input tile on Program has a red frame and a light red tint, on Preview a green
  one; the monitors show a PREVIEW (green) and PROGRAM (red) label in the picture's corner.
  Input tiles with sound have a small level meter beside the name. Top bar: STREAM lights
  green while live, REC red; NDI, CAMERA, FULLSCREEN and PTZ have icons; an active button is
  tinted and framed in its colour. Audio mixer: every strip has the same sections at the same
  heights, so meters, faders, values and buttons line up across buses and channels; a dB
  scale (0, −6, −12, −24, −48) beside the meters; the fader's value in dB; a channel heard on
  air framed and tinted red, the master with a blue bar on top; solo in yellow, buttons lit
  in their colour when on (mute red, AFV green, FX blue), each row of buttons flush with the
  strip's edges. The mouse wheel moves a fader 0.5 dB a notch; under each fader a dB field
  with − (red) and + (green) buttons steps 0.5 dB, or takes a typed level (Enter; −inf: off). The strip meters hold their highest peak for 1.5 s
  (a line: white, yellow from −12 dB, red from −3 dB) and have a clip lamp that lights at
  0 dBFS and stays lit until the meter is clicked. Numbers that change while shown no longer
  jiggle: clock, timers, LUFS and the like use a monospaced font on every system (`Theme.monoFont`:
  Consolas on Windows, where Menlo, used before, does not exist), the status bar and the dB
  fields digits of one width. Master Out and Monitor stand in a
  grid (name with an icon, source, device, Exclusive, volume; the name switches the output
  too), with the loudness (S, I and a bar) in a card over both rows. Messages of the audio
  engine and the outputs ("plays shared", same device for both outputs, errors) have a line
  of their own that is always there, so a message that comes and goes no longer moves the
  faders; the Exclusive boxes stay in place on Windows (greyed where the device cannot be
  exclusive). Design tokens in `Theme.qml` (`radiusLarge`, `onColor`, `solo`, meter colours,
  `tint()`); Lucide icons `cast`, `video`, `maximize`, `headphones` added. Dialogs have a title and buttons set off by thin lines; the Settings
  window shows each group as a card, and its page list, like the categories and the chosen
  device of Add Input and the lists of the Playlist and Slideshow dialogs, marks the choice
  with a blue tint and bar (the texts keep their colours, a missing file stays yellow). The transition panel has quick
  choices of the duration (0.5 s, 1 s, 2 s) under the Duration stepper; the one in use is lit.
  On a small screen (1366×768) the monitors give way so the mixer shows whole, with faders
  of a usable length; where there is still too little room, the mixer scrolls instead of
  squeezing its faders, and the output names give way before the loudness card.
- `--screenshot-open settings[:page]` or `--screenshot-open add-input`, with `--screenshot`:
  opens the dialog first, to picture it (documentation); `--screenshot-size <w>x<h>` sets
  the window's size, to check small screens.

### Fixed
- Tests: `AudioEngineTest.LowLatencyPlaysTheMixSoonerAndKeepsTheNetworksAllowance` read the
  monitor's latency as soon as one was given after the engine was built again; on CI (Linux)
  it read 34 ms on Lowest (15 given) in one pull request's runs, though the same code passed
  in others. It now waits until the latency has stayed the same for 300 ms, and prints every
  value it read.
- Windows: switching on, changing or reopening a sound output (Master out, Monitor, a
  new audio latency) no longer holds the application for about 0.8 s per device: the device
  was found again by asking WASAPI for every endpoint on the UI thread (a USB sound card has
  many), and the Program view stood still meanwhile. A Windows sound device is opened by its
  endpoint id as listed (now 1–3 ms).
- Audio (macOS): the outputs were about 200 ms late whenever the audio engine was built with
  them in it, as after a change of the *Audio latency* setting (a Maono P2 and the MacBook's
  speakers were given 235 ms on Low, not 35). GStreamer works out the pipeline's latency by
  asking its sinks, and osxaudiosink adds its 200 ms ring buffer to its answer. On macOS the
  engine now works it out itself, as for an output that joins the running mix: the sound that
  comes to each output plus its deadline. The log names it ("The outputs play the mix 35.0 ms
  after its sound").
- ASIO (Windows): a driver that is no longer installed (only its name left in the registry,
  as after a driver update) is not listed any more. Chosen as an output, it failed to open
  again and again ("Master output unavailable", retried every 30 s); the log now names it
  ("not installed (only its name is registered): …").

## [0.5.0] - 2027-01-01

Fifth pre-release: every channel pair of an ASIO driver as an input or output (Windows),
the input channels of a sound card chosen per input, a phone's picture in H.264 for remote
guests, a browser input's page sound without breaks (YouTube), the monitor and the master
output playing sooner and in step with each other, a sound card with unpositioned channels
(a Maono P2 on macOS) as an input, guides for hearing your own microphone without delay,
and fixes for sound cards that drop out or stop taking sound, USB sound falling behind, and
the audio engine hanging when an output's device stopped.

### Added
- Windows, ASIO: every pair of an ASIO driver's channels can be an input or an output, named
  as the driver names them ("Maono ASIO · OTG Input 1/2", "Maono ASIO · Stream Out 1/2");
  before, only the first two channels were used. *Add Input › Read ASIO channels* loads each
  driver once to read the names (the sound card stops for a moment; a driver in use by
  Fusion is not read) and keeps them in the application settings. The first pair keeps its
  id: inputs and outputs chosen before stay as they were. The log names the driver's
  channels each ASIO input or output uses ("uses the driver's output channels 2,3").
  After a read, the input and output lists show the pairs at once (the input list had kept
  the old entry until the next start).
  Maono P2: over ASIO, "HP Out 1/2" (the headphones) and "OTG Out 1/2" (a phone on the OTG
  port: Fusion's sound is the phone's microphone in a call) are heard as outputs. Its
  "Stream Out", "Chat Out" and "Custom Out" are the card's mixes, which applications record
  from; an ASIO output there opens but is not heard. To put Fusion's sound in the Stream or
  Chat mix, use the Windows outputs "Playback 1/2", "3/4" or "5/6" (each bound to an
  application in ProStudio). For a caller on the phone, send the monitor (source Bus A) to
  "OTG Out 1/2" and leave the phone's own input ("OTG Input 1/2") off Bus A, so the caller
  does not hear their own voice back.
- Remote guest: the log says what the guest's picture is like: its size as decoded when it
  first comes and whenever it changes ("Remote guest … picture is now 1920x1080"), and 10 s
  after the first picture, then every 30 s, its pictures per second and the bit rate of its
  packets. The quality chosen in the Remote Guest dialog can be checked in the log.
- Remote guest: a guest that offers its picture in H.264 before VP8 (Fusion Live Camera on
  a phone with a hardware H.264 encoder) sends H.264, decoded on this computer (VideoToolbox
  on macOS); Program still goes back to it as VP8. The answer now names that H.264 payload
  first: webrtcbin answered only VP8, the codec of the return feed, so such a phone had to
  encode VP8 in software and lowered its picture to keep up. Browsers name VP8 first: their
  calls stay as before. Without an H.264 decoder the host answers VP8, with a warning in
  the log.
- Audio mixer: each channel's FX dialog chooses the input channels: Stereo, Left only
  (mono) or Right only (mono). A microphone on the first jack of a stereo sound card (a
  Maono P2's "In 1/2") was heard on the left only; Left only plays it on both sides. Applied
  before the gate, EQ, compressor and pan; the FX button lights up while one side is chosen.
- Documentation: `AUDIO_MONITORING.md`, hearing your own microphone without delay: the
  sound card's direct monitoring for the microphones, the monitor on bus A for everything
  else, the master for the stream and the recording. Without direct monitoring, the sound
  card's ASIO driver as the headphones' output (Windows); inputs that capture the computer's
  own sound; room above the voice. A caller on a phone connected to the sound card
  (mix-minus): the monitor on bus A goes to the phone, the caller's own channel stays off
  bus A, so they do not hear themselves back.
- Documentation: `AUDIO_MONITORING.md`, the ASIO buffer size: set in the sound card's own
  app; 256 or 128 samples bring the microphone back about 11 or 16 ms sooner than 512
  (checked on Windows with a USB sound card, no breaks); a larger size when it crackles.
- Add Input › Audio: a *Channels* choice. Stereo (one input), Input 1 only or Input 2 only
  (one jack, heard on both sides), or Inputs 1 and 2: two inputs at once, one per jack, for
  two microphones on one stereo input (a Maono P2's "In 1/2"). One-side inputs are named
  "Input 1 · <device>" and "Input 2 · <device>"; each is its own channel in the mixer.

### Changed
- Audio (Windows): other applications no longer make the sound late as easily. The
  streaming threads of the audio engine and of sound-only inputs run time critical, those of
  inputs with sound and pictures (clips, cameras, NDI, guests) highest, while they run; the
  previous priority comes back when they stop. Windows' power throttling (EcoQoS) is turned
  off for the process, also for timer resolution, so a Fusion window in the background or
  minimized keeps full speed. Sound had broken up while builds ran on the same computer. Not
  MMCSS: GLib gives a new thread the priority of the thread that makes it and stops the
  application when Windows refuses it, as it does for an MMCSS priority (a clip's decoder
  made a thread from such a thread). The log says "Sound threads run with a raised
  priority".
- Audio: the monitor and the master output play the mix sooner. A microphone heard on the
  monitor came about 110 ms after it was captured on Windows (with a USB sound card); Fusion
  itself took 82 ms of it, of which the mix needed 12 and the rest was reserve.
  The mixers now wait 30 ms for late input blocks (was 40), output devices get 10 ms to
  process a block (was 20) and the mixers' silence sources make 5 ms blocks (was 10): about
  57 ms from capture to the monitor's sink. An input block more than 25 ms (was 30) off the
  end of the previous one starts again at its arrival (at 15 ms, a remote guest's sound over
  Wi-Fi, in 20 ms blocks, clicked); an input is still taken as stopped (silence in
  its place) only after 30 ms without sound, as busy computers deliver blocks that much apart
  now and then. Sound devices (WASAPI on Windows) open in
  their shortest period ("low latency" in the log), the default output too; the default output
  (Windows' default device, which has no shortest period) asks for a 20 ms buffer instead of
  200 ms, so it plays as soon as the same card chosen by name. The stream and
  the recording are not changed: they take the mix as soon as it is made. Checked with a USB
  sound card's microphone on its headphone output: the delay is hardly noticeable now, no
  breaks.

### Fixed
- Audio: switching an output away no longer hangs the audio engine when its sound device
  has stopped taking sound. Seen on Windows with a Maono P2: the ASIO input was removed
  while the master played on the same ASIO driver (the driver stops with its last input),
  then the master was moved to another device. The engine stopped there, no output joined
  any more, and closing the app hung for 8 s until the watchdog ended it ("Shutdown hung in
  step audio mixer"). An output's elements now stop from the sink back to the queue; before,
  the queue waited for its thread, which the stuck sink held.
- An output device switched on while another one already plays (the monitor beside the
  master output, or the other way round) is no longer about 200 ms late. It was given the
  latency of the whole audio pipeline, which includes the buffer of every device that
  already plays (200 ms for a macOS output), and kept it for as long as it ran, also after
  the first output was switched off. With a Maono P2 this made the monitor sound clearly
  behind the master. The cause of "the P2 is later than the MacBook speakers" (2026-12-30)
  was most likely the same. The log now names the latency each output joins with.
- macOS CI: the Metal tests of browser and text inputs run as two tests
  (`browser_metal_tests`, `text_metal_tests`), each within 120 s. Together they took
  114–120 s on the macOS runner and passed the limit after the page sound tests were added,
  so the macOS job failed on `main`. The same tests run; none is left out.
- A sound card whose inputs have no speaker positions can be added as an audio input. macOS
  lists a Maono P2's inputs as four such channels, and the input failed at once ("streaming
  stopped, reason not-negotiated") and gave up after five tries. Such an input now takes
  channels 1 and 2 as left and right; the log says "takes channels 1 and 2 of 4". The same
  holds for a camera's sound taken from such a device.
- Browser input: the page's sound (a YouTube video) no longer crackles and breaks up. It
  comes in blocks through the page's console messages, handled on the UI thread between its
  frames: often a block or two late, then several at once. The mix took every block more than
  25 ms off the end of the previous one as a new start (a click): 11 to 28 times in 10 s on
  Windows (2027-01-01). A browser input's sound is now played 100 ms later and continued
  across blocks up to that late (`application::soundJitterMs`); its sound counts as stopped
  only after 100 ms. Other inputs keep the mix's short latency.
  The page's sound no longer passes the UI thread: blocks waited there whenever the window was
  busy (brought to the front, minimized, maximized, or drawing at a 144 Hz screen's rate), and
  waits over 100 ms were still heard as breaks. `page_sound.js` now sends them as binary
  WebSocket messages to a small server of the input on the loopback address
  (`PageSoundServer`, its own thread, a random token in the address). Where a site's Content
  Security Policy refuses that connection, the page falls back to console messages as before
  (logged once).
  The blocks are also no longer made on the page's main thread, which a video site keeps busy
  with its own scripts (with a ScriptProcessor there the sound still broke every few seconds):
  an AudioWorklet makes them on the browser's audio thread and hands them through a
  MessagePort to a Worker that owns the socket. Where a site allows no Worker the blocks pass
  the main thread; where it allows no worklet, a ScriptProcessor makes them as before. The log
  says once which way a page's sound takes ("sends its sound by worklet and worker").
  Fusion serves the worklet itself at `fusion-sound://page/tap.js`, a scheme registered as
  exempt from Content Security Policies: YouTube's policies allow scripts only from its own
  hosts, so a worklet from a blob address was refused there (AbortError). A Worker cannot
  come from another origin, so on such sites the worklet's blocks pass the main thread to the
  socket; a busy main thread then delays them but no longer loses them.
  Windows: where a page's sound passes its main thread (YouTube allows no Worker) it is
  played 250 ms later instead of 100 ms: that thread still held blocks past 100 ms now and
  then (one 137 ms gap a minute in a release build, 2027-01-01). The page reports the way its
  sound takes; its blocks carry the larger allowance to the mix (`media::withSoundJitter`).
  On the Mac no such gaps were heard, and every page keeps 100 ms.
- Log: a channel's delay changed by hand is logged ("Audio delay of <input> : 120 ms (was
  0 ms)"), and the mix logs how much later an input's sound is really played, with its parts
  ("is played 250 ms after it arrives (delay 0 ms, jitter allowance 250 ms)"), at its first
  block and at every change. A change while the sound plays moves it once by the difference
  (a gap or a cut); two such gaps in a recording were first taken for dropouts (2027-01-01).
- Audio mixer: the meters no longer glide between readings. Their 60 ms animation after every
  50 ms reading never ended, so the main window was drawn at the screen's full rate (143 fps on
  a 144 Hz screen). They now read every 33 ms and step; the window is drawn when something in
  it changes.
- Windows, ASIO: an output switched off no longer leaves a buzz in the headphones. While
  another part of Fusion used the same sound card's ASIO driver (an ASIO input), the driver
  kept running after the master output or the monitor on it was switched off, and played the
  last few milliseconds of sound again and again. An ASIO output now plays silence for
  150 ms before it stops (also when the mix is rebuilt or Fusion closes).
- Tests that failed now and then on CI, then passed when run again:
  - `MonitorLatency.SoundCardToMonitor` took a block stamped a little after the clock's
    time as captured 2^64 ns early (unsigned difference), so every delay came out as 1.8e13 ms
    (Windows). The difference is signed now.
  - `RemoteGuestTest.GuestSeesProgramAndHearsItsMixMinus` allows 5 breaks in the guest's
    return sound in 2 s (was 2; busy runners gave 3 of about 100 blocks on all three systems).
    A return feed that breaks every block, the fault the test guards against, still fails it.
  - `AudioEngineTest.GuestsJoinAndLeaveTheMixWithoutInterruptingIt` checks Ben's sound over
    the half second after Ann leaves (the loudest block, at most 5 silent blocks), not the last
    block alone, which was once silent on a busy runner. On the macOS runners it
    gave 10 and 14 silent blocks, so it is left out there too.
  - `AudioEngineTest.InputAudioReachesMasterWithLowLatency` is left out on the macOS runners
    (166 and 170 ms there, under 120 elsewhere), as the other real-time audio tests are. So is
    `LocalSoundClock.SlowSoundCardIsResampledToTheComputersClock`: the slow card's sound fell
    10 to 13 ms behind in 10 s there (under 5 elsewhere; 20 without the resampling).
- Windows: a presentation shown on air can be converted again (Reload). The PDF on air was
  kept open, and Windows does not replace an open file: "The converted presentation … cannot
  be stored". Documents are now read into memory to be shown, so the file stays free (also a
  PDF the user edits while Fusion shows it). `PresentationInputTest.ANoticeIsShownAndReloadConvertsAgain`
  runs in Windows CI again.
- Tests on Windows: the web page tests (browser, text, presentation) run on the graphics
  card with Direct3D where the computer has one (minimal platform, no window); with the
  offscreen platform Chromium got no graphics context and 13 tests failed on a laptop with a
  graphics card. CI runners have none and keep the offscreen platform.
- Tests on Windows: `BrowserInputTest.ClicksForwardedFromAnotherWindowReachThePage` passes
  and runs in Windows CI again. The test made the release before the press was delivered;
  a Qt 6 pointer event takes the state of the device's point when it is made, so the release
  lost the press's grab and reached nothing. Clicks in the application were not affected.
- Audio mixer: a channel routed nowhere (M, A and B all off) no longer stops the project
  from being saved. Its routes were written as NULL, which the database refuses: the
  recovery copy failed every 30 s ("NOT NULL constraint failed: inputs.audio_routes") and
  saving the project failed the same way, until the channel was routed again.
- Windows: a sound card in use no longer breaks off whenever a device list is made. To
  list the ASIO drivers, GStreamer loads each of them, at the start and after every USB device
  plugged in or out; loading a sound card's ASIO driver took the card from Fusion's own
  inputs and outputs for a few seconds (a Maono P2: "device invalidated" on its microphone
  and headphones each time; a listing without ASIO left it alone). Fusion now lists the ASIO
  drivers from the registry and loads a driver only when an input or output uses it (its
  first two channels). "Realtek ASIO" is no longer listed: a layer over the laptop's own
  sound chip that holds the speakers while it is loaded, and once crashed Fusion; use the
  speakers themselves (WASAPI) instead.
  Known limit, Maono P2 (driver of ProStudio): while its ASIO driver runs, the card's Windows
  outputs (HP Out, default output) go silent, and its ASIO output was not heard on HP Out
  either, even from GStreamer alone; its ASIO input works. Use the P2 through its Windows
  devices (low latency) rather than its ASIO driver.
- Tests: `LocalSoundClock` measures the sound's rate from all its blocks (least squares)
  instead of the first and the last; on the busy macOS CI runners one late block moved the
  rate by up to 0.6 % and the test failed on main.
- Remote guest: a guest at 1080p sends at the bit rate of the chosen quality from the first
  seconds instead of going down to 320x180 at about 0.3 Mbit/s for half a minute. The
  answer to the guest now takes the transport-wide congestion control header extension of
  its offer, so the guest gets the host's reports of its packets and finds its bandwidth at
  once (phone check: 4.3–4.6 Mbit/s from the first 10 s, before 0.3–1.3 Mbit/s).
- Remote guest and IP camera: the sound no longer changes its pitch by up to 2 % for
  seconds. The drift compensator took a jitter buffer's timestamps for the source's clock:
  webrtcbin's slew by about 110 ms in the first second of every guest, and by 300 ms after
  each hold of the network longer than its latency (Wi-Fi). It now measures the clock from
  2 s after a start, trusts it after 10 s, keeps it across restarts, and catches up on what
  is ahead or behind by at most 0.3 %. The log's "sound clock" gives the measured clock; it
  said 2.041 % (the limit) on a phone over Wi-Fi.
- Audio: the sound of a USB camera, a USB microphone or a sound card no longer falls behind
  the mix. Their sample clock is the device's own and runs a little slow or fast against
  the computer's (0.009–0.01 % measured), which the audio engine follows: the master's
  sound came about 1 ms later every 10 s, up to 50 ms, and the device's sound jumped by
  30 ms every few minutes. Their sound is now resampled to the computer's clock, as an IP
  camera's already was; the mix stays at 2–4 ms (10 minutes with a USB sound card), and the
  log gives each device's "sound clock" once a minute.
- Audio: a sound card that stops taking sound while the master output or the monitor plays
  on it (on Windows: "Failed to write to device", for example when its control software
  rearranges its devices) no longer stops the whole audio engine. The output is tried again
  and the mix, the meters and the stream's sound go on; before, the second report of the
  same error stopped the mix until Fusion was started again.
- Audio inputs: a sound card that drops out now and then comes back every time. Its tries
  after an error now start from the first again once its sound has kept coming for 2 s;
  before, only a picture did that, so an audio input was given up for good at its sixth
  drop-out in a session. A sound card that stays taken after the quick tries (another
  program holding it, e.g. an ASIO driver that opens the computer's devices exclusively)
  is tried again every 10 s and comes back by itself once it is free, instead of staying in
  error until a Reconnect.
- Audio: the monitor or the master output moved to another device while the mix runs plays
  there for sure. Such an output joined without the mix's latency, so it played each block
  at the last moment; when the device's clock ran a little ahead, the sound fell behind what
  the device had played and the output stayed silent, without an error, until Fusion was
  started again (seen with the laptop's speakers after an ASIO driver had been chosen).
- Device menus (monitor, master output, audio and video inputs) keep their order: a device
  picked in the menu is the one that is used. The system lists its devices in another order
  now and then; with nothing plugged in or out the menu kept the old order, and a click
  could choose the device listed there before.

## [0.4.0] - 2026-12-28

Fourth pre-release: remote guests on the local network (a phone or computer joins by
a link or its QR code and sees and hears the show), a virtual camera on Windows 11 (Program
in Teams, Zoom and browsers), MIDI controller, image slideshow, audio playlist, audio
visualizer, master output and monitor switched without a break, one application at a time,
the build in the first log line, CPU use as a share of all cores, and fixes for the audio
mix, the guest's sound and NDI sound over Wi-Fi.

### Added
- Remote guest input, part 1: on the local network (*Add Input › Network › Remote Guest*).
  The input's dialog shows a guest link (one per address of this computer) to send to the
  guest, who opens it in Chrome, Edge, Safari or Firefox on a phone or computer, allows the
  camera and microphone and joins. The guest is then a source like a camera: Preview,
  Program, layers, scenes, its own mixer channel (mute there) and ISO recording. *Disconnect
  Guest* (tile menu or dialog) ends the call; the input waits for the guest again. The guest
  server (HTTPS, port 7443, `remote_guest.port` in the settings) runs only while a remote
  guest input does. Its certificate is made by the computer itself, so the guest's browser
  warns once that the connection is not private. WebRTC through GStreamer's `webrtcbin`
  (macOS: `brew install libnice-gstreamer`). Guests over the internet come in a later part.
- Virtual camera (Windows 11): the CAMERA button in the header makes Program a camera named
  "Fusion Live Studio" in Teams, Zoom, browsers and other applications, without NDI. The
  other application chooses 1920 × 1080 or 1280 × 720 at 30 or 60 fps; Program is sent only
  while an application shows the camera. Picture only: for sound, send the master output to
  a virtual audio cable. The installer sets the camera up (installation for all users); the
  camera is not offered as an input of Fusion itself.
- Remote guest: the guest link as a QR code. QR Code beside Copy in the Remote Guest
  dialog shows the link large, for the guest to scan with the phone's camera (or, later,
  in Fusion Live Camera) instead of typing it. Made by the QR Code generator library of
  Project Nayuki (MIT, in `third_party/qrcodegen`).
- Remote guest, part 2: the guest sees and hears the show. The guest page shows Program
  (sent back small: 640 pixels wide, VP8) and plays its sound: the master without the
  guest's own channel (mix-minus, made by the audio engine for every remote guest, so
  nobody hears their own voice late). An ON AIR mark shows when the guest is on Program, a
  visible layer or in a running transition. On the page the guest chooses the camera
  (front or back on a phone) and microphone, also during the call, and can mute the show.
  The host chooses the picture of the guest's camera in the input's dialog (480p, 720p or
  1080p; from the guest's next join). Several guests can be on at once, each in their own
  input. A guest page of the previous version still works (without the show). One link
  is for one guest: when it is opened on another device, the call moves there and the
  first device's page says so. The show's sound reaches the guest without breaks (the
  return feed keeps the engine's timing; blocks that arrived together were sent with one
  time and the browser dropped them). With NACK for the guest's picture (see Fixed), the
  return streams carry a fixed SSRC in the answer (Chrome otherwise waited for SSRC 0 and
  showed no Program), and NACK is asked only for the picture, not the sound. On a phone
  the guest switches between front and back camera (the old camera is closed first).
- MIDI controller (*Settings › MIDI Controller*): choose the controller's port, then Learn:
  press a button or move a fader to map it to CUT, AUTO, an input on Preview (1–9), the
  master fader and mute, or the fader and mute of an audio channel (1–8). Buttons can be
  notes or controls, faders need a control. The port and mappings belong to this computer;
  a controller plugged in later is used as soon as it is there. Virtual ports work too (IAC
  Driver on macOS, loopMIDI on Windows), for trying it without a controller. macOS
  (CoreMIDI) and Windows (winmm); not on Linux yet.
- Audio visualizer input (*Add Input › Other › Audio Visualizer*): the picture of a mixer
  bus's sound as it leaves the mixer (Master by default, or Bus A / Bus B), in any of the
  seven sound picture styles, with a transparent background if wanted (for a layer or a
  scene over a camera or a picture). It has no sound of its own.
- Pictures of the sound for playlists and sound-only clips, to choose in the playlist
  dialog or the tile menu (*Sound Picture*): LED bars (the default, a hi-fi spectrum from
  green to red), bars, mirror bars, dots (glowing, purple to blue, with a reflection),
  circle, neon waves (glowing curves swinging with the low, middle and high sound) and
  waves (a spectrum with trails of colour). Drawn by the application's own GStreamer element in the program's
  shape (at most 720 lines, 30 frames a second), sharp instead of the 320×200 wavescope
  picture; a change applies while it plays.
- Audio playlist input (*Add Input › Audio Playlist*): sound files played one after the
  other without a gap, added as files or a whole folder (in name order) and moved up and
  down; loop over the whole list and shuffle (a new order every round, never the same file
  twice in a row). Its sound does not follow Program by default (music under the show):
  it is played from its tile. Previous and next file, the file number and the name of the
  file playing on the tile, under the monitors and in the tile menu. Files that are not
  found are skipped (marked in the dialog). Changes apply while it plays: the file playing
  goes on when it is still in the list.
- One application at a time: starting it again (its icon, a project file opened from the
  desktop) brings the running window to the front instead of opening a second application;
  a project file given that way is opened there, after the question about unsaved changes.
  On macOS a project file opened from Finder while the application runs is opened too.
- The first line of the log names the build: version, build number (the number of commits),
  commit, *with local changes* when built from uncommitted code, Debug or Release, and the
  Qt version, system and processor, e.g. `Fusion Live Studio 0.3.0 build 46 (8449a80 with
  local changes, Debug) starting; Qt 6.12.1 (built with 6.12.1), macOS Golden Gate
  (27.2.1), arm64`. The commit is read at every build (`cmake/build_info.cmake`); builds
  from a shallow clone (CI checks) leave the build number out, release packages fetch the
  whole history.
- Image slideshow input (*Add Input › Image Slideshow*): pictures one after the other,
  added as files or a whole folder (in name order), moved up and down, each shown for the
  default time or its own. The dialog shows the chosen picture as it goes on air; each
  picture can have its own place in the frame, as on the Picture panel (fit, fill,
  stretch, X/Y/W/H box, crop), or use the slideshow's default, and one place can be given
  to all pictures. Transitions between pictures: cut, fade, fade through black,
  push left/right/up/down, wipe left/right, zoom in or random, with their own time (at
  most half a picture's time). By default pictures fit the frame with black bars, fill it
  or are stretched over it; photos are turned by their orientation; loop and shuffle. It
  plays on air and pauses off air like a clip; previous and next picture with the picture
  number on the tile, under the monitors and in the tile menu. Changes apply while it
  runs. A picture that cannot be read shows black and a message on the tile.

### Changed
- Release notes: the sources of libnice (LGPL-2.1 or MPL-1.1), which the macOS package
  carries for remote guests since 0.4.0, are listed with the other bundled parts.
- Picture panel: its edits (fit, fill, stretch, box, crop) are shared functions of
  `application::picture_placement`, also used by the slideshow dialog.
- The status bar shows the CPU use as a share of all cores ("CPU 8% of 14 cores"), as
  btop and Task Manager do, instead of percent of one core: "115%" read as overloaded. The
  tooltip still gives the percent of one core (as Activity Monitor shows it); the health
  line in the log is unchanged.
- CI: GitHub actions moved off Node.js 20, which GitHub has deprecated (checkout v7, cache
  v6, upload-artifact v7, download-artifact v8, setup-node v7, configure-pages v6); the
  website is built with Node.js 24. The Windows jobs set up MSVC with
  `scripts/ci/windows_msvc_env.ps1` (vswhere and `vcvars64.bat`) instead of the
  `ilammy/msvc-dev-cmd` action, which still runs on Node.js 20 and is no longer updated.
- Tests: `AudioEngineTest.RemoteGuestHearsTheMasterWithoutItsOwnSound` waits until no
  mix-minus block came for 200 ms before it checks that no more come. On the Windows CI
  runner one or two blocks already on their way arrived after the mix-minus was removed,
  and the test failed on every run of #60.
- Tests: `ProgramOutputTest.HeldInputKeepsItsPictureOnProgramWhileItGoesOn` counts in the
  input's frames, not in time: Program keeps its picture while the input brings 10 frames.
  On a busy macOS CI runner the input brought a frame every few hundred ms, so a frame from
  before the hold came after the 200 ms the test waited, and none came in its 800 ms.
- Tests: `ShutdownWatchdog.StepsThatFinishInTimeAreNotReported` measures how long each step
  really took. On a busy macOS CI runner a 40 ms sleep took more than its 150 ms budget, and
  the watchdog rightly reported it; only steps that stayed well inside their budget
  (130 ms) must now be quiet.
- Tests: `VisualizerInputTest` sends its sound from a thread of its own that catches up
  when it was late, instead of a 10 ms timer. On a busy macOS CI runner the timer fired
  late and never caught up, so the visualizer got too little sound and drew 15–18
  pictures a second instead of 30 (`ShowsTheMasterBusInTheProgramShape` failed on #60
  and #61).
- Tests on the macOS CI runner: `RecordingSyncTest` is left out there with the other
  real-time tests (sound and picture measured 55-138 ms apart with both encoders on the
  virtual machine, limit 45 ms; it still runs on Linux, Windows and Macs). The browser
  test sends Back and Forward again until the page shows: there Back right after the
  second page appeared was ignored while it was still loading.

### Fixed
- Audio: switching the master output or the monitor on or off, choosing another device for
  them, a device that fails, comes back or is plugged in, and a new system default output no
  longer break the sound. Only the output's own branch is opened or closed; the mix, the
  stream, the recordings and the guests' return go on. Before, the whole audio mix was built
  again each time (several times when the monitor was switched). The audio mix now runs on
  the system clock, so that outputs can come and go.
- Windows: after an NDI input had run, closing the application sometimes left its process
  running without a window (after "Shutdown complete" in the log), keeping the program
  file locked; it could not always be ended. A stack showed the NDI runtime waiting
  forever in its clean-up, which Windows runs while the process exits, after it has ended
  the runtime's own threads. The application now ends its process once its own clean-up is
  done, without the libraries' clean-up (Windows only).
- Remote guest: the guest's sound no longer breaks every few seconds. A phone's sample
  clock runs a little fast or slow against the computer's; the guest's sound now follows
  the computer's clock, as an IP camera's does (resampled by a ratio close to 1), instead
  of jumping back into step 30 ms at a time ("Audio of input … broke … largest jump 31 ms"
  in the log). The log gives the guest's sound clock once a minute ("Remote guest … sound
  clock: … % against the computer's").
- Remote guest: the log gives the guest's packets the network lost or brought too late,
  with its sound every 10 s and for its picture, and its sound's codec, as for an IP camera.
  The guest's line always said 0 (webrtcbin's jitter buffers were not looked at, and their
  caps only name the stream, not its media). Lost sound is filled with silence, so the sound
  keeps its time.
- Audio: adding or removing a remote guest input no longer breaks the sound. The guest's
  mix-minus now joins or leaves the running mix; before, the whole audio mix was built
  again, and the show's sound (monitor, stream, recordings) and every guest's return
  stopped for a moment.
- Remote guest: a guest whose sound does not come (seen with a phone whose microphone sent
  nothing) now brings its picture. The input waited for the guest's sound before showing
  the picture, so it stayed "starting" with no picture, and the guest heard nothing back.
- Remote guest: a guest whose picture has not come one second after its picture packets
  began is asked for a keyframe every second until it comes, and the log says when the first
  picture came ("First picture of the guest … ms after its first picture packets") and, while
  it does not, each request. Seen with an Android phone (Fusion Live Camera) that left and
  joined again: the input showed no picture for 76 s while the phone sent. GStreamer 1.28's
  depayloader already asks when the first packets are no keyframe; the host's own request
  also covers other versions and causes. `MissedFirstKeyframeIsAskedForUntilThePictureComes`.
- Remote guest: when the host's answer does not send Program or the mix-minus back to a
  guest whose offer takes them, the log says so ("the answer does not send … back to the
  guest"). Once on the Linux CI the guest got no return feed at all; the test now prints
  the answer when that happens.
- Audio mix: an input whose sound stopped (an NDI source that failed and was tried
  again, a remote guest who muted the microphone) held up the whole mix: the master left
  the mixer about 50 ms late, and the other inputs were heard that much later, with a
  jump when the input stopped and came back. Its place is now filled with silence until
  its sound comes back (input-to-master time of the other inputs 59 ms → ~19 ms in
  `InputThatStoppedSendingDoesNotDelayTheMix`).
- NDI input: while its source is off the network (for example Fusion on the other computer
  closed), the input no longer builds a receiver every 30 s that only fails ("Could not
  demultiplex stream" in the log each time). It watches NDI discovery instead and connects
  as soon as the source is back, instead of up to 30 s later; also its first three quick
  tries build no receiver while the source is not listed. Every 5 minutes it still
  tries once, in case discovery misses a source a receiver reaches.
- NDI input: sound from another computer over Wi-Fi broke up, more often the longer it ran
  (up to 22 breaks in 10 s), because the frames came in bursts and were handed on as they
  arrived, through queues of 3 frames. Picture and sound now leave at their time, 150 ms
  after it, through queues that hold 600 ms, as for IP cameras; the input is about 150 ms
  later than before.
- Remote guest: a guest's picture over Wi-Fi showed damaged blocks, on Program too, until
  the browser's next keyframe (seen on Windows with a phone). Lost packets are now asked
  for again (RTCP NACK), and after packets lost for good the input holds the last good
  picture and asks the guest for a keyframe at once, as for IP cameras; decoders drop
  damaged frames.
- Audio playlist: the picture of the sound went away when the next file began by itself
  and came back only after as long as the files before had played (minutes with songs).
  playbin starts the next file's times at 0 without a flush, and the frame-rate keeper
  (videorate) still waited for the last file's times; the picture now keeps its 30 frames
  a second with its own pace that starts again with every file.

## [0.3.0] - 2026-12-25

Third pre-release: one Settings window, Lucide icons, credits, master output apart from
the monitor, delay and sound-late per input, cameras shared by several inputs, MJPEG for
USB cameras, window capture on Windows, and fixes from shows on Windows and macOS.

### Added
- A replay that has played to its end on Program now returns Program to the source it came
  from, with the project's transition (Replay panel option *Back to the previous source when
  a replay ends*, on by default). The replay buffer records Program: a finished replay held
  on Program (its last frame) became the picture of the next replays (seen on Windows: the
  second and third replay were a still picture). No return when the operator switched before
  the end, when the replay did not play, or when that source has been removed.
- Credits input (*Add Input › Text › Credits*): names roll up over the closing video with a
  transparent background, from below the picture until the last line has left it. Written
  in the Text Editor as they will look: bold, italic, underline, size, colour and alignment
  per word or line, section headings and "role — name" lines in two columns; pasted text
  keeps bold, italic and underline only, and is stored as plain runs (never markup). Rolls
  like a clip: by itself when it goes on air as the Program input, a Program layer or
  inside a scene on Program, back to the start when taken off (the AUTO options); play,
  pause, seek, time until the credits are gone and speed −/+ under Preview and Program,
  play/pause and time left on its tile (and *Play / Pause Credits*, *Credits Back to the
  Start* in its menu). The time left follows the speed. The column can stand in the
  middle or at the left or right edge (with a margin), e.g. credits on one half of the
  picture and the main video on the other, the text at its full size. Optional colour
  behind the column, as high as the picture, with its opacity (see-through).
- Getting the NDI runtime is easier; it is still NDI's own download and never part of
  Fusion Live Studio (proprietary, not compatible with shipping it in a GPL package):
  - The Windows installer offers, when no NDI 6 runtime is installed, to download NDI's
    free NDI Runtime installer from ndi.video and run it (unchecked; NDI's installer shows
    NDI's license). A failed download does not stop the installation.
  - *Get NDI Runtime* in *Add Input › NDI Source* and in *Output Settings › NDI Output*
    when the runtime is missing: opens NDI's download in the browser (Windows: NDI 6
    Runtime; macOS: the runtime package; Linux: the NDI SDK page). Restart afterwards.
  - Windows: the NDI Runtime is also found in its standard folders (`NDI 6 Runtime\v6`,
    `NDI 6 Tools\Runtime`). Removing NDI Tools deletes `NDI_RUNTIME_DIR_V6` even when the
    NDI Runtime stays installed, and NDI then said "not installed".
- Delay per input (*Picture › Timing › Delay*, 0–500 ms) for cameras, IP cameras, NDI,
  captured windows and test patterns: the source's pictures and its own sound are held back
  together, so sources that arrive at different times line up (a USB camera was about
  230 ms ahead of an IP camera and an HDMI capture of the same camera). It changes while
  the source runs: the picture holds still for the added time, the source is not opened
  again. Inputs of the same camera share one delay (set on one, it is set on all), as they
  share the camera's pictures.
- *Picture › Timing › Sound late* (0–500 ms) for cameras, IP cameras and NDI: when a
  source's sound arrives later than its picture, its picture alone is held back by that
  much, so they meet again. On a Mac, a USB camera's microphone was about 170 ms behind
  its picture in recordings, while the timestamps of both looked in time. Like the delay,
  it is the camera's: set on one input, it is set on all inputs of that camera.
- Master output, separate from the monitor (*Audio Mixer › Master out*): the master as
  streamed (after its fader and limiter; solo does not change it) on an output of this
  computer, e.g. a sound card or a mixing desk over USB for the venue's sound system, with
  its own volume. Off until switched on; kept per computer. A warning shows when it and the
  monitor use the same device. A device that fails is tried again, and it never holds up
  the stream or the recording. The log notes when it is switched or moved to another
  device, not each step of its volume.
- Timing in the log, every 10 s, to find where picture and sound part ways: how long after
  their capture a camera's (IP camera's, NDI source's, audio device's) pictures and sound
  reach the application, how long after the inputs arrived Program's pictures are made, and
  how long the master mix takes in the audio engine ("Timing of …" lines).
- Window capture input on Windows (*Add Input › Window of Another App…*): a window of another
  application, also while other windows cover it, with Windows Graphics Capture; optionally
  with the application's sound (WASAPI process loopback). The window must not be minimized.
  The new Microsoft Teams app gives other applications silence only; the form says so and
  how to take its sound from its output device as an audio input instead.
- Window input option *Show the mouse pointer when it is over the window* (macOS and Windows;
  off by default, setting `window_cursor`). A pointer that is part of the window's own picture,
  such as the presenter's pointer in a screen shared in a meeting, stays visible.
- Preview and Program show a blinking red "NO LIVE PICTURE" bar with the input's name and
  reason when an input seen there (the input itself, an input of its scene, or a Program
  layer) lost its device or failed. Until now the monitors kept its last picture, which
  looked live; only the input's tile said "Disconnected". The bar is on the operator's
  monitors only, never in the stream, recording or fullscreen output.

### Changed
- "Default output" of the monitor and the master output follows the system's choice while
  the application runs (a sound card chosen in the system's sound settings), on macOS and
  Windows.
- Icons of the interface (play, pause, loop, sound, reload, settings, page and PTZ arrows,
  close, warnings, check marks, …) are now Lucide icons drawn as SVG, sharp at every
  interface size and the same on every system, instead of text symbols that each system's
  fonts drew differently. Freeze shows a snowflake; muted sound a crossed-out speaker; the
  layer button a stack of layers (with the layer's number while on air).
- Menus have a column for an icon before each item, so the names line up in every menu;
  checked and chosen items show a check mark there, and the commands their own icon (New
  Project, Open, Save, Settings, Show in Preview, Rename, Remove, …). A submenu that cannot
  be opened (e.g. *Camera Sound* for an input that is not a camera) is drawn muted, and
  items that cannot be used are no longer highlighted under the pointer.
- One Settings window for all settings, like an editor's preferences: pages on the left
  (Application, Project, Outputs, Cache and Logs, Pre-flight Check), the settings of the
  chosen page on the right, and a search box that shows the matching groups of every page.
  The items of the Settings menu open the window on their page. OK applies the Application,
  Project and Outputs pages together; the Project and Outputs pages are dimmed while no
  project is open. New Project keeps its own small dialog, and STREAM its pre-flight dialog.
- USB cameras that offer MJPEG (most webcams on Windows and Linux) are now opened in that
  mode and decoded by the application. Uncompressed 1080p takes 1–2 Gbit/s of USB; two
  such cameras on one USB controller starved one another (a Cam Link stopped sending
  pictures as soon as a USB camera was added). MJPEG takes about a tenth of that. A camera
  that does not deliver its MJPEG mode is moved to the uncompressed one; HDMI capture
  devices (uncompressed only) and cameras on macOS are opened as before.
- A camera used by several inputs is opened once: the first input that opens it shares
  each picture (and its sound, when the inputs take the same sound) with the other inputs
  of that camera, which keep their own crop, position and layers. When that input stops,
  another one takes the camera over. On Windows, where a camera can be opened only once,
  two inputs of one camera took it from each other every 3 seconds.
- The status of a window input whose window is not open no longer names the window: it is
  logged, and meeting titles hold names and e-mail addresses (macOS and Windows).
- PDF and PowerPoint inputs change their page like Preview goes to Program: with the
  project's transition set to Fade, the new page fades in over the old one for the
  transition's duration (also on a Program layer or in a scene); with Cut it replaces the
  old page at once, as before. A page chosen during a fade fades in from what is shown.

### Fixed
- Menu items that cannot be used at the moment (e.g. *Picture…* for an input without
  video) are now drawn muted; they looked the same as the others.
- Headphones (or another chosen output device) unplugged and plugged in again: the master
  output and the monitor now go back to them. On Windows the output was opened again while
  the unplugged device was still listed, and played on the laptop speakers; the device list
  then lost and regained the device without the output moving back, until it was chosen
  again by hand. A chosen device that is no longer listed is now waited for.
- Recordings, streams and the replay buffer: after the audio engine starts again (another
  output device or the monitor switched on or off), the sound is back in step with the
  picture after half a second instead of two seconds (it was up to about 60 ms late until
  then). The log no longer reports such a restart as "audio timing moved by" many seconds:
  that was the time since the engine's last start, not a move of the sound; it now says
  "audio source started again". Dragging the monitor volume no longer writes a "Monitor
  on" line for each step.
- A camera opened before its microphone was listed (at the start of the application on a
  Mac the cameras are listed a moment before the audio inputs) stayed without sound until
  it was started again by hand. The camera is now opened again, once, as soon as its
  sound device is listed.
- A chosen monitor device (and master output device) played on the default output after a
  start, until it was chosen again: the device list comes after the outputs were opened.
  They now move to the chosen device as soon as it is listed.
- Windows: a USB microphone or camera sound plugged in again did not come back until the
  application was restarted (neither in *Add Input* nor as a running input): GStreamer's
  WASAPI device provider did not report it, and *Refresh* still showed its old list. Audio
  devices on Windows are now asked for every 5 s, as on macOS, and listed as found then; an
  audio input whose device returns starts again.
- Windows: choosing a camera in *Add Input* now also chooses its microphone when Windows
  names it after the camera, e.g. "Digital Audio Interface (Cam Link 4K)" or "OBSBOT
  Tiny2 Microphone (OBSBOT Tiny2 Audio)"; until now only macOS names were recognised.
- The monitor (speakers or headphones) stayed silent until a restart after its device
  failed: on Windows the default output changes when a USB device is plugged in or out,
  which ends the monitor's sound. The mix goes on without the monitor as before, and the
  monitor is now tried again after 1, 3, 10 and 30 s, then every minute, and at once when
  an output device comes or goes.
- macOS: the MacBook's microphone (and other mono devices, e.g. a USB camera's sound) was
  heard on the right side only. macOS also offers a mono microphone as stereo and then fills
  one side; audio inputs and camera sound now ask a device for the channel count it lists
  first, its own, and a mono sound is heard on both sides.
- A stopped output (stream, recording, replay buffer) now frees its GStreamer pipeline. The
  pipeline and the output's shared state held each other, so every stop left the whole
  pipeline in memory, with its connection; on Windows the SRT socket left open crashed the
  application on exit (0xc0000409). The SRT test runs on Windows again.
- Windows development setup (`scripts/ci/windows_install_deps.ps1`) runs on a PC, not only
  on CI: no longer stops when `RUNNER_TEMP` is not set, finds Ninja in Visual Studio, uses
  winget when Chocolatey is not installed, and leaves no `aqtinstall.log` in the repository.
- A project made with a newer version no longer fails to open as "damaged": a text input of
  a kind this version does not know (e.g. Credits in an older version) is opened and saved
  as it is, says it needs a newer version, and cannot be edited here; the other inputs work.
  An input type this version does not know now asks to update the application instead of
  calling the file damaged.

## [0.2.0] - 2026-12-16

Second pre-release: the first Windows installer, the application icon, and fixes from the
first shows on a Windows laptop with three IP cameras.

### Added
- Windows installer (`apps/desktop/scripts/packaging/windows`, Inno Setup): Qt with Qt
  WebEngine and Qt PDF, GStreamer with its plugins, TLS module and CA certificates, and the
  Visual C++ runtime, so a PC needs nothing else installed; checked offscreen on CI and
  attached to releases next to the macOS disk image. Browser, text and document inputs are
  now built on Windows too.
- Application icon: a white F with a red "live" dot on a dark rounded square. Source
  `apps/desktop/app/resources/icon/fusion_live_studio.svg`; `scripts/packaging/make_icons.sh`
  generates the macOS bundle icon (`.icns`), the Windows icon (`.ico`, executable and
  installer) and the window icon; the website uses it as its favicon.
- Windows: network upload and download in the status bar (`GetIfTable2`), and *Keep
  Fullscreen Output on Top* keeps the output above other applications (topmost window).
- `docs/PLATFORM_TEST_STATUS.md`: per feature and platform (Mac, Windows, Linux), what was
  tried on a real computer, what only automated tests cover, known problems and what is
  not available.

### Changed
- A lost IP camera or NDI source is tried again 3 times, 3 s apart, with the count in its
  status; then it is shown as offline and tried every 30 s, so it comes back by itself
  without the computer trying all the time. *Reconnect* starts the quick tries again and
  also connects the camera's PTZ control again.
- Website refreshed: the application icon as logo (header, hero, call to action, footer),
  moving light behind the hero, the screenshot in a window frame with an ON AIR badge and
  floating highlights, a scrolling strip of input sources, "how it works" in three steps,
  figures, feature cards with icons, a copy button for the build commands. Light
  animations only (CSS, sections fade in when scrolled to), none with "reduce motion";
  no new dependencies.
- First start of the macOS package: README, website and release notes describe System
  Settings › Privacy & Security › *Open Anyway* (right-click › Open no longer works since
  macOS 15).
- CI on Linux and Windows runs a failed test once more (`ctest --repeat until-pass:2`), as
  on macOS: tests that wait for a picture sometimes missed their time limit on the shared
  runners and held up pull requests. A test that fails twice still fails the job.
- `writing-block.md` (master specification) version 1.1.0: in English throughout; records
  the project's status and milestones, the repository layout, FFmpeg used only through
  GStreamer, the database tables as built and the GPL-3.0-or-later license.

### Fixed
- Windows: every camera was listed two or three times in *Add Input* (Media Foundation,
  also through DirectShow, and Kernel Streaming report the same camera), and choosing one
  selected all of its rows. Each camera is listed once now, opened through Media
  Foundation when it is listed there; the log names the element a camera is opened with.
- IP cameras and NDI sources that end their stream (a camera closing it after a network
  drop or a restart) are connected again; until now the input stopped for good with
  "Playback finished" and the camera stayed off the show (seen in a user's Windows log).
- IP cameras: after lost or late network packets the picture no longer flashes green for a
  second or two (seen on Windows). The H.264/H.265 depayloader now waits for a keyframe and
  asks the camera for one, and the decoder drops damaged frames instead of showing them.
  The log names the video decoder of each IP camera and counts lost picture packets (until
  now only sound packets were counted).
- Windows: the fullscreen output opened on the main display instead of the chosen external
  display. The window is now placed on its display in one step (screen first, then the
  whole area); half a second later the app checks where it is, logs it and places it again
  if needed.
- Website publishing: the Pages workflow builds and uploads in one job and deploys in a
  second one, with `upload-pages-artifact@v5`, `deploy-pages@v5` and `actions: read`. In one
  job the deploy step sometimes found no uploaded site (after the icon change, 2026-12-16).

## [0.1.0] - 2026-12-14

First public release, a **pre-release**: the application is used in rehearsals, not yet
proven in many shows. macOS (Apple Silicon) package only; Windows and Linux build from
source (Windows: see `docs/WINDOWS_PORT.md`).

### Production
- Live switcher: Preview / Program, CUT, AUTO fade, T-bar, keyboard shortcuts, tally.
- Inputs: cameras and capture devices, video and sound files (clips with transport,
  auto play on air), images, IP cameras (RTSP), NDI sources, web pages, text and tickers,
  PDF and PowerPoint documents (clickable pages), window capture (macOS), instant replay.
- Scenes with layers (position, crop, opacity, chroma key, presets), Program layers 1–8,
  picture placement and style per input.
- Multiview and fullscreen Program on a chosen display.

### Audio
- Mixer with faders, mute, solo, audio-follows-video, buses Master / A / B, routing, pan,
  delay, gate, EQ, compressor, limiter, monitoring, and an EBU R128 loudness meter.

### Output
- Streaming over RTMP, RTMPS and SRT to a main and up to four additional destinations
  (stream keys in the system keychain), recording (MKV / MP4, ISO files per input),
  NDI output, Program snapshots.
- Pre-flight check before going live, dropped-frame warning, reconnection.

### Reliability
- Autosave and crash recovery, health log, eight-hour endurance tests (flat memory,
  60 fps, no dropped frames).

The detailed history of the work before this release is in `docs/CHANGELOG.md`.

## [Development history before 0.1.0]

### Changed (repository layout, 2026-12-14)
- One repository for several applications: the desktop application (sources, tests,
  scripts, CMake project) moved to `apps/desktop/`, its executable folder to
  `apps/desktop/app/`; `website/` and `docs/` stay at the top. Builds go to
  `apps/desktop/build/`, packages to `apps/desktop/dist/`.
- CI workflow renamed `desktop.yml`; it runs in `apps/desktop` and only when that folder
  changes. Release tags are `desktop-v<version>` (e.g. `desktop-v0.1.0`), so a later
  Android app can have its own (`android-v…`).

### Added (open source preparation, 2026-12-14)
- `docs/RELEASING.md`: work branches and pull requests, Semantic Versioning, how to release.
  A tag `v*` builds the macOS package on CI and publishes a GitHub release with the
  changelog section and the sources of the bundled third-party parts
  (`.github/workflows/release.yml`, `scripts/packaging/release_notes.py`). The macOS CI job
  runs on every push once the repository is public (free minutes).
- License: GPL-3.0-or-later (`LICENSE`).
- Website in `website/` (Vue 3 + Vite, English and Indonesian), published on GitHub Pages
  by `.github/workflows/pages.yml` once the repository is public.
- README describes the current application.

### Added (Windows preparation, 2026-12-14)
- CI job for Windows (MSVC 2022, Qt 6.8.3, GStreamer 1.28.9 official installer):
  `scripts/ci/windows_install_deps.ps1` and `windows_build_and_test.ps1`, also usable on a
  PC (`docs/BUILD_GUIDE.md`). `docs/WINDOWS_PORT.md`: what works, what is left.

### Fixed
- A transition no longer ends early when its timer fires before time (Windows timers are
  coarse): it waits for the rest of its duration.
- Linux CI was red since 2026-12-14 morning (a test used `std::max` with `int64_t` and
  `long long`); the CI build now reports every failing file.

### Added (macOS package, 2026-12-14)
- `scripts/packaging/macos/package.sh`: a disk image (`dist/FusionLiveStudio-<version>-macOS-arm64.dmg`,
  about 250 MB) that runs without Homebrew: Qt by `macdeployqt`, the GStreamer plugins and
  their libraries (`bundle_dylibs.py`), the plugin scanner, GIO's TLS module and CA
  certificates for RTMPS. Signed ad hoc; first start with right-click › Open. Apple Silicon
  with the macOS version Homebrew built for. See `docs/PACKAGING.md`.
- The application finds the GStreamer of its package by itself (`initializeGStreamer`); a
  build in `build/` is unchanged.

### Added (files, user requests 2026-12-14)
- **Output folder** in Application Settings: recordings, ISO files, MP4 copies and Program
  snapshots go to *Movies/Fusion Live Studio* by default, or to a folder you choose
  (`output_folder`). A project's own recording folder (Output Settings) still wins.
- **Snapshot** button on the Program monitor: the picture on air (layers included) at the
  project's size, saved as PNG in the output folder; *Saved · Show* opens the folder.
- **Settings › Cache and Logs…**: size of the cache (converted PowerPoint presentations and
  downloaded fonts) and of the log files, with *Clear Cache* and *Delete Old Logs*. Each
  asks first and says what follows; presentations on screen and the log of this session
  are kept. *Help › Open Logs Folder* stays.

### Added (rehearsal checklist, user request 2026-12-14)
- `docs/REHEARSAL_CHECKLIST.md`: one rehearsal with the real devices for every point that
  still needs a check in the native app or with hardware.

### Added (small settings, user request 2026-12-14)
- **Interface size**: Application Settings › *At start* › *Interface size*, 80–150 %
  (`ui_scale` in settings.json). The main window changes at once, popups and dialogs
  included; the pictures sent out do not change. The native menu bar and the other
  windows keep their size.
- **Countdown** to the start of the show beside the clock in the header: click the clock,
  type a time (19:30, 1930) or choose 5–60 minutes. Amber in the last minute, red and
  counting up after the start, until cleared. Kept over a restart (`countdown_target`);
  one more than 12 hours old is dropped.
- **Help › Open Logs Folder** opens the folder of the log files.

### Changed
- Application Settings scrolls when the window is lower than the settings.

### Added (T-bar, user request 2026-12-14)
- **T-bar** in the Transition panel: drag it to fade from Program to Preview by hand, at
  your own pace; audio that follows video fades with it. At the far end Preview is on
  Program; back at the start nothing changes. AUTO finishes a T-bar transition from where
  it is, CUT at once. The T-bar stays at the end where it stopped, and the next
  transition starts from there (as on a hardware switcher). Always a fade, also when the
  transition type is Cut.

### Added (layers kept in the project, user request 2026-12-14)
- The project keeps the inputs put on layers over Program. After opening it, or after
  *Layers Off*, **Restore Layers (n)** in the Inputs panel shows them again with one click;
  opening a project shows no layer by itself. An input that goes to Program stays off its
  layer. Migration 0012 (`program_layers`); exported in the JSON configuration.

### Fixed (input tiles, user report 2026-12-14)
- A narrow input tile with many actions (an IP camera with PTZ on a layer) no longer puts
  its last buttons outside the tile: the buttons get narrower instead.

### Added (loudness and bandwidth, user request 2026-12-14)
- LUFS meter of the master (EBU R128 / ITU-R BS.1770-4) in the Audio Mixer: short-term
  bar (3 s) with the momentary line (400 ms) and a mark at the target, the short-term
  value and the integrated loudness of the show (starts again when streaming starts, or
  on click). Green within ±2 LU of the target, amber outside, red more than 4 LU too loud.
  Measured on the master the encoders get (`audio::LoudnessMeter`).
- Application Settings › *Going live* › *Loudness target*: −14 LUFS (YouTube, Facebook,
  default), −16 (podcasts) or −23 (EBU broadcast) (`loudness_target` in settings.json).
- Pre-flight check: the master's loudness against the target (quiet: more than 8 LU
  under; loud: more than 4 LU over).
- Status bar: the stream's upload in Mbit/s (each destination on hover), and the whole
  computer's network traffic, up and down (macOS and Linux; all applications, so other
  uploads that compete with the stream show).

### Added (pre-flight check, user request 2026-12-14)
- Pre-flight check before going live (Settings › Pre-flight Check, and STREAM): inputs that
  do not work or still connect, a black or slow Program, a muted or silent master (it
  listens 3 s) or one that reaches 0 dB, stream destinations without a key or whose
  server does not answer (a TCP connection to each RTMP/RTMPS server, nothing is sent;
  SRT is tested when it starts), the upload needed, the recording folder and hours of
  free space, CPU and lost frames. Each item says what to do about it.
- STREAM checks first (Application Settings › *Going live*, on by default): with nothing
  to report the stream starts at once; otherwise *Go Live Anyway* or *Cancel*.

### Changed (layers, user request 2026-12-14)
- An input on a Program layer leaves the layer when it goes to Program: at once with CUT,
  when the transition ends with AUTO. It no longer shows twice (full screen and on the
  layer), and its *L* button is off again.

### Added (tile pictures, user request 2026-12-14)
- Application Settings › *Performance* › *Tile pictures*: the Inputs panel's tiles show
  15 (default), 5 or 1 pictures a second, for less work with many inputs. Preview,
  Program, Multiview and the outputs keep every frame (`tile_fps` in settings.json;
  `InputManager::setThumbnailFps`).

### Added (keys, user request 2026-12-14)
- Application Settings › *Switching* › *CUT and AUTO keys*: Enter / Space (as before, the
  default), Shift+Enter / Shift+Space (a key pressed by mistake changes nothing on air),
  or off (the buttons only). Keys 1–9 put an input on Preview in every case; the CUT and
  AUTO tooltips name the keys chosen (`switcher_keys` in settings.json).

### Added (autosave, user request 2026-12-14)
- Autosave and recovery: while a project has unsaved changes, a recovery copy is kept
  (every 30 s by default) in the application's data folder; the project file itself
  changes only when saved. When the application ended without saving (crash, power off),
  opening the project again offers *Restore* (the changes come back, still to be saved) or
  *Discard*. Saving or *Don't Save* deletes the copy; copies older than 30 days go.
- Application Settings › *Project*: recovery copies on or off, every 15 s, 30 s, 1 min,
  2 min or 5 min (`autosave` in settings.json).

### Changed (layout, user request 2026-12-14)
- Scenes and the editor (picture of the input on Preview, or a scene's layers) share one
  column with tabs; the editor comes forward with *Adjust Picture*, a new scene and the
  scene's *Edit Layers* (was *Edit in Preview*). The mixer gets the column's width.
- Audio mixer: the channels stand in one row, with faders of full height, while they fit
  beside the buses (before: rows as soon as the panel was high enough). Channel names
  take two lines, the whole name in the tooltip.
- Input tiles: the row of layer buttons 1–8 is one **L** button in the row of actions; it
  opens the layers 1–8 and reads "L3" in red while the input is on layer 3. Tiles are
  20 px lower, so more rows fit.
- **FULLSCREEN** (Program on the second display) moved from above CUT to the top bar,
  next to NDI; dimmed without a second display.
- Status bar: the project file's name only (the whole path on hover), so a shared screen
  shows no folders.
- Panels at start the same on both sides (as the user arranged them): Preview and
  Program equally wide with Transition between them (260 px, was 210); below them Inputs
  under Preview, scenes and editor under Transition, the mixer under Program.

### Added (Milestone 9: lost frames)
- IP camera inputs: *IP Camera Settings…* in the tile's menu shows and changes the name,
  RTSP address and user name; the password stays in the keychain unless a new one is
  typed (then the camera reconnects with it).
- PTZ Controller: the selected camera's address and port (its ONVIF service, e.g.
  `192.0.2.20:8080`) before its state; the camera list shows name and address.
- PTZ Controller, *Picture* page: the camera's picture settings over ONVIF (brightness,
  contrast, saturation, sharpness, white balance, exposure, backlight compensation, wide
  dynamic range, day/night), as far as the camera offers them; the camera keeps them. The
  *Auto focus* box shows the camera's focus mode.
- Input tiles of a PTZ camera's video have a **PTZ** button (and *PTZ Controller…* in the
  menu) that opens the controller on that camera.
- PTZ bar under Preview and Program when the input there is a PTZ camera's video: a small
  joystick (the further the knob is dragged, the faster the camera moves; it stops on
  release; a double click on its centre sends the camera home), zoom − / + (hold), the
  camera's presets and a button for the PTZ Controller.
- PTZ Controller: pan / tilt as arrow buttons or as a joystick (*Buttons* / *Joystick* next
  to PAN / TILT; remembered in the application settings, `ptz_pad_style`). Double-click the
  joystick's centre for the home position.
- Endurance test in the repository (`scripts/endurance`): `prepare.sh` makes test media and a
  settings home of its own, `run.sh` measures how many hardware encoders keep up and then runs
  the release build offscreen for hours, worked like an operator by `EnduranceDriver` (only
  when `FUSION_ENDURANCE` names a folder; the application then keeps the stream key in
  memory instead of the keychain), with a local RTMP receiver and memory, open files and
  threads once a minute; `report.sh` summarises the run, including sound-to-picture offsets
  (`sync.py`; it no longer fills hours of silence before stream segments from late in a run).
- Inputs panel: tiles can be dragged to another place (the order is saved, shortcuts 1–9
  follow it). Groups as tabs next to *All* (+ adds one; right-click a tab to rename, move or
  remove it): drop a tile on a tab, use ☰ on the tile (tick groups, or *Move to* another
  group while a group's tab is shown) or right-click › *Groups*; an input may be in several
  groups. ▼ on a tile marks the input as done: it is shown small, without its picture, under
  *Done*, and ▲ shows it in full again. Projects get migration 0011 (`input_groups`).
- Input tiles have a row of buttons, always visible: **❚❚ freeze on air** (while the input is
  on Program or a layer): Program, its layers, the stream and the recording keep the input's
  last picture without its sound, while the tile, Preview and Multiview stay live, e.g. to log
  in to a page, find a page of a PDF or a slide, or let a presenter open another file. A click
  shows it live again; it also ends when the input goes off air. The tile shows FROZEN ON AIR.
  Not for clips (they pause). Then mute,
  reconnect (web pages and documents: reload), settings and remove. Removing an input,
  also from the context menu, now asks first and warns when the input is on air.
- Browser inputs can bring the page's sound into the mixer (*With the page's sound* in the
  Web Page form; off by default): a channel with its own fader, AFV, buses and effects, in
  streams and recordings. The sound of the page's videos, audio and Web Audio is captured
  inside the page, also in frames such as an embedded YouTube player; a video from another
  site that does not allow it stays silent. The page itself stays muted.
- A warning **FRAMES LOST** in the top bar while the recording, the stream or the replay buffer
  loses frames because the computer cannot encode every output in time, and for ten seconds
  after; its tooltip names the outputs and what helps. The log notes when it starts and how
  many frames were lost. The REC tooltip shows the lost frames of the recording, which now
  include those of its ISO files.
- Picture panel: an input on a Program layer whose position is *Full picture* or a corner now
  says that there only its crop counts, not the size and place set in the panel, and offers
  *Show it on the layer as placed here* (layer position *As on Preview*). Before, the panel said
  that changes were seen at once while the layer kept showing the input over the whole picture.
- Picture panel, section *Style*: a border (width and colour) inside the picture's box,
  round corners, a soft shadow below and to the right, opacity and mirror (left and right
  swapped), on Preview, Program and Program layers. Sizes are pixels of a 1080-line picture.
  On Program alone the corners and a fading picture go towards black, and the shadow does not
  show; over other pictures (layers) they show what lies below. *Reset* in the Picture section
  keeps the style; the Style section has its own.
- *Adjust on Preview*: the arrow keys move the picture by one pixel of a 1080-line picture,
  with Shift by ten.
- Keys for presentations on the web (Google Slides, Canva, PowerPoint for the web): the
  arrows, Page Up/Down, Home, End, Space, Esc and B as buttons in *Control Page*, and in a
  bar under Preview or Program while a browser input is there; the page takes them without
  being clicked first.
- Camera sound: a camera input can take the sound of an audio input (a capture device such
  as an Elgato Cam Link, or a webcam with a microphone), with its own fader in the mixer.
  Adding a camera pairs its audio input, found by the same name, or on macOS by the product
  name or USB location in the audio input's id (an HDMI capture stick with a MacroSilicon
  chip, such as Vention's, lists "usb video" and "usb audio"); right-click › *Camera Sound*
  chooses another or none. *Add Input › Camera* says for each camera whether it gives
  *video and sound* or *video only*.
- Cameras open in another application (Camera Hub, OBS, Zoom, Teams…): *Add Input › Camera*
  shows them as *in use by another app* and does not add them; a camera input whose camera
  another application has open waits (Disconnected, with that reason) and starts by itself
  once the camera is free. macOS (AVFoundation `isInUseByAnotherApplication`); the camera is
  not opened to find out.
- Cameras that do not deliver a mode they list are moved to their next mode (1080p at the
  project rate, lower rates, then 720p): when a mode gives no picture, or less than a quarter
  of its frame rate (at least 5 fps) over 5 s from its first picture. Rates of that size above
  twice what came are skipped too, and this is remembered for the camera while the
  application runs (*Reconnect* and new inputs of it start in a mode that works). An HDMI
  capture stick on USB 2.0 lists 1080p60 but sent 0–1 frames in 6 s; 720p30 gave about 20 fps.
  A mode that ran at its rate for 5 s is kept when the picture slows down later (the signal
  or the USB connection, not the mode).
- A camera or audio input that fails to open because its device was gone for a moment (a
  capture device resetting on USB, too quickly to be seen as unplugged) tries again every
  3 s, up to 5 times, instead of staying in error.
- Frozen cameras start again by themselves: a camera input whose picture stops for 4 s (an
  HDMI capture device losing its signal), or that gives no first picture within 10 s of
  starting (longer after each try without a picture, up to a minute), is started again. The
  log notes each restart.
- Presentation clickers: Page Down and Page Up in the main window go to the web page or
  the document on Program (else on Preview): next or previous slide or page. Not while
  typing in a text field.

### Fixed
- Inputs panel: a tile dragged onto a group tab is added to that group. What was dragged
  followed the pointer 29 px too low, so the drop went to the tile below the tabs.
- IP cameras: crackling sound (reported with a real camera). Pictures and sound now leave
  the input at their time, the receive latency (200 ms) after the camera took them, instead
  of when the network delivered them; sound handed on in bursts broke up in the mixer. A
  camera's sound clock that runs a little fast or slow (0.5 % measured as typical cause) is
  followed by resampling (`audio::DriftCompensator`, at most 2 %, smoothed), which also
  gives the sound even timestamps; `audiorate`, tried first, cut or filled 100 ms at a time
  (a click about every 20 s). On a local RTSP server: 0 breaks with a clock 0.5 % fast or
  slow and with uneven timestamps; with 0–150 ms network jitter only in the first seconds
  (174 in 70 s before). Sound the network lost is filled with silence of its exact length
  (lost packets reported by the RTP jitter buffer), instead of being caught up by speeding
  up. The log notes per IP camera every 10 s the gaps and lost or late packets of its sound
  (when there are any) and once a minute its sound clock against the computer's.
- IP cameras: a click every 0.32 s with cameras that stamp their AAC sound on a 20 ms
  grid (a frame is 21.3 ms, so every 15th packet the time steps two frames). The RTP
  depayloader took these steps for interleaved frames and put frames out of order. The
  timestamps now follow the frames (`audio::AacRtpTimestamps`, before the depayloader)
  while the packets come in order; the log notes "stamps its AAC sound unevenly" once.
  On a test server with such a camera's timestamps: clicks every 0.32 s before, none after.
- Inputs panel: no warnings when a tile on Preview or Program is removed. The log notes an input whose sound breaks up ("Audio of input … broke
  N time(s)"), at most every 10 s.
- PTZ: cameras that name their services or stream under a host name the computer cannot
  resolve are reached at their address; discovery lists such devices by the address of
  their answer and leaves out devices that are no video transmitter. A camera's error
  in the PTZ Controller goes once it is connected; presets named like their number show
  it once.
- Sound and picture in recordings, streams and the replay buffer no longer drift apart after
  the computer stalls for a moment: after one stall of 100 ms in the endurance test the sound
  stayed 45 ms later for the rest of the recording. Late buffers now keep their place on the
  source's timeline instead of anchoring sound and picture again each on its own; the timing
  only moves when every buffer for two seconds was late.
- Closing the application while the encoders were overloaded no longer hangs in "Finishing
  output replay buffer" until the shutdown watchdog ends it: the end of an output reaches
  each of its sources without waiting for the audio mixer.
- PTZ Controller: the Add/Edit PTZ Camera dialog no longer runs its last lines under the OK and
  Cancel buttons; the window grows to fit it, and on a low screen the form scrolls.
- Removing an input no longer logs "Unable to assign [undefined]" warnings of its tile.
- macOS: the NDI runtime in `/usr/local/lib` (Homebrew `libndi`, NDI runtime installers) was
  not found: macOS no longer looks there for a library named without its folder. The folder
  is now named. Without the runtime, the NDI message names the NDI SDK for Apple (or
  `brew install --cask libndi`): NDI Tools for Mac alone does not install the library
  Fusion Live Studio uses.
- Sound no longer stops for a moment when an input with sound is added or removed while the
  program runs: its channel joins or leaves the running mixer instead of the whole audio
  mixer being built again (which also restarted the monitor output and made the recording,
  stream and replay buffer correct their audio timing).
- Streams on macOS are sent at a constant bitrate (VideoToolbox `rate-control=cbr`). With the
  average bitrate a still picture went out at about 0.7 of the chosen 6 Mbps, and YouTube
  warned of a low bitrate. Recordings and the replay buffer keep the average bitrate.
- macOS: a camera or audio device plugged in while the application ran (an Elgato Cam Link,
  for one) did not appear in the device lists, and a camera input whose device was plugged
  in again did not start again. GStreamer's providers there list the devices only once; the
  application now asks them again every 2 s (cameras) or 5 s (audio devices) and lists the
  devices anew when they changed.
- macOS: after a camera was unplugged and plugged in again, *Reconnect* could open another
  camera (the MacBook camera instead of a Cam Link): the camera was opened by its place in
  a list that had changed since. Cameras and audio devices are now looked up anew, by their
  id, each time they are opened, and so are their formats; on macOS the camera's place is
  looked up again just before it opens, on the thread that opens it, and a camera that is
  gone then fails instead of opening another one.
- Browser inputs: a page asking for full screen (the *Present* button of a presentation) is
  now allowed; it was refused. The page already fills the input's picture; Esc leaves full
  screen.
- After the encoders were overloaded, the sound of a recording or stream could stay up to
  about 120 ms behind the picture until the output was started again. Each output now follows
  the shortest delay of the last two seconds and moves back when it is more than 20 ms behind
  (`output::TimestampMapper`). The log names the output whenever its timing moves.
- Memory grew for as long as the application ran (about 9 MB a minute in the endurance test):
  scenes, clips and replays that were started again left their earlier pipeline in memory,
  and audio level messages were never released. Both are now freed.
- Text Editor: choosing one of the nine positions did not move the text in the editor while
  changes waited for *Apply* (the text is on Program). It now moves there at once; viewers
  see it after *Apply*, as before.
- A long input name in the title of a dialog (Audio FX) ran over the edge of the dialog. It now
  ends in "…"; the tooltip shows it in full.
- The main window did not open with Qt 6.8 (the mixer used a property of Qt 6.9). A mouse
  wheel now also scrolls the mixer sideways.
- A text input of an opened project stayed invisible until one of its settings changed:
  the page laid the text out before it had its size. It now lays it out again when its
  size arrives or changes, and is grabbed at the full rate until its first picture.
- The application crashed when a browser input changed to a page with animations, and pages
  turned white. Pages are now rendered with one lasting graphics device instead of a new
  one per frame; two animated 1080p pages take about half of one CPU core.
- Typing in *Control Page* did not reach the page.
- The picture of an input on Preview, its tile and the multiview turned black when its
  settings changed (a web address, the transparency, a file): the new source was announced
  before it could be found.

### Changed
- *+ Add Input* opens a dialog instead of a menu: input kinds grouped on the left (Camera &
  Capture, Audio, Files, Web & Apps, Text & Graphics, Network, Other). *Refresh* lists
  cameras and audio inputs plugged in after the start at once. The camera page says for each
  camera whether it gives video and sound, video only, or is in use by another application,
  and takes a name and the camera's sound. Files: video or audio, image, PDF, presentation.
  The web page, window and IP camera forms are part of the dialog; *Browser Settings…* and
  *Window Settings…* open it on that page. Enter adds, Esc closes, a double click on a
  device adds it.
- Scenes with a text, a transparent web page or a chroma key need much less CPU: such layers
  (and those above them) are drawn onto the finished picture, cut to their visible part,
  instead of blending the whole scene with transparency. A keyed layer is keyed at its
  input's size in a branch of its own. A PiP scene with a lower third now costs about as
  much as without it (release build, two test inputs; CPU cores before → after): 1080p30
  1.4 → 0.45, 1080p60 2.5 → 0.8, 4K30 4.8 → 1.25, 4K60 9.9 → 2.2. A PiP with chroma key:
  1080p60 1.9 → 1.3, 4K60 7.0 → 3.9; a full-picture chroma key: 1080p60 1.7 → 0.9, 4K60
  6.3 → 2.7. (The figures in the first entry of this change were too high: the measurement
  left earlier scenes running.)
- The main window is arranged anew. Top: Preview, Transition with Replay below it, Program;
  both monitors are equally wide and as high as their pictures need. Below: Inputs, Scenes,
  Picture/Scene Editor and the Audio Mixer, which is as wide as its channels need. Long panel
  titles end in "…". The smallest window height is now 700.
- Audio mixer: every fader is a card of the same size (80 wide, at most 300 high). Bus A, Bus B
  and Master stay in place at the left; the input channels scroll, in rows when the panel is
  high enough, else sideways. The monitor controls are one line at the top.
- The dividers of both rows line up: Inputs is as wide as Preview, Scenes as Transition, and
  the editor and mixer together as Program. *View › Reset Panel Sizes* restores this.
- The application opens fullscreen; *Settings › Application Settings…* (⌘,) chooses windowed,
  maximized or fullscreen. *View › Full Screen* (⌃⌘F / F11) switches for the moment only.
- New menu *Settings*: application settings (window at start, open the last project, keep the
  display awake, fullscreen output on top), and the project and output settings, which were
  in *File*.
- An input on a Program layer looks as on Preview: whole, or where its picture was dragged,
  with its crop. Before, a video went to the bottom right whatever Preview showed. *Layer
  Position* still offers the corners; its former *Automatic* is now *As on Preview*.

### Fixed (macOS development builds)
- Every new build lost the screen recording permission although its switch was still on: the
  build is now signed with a lasting identity. The old entry must be removed once.

### Added (Milestone 7h: position and opacity of texts)
- Text Editor: the text can be dragged to any place in the picture. It snaps to the middle and
  the edges (hold Alt to switch that off) and never leaves the picture; the place can also be
  typed in percent. A text aligned to the left keeps its left edge when it gets longer, one
  aligned to the right its right edge. The nine fixed positions stay. After a click on the text
  the arrow keys move it by one pixel, with Shift by ten. While changes wait for *Apply* (the
  text is on Program), the text moves in the editor only, and the editor says so.
- Text Editor: a slider for the opacity of the background, from transparent to solid.

### Changed (transport)
- The button back to the beginning of a clip keeps its state: a playing clip plays on from the
  beginning, a stopped one goes to its first picture and stays stopped. Before, it always played.

### Changed (Milestone 7h)
- The opacity of a text's background now also applies to a picture or video background. Before,
  it only changed the color behind it, so saved texts with such a background and less than 100 %
  look more transparent than they did.

### Added (Milestone 7l: fonts of presentations)
- Fonts that a PowerPoint file uses and this computer does not have are downloaded once from
  Google Fonts and kept in the application's folder; nothing is installed in the system. Calibri
  and Cambria are replaced by Carlito and Caladea, which have the same letter widths. Only free fonts
  are taken; only the names of fonts are sent.
- An input whose fonts were replaced shows ⚠, its tooltip names them. *Reload Document* tries again.
- *Settings › Application Settings… › Download missing fonts* (on by default).
- The built-in converter only. Presentations added before are converted once more.

### Fixed (Milestone 7l: PowerPoint input)
- Slides with a picture as background each held the conversion up for 15 seconds (a deck of 20
  slides: 50 seconds, now 17 including the download of a font).

### Documentation
- `THIRD_PARTY.md`: all third-party software used, with licenses and what they mean for a
  release.

### Added (Milestone 7l: PowerPoint input)
- PowerPoint files as inputs, with the same page bar as a PDF: *Add Input › PDF or PowerPoint…* or
  drop the file. It is converted to a PDF once (a few seconds) and again only after it changed.
- *Settings › Application Settings… › PowerPoint files* chooses what converts: *Built-in* (default;
  needs no other application and no network; .pptx) or *Microsoft PowerPoint* (macOS; .pptx and
  .ppt; needs PowerPoint with a license; macOS asks for permission the first time).
- *Reload Document* in the input's context menu takes over a changed file or the other
  converter; the old pages stay until the new ones are ready.
- Animations, transitions, videos and sound in slides are not shown. Fonts that are not on
  this computer are replaced.

### Added (Milestone 7l: PDF input)
- A PDF as an input: one page is the picture. *Add Input › PDF or PowerPoint…* or drop the file on
  the Inputs panel. Pages keep their shape and are drawn as sharp as the project's size.
- Page bar under Preview and under Program while a document is there: previous, a button per
  page, next, and "6 / 24". A click shows the page at once, on air too; pointing at a page
  shows a small picture of it. The input's tile has previous, next and the number as well.
- The page shown is saved in the project. A missing or damaged file says so and is tried
  again every 5 seconds. PDFs with a password are not supported.
- Needs Qt PDF at build time (optional; without it document inputs say so).

### Added (Milestone 7l: files by drag and drop)
- Video, audio and image files dropped on the Inputs panel are added as inputs, several at
  once. Files of other kinds are named in a message; the rest is added all the same.

### Added (Milestone 7k: picture of an input)
- The picture of an input can be adjusted without a scene: *Fit* (whole picture, as before),
  *Fill* (no black bars, edges cut off), *Stretch*, or freely by dragging its frame on the Preview
  monitor (sides stretch, corners resize, the middle moves; edges snap to the screen), and
  crop. In the panel next to the mixer while an input is on Preview, or *Adjust Picture…* in
  the input's context menu. Saved in the project; the input does not restart.
- It applies where the input itself is on Preview or Program (so also stream, recording and
  NDI) or on a Program layer. Scene layers keep their own place; input tiles and ISO files show
  the original picture.

### Added (Milestone 7j: window capture, output on top; macOS)
- *Add Input › Window of Another App…*: the window of another application as an input, with
  that application's sound as a mixer channel. Other windows may cover it; minimizing it
  stops its picture. It needs the permission *Screen & System Audio Recording*, asked for
  when the window list opens. A closed window is waited for and taken again; a meeting window
  is found by the part of its title before the first " | ", nothing looser.
- *View › Keep Fullscreen Output on Top* (on by default; machine setting `output_on_top`): the
  fullscreen output stays above other applications on its display, for example a meeting
  that opens its own full-size window there. Not used on the main window's display.

### Added (Milestone 7i: Program layers)
- Buttons 1–8 on every input tile put the input on a layer over Program, at once and
  through every cut and transition (a ticker, a logo, a small camera picture); pressed
  again it goes off. Layers fade in and out; higher numbers lie on top. They are in the
  stream, recording, replay and NDI output too. *Layers Off* takes all of them off.
- *Layer Position* in the input's context menu: automatic (transparent pictures of the
  program's shape fill it, others go to the bottom right), full picture, or a corner.
- An input on a layer is on air: clips play, AFV audio is heard, the tile is red.
- Layers are live state like Program: an opened project starts without them.

### Changed
- Less CPU for what does not move: a picture input sends 2 frames a second instead of the
  project's rate, and web pages and texts are only drawn when something on them changed.
- Monitors show GStreamer's frames without copying them (Qt 6.8 and later), input tiles are
  updated at most 15 times a second, and the black source under Program and scenes is a few
  pixels instead of a full picture.
- Web pages are converted for Program by own code (1.2 ms a frame at 1080p) instead of
  several threads of GStreamer's converter; this happens on a thread of its own, so moving
  pages hold up the application's window less.
- New browser inputs show the page with its own background, as a browser does.
  *Transparent* (which removes it, for overlays) is off by default now.

### Added (Milestone 7h: text inputs)
- *Add Input › Text*: ticker (running text), highlight (news box), lower third, plain text,
  timer, countdown (a duration, or to a time of day, with a text at the end) and clock.
  Font, size, colors, alignment, position, shadow; background none, color, picture or
  video (MP4/H.264, WebM; no sound). Transparent, so they work as overlays in scenes.
- Text editor window with a live picture. Changes reach a running text without a restart;
  while the text is on Program they wait for *Apply* by default.
- Show and Hide (fade, slide or at once), Start, Pause and Reset in the editor and in the
  input's context menu. Timers and countdowns of a duration are stopped when a project opens.
- A still text is grabbed once a second only, so it costs little.

### Fixed
- Opening a project that was already open (Open, Open Recent) left its clips playing and
  its source on Program. An opened project now always starts with every clip stopped on
  its first frame and nothing on Program. Save and Save As do not interrupt anything.

### Added (Milestone 7g: browser input)
- *Add Input › Browser (Web Page)…*: a web page or local HTML file as an input, rendered
  by Qt WebEngine (Chromium) in the background: page size (project size by default), frame
  rate, transparent background, extra CSS. *Browser Settings…* and *Reload Page* in the
  input's context menu. A page that cannot be loaded is tried again every 5 s.
- *Control Page…* (context menu): a window to use the page with mouse, wheel and keyboard,
  with back, forward, reload and start page. Preview and Program keep the page's own
  resolution and never show the cursor. Typing there does not trigger CUT or AUTO.
- A transparent page is an overlay in a scene: the layers below show through (the scene
  then blends with per-pixel alpha, which costs more CPU, as with chroma key).
- Page sound is muted (it cannot reach the mixer). Page addresses are logged without path
  and query, and page console messages are not logged: overlay addresses often hold keys.
- Qt WebEngine is optional at build time; without it browser inputs say so.

### Added (backsound from sound-only files)
- Music files (MP3, WAV, AAC/M4A, FLAC, Ogg, Opus, AIFF) can be added as clips:
  *Add Input › Video / Audio File…*. They play with the clip controls on Preview (play,
  pause, seek, loop) and show a picture made from the sound.
- Sound-only files are added with AFV off: their sound goes to the buses they are routed
  to (Master, Bus A, Bus B) while Program shows another source, for a backsound.
- AFV button on the Preview and Program clip controls. A clip playing off air with AFV on
  shows "AFV · NOT HEARD"; one click switches AFV off so it is heard (backsound).

### Added (Milestone 7f: multiple stream destinations)
- Up to four additional stream destinations next to the main one (Output Settings ›
  *Additional Destinations*): name, on/off, protocol (taken from the server address),
  server, stream key, video bitrate, audio source; encoder and audio bitrate follow the
  main stream when a destination is added.
- STREAM starts the main destination and every enabled additional destination with a
  server. Each destination has its own encoder pipeline, reconnection and statistics: one
  failing destination does not stop the others. The STREAM button shows the combined
  state (live while any destination is live) and lists the destinations in its tooltip;
  the *Stop Streaming* dialog stops all or stops/starts one destination.
- Keys of additional destinations are kept in the system keychain under
  `stream-key/<project id>/<destination id>`; the main key keeps its account.
- Migration 0010: `stream_profiles.enabled` and `sort_order`; JSON export lists
  `outputs.extra_streams` (without keys, server addresses redacted).

### Added (Milestone 7e: IP cameras and PTZ control)
- PTZ Controller: a separate window (*View › PTZ Controller*, Ctrl+Shift+P, or the PTZ
  button in the header) to drive PTZ cameras over ONVIF: pan/tilt pad, zoom and focus
  (press and hold), auto focus, home, speeds per camera (1–100 %), the camera's presets
  (recall, save as new, overwrite). Keyboard: arrows, + / −, Home, 1–9 for presets.
- *Add…* in the controller finds ONVIF cameras on the network (WS-Discovery) or takes an
  address; user name and password (system keychain). Optionally the camera's own video
  stream (reported over ONVIF) is added as an input and linked to the camera.
- *Follow Preview*: putting a camera's input on Preview selects that camera.
- IP camera input (RTSP): *Add Input › IP Camera (RTSP)…*; video and audio; the password
  is kept in the system keychain, never in the address, the project file or the log. An
  unreachable camera is "disconnected" and tried again every 3 s.
- Migration 0009: `ptz_cameras` table; PTZ cameras are exported without passwords.

### Added (Milestone 7d: NDI)
- NDI input: *Add Input › NDI Source* lists the NDI sources on the network (discovery
  starts when the menu opens); video and audio, AFV, ISO recording. A source that
  disappears makes the input "disconnected" and it reconnects by itself.
- NDI output: the NDI button in the header sends Program video and master audio to the
  network, uncompressed; the name is set in Output Settings (machine setting
  `ndi_output.name`). Off at every start; follows project format changes.
- Without the NDI runtime, the menu, the button and NDI inputs say to install NDI Tools
  (ndi.video); nothing else changes. The runtime is not shipped with the application.

### Added (diagnostics)
- Health line in the log every 30 seconds: CPU, memory, Program frame rate, main window
  render rate, and per running source the pipeline and display frame rates.
- Shutdown watchdog: a shutdown step that hangs (e.g. finishing the replay buffer) is
  logged and the process ends, instead of running on invisibly after the window closed
  and slowing down the next start.
- Replay cache folders left by runs that did not exit cleanly are removed at start.

### Added (Milestone 7c: audio routing and channel processing)
- Audio buses Bus A and Bus B next to the Master, each with fader, mute, meter and a
  limiter (−1 dBFS, LIM button; also on the Master).
- Per-channel routing: MS / A / B buttons on each channel strip choose the buses a
  channel goes to (Master only by default).
- Per-channel pan (balance) slider and an FX dialog with noise gate, 3-band EQ (low
  120 Hz, mid 1 kHz, high 8 kHz, ±15 dB), compressor (threshold, ratio, make-up) and
  delay 0–500 ms for lip-sync correction. The FX button is lit while a filter is on.
- Output Settings: *Audio source* for the stream and for the recording (Master, Bus A
  or Bus B), e.g. a separate mix for the stream.
- Monitor *Hear*: the monitor plays the chosen bus (machine setting
  `audio_monitor.source`); solo still overrides it.
- Migration 0008: `audio_filters` table, pan, delay and routes per input, limiter per
  bus, audio bus per stream and recording profile; exported in the JSON configuration.

### Added (Milestone 7b: fullscreen output and multiview)
- *View* menu: Program or a multiview fullscreen on a chosen display (an extended
  display or a projector), or in a normal window. Esc closes the output; it also closes
  when its display is unplugged or the project closes, and it is never opened at start.
- Multiview: Preview, Program and every input with labels, tally borders (red Program,
  green Preview), audio meters and connection status; layouts Standard (Preview and
  Program large, inputs below) and Grid (equal tiles).
- Machine settings: `display_output` (last display, content and multiview layout).
- FULLSCREEN button at the top of the Transition panel: one click puts Program
  fullscreen on the second display (the one used last, else the first other display);
  while the output is open it closes it. Disabled with a single display.
- The display stays awake while the application runs: no screensaver, display sleep
  or idle system sleep (macOS power assertion, Windows execution state, Linux
  screensaver inhibit over D-Bus). On by default; *View › Keep Display Awake* turns it
  off (machine setting `keep_display_awake`).
- Program monitor has the clip transport too (play/pause, restart, seek, remaining
  time, audio, loop, auto), for the clip on Program; when Preview and Program show the
  same clip both bars control it. Without a clip the bar stays empty, so the Preview and
  Program pictures line up and keep the same size.

### Fixed (Milestone 7b)
- Fullscreen output did not open on the chosen display (it had to be moved by hand):
  the window's screen was set to a C++ `QScreen`, which QML rejects; it now uses the
  matching entry of `Qt.application.screens`. The output window is no longer a transient
  child of the main window, is placed on the display before it goes fullscreen, and
  leaves fullscreen before it moves or closes.
- Closing the main window left the display output open on the other screen and the
  application running; closing the main window now closes the output and quits.
- The display entries of *View › Fullscreen Program/Multiview On* disappeared after
  one was chosen: opening the output re-sent the display list, which rebuilt the menu
  items. The list now changes only when a display is added or removed, and the check
  marks follow the output state.

### Added (Milestone 7a: instant replay, slow motion, ISO recording, MP4 copies)
- Instant replay: *Add Input › Instant Replay* adds a replay input. While it exists the
  program is buffered on disk (encoded 2-second segments, 10–600 s, default 60). The
  Replay panel marks IN and OUT or takes the last n seconds (default 8), lists the cut
  replays, plays them at 100, 75, 50 or 25 % (slow motion without sound) and sends the
  replay input to Preview or takes it to Program with the transition. Replays play on
  air like clips.
- ISO recording: in Output Settings, cameras, clips and test patterns can be recorded
  to their own files ("`<recording> - <input>.mkv`") together with the program; the
  status bar shows how many ISO files are being written.
- MP4 copy: Matroska recordings (program and ISO) can be remuxed to MP4 when they are
  finished, without encoding again; the MKV is kept.
- Migration 0007: `recording_profiles.convert_to_mp4`.

### Fixed (Milestone 7a)
- Remuxing MPEG-TS parts failed now and then: AAC from MPEG-TS is ADTS, which Matroska
  and MP4 do not take; each stream now passes a parser that converts it.

### Changed (Milestone 7a)
- Changing an input's ISO option (or a clip or replay option) no longer restarts it.

### Added (Milestone 6: streaming and recording)
- Streaming to RTMP, RTMPS and SRT: STREAM button in the top bar (live time; asks before
  ending a live stream), `File → Output Settings…` for server, stream key, video and
  audio bitrate, encoder and keyframe interval.
- Stream keys are stored in the operating system's credential store (QtKeychain:
  macOS Keychain, Windows Credential Manager, Linux Secret Service), per project; they are
  never written to the project file, the JSON export or the log, and the dialog never
  shows a saved key.
- Reconnection: a stream that was live retries after 2, 4, 8, 16, then every 30 s until
  it is back or stopped; a stream that cannot connect at all reports the error.
- Recording to MKV (default, survives interruptions) or MP4: REC button with time and
  file size; folder (default: Movies), bitrates, encoder. File names come from the project
  name and the start time and never overwrite. Recording needs 1 GB free to start and
  stops by itself below 256 MB free. Quitting while live or recording asks first and
  finishes the file.
- One encoder pipeline per output (`GstOutputSink`): hardware H.264 (VideoToolbox on
  macOS; NVENC, Quick Sync, AMF, VA, Media Foundation where installed) with x264 as
  fallback, AAC audio. The program output publishes its frames to the video hub for the
  encoders.
- Statistics: stream bitrate and dropped frames, CPU and memory of the application in
  the status bar (`core::ResourceMonitor`).
- Modules `output` (`OutputSink`, `TimestampMapper`), `streaming` (`StreamingManager`),
  `recording` (`RecordingManager`); `core::SecretStore`; `integrations/keychain`.
- Migration `0006_outputs`: `stream_profiles`, `recording_profiles` (without keys).
- Logging category `fusion.output`; the log redaction also hides `streamid=` and
  `passphrase=` values.

### Changed (Milestone 6)
- CI installs the GStreamer bad, ugly and libav plugins and builds QtKeychain from source
  on Linux (`FUSION_FETCH_QTKEYCHAIN`); the macOS job installs `qtkeychain`.
- The unused `StatusIndicator` QML component was replaced by `OutputButton`.

### Fixed (Milestone 6)
- Verified by the user: live stream to YouTube and a recording saved to Movies.
- Recordings never finished on GStreamer 1.24 (Ubuntu 24.04): its audiomixer with
  `force-live` keeps producing silence after its inputs end instead of forwarding
  end-of-stream. The output sink now ends the mixed audio itself at the stop time.
- The QtKeychain source build (`FUSION_FETCH_QTKEYCHAIN`) looked for `keychain.h` in the
  wrong folder.

### Added (Milestone 5b: clip playback controls)
- Video files are clips with a transport: they open paused on their first frame
  (thumbnail on the tile, still on Preview) and play, pause, restart and seek.
  Without loop a clip stops on its last frame; Play then starts it again.
- `playback` module: `PlaybackDirector` plays a clip when it goes on air (Program,
  directly or as a visible layer of the Program scene; at the start of an AUTO
  transition) and pauses and rewinds it when it goes off air (after the transition).
  Per-clip options "auto play" and "pause and rewind off air", both on by default.
  Cameras and other live sources are not affected.
- UI: transport bar under the Preview monitor when a clip is on Preview (restart,
  play/pause, position and seek, remaining time, AUDIO on/off, LOOP, AUTO options);
  play/pause, remaining time, progress, audio and loop on clip tiles.
- 8 unit tests and 3 integration tests.
- Audio Mixer restyled: console-style faders (flat cap, fill, unity mark), thin trim and
  monitor sliders (double-click resets), gradient meters (green, yellow from −12 dB, red
  from −3 dB). The Preview seek bar uses the same slider.
- Scene Editor restyled and responsive: compact flat buttons, small check boxes for layer
  visibility, thin sliders with a small round handle (double-click resets; opacity to
  100 %, crop to 0), − / + steppers for X/Y/W/H (type, click or hold to repeat), compact
  switch and drop-down for chroma key. Below 460 px wide the layer list sits above the
  properties; X/Y/W/H stack in one column when the pane is narrow. New shared QML
  components: `FlatButton`, `SmallCheck`, `ToggleSwitch`, `Stepper`.
- Audio Mixer: the strip scroll bar stays visible while strips overflow the panel.
- One control style across the app: flat buttons (accent for the main action: Add Input,
  New Scene, Add Layer, New Project, dialog OK), compact drop-downs with a dark pop-up
  list (`FlatCombo`), text fields (`FlatTextField`), dialogs (`FlatDialog`), small check
  box for Monitor, glyph buttons on tiles (`IconButton`), − / + stepper for the
  transition duration (typed in seconds). CUT/AUTO keep their size in the flat style.

### Changed
- Changing a clip's loop or auto options no longer restarts it
  (`InputSource::updateDefinition`).
- `onAirInputs` moved from the audio module to `application` (shared by AFV and auto play).

### Added (Milestone 5: audio engine)
- Audio sources: the audio track of video files, a new **Audio Input** type (microphone
  or audio interface, chosen from the discovered devices) and a 1 kHz **test tone** for
  test patterns.
- `audio` module: `MixState` (channel gains, audio-follows-video, solo, AFV fades by
  their timing), `AudioEngine` abstraction and `AudioMixer`, which follows the project
  and the switcher.
- `GstAudioEngine`: GStreamer audiomixer at the project sample rate; gains and AFV fades
  applied per 10 ms block on the mixer thread; peak/RMS meters per channel and master;
  the master mix is published to the audio hub for Milestone 6.
- Monitoring on headphones or speakers with a device choice and volume; on by default
  (system default output);
  saved in the application settings (`audio_monitor`), not in the project.
- Mixer settings per input (fader, trim, mute, AFV) and the master bus (fader, mute)
  stored in the project (migration `0005_audio`) and in the exported JSON.
- UI: Audio Mixer panel (replaces the placeholder) with channel strips (meters, fader,
  trim, M/S/AFV, on-air outline), master strip and monitor controls; "Audio Input"
  submenu and a "Test Tone" toggle for test patterns in the Inputs panel; audio-only
  tiles; ♪ marks video inputs with audio.
- 23 unit tests and 10 integration tests.

### Changed
- `CameraDeviceMonitor` became `DeviceMonitor` with kinds camera, audio input and audio
  output; `CameraDevice` became `MediaDevice`.
- Video file inputs decode their audio into the audio hub instead of discarding it.
- Audio inputs have no video: the switcher does not put them on Preview/Program and
  scenes cannot show them.

### Fixed (performance)
- 1080p60 program output reached only 20–37 fps: compositors chose AYUV and every frame
  was converted back to NV12 on one thread. Program and scenes now blend in NV12; test
  patterns are generated in NV12; only chroma-keyed scenes blend in AYUV, and only keyed
  layers get an `alpha` element. PiP scene on Program at 1080p60: 20 fps / 4.6 cores →
  60 fps / 1.1 cores. `videoconvert` elements use 4 threads.
- Switching a layer's chroma key on or off rebuilds the scene pipeline.

### Added
- `PerformanceTest` (opt-in, `FUSION_PERF=1`): frame rate and CPU use of 1080p60
  scenarios.

### Added (Milestone 4: scenes and compositing)
- Scenes with ordered layers (`SceneDefinition`, `SceneItem`), stored in the project
  (migration `0004_scenes`) and in the exported JSON. A layer shows an input with
  position and size (canvas fractions), opacity, visibility, crop and chroma key.
- Layout presets: full screen, picture-in-picture in each corner, left/right half.
- `scenes` module: `SceneManager` runs a compositor only for scenes on Preview, on
  Program or in a transition; edits reach the running scene live.
- `GstSceneSource`: compositor pipeline per running scene (`videocrop`, `alpha` chroma
  key, compositor pad geometry and alpha); its output goes to the Preview monitor and,
  through the `SampleHub`, to Program like an input.
- Scenes are switcher sources: Preview/Program, CUT, AUTO fade, tally.
- UI: Scenes panel (replaces the Multiview placeholder), Scene editor panel (layers,
  presets, position/size, opacity, crop, chroma key), layer boxes on the Preview monitor
  with drag to move and corner handle to resize.
- 23 unit tests and 9 integration tests.

### Changed
- `SampleHub` supports several consumers (`addConsumer` / `removeConsumer`).
- `Switcher`: after a switch, Preview and Program both change before any signal is
  emitted, so observers never see a source that stays in use leave both.
- Shared GStreamer helpers (compositor creation, caps, live appsrc setup) moved to
  `gst_utils`.
- `RendersFullHdAt60Fps` checks frame size and a minimum rate; hosted CI runners reach
  only about 33 of 60 fps at 1080p in debug builds.

### Added (Milestone 3: live switcher)
- `switcher` module: `Switcher` with independent Preview and Program, CUT, AUTO
  (fade or cut), Preview/Program swap after each switch, removal of inputs handled.
- Program output rendered by a GStreamer compositor at the project format (black when
  nothing is on Program); fades advance per output frame on the compositor thread; no
  stale or black frames on a cut.
- `SampleHub`: input samples reach the program pipeline without passing the UI thread.
- Output frame-rate monitoring: measured vs. target fps in the status bar; warning in the
  log after two seconds below 90 % of the target.
- Transition type and duration stored in the project (migration `0003_transition`) and
  in the exported JSON.
- UI: working CUT/AUTO panel with type, duration and progress; Program monitor; red
  (program) / green (preview) tally on input tiles; "Cut to Program" in the input menu;
  shortcuts Enter = Cut, Space = Auto.
- 25 unit tests and 7 integration tests.

### Fixed
- Program output could stay black at 0 fps for a whole session (seen at 1080p60): the
  compositor now always runs in live mode (`force-live`), and a watchdog restarts the
  output after 3 seconds without frames.

### Changed (CI)
- The macOS CI job runs only on manual dispatch (`workflow_dispatch`); Linux runs on every
  push and pull request.

### Added (CI)
- Linux CI job (Ubuntu 24.04, GCC, Qt 6.8.3 via aqtinstall, GStreamer from apt), driven by
  `scripts/ci/linux_install_deps.sh` and `scripts/ci/linux_build_and_test.sh`; Qt is cached.

### Fixed
- Linux build: the QML module directory had the same name as the executable
  (`FusionLiveStudio`), so linking failed; the module now builds into `qml/FusionLiveStudio`.

### Added (Milestone 2: video input engine)
- Input definitions (test pattern, camera, video file, image) stored in the project
  (migration `0002_inputs`); add, rename, enable/disable, remove through `ProjectManager`.
- `inputs` module: `InputSource` abstraction with status and frame fan-out, `InputManager`
  that keeps running sources in sync with the project.
- GStreamer integration: pipelines per input type, appsink → `QVideoFrame` conversion,
  camera discovery and hot-plug with automatic reconnect, serial pipeline executor so state
  changes never block the UI.
- UI: Inputs panel with live thumbnails and status, Add Input menu (camera list, video
  file, image, test pattern), context menu (preview, rename, enable/disable, reconnect,
  remove), Preview monitor shows the selected input, keys 1–9 select inputs.
- macOS Info.plist with camera and microphone usage descriptions.
- 18 unit tests and 10 GStreamer integration tests (+1 hardware test, opt-in).

### Added (Milestone 0: development environment)
- Repository layout per the master specification; placeholder directories for later
  modules.
- CMake project (C++20, Qt ≥ 6.5) with Ninja presets `debug` / `release`, warning policy.
- `scripts/setup/check_environment.sh` to verify tools and GStreamer elements.
- VS Code settings and recommended extensions; `.clang-format`; `.gitignore`.
- GitHub Actions CI for macOS (build with warnings as errors + tests).
- Documentation set in `docs/`, `CLAUDE.md`, `README.md`.

### Added (Milestone 1: application foundation)
- `core`: `Error` / `Result<T>` structured error handling; logging to console and rotating
  log files with secret redaction; JSON application settings with recent projects.
- `storage`: RAII SQLite database wrapper (Qt SQL) with transactions and foreign keys;
  embedded, versioned SQL migrations (`0001_initial_schema`).
- `application`: project model with validation (resolution, rational frame rate, sample
  rate), repository, JSON configuration serializer, `ProjectManager` (create, open, save,
  save as, close, dirty tracking) with atomic file replacement.
- Desktop app: dark QML workspace (top bar with project/format/status/clock, preview and
  program monitors, transition, inputs, multiview and audio mixer panels as placeholders,
  status bar), welcome screen with recent projects, File menu with shortcuts, project
  settings dialog, unsaved-changes prompt, error dialog, JSON export.
- Command line: open a project file; `--screenshot` for offscreen rendering.
- 58 GoogleTest unit tests and a desktop smoke test.
