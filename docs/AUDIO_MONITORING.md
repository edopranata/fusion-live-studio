# Hearing your own microphone without delay

Last updated: 2026-12-31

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

- Fusion uses the first two channels of an ASIO driver: "In 1/2" as an input, "Out 1/2" (on
  a Maono P2 its headphone output, "HP Out 1/2") as an output.
- One ASIO driver can be an input and an output at the same time, and the sound card's
  other Windows devices keep working meanwhile (checked with a Maono P2).
- "Realtek ASIO" (the laptop's own sound chip) is not in the lists: it takes the laptop's
  speakers away from every other program while it is loaded.
- Only one output on the headphones: if both the master output and the monitor play into
  them, you hear everything twice.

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
