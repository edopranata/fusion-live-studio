# Hearing your own microphone without delay

Last updated: 2027-01-01

Speaking into a microphone and hearing yourself through Fusion takes about 45 to 55 ms:
capturing the sound, mixing it and playing it back each need a little time (measured on
Windows with a USB sound card, 2026-12-31). People notice their own voice coming back late from about
10 to 15 ms. This is the same for any software mixer, not only Fusion.

The answer is **direct monitoring** on the sound card: you hear your microphone straight
from the sound card, with no delay, and Fusion sends you everything else (music, clips,
guests). The stream and the recording still carry everything, microphones included.

## What you need

- A sound card with direct (hardware) monitoring: most USB audio interfaces have it, as a
  switch, a knob or a setting in the maker's app (for example Maono's ProStudio for the
  Maono P2, or Focusrite Control for a Scarlett).
- Headphones on the sound card's headphone output.

## Set up

1. **Sound card:** turn direct monitoring on for the microphone inputs, so your voice is
   heard in the headphones without Fusion.
2. **Mixer, each microphone channel:** routing **M** only; **A** off.
3. **Mixer, every other channel with sound** (clips, playlists, guests, NDI, browser
   pages): routing **M** and **A**.
4. **Monitor:** source **Bus A**, device the sound card's headphone output (for example
   "HP Out 1/2 (Maono P2)").
5. **Master out:** off, or on a device that does not reach your headphones. If the master
   is also played into the headphones, you hear your voice twice: once at once from the
   sound card, once later from Fusion.

| Path | What it carries | Where it goes |
|---|---|---|
| Direct monitoring (sound card) | your microphones, without delay | headphones |
| Monitor, Bus A | music, clips, guests: no microphones | headphones |
| Master | everything, microphones included | stream and recording |

The stream and the recording take the master from the mixer itself, not from the master
output device: turning the master output off changes nothing for them.

## Check

- Speak without music: you hear yourself once and without delay. The **MASTER** meter
  moves; **BUS A** does not.
- Play a clip: you hear it in the headphones, and **BUS A** moves too.
- Make a short recording: your voice is in it.

## Without direct monitoring: the sound card's ASIO driver (Windows)

When the sound card has no direct monitoring, or when you want to hear your voice with
Fusion's EQ and compressor, choose the sound card's **ASIO driver** (for example "Maono
ASIO") as the device of the output you listen to. ASIO plays the mix sooner than the usual
Windows path: with a Maono P2 the microphone in the headphones sounded "almost like direct
monitoring" (by ear, 2026-12-31; the microphone itself came in through the usual Windows
input).

- Each pair of an ASIO driver's channels is its own input or output, named as the driver
  names it (for example "Maono ASIO · HP Out 1/2", "Maono ASIO · OTG Input 1/2"). Without
  the names, Fusion lists the driver's first two channels; *Add Input › Read ASIO channels*
  reads them (the sound card stops for a moment).
- One ASIO driver can be an input and an output at the same time, and the sound card's
  other Windows devices keep working meanwhile (checked with a Maono P2).
- "Realtek ASIO" (the laptop's own sound chip) is not in the lists: it takes the laptop's
  speakers away from every other program while it is loaded, and its clock does not keep the
  rate it reports (tried on an Asus laptop, 2027-01-01: a droning loop, or with GStreamer's
  clock corrections off, broken and then no sound). Use the speakers over Windows' sound.
- An ASIO driver that is no longer installed (only its name left in the registry, as after
  a driver update) is not listed either; the log names it.
- Only one output on the headphones: if both the master output and the monitor play into
  them, you hear everything twice.

### The ASIO buffer size

The buffer size of an ASIO driver is set in the sound card's own app (for example Maono's
ProStudio), not in Fusion; Fusion uses what the driver gives it. The driver waits for one
buffer on the way in and one on the way out, so a smaller buffer brings the microphone back
sooner: from 512 to 128 samples (at 48 kHz) is about 16 ms less, 8 ms each way.

