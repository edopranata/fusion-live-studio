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

- The picture in H.264 where the phone encodes it in hardware (for example MediaTek's
  `c2.mtk.avc.encoder`): WebRTC's own hardware factory takes H.264 only from Qualcomm and
  Samsung encoders with the old OMX names, so such a phone encoded VP8 in software and made
  its picture small to keep up (270x480 within 10 s at 1080p). The offer then names H.264
  (constrained baseline) first and VP8 after it; Program comes back as VP8. Needs Fusion
  Live Studio after 0.4.0 (an older host answers VP8 only). Phones without a hardware H.264
  encoder send VP8 as before. The log says which encoder was found (`GuestVideoEncoders`).

### Fixed
- The picture no longer starts small: the call's bandwidth estimate starts at 60 % of the
  host's maximum bit rate (`VideoQuality`), instead of WebRTC's low start. In a check at
  1080p over Wi-Fi the host received 320x180 for half a minute and 1920x1080 only after a
  minute, and the picture looked soft that long.
- Every call starts with the microphone and the show's sound on. A mute left over from the
  last call stayed on when the phone joined again: with the microphone, the host got the
  picture but no sound; with the show, the phone played no sound of the show. The log says
  when either is muted or on again.
