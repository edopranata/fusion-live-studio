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

## Watch out

- Do not send the master output to the laptop's speakers while a microphone is on air: the
  microphone hears the speakers, and the sound feeds back (a loud howl).
- Two microphones on one stereo input (for example "In 1/2"): add the input twice and set
  each one's *FX › Input channels* to *Left only (mono)* and *Right only (mono)*; both
  channels are microphones (routing **M** only).
- Some sound cards mix the computer's sound into their own outputs or into a loopback input
  ("Stream Out" on a Maono P2). Do not take such an input into Fusion while Fusion plays into
  the same sound card: the sound goes round in a loop.

Checked on Windows with a Maono P2 (2026-12-31): one voice, no delay, music from Bus A in the
headphones, the microphone in the recording.
