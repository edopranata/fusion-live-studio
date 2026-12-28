# Changelog of Fusion Live Camera (Android)

All notable changes are recorded here. Format based on Keep a Changelog. Releases are tagged
`android-v<version>`.

## [Unreleased]

### Added
- Fusion Live Camera, part 1: an Android phone films for a Fusion Live Studio show as a
  remote guest (WebRTC), on the local network. The guest link of the desktop's Remote Guest
  input is pasted or shared to the app from a chat; the host's certificate is trusted on
  first use (its fingerprint shown) and pinned for that host and port. Back or front camera
  and microphone to the host (VP8, Opus; picture size and bit rate as the host asks), the
  show (Program and its sound without the phone's own) back on the phone, ON AIR while the
  host has the phone on Program. Microphone and show sound can be muted; the screen stays
  on.
- The log (`adb logcat FusionCall:V`) gives the call's statistics every 5 s (frames
  encoded and sent, picture size, encoder, keyframes and PLI/NACK from the host, Program
  decoded, sound packets) and its events: call number, on air, camera switch, end.
- Scan QR code on the first screen: the back camera reads the QR code of the guest link
  in the host's Remote Guest dialog (QR Code beside Copy, Fusion Live Studio after 0.4.0)
  and fills in the link. CameraX and ZXing (Apache-2.0); the camera permission is asked
  for when scanning.
- Portrait: the app turns with the phone. Held upright, the host gets an upright 9:16
  picture (Program shows it with bars at the sides; a scene can place it); held sideways, 16:9
  as before. The phone turns the picture itself (the offer leaves out the video orientation
  header extension, which the host does not apply). The call's buttons go on two lines when
  upright.

### Fixed
- The picture no longer starts small: the call's bandwidth estimate starts at 60 % of the
  host's maximum bit rate (`VideoQuality`), instead of WebRTC's low start. In a check at
  1080p over Wi-Fi the host received 320x180 for half a minute and 1920x1080 only after a
  minute, and the picture looked soft that long.
- The picture is sent at the size the host asked for from the start: the sender keeps the
  size (`MAINTAIN_RESOLUTION`) and sends fewer pictures per second when bandwidth or the
  processor runs short. With the host's congestion feedback (desktop PR #82) the full bit
  rate came at once, but WebRTC still sent 540x960 for 46 s before 1080x1920.
- Every call starts with the microphone and the show's sound on. A mute left over from the
  last call stayed on when the phone joined again: with the microphone, the host got the
  picture but no sound; with the show, the phone played no sound of the show. The log says
  when either is muted or on again.