- 128 or 256 samples: checked on Windows with a USB sound card (2027-01-01), a microphone
  and the headphones both on the card's ASIO driver, a clip playing on Program: no breaks
  in the sound, and the audio mix's timing stayed steady.
- If you hear crackles or small breaks, the computer cannot fill such small buffers in
  time: take the next larger size (256, then 512).
- Change the buffer size while Fusion is closed, or at least with no input or output on
  that driver: the driver restarts when its buffer changes.
- The rest of the delay is Fusion's own mixing: *Low audio latency* (below) shortens it. For
  your own voice, direct monitoring stays the way without any delay.

### Low audio latency

*Settings › Application › Sound › Audio latency* sets how long the mix waits before the
monitor and the master output play it:

| Choice | The outputs play the mix | Use |
|---|---|---|
| Normal (default) | about 55 ms after its sound | every show; safe on a busy computer |
| Low | about 35 ms after its sound | hearing a microphone through Fusion on an ASIO driver |
| Lowest | about 15 ms after its sound | the same, with a sound card's ASIO driver |

- Low brings your voice back about 20 ms sooner: with a sound card's ASIO driver for the
  microphone and the headphones, about 40 ms from the microphone to the headphones, not 60.
  It is still not "no delay": for that, use direct monitoring.
- Lowest brings it about 20 ms sooner again: about 20 ms from the microphone to the
  headphones over a sound card's ASIO driver (Maono P2: blocks of 2.7 ms; under a full build
  on a laptop its microphone came at most 3 ms late, with 8 ms allowed). Sound that comes in
  blocks longer than 5 ms (clips, devices on Windows' shared sound that give 10 ms) is played
  its block's length later, so it does not click; the log says so ("is played 10 ms after
  it arrives"). If you hear clicks, choose Low.
- "Realtek ASIO" (the computer's own sound chip) stays out of the device lists: as an output
  it first failed to open and droned (its last buffer played in a loop) until Fusion opened
  it again, and the laptop's speakers over Windows' shared sound droned too after it had
  been used. The same speakers over Windows' shared sound alone were clean on Lowest.
- An output on Windows' shared sound (WASAPI, such as "Speakers (…)") stays later than the
  same card over ASIO, whatever you choose: Windows' own mixer and the driver's buffer come on
  top of Fusion's time. Tick **Exclusive** next to the device (Master out or Monitor) to
  skip Windows' mixer: see below.

### Exclusive (Windows)

A device chosen by name from Windows' list (not the default output, not an ASIO driver) has
an **Exclusive** box next to it in the mixer. Ticked, Fusion opens the device alone (WASAPI
exclusive mode), past Windows' own mixer: on a laptop's speakers the device's buffer is
5 ms, not 22 ms. Meanwhile **no other program is heard on that device** (the browser,
calls, Windows' sounds), and Fusion cannot use it for both the master output and the
monitor. A device that refuses exclusive mode (another program has it, or it does not
offer the mix's sample rate) is opened shared half a second later; the log says so
("could not be opened exclusively; it is opened shared"). It stays shared until you change
the output's device or the box again.

Some devices' clocks do not keep their rate without Windows' mixer: a laptop's own Realtek
chip ran 2 % slow, later about half its rate, and sounded rough, like a speaker driven too
hard (a USB sound card, the Maono P2, was clean). Fusion compares an exclusive device's clock
with the computer's every 4 s; a device off by more than 0.5 % is opened shared at once, and
the log says so ("does not keep its rate in exclusive mode (off by … %)"). A device that
keeps its rate is logged once ("keeps its rate in exclusive mode"). The same chip was steady
for 3 minutes once, then 3 % off; another time 14 % off after 6 s. So Fusion remembers such
a device (in the application settings): it always plays shared from then on, also after a
restart, and the mixer shows "plays shared" next to its Exclusive box. Untick and tick the
box to try it once more.

The box is unticked by itself when the output is switched off, or moved to a device that
cannot be exclusive (an ASIO driver's outputs, the default output): the output comes back
shared, and you tick the box again when you want it.

When Fusion opens such a device shared, the audio engine is built again, as when the audio
latency changes: every output stops for about 0.3 s (also an ASIO monitor). Opened shared
again within the running engine, the laptop's Realtek speakers stayed rough, then silent; in
a new engine they played at once. Unticking the box of a device that kept its rate only
opens that output again; the others play on.
- Sound from the network (NDI, IP cameras, remote guests) keeps the normal allowance for
  blocks that come late: it is played 25 ms later than local sound, and does not click.
- A busy computer may crackle with Low or Lowest (a block that misses the shorter wait):
  choose a longer one again.
- Changing it stops the sound for a moment (the audio engine is built again): change it
  before the show, not on air.

## A caller on a phone (mix-minus)

A phone connected to the sound card (on a Maono P2: its OTG port) brings a caller into the
show: the call's sound comes into Fusion, and Fusion's sound goes to the phone as its
microphone. The caller must hear everything **except their own voice**, or they hear
themselves back, late (an echo). That is a *mix-minus*, made with bus A.

1. **Input:** add the phone's input (on a Maono P2 over ASIO: "Maono ASIO · OTG Input 1/2";
   read the ASIO channels first).
2. **Mixer, the caller's channel:** routing **M** only; **A** off. The caller is in the
   stream and the recording, but not in what goes back to the phone.
3. **Mixer, every channel the caller should hear** (your microphones, clips, music):
   routing **M** and **A**. Channels the caller does not need: **M** only.
4. **Monitor:** source **Bus A**, device the output to the phone (on a Maono P2:
   "Maono ASIO · OTG Out 1/2").
5. **Master out:** your headphones (on a Maono P2: "Maono ASIO · HP Out 1/2"). You hear
   everything, the caller included. Your microphone comes back through Fusion here, so turn
   the sound card's direct monitoring off for it, or you hear yourself twice; over ASIO the
   delay stays small.

| Path | What it carries | Where it goes |
|---|---|---|
| Monitor, Bus A | everything except the caller | the phone (the caller hears it) |
| Master | everything, the caller included | your headphones, the stream and the recording |

Check: the caller hears you and the clips, without their own voice; the **MASTER** meter
moves when the caller speaks, **BUS A** does not. If you hear the caller twice, the sound
card also sends the phone straight to the headphones: switch that off in its app.

Checked on Windows with a Maono P2 and a phone call (2027-01-01): the caller heard Fusion
clean and without an echo, with the phone's input, the headphones and the phone's output
all on the "Maono ASIO" driver at once.

## Watch out

- Do not send the master output to the laptop's speakers while a microphone is on air: the
  microphone hears the speakers, and the sound feeds back (a loud howl).
- Two microphones on one stereo input (for example "In 1/2"): add the input twice and set
  each one's *FX › Input channels* to *Left only (mono)* and *Right only (mono)*; both
  channels are microphones (routing **M** only).
- Some sound cards mix the computer's sound into their own outputs or into a loopback input
  ("Stream Out" on a Maono P2). Do not take such an input into Fusion while Fusion plays into
  the same sound card: the sound goes round in a loop.
- The same goes for inputs that capture what the computer plays into the sound card
  ("Playback 1/2" on a Maono P2): Fusion's own sound comes back in, and you hear it doubled.
- Leave room above your voice: the loudest words should stay below about −6 dB on the
  **MASTER** meter. A compressor with +10 dB of makeup took a speaking voice to full scale
  (0 dB) in a test: lower the makeup (for example to +5 or +6 dB) until it does not.

Checked on Windows with a Maono P2 (2026-12-31): one voice, no delay, music from Bus A in the
headphones, the microphone in the recording.
