# Fusion Live Camera (Android)

*Fusion Live Camera* (`apps/android`, application id `io.github.fusionlivestudio.camera`)
films for a Fusion Live Studio show with an Android phone. It joins a **Remote Guest**
input of the desktop application, the same way the guest page in a browser does, so the
phone is a source like a camera: Preview, Program, layers, scenes, its own mixer channel and
ISO recording.

Status: part 1 (milestone A1), implemented, needs a check with a phone.

## Using it

1. On the desktop: *Add Input › Network › Remote Guest*. The input's dialog shows the guest
   link (`https://<address>:7443/guest/<token>`), one per address of the computer.
2. In the app, tap **Scan QR code** and point the phone at the link's QR code (**QR Code**
   beside **Copy** in the dialog). Or send the link to the phone (a chat message, an
   e-mail) and share it to *Fusion Live Camera*, or paste it into the app. The phone must be
   on the same network as the computer.
3. Join. The first time, the app shows the fingerprint of the computer's certificate and
   asks whether to trust it (see below).
4. During the call the phone shows its camera, the show (Program) in a corner and **ON AIR**
   when the host has it on Program, a visible layer or a running transition. Buttons: front
   or back camera, mute the microphone, mute the show, leave.

The app keeps the screen on during a call and turns with the phone (as the phone's
auto-rotate allows). Held sideways, the host gets a 16:9 picture; held upright, an upright
9:16 picture, which Program shows with bars at the sides (or a scene places it). The phone
turns the picture itself: its offer leaves out the video orientation header extension,
which the host would not apply.

## How it works

The app talks to the desktop's guest server (`apps/desktop/src/guest/guest_server.cpp`):

| Request | Purpose |
|---|---|
| `GET <link>/status?session=` (empty) | Reach the host and check its certificate before the camera opens |
| `POST <link>/offer` `{"sdp", "name"}` | The call: a non-trickle offer; the answer gives `sdp`, `session` and `video` (`height`, `maxBitrate`) |
| `GET <link>/status?session=<id>` every second | `live`, `onAir`, `replaced` (the link was opened on another device) |
| `POST <link>/leave` `{"session"}` | Leaving |

The call is built as the guest page builds it (`guest_page.html`): one bundle
(max-bundle), a sendrecv transceiver each for the camera and the microphone with VP8 and
Opus first (H.264 first, constrained baseline, where the phone encodes it in hardware:
`org.webrtc.GuestVideoEncoderFactory` takes any hardware H.264 encoder, where WebRTC's own
factory takes only the old OMX names of Qualcomm and Samsung; the host then answers H.264
first and VP8 for Program), and the offer sent once ICE gathering is complete (at most 3 s; the host takes
no trickled candidates). The host sends Program and the mix-minus back on the same
transceivers. WebRTC comes from `stream-webrtc-android` (libwebrtc); hardware encoders are
used where the phone has them.

### Certificate

Fusion Live Studio makes its own certificate for guests (self-signed, kept in a file and
renewed after a year), so no certificate authority can vouch for it. The app trusts it on
first use: it shows the SHA-256 fingerprint and remembers it for that host and port once
the user accepts it. A different certificate later stops the call until the user accepts it
again (expected after the yearly renewal; otherwise someone else may be answering). Nothing
of the app's data is backed up or moved to another device.

### Privacy

The token of a guest link is a secret: logs show only its first characters
(`GuestLink.forLog`). The guest's name goes to the host only.

## Building

Needs the JDK of Android Studio (or JDK 21) and the Android SDK (platform 37.0,
build-tools 36.0.0).

```bash
cd apps/android
export JAVA_HOME="<Android Studio>/Contents/jbr/Contents/Home"  # macOS
export ANDROID_HOME="$HOME/Library/Android/sdk"
./gradlew assembleDebug testDebugUnitTest lintDebug
```

The debug APK is `app/build/outputs/apk/debug/app-debug.apk`; install it with
`adb install -r <apk>` (USB debugging on). CI (`.github/workflows/android.yml`) builds it,
runs the unit tests and lint (warnings are errors), and keeps the APK as an artifact for 14
days.

## Next parts

- Camera controls: focus, exposure, white balance, lens (wide, tele), 1080p60.
- A signed release build and the `android-v*` release workflow.
