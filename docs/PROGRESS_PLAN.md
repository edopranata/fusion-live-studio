# Progress Plan

Last updated: 2027-01-02

**Current milestone:** M9 (optimization and release); version 0.1.0 published as a
pre-release on 2026-12-14, 0.2.0 (first Windows installer) prepared on 2026-12-16, 0.3.0 published on 2026-12-25, 0.4.0 prepared on 2026-12-28, 0.5.0 published on 2027-01-01, 0.6.0 published on 2027-01-02, 0.6.1 (fixes) prepared on 2027-01-02. The notes below on M7 parts are from 2026-12-12/13.

M7l (documents): drag and drop, the PDF input with its page bar and
the PowerPoint input are implemented and need a check in the native app. M7k (picture of an input: fit, fill, stretch, crop): done, checked by
the user. M7j (window capture input, output on top): implemented; tested with a
capturer made for the tests; needs a check in the native app with Microsoft Teams and an external display
(planned for Monday 2026-12-14). M7i (Program layers, see below) and M7h (text inputs): implemented; tested offscreen only; needs a check
in the native app. M7g (browser input) is committed and runs in the user's app (about 29
fps in the health log); its points for the user to check are open. M7f (multiple stream destinations): implemented; tested with fake
encoder pipelines and in the app (offscreen); streaming to several real services at once
needs a check by the user. M7e (IP camera input over RTSP, PTZ control over ONVIF, PTZ
Controller window) is committed; a real camera (the user's Feelworld 4K12X) needs
hardware validation. M7d (NDI) is
committed; sending and receiving need the NDI runtime (NDI Tools) for validation. M7c (audio
routing) is committed and waits for the user's check by ear. M7b (fullscreen output,
multiview) is committed and was checked by the user on a second display. M7a (instant
replay, slow motion, ISO recording, MP4 copies) is committed and waits for the user's
check in the native app.
M7 was split with the user (2026-12-11): M7a first; NDI, PTZ, MIDI, virtual camera,
remote guest and advanced audio routing follow in later parts. M6 is done (YouTube stream
checked by the user). The backsound follow-up (sound-only files, AFV button) was checked
by the user on 2026-12-12 ("sudah berhasil").
**Deferred by the user (2026-12-12):** virtual camera, remote guest and MIDI controller,
the remaining M7 parts. They will be developed on Windows first, later (see "Deferred M7
parts" below). No code for them yet. **MIDI controller** started on 2026-12-25 on the Mac,
in parts, after the user asked to go on with the rest of M7 ("M7m: MIDI controller" below).
**Remote guest** started on 2026-12-25 on the Mac, in parts ("M7n: Remote guest" below):
part 1 (local network) and part 2 (the guest sees and hears the show) are implemented.
**Virtual camera** built on 2026-12-26 on Windows 11 ("M7o: Virtual camera" below).
**Android camera** (A1, *Fusion Live Camera* in `apps/android`) started on 2026-12-27:
part 1 (a phone joins a remote guest input over WebRTC) is implemented ("A1" below).

## M0: Development environment: Done

| Task | Status | Evidence |
|---|---|---|
| C++ compiler | Done | Apple clang 21 (Command Line Tools) |
| Qt 6 | Done | 6.12.1 (Homebrew) |
| GStreamer | Done | 1.28.9 incl. avfvideosrc, vtenc_h264, rtmp2sink, srtsink, mp4mux, matroskamux |
| FFmpeg | Done | 9.0.2 (Homebrew; includes GPL libx264, see TECH_STACK.md) |
| CMake, Ninja | Done | 4.5.1, 1.13.2 |
| VS Code configuration | Done | `.vscode/` |
| Repository | Done | Private GitHub repository `fusion-live-studio`, branch `main` |
| Documentation | Done | `docs/` |
| Basic CI | Done | Linux job (Ubuntu 24.04, GCC, Qt 6.8.3 via aqtinstall; `scripts/ci/`) runs on every push and pull request and has passed on GitHub (runs 48595204657, 48610218115). Since the repository is public (2026-12-14) Linux, Windows and macOS jobs run on every push and pull request that changes `apps/desktop/` (`.github/workflows/desktop.yml`); the macOS job leaves out eight tests that measure in real time, which the hosted virtual machine cannot meet (they pass on a Mac). |

## M1: Application foundation: Done

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Application launches | Done | `desktop_smoke_test`; manual launch on macOS |
| Main window renders correctly | Done | Offscreen render of welcome screen and workspace (no QML warnings) |
| Project can be created and saved | Done | `ProjectManagerTest.*` |
| Project can be reopened | Done | `ProjectManagerTest.CreatedProjectCanBeReopened`, `SavedChangesPersist`; app opens a project from the command line |
| Settings persist after restart | Done | `AppSettingsTest.PersistsAcrossInstances` |

Build: no warnings. Tests: 58 unit tests + 1 smoke test, all passing.

Not yet verified manually: interactive dialog flows (New Project → file dialog, Save As,
unsaved-changes prompt on quit) through the real UI. Their logic is covered by unit tests
of the underlying services.

## M2: Video input engine: Done

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Camera can be opened | Done (built-in camera) | Manual check in the app on 2026-12-10: MacBook Pro Camera runs live in Preview at landscape 1080p next to a video-file input. USB cameras and unplug/replug still need hardware validation. |
| Video file can be played | Done | `GstInputsTest.VideoFilePlaysAndFinishesWithoutLoop`, `VideoFileLoops` |
| Multiple sources can be managed | Done | `InputManagerTest.*`, `GstInputsTest.MultipleSourcesRunTogetherWithInputManager`; native render with 4 live inputs |
| Input errors are handled | Done | `MissingFileReportsError`, `CorruptFileReportsError`; error state shown on the tile |
| UI remains responsive | Done by design, not measured | Pipeline state changes run on the serial executor, frame conversion on streaming threads; no profiling yet |

Image input and test pattern: done (`ImageIsShownContinuously`, `TestPatternProducesFramesAtProjectFormat`).
Device disconnect handling: implemented (status `disconnected`, auto-restart on reconnect); needs
hardware validation with a USB camera or capture card.

Tests: 76 unit tests, 10 integration tests (+1 opt-in hardware test), 1 smoke test; all pass
locally. Build has no warnings (`-Werror`).

## CPU use (2026-12-12): Measured, first savings done (user check pending)

Asked by the user (90 % and more of one core with a photo, a ticker and a web page). CPU in
percent of one core, measured on the user's machine (Apple M4 Pro) with a copy of the
project, without a display (so without drawing the window):

| Case | Before | After |
|---|---|---|
| Empty project, Program 1080p60 | 13 | 12 |
| With the replay buffer (encodes Program all the time) | 20 | 20 |
| With a 4112×2336 picture | 26 | 12 |
| All (picture, replay, ticker, web page) | 46 | 33 |
| One web page that stands still (Metal) | not measured | 1 |
| Two animated 1080p pages (Metal) | 49 | 21 |

A release build makes no difference: the time goes into copying and converting frames.
In the user's app (picture, replay buffer, ticker, web page on Preview and Program): 85 to
100 before, 68 on average after the first savings (2026-12-12 14:52). A profile showed the
rest to be mostly memory copies. Second round: frames shown without a copy,
tiles at 15 fps, a 16×16 black source under compositors; the app measured 78 with a page
that moved all the time (not comparable with the 68), most of it the conversion of that page
to NV12. Third round: own conversion (`bgraToNv12`).
The app then measured 48, but its window only drew 10 to 25 frames a second (Program stayed
at 60): the conversion had moved to the UI thread, which also waited for the GPU for every
page picture; the Mac was in Low Power Mode. Fourth round: the conversion and the way
into the pipeline have a thread of their own. Drawing and read-back stay on the UI thread (two
moving 1080p pages hold it up for 11 % of the time): on a render thread Qt WebEngine leaked the
pictures of every page it left.
Open: Qt WebEngine itself keeps about 14 MB of graphics memory for every 1080p page closed or
left (test program without our code; the user's app shows no clear growth over a few pages).
Restarting the application frees it. Compare only intervals with the window in view (macOS stops drawing a covered window, the
health line then says "UI 0 fps") and a page that moves: 90 to 111 % in five sessions before,
65 % after, with the window and Program at 60 fps (2026-12-12 17:44; on AC power, the
sessions before partly on battery).

## Publishing as open source: Planned

Asked for by the user on 2026-12-12. Decided the same day: the public repository will be a **new
one without the history of this one**, which stays private. A public repository shows its whole
history, also files deleted later.

| Task | Status |
|---|---|
| List of all third-party software (`THIRD_PARTY.md`) | Done |
| License of Fusion Live Studio itself (`LICENSE`) | To be decided by the user |
| New repository with one first commit | Planned; only files that belong to the project, so without `laporan-undian-S3TJ89-batch-4.xlsx` (names of people) |
| Commits there with GitHub's no-reply address instead of a private email address | Planned |
| Read the documents for private notes (plans, equipment, events) | Open |
| README: status and features are those of Milestone 1 | Open |
| Contribution guide, security contact | Open |
| License texts inside the installers | Open, with packaging |

## M7l: Documents (PDF, PowerPoint) and files by drag and drop: In progress

Asked for by the user on 2026-12-12. All parts implemented.

| Task | Status | Notes |
|---|---|---|
| Drop files on the Inputs panel to add inputs | Done, needs a check in the native app (Finder) | `InputFiles.ExtensionTellsTheKindOfInput`; app run offscreen with a simulated drop of a picture, a video and a text file. PDF and PPTX followed with their inputs |
| PDF as an input: one page is the picture | Done, needs a check in the native app | Qt PDF (PDFium, optional; TECH_STACK.md). `DocumentInputTest` (page change without restart, rapid choices, missing and damaged file, stop at any moment, build without Qt PDF, thumbnails), `DocumentInput.*` |
| Page indicator: current page and number of pages; click a page to go there at once | Done, needs a check in the native app (pointing at a page for its small picture) | Page bar under Preview and Program, previous/next on the input's tile; works on air. Last page saved in the project. App run offscreen with a simulated click: page 3 to 6 on both monitors |
| PowerPoint (.pptx) as an input | Done with the built-in converter, checked by the user with own files (2026-12-12) | Converted to PDF once, then the same as a PDF. `SlideRendererTest` (real deck with chart, damaged file, cancelled at any moment), `PresentationInputTest` (converted once, reload keeps the old pages, failure, quitting, choice of program); app run offscreen |
| Missing fonts downloaded from Google Fonts | Done (checked by the user, 2026-12-12) | `OpenFontsTest` (candidates, once only, only free fonts, no connection), `ANoticeIsShownAndReloadConvertsAgain`; a deck with Montserrat SemiBold, Calibri, Lobster and Aptos converted with the real Google Fonts |
| Microsoft PowerPoint as the other converter | Implemented (macOS), needs validation with a licensed PowerPoint | The user's PowerPoint has no license. `PowerPointTest` with `FUSION_TEST_PPTX=<file>`. Windows: open, with the Windows build |

Order proposed: drag and drop, PDF, page indicator, PowerPoint.

Decided by the user (2026-12-12): a library inside the application converts (pptx-renderer);
Microsoft PowerPoint stays as a choice in the application settings. Not LibreOffice.

- Animations, slide transitions, videos and sound in slides are lost by the conversion. For
  those, a running slide show can be taken with the window capture input (M7j).

## M7k: Picture of an input: Done (checked by the user in the native app, 2026-12-12)

Asked by the user (2026-12-12): a captured window leaves black bars left and right; adjust
the picture of an input by dragging, as in vMix.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Fit, Fill, Stretch, free box, crop; same arithmetic for Preview and Program | Done | `PicturePlacement.*` (5 unit tests) |
| On Program, also for a picture that stands still and partly or wholly off the screen | Done | `ProgramOutputTest.PictureIsFilledStretchedMovedAndCropped` |
| Follows cuts and transitions; changes on air at once; the input does not restart | Done | `SwitcherTest.ProgramGetsThePicturePlacementOfItsInputs`, `GstInputsTest.ClipOptionsChangeWithoutRestart` |
| Panel and frame with handles on Preview | Done offscreen | App run with simulated drags |
| Works in the native app | Done | Checked by the user, 2026-12-12 |
| A Program layer looks as on Preview (asked for after that check) | Done (seen in the user's app, 2026-12-12) | `ProgramOutputTest.LayersAreDrawnOverProgramWithTheirTransparency`, `SwitcherTest.ProgramGetsThePicturePlacementOfItsInputs` |
| Main window rearranged: aligned dividers, Replay under Transition, mixer of equal cards | Done (arrangement given by the user, 2026-12-12) | Offscreen at four sizes |
| Settings menu; window at start windowed, maximized or fullscreen; open the last project | Done (checked by the user, 2026-12-12) | `AppSettingsTest.PersistsAcrossInstances`, `AppSettingsTest.UnknownWindowModeFallsBackToFullscreen` |

## M7j: Window capture, output on top: Implemented (needs a check in the native app)

Asked by the user (2026-12-12): Microsoft Teams "Optimize for room" opens its gallery
full-size on the second display, over the Program output. Chosen: capture that window while
it is covered, and keep the output above it (decision D16). macOS, and Windows since
2026-12-22.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Window as an input; follows the window's size; a still window keeps its picture | Done with a fake capturer | `WindowInputTest.ShowsTheWindowAndFollowsItsSize`, `StillWindowKeepsSendingItsPicture` |
| Sound of the application as a mixer channel, can be left out; a silent application still shows its picture | Done with a fake capturer | `WindowInputTest.SoundGoesToTheMixerOnlyIfWanted` |
| Closed window: reported, waited for, taken again; only the same kind of window | Done with a fake capturer | `WindowInputTest.WaitsForAClosedWindowAndTakesItAgain`, `InputDefinitions.WindowTitleMatchesTheSameKindOfWindowOnly` |
| Choosing the window; the output covers the external display, never the main one; switching on and off | Done offscreen | App runs with two simulated displays and a made-up window list |
| ScreenCaptureKit: permission, list, picture of the window | Done | The user's app, 2026-12-12: Teams meeting window on Preview, Program and tile; Program 60 fps, CPU 66 % |
| ScreenCaptureKit: sound of the application | Needs a check in the native app | |
| Mouse pointer not in the picture unless chosen (option *Show the mouse pointer*, `window_cursor`, asked by the user 2026-12-22) | Done (macOS `showsCursor`, Windows `show-cursor`) | `WindowInputTest.MousePointerOnlyIfWanted`; a pointer in a Teams screen share is part of the shared picture (drawn by Teams) and stays |
| The output stays above the Teams room window on an external display; Esc closes it | Needs hardware validation | |
| Windows: list, picture, size, closed window | Done; picture checked by the user with Teams (2026-12-22) | `WindowsCaptureTest.*` (a window of the test process, behind the others): listed (not in the picker), red then blue in NV12, fitted, closing reported |
| Windows: sound of the application | Done for applications that share their sound; not possible for the new Teams app (hint in the form) | Process loopback of a test process on two output devices (2026-12-23); with Teams: silence, while its output device carried the call (known Windows/Teams limitation) |
| Linux | Later | The input says that the system cannot capture windows; the menu entry is hidden |

## M7i: Program layers: Implemented (needs a check in the native app)

Asked by the user (2026-12-12): layers 1–8 on the inputs that go straight to Program, for
the running text. Chosen: blend finished program frames on the CPU (decision D15).

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Eight layers, one input each; on and off from the input tile | Done | `SwitcherTest.LayersStayOverProgramThroughCutsAndAreNotSaved`; app run (offscreen) |
| Transparent over Program, also in the frames for stream and recording; order, position, format change | Done | `ProgramOutputTest.LayersAreDrawnOverProgramWithTheirTransparency` |
| Clips play and AFV audio is heard while on a layer | Done | `PlaybackDirectorTest.ClipOnALayerPlaysUntilTheLayerGoesOff`, `AudioMixerTest.InputOnALayerIsHeardWhateverIsOnProgram` |
| 1080p60 stays at 60 fps | Done | `PerformanceTest.ProgramLayers` (Apple Silicon, % of one core): no layer 21, ticker 29, full picture 56, eight tickers 98; 59.5 fps or more |
| Own size and free position per layer, scenes on layers | Later | |

## M7h: Text inputs: Implemented (needs a check in the native app)

Asked by the user (2026-12-12): ticker over a picture or small video, highlight (chosen:
a news box), timer, countdown and others; "all at once". Specification 4.6 (text overlay,
lower thirds, ticker) and 4.7 (editor, font, color, background, alignment, animation,
live updates). Drawn by one page template on the renderer of M7g.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Seven kinds, transparent, at the project size | Done offscreen | `TextInputTest.EveryKindShowsItsBoxAndText`, `TextInput.*` (3 unit tests); pictures of every kind looked at |
| Text and look change on air without a restart; text is never markup | Done | `TextInputTest.TextAndLookChangeWhileRunning` |
| Timer and countdown: start, pause, reset, text at the end; stopped at first | Done | `TextInputTest.TimerWaitsForStartAndPauses`, `CountdownEndsWithItsText` |
| Countdown to a time of day | Implemented, not covered by a test | |
| Ticker; show and hide | Done | `TextInputTest.TickerMovesOnlyWhileShown` |
| Picture and video behind the text; a missing file is reported | Done | `TextInputTest.PictureAndVideoBackgrounds` (WebM); MP4/H.264 tried once in a prototype |
| A still text costs little | Done | `TextInputTest.StillTextIsNotGrabbedAllTheTime` |
| Text of an opened project appears by itself | Done (checked by the user) | Reported by the user (macOS); `TextPage.TakesItsSizeWhenItArrivesAfterTheText` (failed before the fix). Not reproducible in the app offscreen. The user's log shows Qt WebEngine delivering no picture ("null texture") while the still text was grabbed once a second only; now it is grabbed at the full rate, and laid out again, until its first picture |
| Own position by dragging in the editor, opacity slider (asked 2026-12-12) | Done offscreen | `TextInputTest.OwnPositionFollowsTheAlignedSideAndStaysInside`, `TickerOnlyMovesUpAndDown`, `BackgroundOpacityCoversPicturesToo`; drag and arrow keys simulated in the app; checked by the user (2026-12-13) |
| Editor with live picture | Done offscreen | App run: fields follow the edited text, on-air state recognised; the live picture needs the native app |
| Scoreboard, own templates, entry animations per letter | Later | Scoreboard needs its own control panel |

## Credits roll (2026-12-16): Implemented (needs a check in the native app)

Asked by the user (2026-12-15, details agreed 2026-12-16): credits after the event, rolling
over the closing video with a transparent background; written like in a word processor;
shown as a Program layer or in a scene; speed only, no duration; rolls until everything
has gone; the time until the credits are gone is shown. Built on a work branch, to be
merged after release 0.2.0.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| New text kind "credits": rolls up from below the picture until nothing is left; transparent | Done offscreen and on Metal | `TextInputTest.CreditsRollUpUntilEverythingHasGone` |
| Colour behind the column with opacity (asked by the user after trying it, 2026-12-16) | Done | `TextInputTest.CreditsCanHaveAColourBehindTheirColumn` |
| Column at the left or right edge with a margin (asked 2026-12-16: half of the picture for the credits; *Adjust on Preview* squeezed the text) | Done | `TextInputTest.CreditsColumnCanBeAtTheLeftOrRightEdge` |
| Play, pause, seek, back to the start; position and duration reported; speed changes the duration | Done | same test |
| Rolls on air as Program input, Program layer or in a scene; back to the start off air | Done | `PlaybackDirectorTest.CreditsRollWhileOnAirAndGoBackToTheStartAfterwards`; scenes use the same rule as clips |
| On air while the input starts (before its page is there) | Done | `TextInputTest.CreditsOnAirAtOnceRollWhenTheirPageIsThere` (failed on Metal before the fix) |
| Only the stored format: no markup, limits on lines and length | Done | `TextInput.CreditsKeepOnlyTheirOwnFormat`, `CreditsAreLimited` |
| Rich text editor (bold, italic, underline, size, colour, alignment, heading, role — name), paste cleaned | Done (editor text) | `CreditsDocument.*` (3 tests); the editor window itself needs a check in the native app |
| Controls: transport and speed −/+ under Preview and Program, play/pause and time left on the tile | Implemented | Needs a check in the native app |

## Audio visualizer (2026-12-25): Implemented (needs a check in the native app)

Asked by the user (2026-12-25, after the pictures of the sound): the spectrum as an input of
its own, showing the sound of the chosen audio bus (Master by default), with a transparent
background.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| New input type "visualizer": a bus (Master by default), a sound picture style, transparent or not; no sound of its own (it would come back into the mix) | Done | `Visualizer.ShowsABusWithoutSoundOfItsOwn` |
| Shows the chosen bus's sound from the audio hub, in the program's shape (at most 720 lines, 30 fps); another bus's sound is not shown | Done | `VisualizerInputTest.ShowsTheMasterBusInTheProgramShape`, `ShowsOnlyTheChosenBus` (since 2026-12-26 the test's sound comes from a thread that catches up, not a timer: on the macOS CI runner the timer gave too little sound, 15–18 pictures a second; passes on this Mac also with 20 busy processes) |
| Transparent background: BGRA frames, only the picture drawn (for layers and scenes) | Done | `VisualizerInputTest.TransparentBackgroundKeepsOnlyThePicture`, `SoundPicture.TransparentFrameKeepsOnlyThePicture`; drawing time also checked transparent |
| Dialog (name, bus, picture, transparent), *Add Input › Other*, tile settings and menu | Implemented | Offscreen screenshot; needs a check in the native app with the real mixer |

## Audio playlist (2026-12-25): Implemented (needs a check in the native app)

Asked by the user (2026-12-25, after the slideshow): an input that plays several sound files
one after the other. Its own input type, like the slideshow.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| New input type "playlist": list of sound files; at least one; sound, a picture from the sound; does not follow Program by default | Done | `Playlist.*` (3 tests) |
| Files play one after the other without a gap; at the end it stops, or starts again with loop | Done | `PlaylistInputTest.PlaysTheFilesOneAfterTheOtherAndStopsAtTheEnd`, `LoopPlaysTheFirstFileAgainAfterTheLast` |
| Shuffle: a new order every round, never the same file twice in a row | Done | `PlaylistCursor.ShufflePlaysEveryFileOnceARoundAndNotTwiceInARow` |
| Previous, next, from the start; file number and name | Done | `PlaylistInputTest.PreviousNextAndFromTheStart`, `PlaylistCursor.*` |
| Missing files skipped | Done | `PlaylistInputTest.MissingFileIsSkipped` |
| Changes apply while it plays; the file playing goes on when still listed | Done | `PlaylistInputTest.ChangedListKeepsTheFilePlaying` |
| Dialog (add files or a folder, order, loop, shuffle), tile, monitor bar and tile menu | Implemented | Offscreen screenshots; needs a check in the native app (by ear) |
| Pictures of the sound (asked by the user after a first try, like a hi-fi LED spectrum): seven styles (LED bars, bars, mirror bars, dots, circle, neon waves, waves; a glowing line of the wave was dropped after the user's try: at 35 ms a frame it held up the sound) for playlists and sound-only clips; spectrum from 40 Hz to 16 kHz, rises at once, falls slowly, peaks hold | Done | `SoundPicture.*` (unit 2, integration 6: LED colours, silence, fall, every style, drawing time under 15 ms a 1280×720 frame, element frame size) |
| The picture in the program's shape (at most 720 lines, 30 fps); the style changes while it plays, without a restart | Done | `PlaylistInputTest.SoundPictureHasTheProgramShapeAndChangesWhilePlaying`; needs a look in the native app |
| The picture goes on when the next file begins by itself (found by the user: it went away until as long as the files before had played) | Done | `PlaylistInputTest.SoundPictureGoesOnInTheNextFile` |

## One application at a time (2026-12-25): Implemented (needs a check on Windows)

Asked by the user (2026-12-25): when the application is open, starting it again shows the
open window instead of a second application.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| A second start finds the running application (local socket per user and data folder), hands over its project file (if any) and ends, before writing a log | Done | `SingleInstance.SecondStartHandsItsProjectToTheRunningOne`, `PlainSecondStartOnlyBringsTheWindowToTheFront`; app run on macOS (second start ended at once, the first came to the front) |
| The running window comes to the front (restored if minimised, its full screen kept); a project file is opened as File › Open Recent (unsaved changes asked first; the open project is not opened again) | Implemented | App run on macOS (offscreen); Windows: `AllowSetForegroundWindow` from the second start, needs a check on the Windows laptop |
| A name left by a crashed application is taken over; screenshots, the endurance test and test runs with their own data folder run beside it | Done | `SingleInstance.NameLeftByACrashedApplicationIsTakenOver`, `FirstStartFindsNobodyAndOtherFoldersAreOtherApplications` |
| macOS: a project file opened from Finder while the application runs (file open event) | Implemented | Needs a check with the installed package |

## Image slideshow (2026-12-25): Implemented (needs a check in the native app)

Asked by the user (2026-12-25): a new input with pictures one after the other, with a
choice of transitions between the pictures and the time each picture is shown. A
separate input type (not built from inputs already added); the audio playlist follows in
a later change.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| New input type "slideshow": list of picture files, each with the default time or its own; at least one picture | Done | `Slideshow.*` (9 tests) |
| Transitions: cut, fade, fade through black, push (4 directions), wipe (2), zoom in, random; transition time, at most half a picture's time | Done | `SlideTransitions.EachGoesFromTheOldPictureToTheNewOne`, `SlideshowInputTest.TransitionMixesThePictures`, `Slideshow.ChangeTakesAtMostHalfThePicturesTime` |
| Fit (whole picture, black bars) or fill (cropped); photos turned by their EXIF orientation | Done | `SlidePictures.FitShowsTheWholePictureAndFillTheWholeFrame` |
| Each picture's own place in the frame, as on the Picture panel (fit, fill, stretch, box, crop; asked by the user 2026-12-25), or the default; changes apply at once while it runs | Done | `Slideshow.PicturesTakeTheDefaultPlacementOrTheirOwn`, `Slideshow.PlacementIsStoredAsAnInputPictureIs`, `SlidePictures.OwnBoxAndCropPlaceThePicture`, `SlideshowInputTest.ChangedPlacementOfThePictureShownAppliesAtOnce` |
| Preview in the dialog of the chosen picture as it goes on air; thumbnails placed the same way | Done | `SlidePictures.PreviewKeyNamesFilePlacementAndFrame`; offscreen screenshots |
| Plays on air and pauses off air (like a clip); loop or stop on the last picture; shuffle | Done | `SlideshowInputTest.StartsPausedOnTheFirstPictureAndPlaysThemInTurn`, `WithoutLoopItEndsOnTheLastPicture`, `Slideshow.OrderIsAsListedOrShuffledTheSameWayForASeed` |
| Previous, next and seek; picture number shown | Done | `SlideshowInputTest.NextPreviousAndSeekChooseAPicture` |
| Changes apply while it runs, without starting again | Done | `SlideshowInputTest.ChangedPicturesApplyWithoutRestartAndKeepThePictureShown` |
| A picture that cannot be read: black, with a message on the tile | Done | `SlideshowInputTest.PictureThatCannotBeReadIsBlackWithAMessage` |
| Dialog (add pictures or a folder, order, own time, options), tile and monitor controls, tile menu | Implemented | Offscreen screenshots; needs a check in the native app |

## M9: Optimization and release: Started (2026-12-13)

- MJPEG for USB cameras (user's Windows log 2026-12-17, user approval the same day): the
  Cam Link at 1080p60 stopped sending pictures as soon as a USB camera (uncompressed
  1080p30) was added and never came back, while the USB camera ran on; together about
  3 Gbit/s of uncompressed pictures, the practical limit of one USB 3 controller.
  `cameraCapsChoices` now puts a mode's `image/jpeg` variant before the uncompressed one
  when the camera lists it and `jpegdec` exists; the pipeline then decodes with `jpegdec`.
  Capture modes are named with their format ("1280x720 MJPEG"), so a camera that does not
  deliver its MJPEG mode falls back to the uncompressed mode of the same size. macOS
  (AVFoundation lists no MJPEG) is unchanged. Tests: `CameraMjpegTest.*` (fake cameras).
  Needs hardware validation on Windows (two USB cameras and the Cam Link together).
- Lip sync of a USB camera's own microphone (user's Mac recordings, 2026-12-23): in the
  application's recordings the OBSBOT's sound came about 170 ms after its picture (finger
  snaps, three in a row, steady), in a QuickTime recording of the same camera less than one
  frame. The per-input delay cannot help (it holds picture and sound back together). First
  step: timing lines in the log (`core::LagStats`, `media::sampleLag`; `SampleLag.*`,
  `LagStats.*`): capture to arrival of pictures and of sound per live input, Program's
  making of pictures, the audio engine's master. The fix follows from what they show.
  They showed every step in time (pictures 17 ms, sound 11 ms after capture, Program and
  the mix a few ms), and `RecordingSyncTest` (a white frame and a loud sound marked at the
  same moment in the hubs, recorded with the hardware and the software encoder) finds them
  within one frame in the file: the offset arises in the capture itself.
- Delay per input (user's recording 2026-12-16: USB-C ~230 ms ahead of RTSP and HDMI→Cam
  Link): setting `picture_delay_ms` (`application::pictureDelayMs`, live video sources,
  0–500 ms); `GstInputSource` puts a queue ("picture-delay", also at 0 ms) with that
  `min-threshold-time` before the appsink and changes it live (`updateDefinition`; held
  down, the stepper opened the camera again every 0.2 s, user's log 2026-12-17); the input's channel delay in the mix is its sound delay plus the picture delay.
  Panel Picture › Timing. Tests: `GstInputsTest.PictureDelayHoldsThePicturesBack`,
  `GstInputsTest.PictureDelayChangesWhileRunning`,
  `AudioMixerTest.PictureDelayHoldsTheSoundOfItsInputBackToo`,
  `PictureDelay.LiveSourcesOnlyAndWithinItsLimit`. With shared cameras (PR #17) the
  followers get the leader's delayed pictures; a delay set on a follower alone delayed its
  sound but not its picture, and opened it again (Windows check 2026-12-23). Now the delay
  is the camera's: `PictureEditorModel::setDelayMs` sets it on every input of the camera
  (`application::sameCamera`), and a follower takes a delay change without a restart.
  Tests: `PictureDelay.InputsOfOneCameraAreKnownByItsDeviceOrName`,
  `SharedCameraTest.DelayOfTheCameraHoldsTheFollowersPicturesTooWithoutOpeningIt`.
- Master output and monitor separate (user request 2026-12-17: the master to a sound card
  or a mixing desk over USB, the monitor to the operator): `audio::OutputSettings`,
  `AudioEngine::setMasterOutput`; in `GstAudioEngine` the master level feeds a tee: one
  branch to its appsink (encoders) as before, one through a leaky queue (200 ms) and its
  own volume to the output device ("master-out-" elements; failures retried like the
  monitor's). Machine setting `master_output` (off by default). Default output follows the
  system: `DeviceMonitor::defaultDeviceChanged` from the polled providers' `is-default`
  (macOS) / `device.default` (Windows); outputs on the default rebuild. Tests:
  `AudioEngineTest.MasterOutputRunsNextToTheMonitorAndKeepsTheMaster`,
  `MasterOutputComesBackAfterItsDeviceFailed`, `OutputsOnTheDefaultFollowANewSystemDefault`,
  `AppSettingsTest.MasterOutputIsOffByDefaultAndKept`. Built on PR #18 (merge after it).
  Fixed 2026-12-24 (Windows: headphones unplugged and plugged in again stayed on the laptop
  speakers): a chosen device that leaves the list is waited for and opened when it returns.
  Test: `AudioEngineTest.ChosenOutputUnpluggedAndPluggedInAgainIsOpenedAgain`.

- Sound late per input (user's recordings 2026-12-23, OBSBOT on a Mac: sound ~160–180 ms
  behind its picture in Fusion, in time in QuickTime; the timing log and
  a recording test show the timestamps and the recorder in time, so the offset comes
  from the capture itself): setting `sound_late_ms` (`application::soundLateMs`, cameras,
  IP cameras, NDI, 0–500 ms) adds to the "picture-delay" queue
  (`application::pictureHoldMs`), not to the mix channel delay; set on every input of the
  camera, like the delay (`PictureEditorModel::setSoundLateMs`). Panel Picture › Timing ›
  Sound late. Tests: `AudioMixerTest.SoundLateHoldsOnlyThePictureBack`,
  `SoundLate.LiveSourcesWithSoundOnlyAndWithinItsLimit`. Needs hardware validation (the
  user's snap recording with about 170 ms).
- Shared cameras (user's Windows log 2026-12-16, user chose sharing over a block): two
  inputs of "UHD Camera" took the camera from each other every 3 s, as Windows opens a
  camera once. `GstInputSource` keeps the inputs that opened a camera by camera key
  (`cameraShare()`, UI thread); a later input of that camera follows it (no pipeline of its
  own: the leader's streaming thread hands each sample on under the follower's id, and the
  sound when both take the same sound device); when the leader stops, its followers start
  again and the first opens the camera. The capture mode is the leader's.
  `SharedCameraTest.*` with a device provider made for the tests (test pattern as a camera).
  Needs a check on Windows.
- Page transitions of documents (user request 2026-12-16, "follow the Preview to Program
  transition for now"): `DocumentRendererFactory::setPageFade` (set from the project's
  transition in main: Fade and its duration, Cut 0); the documents' worker blends the old
  page over the new one at the input's frame rate (`DocumentInputTest.PagesFadeIntoEachOtherWhenThePageFadeIsSet`).
  Other kinds (slide, wipe) would need new transition types first.
- No live picture on the monitors (user's Windows screenshots 2026-12-16: Preview kept a
  disconnected camera's last picture): `SwitcherViewModel::previewProblem` /
  `programProblem` list inputs seen there (`onAirInputs`, plus Program layers) that are
  Disconnected or in Error, with the first line of their status; `MonitorView` shows them
  as a blinking bar over the picture (operator only). Checked offscreen with a camera whose
  device is missing (screenshot); no automated test (QML).
- Windows audio devices plugged in again (user report 2026-12-16): a USB audio device
  unplugged and plugged in came back only after a restart. The log showed the camera of a
  USB-C device reported at once, its microphone never. The WASAPI provider
  (`wasapi2deviceprovider`, `device.api` "wasapi2") is now polled like the macOS
  providers: its devices are listed every 5 s. Refresh did not help either (the user):
  the monitor kept the provider's old list even when started again, so the devices of
  polled providers are now taken from that fresh listing, not from the monitor; inputs
  start again on `deviceAdded`. First installer check (2026-12-16 19:18 WIB): the camera
  came back at once, its microphone only on Refresh. Cause: GStreamer keeps one provider
  instance per factory, and a started one only returns its kept list. WASAPI is now asked
  through an instance of its own that is never started (each listing enumerates the
  endpoints). Needs a check on Windows.
- Windows camera sound (user report 2026-12-16): the Sound of a USB camera was not chosen
  by itself. `audioOfCamera` now also reads Windows names, "<kind> (<device>)": the part in
  parentheses (without a last "Audio"/"Microphone") equal to the camera's name or the start
  of it, at least 5 letters (`CameraSound.WindowsMicrophoneIsFoundByTheNameInParentheses`,
  names from the user's log). A camera whose microphone has another name ("UHD Camera",
  "HD Audio") is still chosen by hand.
- Monitor after a device change (user's Windows logs 2026-12-16, 16:31 and 19:18 WIB): a
  USB device plugged in or out changed the default output; the monitor sink failed with
  AUDCLNT_E_DEVICE_INVALIDATED and the engine ran without monitor until a restart.
  `GstAudioEngine` now tries the monitor again (1, 3, 10, 30 s, then every minute; at once
  when the output devices change) and logs when it is back
  (`AudioEngineTest.MonitorComesBackAfterItsDeviceFailed`). Each try rebuilds the mix (a
  short gap). Needs a check on Windows.
- Mono microphone on one side only (user, 2026-12-16, MacBook microphone to Bluetooth
  headphones): osxaudiosrc lists the built-in microphone as channels=1 first, then as
  stereo (channel-mask 0x3); the tail asked for stereo and got the stereo one with sound on
  one side. `addOwnChannels` puts a capsfilter with the first listed channel count between
  the device and the tail (audio inputs and camera sound); audioconvert spreads mono over
  both sides. No automated test (audiotestsrc fills both sides either way); needs the
  user's check.
- Sound timing after an audio engine restart (user's Mac log, 2026-12-23: "replay buffer
  audio timing moved by 116699 ms" after choosing another master output). The engine's
  timestamps begin again at each rebuild; the encoders' `output::TimestampMapper` anchors
  the sound again at its arrival, so the large number was the time since the previous
  start, not a jump of the sound. What did move: the first buffers of the new engine
  arrive about 60 ms late, and the mapping stayed that late for its 2 s window. After a
  restart it now moves to the shortest delay after 0.5 s (`settleNs`,
  `TimestampMapper.SettlesSoonAfterTheSourceRestarts`), and the log says "source started
  again". Needs a check in the user's app (replay of a moment right after changing the
  master output).
- Camera sound at the start (user's Mac log, 2026-12-23: after reopening the app the
  OBSBOT camera had no sound; its microphone was listed 1 ms after the camera opened):
  `GstInputSource` remembers that the camera's sound device was missing and opens the
  camera again when the audio device monitor lists it
  (`CameraSoundTest.SoundListedAfterTheCameraOpenedJoinsIt`, fake camera and microphone
  providers). Needs a check in the user's app.

- Projects from newer versions (2026-12-16: the user's project with a Credits input did not
  open in a build without Credits: "The project file is damaged"; 0.2.0 does the same):
  text inputs of an unknown kind are loaded and saved unchanged
  (`application::isTextFromNewerVersion`; the repository accepts them, `updateInput`
  allows renaming and moving), the input source reports "made with a newer version", the
  Text Editor does not save them. Unknown input types get an "update the application"
  message (`InputsPersistence.TextKindOfANewerVersionIsKeptAndTheProjectOpens`,
  `InputTypeOfANewerVersionSaysSo`).

- Windows camera list (user's screenshot and log, 2026-12-16): each camera appeared two or
  three times in *Add Input* and one choice selected all of its rows. GStreamer's Media
  Foundation provider (also enumerating through DirectShow) and the Kernel Streaming
  provider report the same camera; the camera id on Windows is its name. The device
  monitor now keeps one entry per id, preferring Media Foundation, and logs the element a
  device is opened with (to see why the Cam Link gave about 10.6 fps). Saved projects keep
  their camera ids. Two cameras with the very same name still cannot be told apart.
  Checked by the user on Windows (2026-12-16): each camera listed once, the USB-C camera
  and the Cam Link opened with `mfvideosrc`; the Cam Link went from 10.6 to 14 fps, which
  is about what a USB 2 port carries for uncompressed 1080p.

- IP camera after a network drop (user's Windows log of 2026-12-15, 8 hours, steady at
  30 fps and ~1.5 GB): a camera that ended its stream (EOS) stopped for good ("Playback
  finished"). Fixed: live network inputs connect again
  (`IpCameraTest.CameraThatEndsItsStreamIsConnectedAgain`, fails with the old code). Retry
  rule chosen by the user 2026-12-16 (option B): 3 quick tries, then every 30 s as
  "offline"; Reconnect tries quickly again and reconnects the linked PTZ camera
  (`IpCameraTest.UnreachableCameraIsOfflineAfterThreeTriesAndReconnectTriesQuicklyAgain`).
  Checked by the user on Windows (2026-12-16, a PTZ camera): the stream ended, three
  quick tries, "offline" every 30 s, and Reconnect brought the picture and PTZ back at
  once (log).
- Release 0.2.0 prepared (user approval 2026-12-16): version 0.2.0 in
  `apps/desktop/CMakeLists.txt` and the website package, changelog section with a summary,
  README and website (English, Indonesian) offer the Windows installer with the SmartScreen
  hint. The IP camera reconnection fix was checked on the laptop and merged first (PR #12),
  so it is part of 0.2.0; the tag `desktop-v0.2.0` follows.
- Website refresh (user request 2026-12-16: more modern, light animations, the logo):
  new layout and motion in `website/` (Vue, CSS only, `src/reveal.js`), English and
  Indonesian texts; checked in Chrome at desktop and phone widths. The Windows download
  text changes when 0.2.0 is released.
- Website workflow fixed (user approval 2026-12-16): after the icon merge the deploy step
  found no artifact twice although the upload had succeeded (known race in
  actions/deploy-pages); build and deploy are now separate jobs. Deployed from `main` on 2026-12-16 (build and deploy jobs passed).
- CI retries a failed test once on Linux and Windows too (user approval 2026-12-16): scene
  layer tests (`SceneSourceTest`) and a browser test failed once each on the hosted runners
  (2026-12-15) and passed when run again.
- Platform test status (user request 2026-12-15): `docs/PLATFORM_TEST_STATUS.md`, one table
  per area with 🟢 tried / 🟡 not tried yet / 🔴 problem / ⚪ not available for Mac,
  Windows and Linux; updated after each check on a real computer.
- Application icon (user request 2026-12-15, concept "F with a live dot" chosen from
  three): SVG source and generated `.icns`, `.ico` and PNG in `app/resources/icon/`;
  bundle icon on macOS, executable and installer icon on Windows, window icon from the
  Qt resources. Checked in the macOS debug bundle; the Windows icon needs a check on the PC.
- First run on the user's Windows laptop (2026-12-15): the installer starts the app. Finding:
  an IP camera's picture flashed green for 1-2 seconds (damaged H.264 frames after lost or
  late RTP packets; the Windows decoders show them, VideoToolbox hides them). Fixed: the
  depayloader waits for a keyframe and requests one, the decoder discards corrupted frames
  (`gst_input_source.cpp`). The log now names each camera's video decoder and counts lost
  picture packets; the user's first log (3 cameras, about 90 min) only counted sound packets
  (a few lost). IP camera tests pass (RTSP loopback). Checked on the PC (2026-12-15): no
  green frames; the new log shows `d3d12h264dec` and up to about 40 lost picture packets
  per 10 s on one camera (its network link), dropped without green frames.
- Fullscreen output on Windows (user report 2026-12-15): opened on the laptop's display
  although the log named the external display. Placement moved to
  `DisplayOutputModel::placeOnScreen` (screen, then one `setGeometry`) and `checkScreen`
  (logs the window's display, places it again once). Builds and tests pass on macOS;
  checked by the user on the Windows laptop with an external
  display (2026-12-16): the output opens on the chosen display.
- Windows installer (user request 2026-12-14): Inno Setup package built and checked on CI
  (`apps/desktop/scripts/packaging/windows`, `release.yml` builds macOS and Windows packages
  and publishes both). Needs a check on the user's Windows 11 laptop (RTX 4070 Laptop GPU,
  Ryzen 9): install, start, cameras, microphones, NVENC recording, a stream.
  First CI build: installer 190 MB (141 GStreamer libraries, 269 plugins, GIO OpenSSL
  module, CA certificates), package check passed. Web page tests: 11 left out on the CI
  runner (no GPU, pages without transparency); transparency needs a check on the PC.
- Windows network totals (`GetIfTable2`) and output window on top (`SetWindowPos`)
  written 2026-12-14; the network test runs in Windows CI; both need a check on the PC.
- Repository layout (user request 2026-12-14): one repository, the desktop application in
  `apps/desktop/` (executable in `apps/desktop/app/`), room for an Android app under
  `apps/`; CI `desktop.yml` with path filters; release tags `desktop-v*`. Checked: full
  build and ctest at the new place (552/552), disk image built from it (252 MB, signature
  verified); CI on GitHub (Linux, Windows) green at the new place.
- `writing-block.md` updated to version 1.1.0 (2026-12-14, user request): English
  throughout, status and milestone table, directory layout, FFmpeg only through GStreamer,
  database tables as built, GPL-3.0-or-later, finished first task marked as history.
- Open source preparation (user request 2026-12-14): license GPL-3.0-or-later (`LICENSE`),
  website `website/` (Vue 3 + Vite, English and Indonesian; screenshot from a demo project;
  checked in headless Chrome at desktop and phone widths), Pages workflow (runs only in a
  public repository), README updated. The public repository will be a new one, starting
  with an initial release of the current version (user decision). Not yet: the new
  repository and its first release. Release process (decided 2026-12-14,
  `docs/RELEASING.md`): first public release `desktop-v0.1.0` marked as pre-release; work branches
  and pull requests once public; tags `desktop-v*` build and publish the release on CI (not yet
  tried: needs a tag in the public repository).
- Windows preparation (user request 2026-12-14): CI job `windows` (MSVC 2022, Qt 6.8.3,
  GStreamer 1.28.9 MSVC installer, QtKeychain from source, warnings not yet errors). The
  whole project compiles with MSVC; tests run (497 without Qt WebEngine and Qt PDF). Fixed
  on the way: `NOMINMAX`, static GoogleTest, transitions waiting out early timers, a stats
  test that depended on timer order, MSVC debug speed limit of a picture test. Open: SRT
  crash on exit (test skipped on Windows). `docs/WINDOWS_PORT.md` lists the work left
  (network totals, window capture, output on top, installer). Needs the user's Windows PC
  for a first run of the app.

- macOS package (2026-12-14): `scripts/packaging/macos/package.sh` and `bundle_dylibs.py`
  make `dist/FusionLiveStudio-0.1.0-macOS-arm64.dmg` (248 MB; about 600 MB unpacked); the
  runtime uses the bundled GStreamer, GIO TLS module and CA certificates
  (`gst_runtime.cpp`). Checked: copied out of the disk image and run offscreen with a
  scratch home: no library loaded from Homebrew (146 checked), inputs, audio and replay
  buffer work, GnuTLS from the package. The user's first install showed text inputs
  "Disconnected" (Qt WebEngine's QML module and its helper's libraries were missing): fixed
  (`qml_imports`, `@rpath` for the helper); text pages load in the package. Needs a check on a Mac without Homebrew and with a
  real RTMPS destination. Not for publication before the license review (GPL x264 and
  FFmpeg, see `docs/PACKAGING.md`). Windows and Linux packages: not started.

- Files (user requests 2026-12-14): output folder (`AppSettingsData::outputFolder`, default
  *Movies/Fusion Live Studio*, `RecordingManager::setDefaultDirectory`), Program snapshot
  (`RecordingManager::snapshotPath`, `ui::SnapshotModel`: `ProgramOutput::lastFrame` to
  PNG on a worker thread), cache and logs (`core::folderUsage` / `removeFolderContents`,
  `PresentationConverter::clearCache` keeps shown PDFs and refuses during a conversion,
  `OpenFonts::clear`, `ui::StorageModel`, `CacheLogsDialog.qml`; since 2026-12-24 the
  Settings window's `StoragePage.qml`). The application has no other cache of its own:
  the replay buffer is removed at exit, recovery copies are not a cache, web pages use an
  off-the-record profile. Tests: `FolderUsage.*` (3),
  `RecordingManagerTest.TheDefaultFolderCanChangeAndSnapshotsGoWithTheRecordings`,
  `AppSettingsTest` extended. Offscreen: snapshot 1920×1080 written, cache (3 files) cleared,
  19 old logs deleted, dialogs shown. Done; tried by the user.
- Rehearsal checklist (user request 2026-12-14): `docs/REHEARSAL_CHECKLIST.md` gathers the
  points of this plan that need a check in the native app or hardware validation, in the
  order of a show (set up, inputs, switching, sound, outputs, load and shutdown), and lists
  what the user's shows already used. Waits for the user's rehearsal; its results update
  the statuses here.
- Small settings (user request 2026-12-14): interface size (`AppSettingsData::uiScale`; Main.qml
  scales the header, the workspace, the status bar and the window's overlay at once, no
  restart: user request after a first version that needed a restart), countdown in the header (`core/countdown`, `ui::ClockModel`,
  `HeaderClock.qml`, `countdownTarget` in the settings), Help › Open Logs Folder
  (`AppSettingsModel::openLogsFolder`). Tests: `Countdown.*` (3), `AppSettingsTest`
  extended; offscreen screenshots at 125 % and of a change to 150 % while running. Done; tried by the user.
- T-bar (user request 2026-12-14): `Switcher::moveTransition` (a fade at the T-bar's
  position, `ActiveTransition::position`; AFV audio follows through `AfvFade::position`),
  AUTO finishes it from where it is, CUT at once, back to the start: no switch.
  `SwitcherViewModel::moveTBar` / `tBarValue` (rests at either end), slider in the
  Transition panel. Tests: `SwitcherTest.TBarMovesTheTransitionByHand`,
  `SwitcherTest.AutoOrCutFinishTheTBarTransitionAndTheTBarWaitsForAuto`. Done; tried by
  the user.
- More transitions on Program (user request 2027-01-02, "the transitions are already in
  the PDF and PowerPoint" inputs: those of a slideshow): `TransitionType::FadeThroughBlack`,
  `PushLeft` / `PushRight` / `PushUp` / `PushDown`, `ZoomIn` (names as a slideshow's,
  `transitionTypes()`), `ZoomOut` (user's request at the first check: Program shrinks into
  the middle and fades, over Preview; `TransitionLook::fromOnTop`), `CoverLeft` … `CoverDown`
  (Preview slides in over Program, which stays) and `UncoverLeft` … `UncoverDown` (Program
  slides out over Preview; the PowerPoint transitions closest to a wipe without cropping); `switcher::transitionLook` (pure: each picture's alpha, place and
  size at a progress, eased as `slideshow::composeSlides`); `GstProgramOutput`'s
  samples-selected handler sets the pads' `alpha`, `xpos`/`ypos`, `width`/`height` and
  `zorder` (the new picture on top), only when they change. The T-bar moves the chosen
  type (Cut: a fade, as before); document pages fade for any type but Cut. No migration
  (`transition_type` is text); an older version does not open a project with a new type.
  Wipe is left out: the compositor cannot crop a pad. Tests: `TransitionLook.*` (6),
  `TransitionSettings.TypeNamesRoundTrip`, `SwitcherTest.TBarMovesTheTransitionByHand`
  (extended), `ProgramOutputTest.PushZoomAndFadeThroughBlackPlaceBothPictures`.
  Implemented; needs the user's check in the app.
- Program layers kept in the project (user request 2026-12-14, "ready to use": nothing on
  air until Restore Layers): migration 0012 `program_layers`, `Project::programLayers`,
  `ProjectManager::setProgramLayers`, `Switcher::restoreLayers` / `canRestoreLayers`
  (kept on toggleLayer; Layers Off and going to Program keep the arrangement), Restore
  Layers button in the Inputs panel. Tests: `ProgramLayersTest.*` (3),
  `SwitcherTest.LayersAreKeptAndRestoredWithOneClick`. Done; tried by the user.
- Input tile actions fit narrow tiles (user report 2026-12-14): the buttons shrink to
  15 px instead of leaving the tile (offscreen screenshot of an IP camera with PTZ on
  layer 4). Done; tried by the user.
- LUFS meter and bandwidth (user request 2026-12-14): `audio::LoudnessMeter` (K-weighting
  for any sample rate, momentary, short-term, gated integrated in 0.1 LU bins) on the
  master appsink of `GstAudioEngine` (kept across pipeline rebuilds; integrated reset when
  streaming starts); `LoudnessReadout.qml` in the mixer; loudness target setting; pre-flight
  loudness item; status bar stream upload and computer network traffic
  (`core::networkTotals`: sysctl NET_RT_IFLIST2 on macOS, /proc/net/dev on Linux, not yet
  on Windows). Tests: `LoudnessMeter.*` (EBU Tech 3341 cases 1 and 3 shape, one channel,
  44.1 kHz, gating, reset), `Preflight.LoudnessAgainstTheTarget`,
  `ResourceMonitor.ReadsNetworkTrafficOfTheComputer`, `NetworkRateInBitsASecond`,
  `AppSettingsTest`, `AudioEngineTest.MasterLoudnessOfTheTone` (real pipeline: tone at
  −18.07 dBFS peak reads −18.06 LUFS). Tried by the user (Demo project: S −13.7,
  I −14.2 LUFS).
- Pre-flight check (user request 2026-12-14): `core::evaluatePreflight` (inputs, Program,
  sound, each destination's key and server, upload, recording folder and space, CPU,
  lost frames), `ui::PreflightModel` gathers the facts, listens to the master for 3 s and
  opens a TCP connection to each RTMP server (5 s at most); `PreflightDialog.qml` from
  Settings › Pre-flight Check and from STREAM (application setting `preflight_on_stream`,
  on by default; all OK starts the stream at once). Done; tried by the user, live on
  Facebook and YouTube at the same time. Tests: `Preflight.*` (7), `OutputSettings.StreamServerAddressForTheConnectionTest`,
  `AppSettingsTest`; app run offscreen: items as expected for a project with a failing IP
  camera, black Program, no sound and no key; the server test (temporary patch, removed)
  gave "Connection refused" on a closed local port and OK on a listening one.
- An input on a Program layer leaves its layer when it goes to Program (user request
  2026-12-14): at once with CUT, at the end of the transition with AUTO (no jump while it
  runs); other layers stay. Done; needs the user's check. Test:
  `SwitcherTest.InputLeavesItsLayerWhenItGoesToProgram`.
- Tile pictures a second as an application setting (user request 2026-12-14): 15
  (default), 5 or 1, for every source now and later; monitors and outputs unchanged.
  Done; tried by the user in the native app (CPU in the status bar with many inputs: the
  offscreen platform draws no video, so it shows no difference, 88 % both ways with 12
  test patterns). Tests: `InputManagerTest.TileRateReachesEverySourceNowAndLater`,
  `TilesGetAtMostTheirRateWhileMonitorsGetEveryFrame` (50 frames in 1 s: monitor 50,
  tile about 5), `AppSettingsTest`.

- Keys of CUT and AUTO as an application setting (user request 2026-12-14, after the
  recommendation of safer keys): "plain" (Enter, Space; default), "shift" (Shift+Enter,
  Shift+Space) or "off"; 1–9 stay. Done (checked by the user 2026-12-14). Tests: `AppSettingsTest`
  (saved, unknown values fall back). App run offscreen with key events through the
  shortcut path (temporary hook, removed, rebuilt): each mode switches only with its keys
  (plain: Enter cuts, Shift+Enter does nothing, Space runs AUTO; shift: the reverse; off:
  Program never changes), 1–9 change Preview in all three.

- Autosave and recovery (user request 2026-12-14, first of the recommendations after the
  layout; on or off and the interval as application settings, as the user asked):
  `application::ProjectRecovery`, `ProjectManager::writeRecoveryCopy` / `restoreFrom` /
  `projectSaved`, *Unsaved Changes Found* dialog, *Don't Save* deletes the copy. Done
  (checked by the user 2026-12-14). Tests: `ProjectRecoveryTest.*` (9: nothing without changes, copy
  written while the file stays as saved, offered and restored after a run that ended
  unsaved, deleted on save and on discard, not offered when the file is newer or for a
  copy of the file elsewhere, switched off, timer), `AppSettingsTest` (autosave settings).
  App run offscreen (scratch home, temporary change hook removed): copy written after 15 s,
  `kill -9`, the project file unchanged, next start shows the dialog with the time.
  Fix 2026-12-31 (user's log on Windows: "Recovery copy not written: NOT NULL constraint
  failed: inputs.audio_routes" every 30 s): a channel routed nowhere (M, A and B off) was
  saved as NULL routes; it is saved as an empty text now. Test:
  `AudioSettingsTest.AChannelRoutedNowherePersists` (fails without the fix).

- Layout (user request 2026-12-14, after a review of the user's screenshots, maximized and
  fullscreen, 12 inputs): Scenes and the editor in one column with tabs (`TabbedPanel`;
  editor forward on *Adjust Picture*, new scene, *Edit Layers*); mixer channels in one row
  while they fit, names on two lines; tiles with one **L** button (layer popup) instead of
  the row 1–8; **FULLSCREEN** in the top bar; status bar shows the file name only. Done
  (checked by the user 2026-12-14). Checked offscreen at 2053 × 1213 (the user's maximized size)
  and 1600 × 900 with 12 inputs: mixer from 1.5 to 4 channels visible at 1600 px, 6 at
  2053 px; tabs, auto switch to the picture tab, dimmed FULLSCREEN without a second display.
  The commit before (500b561) is the way back. Start positions after the user's check
  (arranged by hand, wanted as the default, the same on both sides): Transition column
  260 px; Inputs, scenes/editor and mixer continue the dividers of Preview, Transition and
  Program. Offscreen at 2053 × 1288 (the user's fullscreen): monitors and the panels below
  them equally wide, 7 mixer channels in one row.

- Endurance test of eight hours (release build, offscreen, 1080p60: clips, page, document,
  texts, scenes, Program layers, replays; recording and RTMP stream without a break). After
  six hours: Program at 60 fps in every health line, no crash, no stream interruption. The
  last two hours do not count: the lid was closed on battery and the Mac slept; the application
  went on after each wake and closed cleanly, with a recording that plays to its end. Found:
  - Memory grew from about 0.8 to 3.6 GB in five hours, and two open files stayed behind for
    every pipeline start. Cause: the bus handlers dropped messages without releasing them,
    which is the handler's task. Fixed (`dropBusMessage`), with tests that count open files;
    a second endurance run with the fix is still to be done.
  - The test is now part of the repository (`scripts/endurance`, `EnduranceDriver`, started
    with `FUSION_ENDURANCE`). Trial run of two minutes (release, on power): Program at
    60 fps, recording and stream without gaps, sound 60 to 80 ms after the picture in both
    (the generated source clip itself: 45 ms), clean shutdown by the stop file.
  - Second run, eight hours with the fix (2026-12-13 21:23 to 2026-12-14 05:22, release,
    commit ed70044; on battery from 21:47 on, the charger had come off, 100 to 36 %): no
    crash, Program at 60 fps in 955 of 956 health lines (once 59.9), 0 frames dropped by the
    recording and the stream, no reconnection, 20 replays (the most kept), shutdown in 0.1 s.
    Memory stays flat: footprint 420 to 475 MB, resident 550 to 720 MB, 325 to 327 open files
    and 154 to 167 threads from the first half hour to the end (the first run: 0.8 to 3.6 GB).
    CPU median 81 %, p90 144 %. Recording 7 h 57 min, 16.4 GB, one gap of 0.21 s.
  - Open: two short stalls of all outputs (100 ms at 23:01, 200 ms at 05:19; nothing in the
    application's log before them) made the outputs move their timing ("timing moved"). After
    the first, the sound stayed 45 ms later than before in the recording (75 to 120 ms after
    the picture, the source clip 46 ms) for the rest of the run: the recording's audio timing
    was moved and its video timing was not. Same effect as the 80 to 140 ms after the overload
    in the first run. Fixed (2026-12-14): the per-second shortest delay (arrival minus source
    time) of sound and picture stayed the same to the millisecond before and after a stall:
    only the late buffers re-anchored the mapping (`TimestampMapper`). Late buffers now keep
    their place; the mapping moves forward only when every buffer of the 2 s window was more
    than 100 ms late. Reproduced with the endurance driver and three stalls of 150 ms
    (`kill -STOP`): before, 63 to 120 ms after the second stall; after, 69 to 80 ms
    throughout, in the recording and the stream, no gaps. Tests
    `TimestampMapper.ABriefStallKeepsTheMapping`, `SoundAndPictureStayTogetherThroughAStall`,
    `MovesForwardWhenEveryBufferOfAWindowIsLate` (they fail with the old mapping).
  - The recorder dropped 8834 frames while a second instance of the application was encoding
    too, on battery in Low Power Mode; none afterwards.
- Hardware encoders at once (M4 Pro, battery, Low Power Mode, 1080p60 H.264, VideoToolbox):
  1 to 3 keep 60 fps; 4 reach about 48 fps, 5 about 43, 6 about 36 (bars moving sideways).
  A picture of pure noise, the worst case, gives 55 fps with one encoder and 25 with three.
  Each output is an encoder: recording, each ISO file, each stream destination, the replay
  buffer. On power, without Low Power Mode (2026-12-13, `scripts/endurance/encoders.c`):
  the same, 1 to 3 keep 60 fps, 4 reach 47, 5 38, 6 32; noise 54, 33 and 23 fps for one to
  three. The limit is the hardware encoder, not the power mode.
- Warning **FRAMES LOST** in the top bar (`output::DropMonitor`, `OutputViewModel`): checked
  offscreen with four extra encoders running beside the application (the replay buffer lost
  frames, the warning appeared). Needs a check in the native app.
- Picture style (user request 2026-12-13): border, round corners, shadow, opacity, mirror
  (`application::PictureStyle`, `media::picture_style`, `PlacedVideo.qml` with MultiEffect).
  Cost with -O2 for a whole 1080p picture: border and corners 2.5 ms a frame, opacity 0.9,
  mirror 0.6, all 4.2; a shadow 10.6 ms once per change. Checked by tests (pixels on Program
  and on a layer) and offscreen (border on Preview); round corners and the shadow on Preview
  use GPU effects that the offscreen platform does not draw: needs a check in the native app.
- Fixed (2026-12-13): closing the application while the encoders are overloaded waited for
  the replay buffer until the shutdown watchdog ended the process after 8 s. Cause (a stack
  `sample` of the hang): the end-of-stream was sent through the pipeline, which also hands it
  to the live audio mixer and waits for the mixer's streaming thread; that thread waited for
  room before the slow encoder, while the muxer waited for video whose end-of-stream had not
  been sent yet. Now each source gets its end-of-stream without waiting
  (`gst_app_src_end_of_stream`, the silence source's pending end-of-stream). Reproduced with a
  1080p60 replay buffer and 4 or 6 more hardware encoders: it never stopped before (killed
  after 120 s); with the fix it stops in 1.3 s and recordings given 10 s finish their files
  in 1 to 2.6 s. Test `OutputSinkTest.FinishesWhenTheVideoStopsComingAndTheAudioQueueIsFull`
  (a stalled video source, no load needed): hung with the old code. Needs a check by the user
  (closing the app while it is busy).
  - The sound stayed 80 to 140 ms behind the picture after that overload instead of returning
    to about 26 ms. Fixed: the timing of each output follows the shortest delay of the last
    two seconds (`output::TimestampMapper`). Measured offscreen with a sync clip on Program,
    recorded while four or five extra encoders ran for 25 to 40 s: with the fix the sound
    was back at its usual place (+19 to +36 ms) in all eight runs; with the old behaviour
    one of two runs stayed at +120 ms. One early run (before the timing log existed) stayed
    at +101 ms; it could not be repeated and its cause is unknown.
- Keys for presentations on the web (user request 2026-12-13): buttons in *Control Page*
  and a bar under Preview/Program for browser inputs (`PageKeysModel`, `PageKeysBar.qml`),
  Page Down/Up from a clicker to the page or document on Program, else Preview; a page's
  full-screen request is granted. Tests: `PageKeysTest`, and
  `BrowserInputTest.PageKeysReachAPageAndFullScreenIsGranted` (fails without the grant).
  Offscreen: the bar shows under Preview; two Page Down on a document on Program went from
  page 1 to 3 (called on the QML function; the key binding itself needs a check in the
  native app). Google Slides, Canva and PowerPoint for the web were not tried (they need
  sign-in): needs a check by the user.
- A scene with a transparent layer (text, transparent page, chroma key) on Program cost
  several CPU cores, because the whole scene blended in AYUV. Done (2026-12-13): from the
  first such layer up, layers are drawn onto the finished NV12 frames (`OverlayPicture`, also
  used for the visible part of Program layers); a keyed layer is keyed in its own branch
  (appsrc → videoconvert → alpha → appsink) at the input's size. The scene compositor always
  blends in NV12 now. Measured with `PerformanceTest.TextSceneFormats` (release, battery, Low
  Power Mode; two test inputs, a lower third changing 30 times a second; one scene at a time;
  CPU cores, old code → new, all at full frame rate):

  | Scene | 1080p30 | 1080p60 | 4K30 | 4K60 |
  |---|---|---|---|---|
  | PiP, no text (reference) | 0.44 / 0.48 | 0.73 / 0.75 | 1.10 / 1.16 | 2.08 / 2.07 |
  | PiP with a text layer | 1.42 → 0.45 | 2.45 → 0.80 | 4.78 → 1.25 | 9.85 → 2.23 |
  | One input with a text layer | 1.05 → 0.22 | 1.77 → 0.44 | 3.09 → 0.78 | 6.48 → 1.36 |
  | PiP with chroma key | 1.16 → 0.66 | 1.93 → 1.26 | 3.46 → 2.10 | 6.97 → 3.90 |
  | Full-picture chroma key | 1.06 → 0.40 | 1.67 → 0.91 | 3.14 → 1.38 | 6.33 → 2.70 |

  The first figures given for this change (commit 80406b1) were too high: the test left
  every measured scene running, so each figure included the scenes before it. Tests:
  `SceneSourceTest.TransparentLayer…`, `…LayersAboveATransparentLayerStayOnTop`,
  `…KeyedLayerInItsBoxChangesLive`, `OverlayPictureTest`. Two full test runs hit timeouts
  while the Mac went to idle sleep; with `caffeinate -i` all 469 passed. Needs a check in
  the native app with real texts and a green screen.
- Elgato Cam Link 4K (user's device, 2026-12-13): seen by macOS as a UVC camera and a USB
  audio input (2 channels, 48 kHz), currently 1080p60. It was missing from *Add Input ›
  Camera* because it was plugged in after the application started: GStreamer 1.28's
  `avfdeviceprovider` and `osxaudiodeviceprovider` list devices once and report no
  plugging, and the device monitor keeps its first list. `DeviceMonitor::poll` asks these
  providers again (cameras every 2 s at 0.2 ms, audio every 5 s at about 0.1 s, on a worker
  thread) and restarts the monitor when their list changed. Test
  `GstInputsTest.PolledDeviceListsStayStable` (listing only). Plugging in and out while the
  application runs, and capture from the Cam Link: needs a check by the user.
  At 14:06 the input failed with "Invalid video capture device index": the Cam Link kept
  dropping off USB (listed in one of five probes) and reported changing formats (1080p60,
  3840×340 at 2147 fps, 2160p29.97), so it was gone when the input opened it. A camera or
  audio input now also starts again from the error state when its device comes back.
  14:11–14:14 (user's screenshots): the Cam Link gave 1 fps with vertical stripes, and
  reported 3840×1022 at 29.97 fps (an odd HDMI mode from the source laptop, so no project
  format matched and the capture took the device's only format); after *Reconnect* the
  MacBook camera opened instead (portrait 1080×1920): `avfvideosrc` opens a device by
  `device-index`, and the monitor's listed device kept an index from before the Cam Link
  came back. `DeviceMonitor::currentDevice` now asks the polled provider for the device by
  id when the element is made and its caps are read. Camera sound: settings
  `audio_device_id` / `audio_device_name` on camera inputs (`application::hasAudio`), an
  audio branch in the camera pipeline (`GstInputSource::addCameraSound`), paired by name
  when a camera is added, chosen in right-click › *Camera Sound*. Test
  `AudioMixerTest.CameraWithSoundGetsAChannel`. Capture and sound from the Cam Link:
  needs a check by the user.
  Cameras in use by another application (user's request, 2026-12-13): `media::cameraInUseElsewhere`
  (`device_in_use.mm`, AVFoundation; false on other platforms) greys them out in *Add Input ›
  Camera*, refuses `addCamera`, and a camera input waits for the camera (retry every few
  seconds). Test `GstInputsTest.CameraInUseIsReadWithoutOpeningIt` (reads only; both cameras
  free at the time). With a camera really open in another application: needs a check by the user.
  14:36–14:37 (user's check with the build above): the Cam Link input stayed *Starting…*
  (never running) and after *Reconnect* the MacBook camera opened again; the Cam Link's
  meter stayed empty (the channel meter is before fader and AFV, so no sound reached the
  application). GStreamer 1.28's `avfvideosrc` opens `devicesWithMediaType` at
  `device-index` (no unique id; main has `unique-id`), the same list as `avfdeviceprovider`,
  but read again when the source opens on the pipeline thread. `media::cameraIndex`
  (AVFoundation) now sets `device-index` just before the pipeline starts
  (`pointCameraAtItsDevice`); a camera that is gone gets an index past the end. Test
  `CameraInUseIsReadWithoutOpeningIt` checks that it matches the provider's index. The Cam
  Link's sound: not found yet, needs a capture of its audio input.
  14:42–14:45 (user's check): picture and sound of the Cam Link worked, then stripes, falling
  frame rate (27 → 15 fps) and a frozen picture; after *Reconnect* the log said "Camera … is
  now at place 0 (was 1)" (it had dropped off USB) and the Cam Link opened, black. The Cam
  Link reported 3840×1264 at 29.97 fps (earlier 3840×340 and 3840×1022): a 4K signal from the
  laptop, about 4 Gb/s uncompressed, through a USB 3.1 hub at 5 Gb/s. Advised: 1080p60 from
  the laptop, Cam Link straight into the Mac. Stall watchdog (`GstInputSource::checkCameraPicture`):
  a camera without a frame for 4 s, or without a first frame for 10 s (× tries in a row, up
  to 6), is started again. Needs hardware validation (no test can freeze a camera).
  Cam Link checks with the application closed (user's consent, 5 s captures to fakesink,
  `videoanalyse`, no picture kept): 3840×1264 and 3840×2160 at 29.97 fps, flat black (luma
  7/255, variance 0) while no HDMI signal reached it; after the HDMI cable was plugged in
  again a real 2160p29.97 picture (the laptop sends 4K although its desktop is 1080p: the
  Cam Link 4K's EDID cannot be changed). With *Extend* at 1080p it stayed 4K and black. To
  be tried again on Windows.
  Vention HDMI capture (MacroSilicon MS2109, USB 2.0): camera "usb video"
  (`0x2120000534d2109`), audio input "usb audio"
  (`AppleUSBAudioEngine:MACROSILICON:usb video:2120000:3`). `media::audioOfCamera` matches
  by name, product or USB location; test `CameraSound.FindsTheAudioInputOfACamera` with these
  ids. Its sound in the application: needs a check by the user.
  Measured with the application closed (user's consent; fakesink, `videoanalyse`, `level`):
  1080p60 1 frame in 6 s (flat), 1080p30 none, 720p30 122 frames in 6 s with a real picture;
  audio input 96 kHz mono F32 (the MS2109's known wrong descriptor: really 48 kHz stereo,
  see the Linux quirk) and digital silence (-700 dB: no sound sent over HDMI). The capture
  mode now steps down (`cameraCapsChoices`, `GstInputSource::checkCameraPicture`) on no
  picture or a rate under a quarter of the mode's. Needs a check by the user.
  15:22–15:28 (user's checks, log fusion-20261213-152259): both devices ran well at first and
  failed after about 25 s: the Cam Link (4K) dropped off USB (input in error: "Invalid video
  capture device index", sound "could not be opened"), and later dropped off again while no
  input used it (the Vention's place moved from 1 to 0), the moment the Vention fell from 30
  to 8 fps. Both sit on the same bus-powered Ugreen hub (Cam Link 4 W, Vention 2.5 W
  allocated); CPU 88–98 % with the 4K input. Advised: one capture device per hub, the
  charger on the hub's PD port, or a powered hub. Device inputs now retry after an error
  (5 × 3 s); a mode that ran well is kept when the picture slows down later.
- YouTube warned of 711 kbps instead of the recommended 6800 while a still picture was
  streamed (user's screenshot, 2026-12-13): `vtenc_h264_hw` defaults to an average bitrate.
  Streams (FLV, MPEG-TS) now use `rate-control=cbr`; measured with gst-launch on 10 s of a
  still 1080p60 picture at 6000 kbps: average 27 062 kbps (offline, unpaced), constant
  5985 kbps. Test `OutputEncoderSettings.StreamsUseAConstantBitrate`. Needs a check with
  YouTube by the user.
- Frames lost in the user's stream at 13:47 and 13:56 (2482 frames by the replay buffer the
  first time): both while builds and tests ran on the same Mac, on battery, with the debug
  build of the application (115–120 % CPU without a stream). Builds and tests are not run
  while the user streams.
- Add Input dialog (user request 2026-12-13) instead of the drop-down menu: categories on the
  left (Camera & Capture, Audio, Files, Web & Apps, Text & Graphics, Network, Other), Refresh
  for devices plugged in after the start (`DeviceMonitor::rescan`,
  `InputListModel::refreshDevices`), per camera "video and sound", "video only" or "in use by
  another app", a name and a sound for the camera. The Browser, Window and IP Camera dialogs
  became forms in it (`BrowserForm`, `WindowCaptureForm`, `IpCameraForm`); *Browser
  Settings…* and *Window Settings…* open the same dialog on that page. No camera preview (agreed
  with the user). Checked offscreen (screenshots of four pages); test
  `GstInputsTest.RescanListsTheDevicesAgain`. Needs a check by the user in the native app.
- Sound stopped briefly when an input was added or removed (user report 2026-12-13; log:
  "replay buffer audio timing moved by 60292 ms" when the Vention was added): a change of the
  channel set rebuilt the audio pipeline. Channels now join and leave the running pipeline
  (`updateChannels`, on the executor; a full rebuild only if a channel cannot be added). Test
  `AudioEngineTest.ChannelsJoinAndLeaveWithoutInterruptingTheMix`: the master's time stamps
  started again 8 times with the old code, never with the new one. Needs a check by ear.
- Teams window input (user's try 2026-12-13, 16:58): the chosen window "Meeting join |
  Microsoft Teams meeting" closes when the meeting starts and the meeting window has another
  title, so the input waited for the old window and never showed the shared screen. Window
  titles during a meeting and a share: to be looked at if it happens again. The user's next try
  (meeting window chosen) worked: "teams masih aman".
- Program as a camera in Teams/Zoom/Meet (user request 2026-12-13): on this Mac (no Xcode, no
  Apple Developer account) through the NDI output and NDI Virtual Input of NDI Tools (chosen by
  the user). NDI Tools 6 for Mac installs no `libndi.dylib` for other applications; the NDI SDK
  for Apple (`brew install --cask libndi`) is needed. It installs `/usr/local/lib/libndi.dylib`,
  which dyld no longer finds by its bare name (checked with dlopen on macOS 27): Fusion now
  names the folder and sets `NDI_RUNTIME_DIR_V6` for the plugin. The native virtual camera stays planned
  (Windows first, see "Deferred M7 parts"). Confirmed by the user 2026-12-13: Fusion's program
  shows in Teams as NDI Virtual Camera (NDI Tools 6.4; the camera extension had to be approved
  in System Settings › Login Items & Extensions › Camera Extensions, and the source chosen in
  the NDI Virtual Input menu bar app, else the camera is black).
- Browser input with sound (user request 2026-12-13): Qt WebEngine gives no access to a page's
  sound, so `page_sound.js` (resource of `fusion_browser`) runs in every frame before the page's
  scripts: `<audio>`/`<video>` (createMediaElementSource) and the page's own Web Audio (its
  connections to the speakers, bridged through a media stream) go into one capture graph per
  frame at 48 kHz; blocks of 1024 frames leave as 16-bit base64 in console messages (the page
  stays muted, silent blocks are not sent). `audio::StreamMixer` mixes the frames' streams;
  the sound goes into an appsrc like the window input's. Setting `page_audio` (default false).
  Tests: `BrowserInputTest.PageWebAudioReachesTheMixer`, `PageAudioElementReachesTheMixer`,
  `SoundOfAFrameInThePageReachesTheMixer`, `PageWithoutSoundSettingSendsNoSound`, unit
  `StreamMixer.*`. Limits: media from another origin without CORS is silent. Checked by the
  user 2026-12-13 (page sound in the mixer).
- Buttons on every input tile, always visible (user request 2026-12-13), in a third row
  below the name and the layers: freeze on air, mute, reconnect or reload, groups (☰),
  done (▼), settings (web page and window dialogs, text editor, else the Picture panel) and
  remove (with a confirmation that warns when the input is on air; the context menu's Remove
  asks too). Freeze on air (changed at the user's request the same day: first it froze the
  input everywhere): `Switcher::setHeld` only for an input on air (Program, a running
  transition, a layer), released when it goes off air; `ProgramState::held` makes
  `GstProgramOutput` (program and layers) skip the input's samples, so the compositor keeps
  its last picture; the source keeps its sound out (`InputSource::setFrozen`) and goes on
  delivering pictures to its tile, Preview and ISO recording. Inputs inside a scene on
  Program are not covered (the scene is on air, not the input). Tests
  `SwitcherTest.InputIsFrozenOnlyOnAirAndLiveAgainOffAir`,
  `ProgramOutputTest.HeldInputKeepsItsPictureOnProgramWhileItGoesOn`,
  `GstInputsTest.FrozenInputKeepsItsPictureGoingAndHoldsItsSound`. Needs a check by the user
  in the native app (log in on a page, find a page of a PDF while frozen). User's try
  2026-12-13 19:24: three inputs frozen and live again on Program (PDF among them), a group
  added, Program 60/60 fps throughout. Checked by the user 2026-12-13 (log in on a page and
  finding a document's page while frozen).
- Inputs panel order, groups and done mark (user request 2026-12-13): drag a tile onto
  another to move it (`ProjectManager::moveInput`; the model moves its rows, so tiles and
  their pictures stay); groups as tabs (`InputGroup`, migration 0011, members per group, an
  input in several groups; *All* is not stored); `mini` input setting (no restart) shows the
  input as a small chip under *Done*. The panel filters with `InputFilterModel` (group, mini).
  Tests `InputGroupsTest.*` (order, groups, members, saving); the user project's copy was
  migrated and shown offscreen with groups and done inputs. Checked by the user 2026-12-13 in
  the native app: dragging tiles to another place and onto group tabs.
  Fix (user report 2026-12-14: a tile could not be dropped onto a group tab): the dragged
  ghost, and so the drop place, was 29 px below the pointer (positioned in the panel's
  coordinates, while it lives in the panel's body under the title); a tab is 22 px high, so
  the drop went to the tile below. Checked in an app run offscreen with a simulated drag
  (temporary patch, removed): drop on the group tab adds the input to the group, moving a
  tile still works. Checked by the user in the app (2026-12-14).
- PTZ camera dialog (user report 2026-12-13): its hint ran under OK and Cancel in the
  440-pixel-high controller window; the window grows to fit it and the form scrolls on low
  screens. Checked by the user.
- Not covered by this test: the picture on a real display, cameras, NDI, sound devices.
- Lucide icons (user request 2026-12-24): `ui::IconProvider` (`image://icon/<name>/<colour>`)
  draws the SVGs of `app/resources/icons/lucide` with Qt Svg in the wanted colour; `Icon.qml`,
  `ButtonContent.qml` (icon or text of `IconButton`, `FlatButton` and the bars' buttons) and
  `IconMenuItem.qml` use it. Every menu is a `FlatMenu` of `IconMenuItem`s: a column for an
  icon before the text (a check mark for a checked or chosen item), so names line up in
  every menu; submenus show a chevron. A command names its icon with `iconName` (an
  Action with its own `readonly property string iconName`: `icon.name` would also be drawn
  by the style, from the system's icon theme on Linux, and `display: TextOnly` crashed the
  Qt 6.12 menu label). A disabled submenu makes its item disabled. The layer button of a tile shows the `layers` icon,
  with the layer's number while the input is on one. Text symbols inside
  sentences and labels ("PiP ↖", "AUTO ▾", "↑ Mbit/s") stay text. Checked by offscreen
  screenshots of a demo project (test pattern, clip, group) at scale 1 and 2, and of menu
  items rendered in the window.
- One Settings window (user request 2026-12-24): `SettingsWindow.qml` with the pages
  `AppSettingsPage`, `ProjectSettingsPage`, `OutputSettingsPage`, `StoragePage` and
  `PreflightPage` (each a `SettingsPage` of `SettingsGroup`s) replaces the Application,
  Output and Cache and Logs dialogs and the menu's Project Settings and Pre-flight dialogs.
  The search matches a group's heading, keywords, labels, options and field hints (never
  typed text: it may be a stream key). Outputs are saved only when changed; the project's
  format only when changed. `ProjectForm` is shared with the New Project dialog,
  `PreflightResults` with the pre-flight dialog of STREAM. Checked by offscreen screenshots
  of every page, with and without a project, and of a search.
- Muted disabled items (user request 2026-12-24): the window palette in `Main.qml` had one
  set of colours for every state, so disabled menu items looked enabled; its `disabled`
  group now uses `Theme.textDisabled` (menus, Basic-style controls). Checked by rendering
  menu items offscreen.
- Release 0.3.0 prepared (user request 2026-12-25): version 0.3.0 in
  `apps/desktop/CMakeLists.txt` and the website package; the changelog's work since 0.2.0
  regrouped into one `[0.3.0]` section (Added, Changed, Fixed) with a summary. Website:
  new screenshot (native run of a demo project with neutral names and generated media,
  Lucide icons, WebP) and texts for credits, shared cameras, window capture on Windows,
  master output, delay and sound offset per input (English, Indonesian). The tag
  `desktop-v0.3.0` follows after the user's approval.
- Release 0.6.1 prepared (user request 2027-01-02, fixes only, after #116 and #117):
  version 0.6.1 in `apps/desktop/CMakeLists.txt` and the website package; the changelog's
  fixes since 0.6.0 in one `[0.6.1]` section with a summary (ASIO drivers of unplugged sound
  cards on Windows, a browser input's sound before its first picture). No new screenshot or
  website texts. The tag `desktop-v0.6.1` follows once the release pull request is merged.
- Release 0.6.0 prepared (user request 2027-01-02, after the Windows work up to #114):
  version 0.6.0 in `apps/desktop/CMakeLists.txt` and the website package; the changelog's
  work since 0.5.0 in one `[0.6.0]` section with a summary. Website and README: a new
  screenshot of the refreshed look (native run of a demo project with neutral names and
  generated media, WebP) and texts for the new transitions, the audio latency setting and
  exclusive outputs (English, Indonesian). The tag `desktop-v0.6.0` follows once the release
  pull request is merged. After 0.6.0: fixes only for now (user's decision 2027-01-02).
- Release 0.5.0 prepared (user request 2027-01-01, after the Windows fixes up to #107):
  version 0.5.0 in `apps/desktop/CMakeLists.txt` and the website package; the changelog's
  work since 0.4.0 in one `[0.5.0]` section with a summary. The tag `desktop-v0.5.0`
  follows once the release pull request is merged.
- Release 0.4.0 prepared (user request 2026-12-27): version 0.4.0 in
  `apps/desktop/CMakeLists.txt` and the website package; the changelog's work since 0.3.0
  in one `[0.4.0]` section with a summary. Website and README: texts for image
  slideshows, audio playlists, the audio visualizer, remote guests and the MIDI controller
  (English, Indonesian); the screenshot of 0.3.0 is kept (the main window looks the same).
  2026-12-28: the Windows pull requests (virtual camera, exit while NDI runs, both checked
  on Windows) and the work after them are merged and in `[0.4.0]`; website and README also
  name the virtual camera and the guest link's QR code. The tag `desktop-v0.4.0` follows
  when the user approves.
- CI off Node.js 20 (user request 2026-12-25, after GitHub's deprecation warnings): newest
  majors of the official actions (all Node.js 24), website on Node.js 24, MSVC environment by
  `scripts/ci/windows_msvc_env.ps1` instead of `ilammy/msvc-dev-cmd`. Checked by the
  pull request's Desktop and Desktop release runs (both packages built as artifacts); the
  website workflow runs after the merge.
- Timing tests on the macOS CI runner (user approval 2026-12-25): `RecordingSyncTest` failed
  on three pull requests in a row there (55-138 ms, limit 45 ms) and joins the real-time
  tests left out on the macOS runner (`-E` in `desktop.yml`; the full suite runs on a Mac);
  `BrowserInputTest.LinksAndNavigationStayInThePage`: first given 40 s for the link (#45), but
  the failing step was Back (the line number had been misread): Back right after the second
  page appeared was ignored there while it was still loading. The test now sends Back and
  Forward again every 2 s until the page shows (within 20 s). Both pass on the Mac (local
  runs, the browser tests three times in a row and on Metal).
- Version and build number in the log (user request 2026-12-14, asked for now on 2026-12-25):
  the first log line names version, build number (commits up to HEAD), commit, local
  changes, build type, Qt (in use and built with), system and processor
  (`core::describeBuild`, `core::describeRuntime`; `BuildInfo.*`). `cmake/build_info.cmake`
  runs at every build and rewrites `fusion_build_info.h` only when it changes; shallow
  clones have no build number, so `release.yml` checks out the whole history. Checked in an
  offscreen run on the Mac (scratch home).

## Opened projects start stopped (2026-12-12): Done (user check pending)

Asked by the user: a video playing on Preview or Program when the project is closed must
be stopped when the saved project is opened again. Play state was never saved; the case
that failed was opening the file that was still open (same input ids, so sources and
Program were kept). `ProjectManager::projectOpened` now resets `InputManager` and
`Switcher`. Verified by `PlaybackDirectorTest.OpeningTheProjectAgainLeavesEveryClipStopped`
(opened again while open: failed before the fix; closed and opened; Save As keeps playing).

## M7g: Browser input: Implemented (needs a check in the native app)

Asked by the user (2026-12-12) instead of capturing a window. The system web views (Qt
WebView) only show a native window and deliver no video frames, so the user accepted Qt
WebEngine (decision D14).

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Web page or HTML file as a video input at its size and frame rate | Done offscreen | `BrowserInputTest.TransparentPageKeepsItsAlphaAtThePageSize`, `OpaquePageIsDeliveredLikeAnyInput`; app run (offscreen, 1920×1080 at 30 fps) |
| Transparent page as an overlay in a scene; switching it applies to a running scene | Done | `BrowserInputTest.TransparentPageIsAnOverlayInAScene` |
| Pages keep their picture; page changes with animations do not crash | Fixed, user check pending | Reported by the user (white page, crash in Qt WebEngine's GPU thread). Cause: `grabWindow` of a hidden window builds a graphics device per grab. `BrowserInputTest.StillPageKeepsItsPicture`, `ManyPageChangesWithAnimations`; `browser_metal_tests` runs the browser and text tests on Metal without a window; 25 restarts and two 1080p pages at 30 fps, CPU 47 % of one core (`FUSION_PERF=1`) |
| Extra CSS, reload | Done | `BrowserInputTest.CustomCssIsApplied`, `ReloadShowsTheChangedPage` |
| Page not reachable: disconnected and tried again; page dialogs do not block | Done | `BrowserInputTest.PageThatCannotBeLoadedIsDisconnectedAndTriedAgain`, `PageDialogsDoNotStopThePage` |
| Operating the page from a window of any size; no cursor and unchanged resolution on Program (asked 2026-12-12) | Done offscreen | `BrowserInputTest.PageCanBeOperated`, `LinksAndNavigationStayInThePage`, `ClicksForwardedFromAnotherWindowReachThePage`, `TypingReachesThePageWhileAnotherWindowIsActive` (typing failed in the user's app: the hidden window is never active); app run: a click in the 1100×680 control window followed a link of the 1920×1080 page (4 of 4 runs; 0 of 4 without a pointing device of its own, which no automated test reproduces) |
| Addresses validated, no keys in the log | Done | `InputDefinitions.BrowserInputNeedsAWebOrFileAddress`; app run with a token in the address |
| Builds without Qt WebEngine | Done | Local build with the module disabled; Linux CI (installs no Qt WebEngine, so the browser tests do not run there) |
| Native app: hidden page window never seen, page keeps running while the app is in the background, Retina size, UI stays smooth | User check pending | Not run: only the offscreen platform was used |

Open: drop-down lists of a page (`<select>`) open as a separate window and are not in the picture;
page sound; cost of reading back frames on the UI thread at 1080p (not measured
natively); H.264 video in pages depends on the Qt WebEngine build.

## Backsound from sound-only files (2026-12-12): Done (checked by the user)

Asked by the user after M7f: play music on Preview while Program shows another source,
its sound on the output or a chosen bus. Clips already do this with AFV off and the
routing buttons (MS / A / B); sound-only files were missing (no picture, so the input
never became ready). Implemented after the user said "terapkan" (2026-12-12).

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Sound-only file plays as a clip (paused at start, play, end, loop) with a picture | Done | `GstInputsTest.AudioOnlyFilePlaysItsSoundWithAStillPicture`, `AudioOnlyFileLoops`, `Mp3FilePlays` (skipped without lamemp3enc) |
| Its sound reaches the audio hub only while playing | Done | `GstInputsTest.AudioOnlyFilePlaysItsSoundWithAStillPicture` |
| Added with AFV off (heard without being on Program); video files unchanged | Done | `InputDefinitions.SoundOnlyFilesAreAlwaysOnForABacksound`; video file tests unchanged |
| Add Input offers audio files | Done | File dialog filters (video and audio, video, audio, all) |
| Clip controls say when a playing clip is not heard (AFV on, off air) and switch AFV | Done | Added after the user's screenshot (clip playing on Preview, not heard). App run (offscreen, test clip with sound): "AFV · NOT HEARD" while playing on Preview; after switching AFV off, the mixer's AFV is off and the master meter shows the clip's sound while Program is black |
| Heard on the stream while Program shows a camera | Done | User check on 2026-12-12 ("sudah berhasil") |

## M7f: Multiple stream destinations: Implemented (user check with real services pending)

Chosen by the user (2026-12-12, "lanjut ke bagian M7 berikutnya" → "Multi-destinasi
stream"). Specification 4.8 Advanced: multiple streaming destinations, independent output
profiles; "never expose stream keys in logs". One encoder pipeline per destination (as
D11: one encoder per output), so destinations can use different bitrates and audio buses.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Up to 4 additional destinations with their own settings, saved with the project | Done | `OutputSettings.ValidatesAdditionalStreamDestinations`, `AdditionalDestinationsPersistInOrderAndExportWithoutKeys`; migration 0010 |
| Projects from before M7f keep their stream (main row by its derived id, else the first row) | Done | `OutputSettings.ProjectFromSchemaVersionNineHasOnlyTheMainStream` |
| Own key per destination in the keychain; main key account unchanged | Done | `MultiStreamTest.StartsTheMainAndEveryEnabledDestinationWithItsOwnKey`, `RemovedDestinationKeepsItsKeyUntilTheRemovalIsUndone` |
| STREAM starts every enabled destination; stop stops all; one can be stopped/started alone | Done | `MultiStreamTest.StopStopsEveryDestination`, `StopDestinationStopsOnlyThatOne`, `AdditionalDestinationAloneCanStream` |
| One failing destination does not affect the others; its own reconnection | Done | `MultiStreamTest.OneFailingDestinationDoesNotStopTheOthers` |
| Combined status (live while any is live; totals) | Done | `MultiStreamTest.CombinedStatusAddsUpTheDestinations`; the 14 single-destination tests unchanged |
| Removing or disabling a live destination stops it | Done | `MultiStreamTest.RemovingOrDisablingALiveDestinationStopsIt` |
| No key or server address in the log | Done | `MultiStreamTest.NoKeyOrServerIsLogged` |
| UI: settings, per-destination status, stop/start one | Done | App run (offscreen, scratch project with a new id): Output Settings with two destinations (RTMPS/Bus A, disabled RTMP); *Stop Streaming* dialog listing Main, Facebook, Twitch with Start buttons |
| Streaming to several real services at once | User check pending | Needs upload bandwidth for the sum of the bitrates |
| Adaptive bitrate | Later | Not part of M7f |

Full `ctest`: 359 tests; 350 pass, 9 skipped (hardware, NDI, performance), none failed
(`OutputSinkTest.StreamsOverSrtToLocalListener` passed this time).

## M7e: IP cameras and PTZ control: Implemented (needs hardware validation)

Proposed after the user asked (2026-12-12) whether their Feelworld 4K12X PTZ camera
(RTSP, ONVIF, VISCA over IP; switched by an ATEM Mini over HDMI, PTZ driven by the IR
remote today) can be added by IP and controlled over ONVIF from the app, in a separate
PTZ dialog; accepted with "lanjutkan sesuai usulan". Specification 4.11: discovery,
connection, pan, tilt, zoom, focus, presets, speed; one adapter per protocol.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| IP camera input (RTSP, video and audio), password in the keychain | Done; needs a real camera | `IpCameraTest.ReceivesVideoAndAudioWithThePasswordFromTheCredentialStore` (local gst-rtsp-server with basic auth, H.264 + Opus) |
| Unreachable camera / wrong password: disconnected and retried, no credentials shown | Done | `IpCameraTest.UnreachableCameraIsDisconnectedAndRetried`, `WrongPasswordIsNotConnected`; URL with credentials rejected (`InputDefinitions.IpCameraNeedsAnRtspAddressWithoutCredentials`) |
| PTZ cameras saved with the project (no password), link to an input | Done | `PtzCameras.*` (5 tests), `PtzCamera.*`; migration 0009 |
| Separate adapter per protocol (ONVIF now) | Done | `ptz::PtzAdapter`, `PtzAdapterFactory`; `OnvifPtzAdapter` in `integrations/ptz` |
| Discovery | Done; needs a real network | `OnvifDiscovery.CollectsProbeMatches` (probe answered over UDP on localhost) |
| Connection (WS-Security digest with the camera's clock, HTTP digest) | Done; needs a real camera | `OnvifAdapter.ConnectsWithTheCameraClockAndReadsProfilePresetsAndStream` (fake camera 1 h ahead), `WrongPasswordIsAnError`, `UnreachableCameraIsAnError` |
| Pan, tilt, zoom, focus, auto focus, home | Done; needs a real camera | `OnvifAdapter.MovesAreSentOneAtATimeAndTheLatestWins`, `PresetsHomeAndFocusCommands`, `CameraWithoutPtzConnectsWithoutControls` |
| Presets (camera's own: recall, save, overwrite) | Done; needs a real camera | `OnvifAdapter.PresetsHomeAndFocusCommands` |
| Speed configuration | Done | `PtzManagerTest.CommandsAreScaledByTheCameraSpeeds` |
| Camera follows Preview | Done | `PtzManagerTest.SelectionFollowsThePreviewInputLink` |
| UI | Done | App run (offscreen, scratch project with a new id, simulated ONVIF camera): PTZ window connected with 6 presets; an offline camera's error shown; PTZ button in the header |
| VISCA over IP | Later | Second adapter if the user's camera needs it (its ONVIF profile and VISCA port are not published) |

Checked with a real camera by the user (2026-12-14, PTZ camera at the user's venue, ONVIF on
port 2000): connected, pan/tilt, zoom and presets work; its video came in as an IP camera
input from the stream address the camera reported (about 27 fps in the health line).
Found and fixed the same day, with the user's further requests:

| Item | Status | Verified by |
|---|---|---|
| Discovery listed a device under a host name the Mac could not resolve (`cam-…:5357`): the address of the answer replaces a host name; devices that are no video transmitter are left out | Done | `OnvifSoap.HostNamesTheComputerMayNotKnowAreReplaced` |
| Service and stream addresses under such a host name use the device's host | Done | `OnvifAdapter.ServicesUnderAnUnknownHostNameUseTheDeviceAddress` |
| The error of a camera stayed in the controller after it connected: it goes once that camera is connected | Done | App code; needs the user's check |
| Presets named like their key number showed "1  1": the number once | Done | QML |
| Binding loop warning of the remove dialog (logged 9 times) | Done | Reproduced with a minimal QML file (Qt's macOS dialog style); fixed width; no warning in an app run |
| Picture settings of the camera (user request): image (brightness, contrast, saturation, sharpness), white balance (mode, red/blue gain), exposure (mode, shutter, gain, iris), backlight, wide dynamic range, day/night; what the camera offers over ONVIF imaging, stored in the camera. Hue, styles, noise reduction and AWB sensitivity of its web page are not part of ONVIF | Done; needs the user's check | `OnvifSoap.ReadsAndChangesPictureSettings`, `OnvifAdapter.ReadsAndChangesPictureSettingsOneAtATime` (changes one at a time from what the camera reports, so a gain does not put the white balance mode back) |
| Auto focus box shows the camera's focus mode | Done | Same tests (focus mode read) |
| PTZ button on the tile of an input linked to a PTZ camera, and *PTZ Controller…* in its menu: opens the controller on that camera (user request) | Done | App run offscreen: button on the linked input's tile only, no QML warnings |
| PTZ bar under Preview and Program when the input there is linked to a PTZ camera (user request): joystick (proportional pan/tilt, dead zone, stops on release), zoom −/+ (hold), the camera's presets, ⋯ opens the controller. Commands go to that camera, the controller's selection stays | Done; needs the user's check with the camera | `PtzManagerTest.CommandsForAGivenCameraLeaveTheSelectionAlone`; app run offscreen with a linked camera: bar on Preview ("Connecting…", controls off until connected), no QML warnings |
| Pan / tilt as buttons or joystick in the PTZ Controller, home from the joystick (double click on its centre), also on the monitors' bar (user request 2026-12-14) | Done; needs the user's check | `AppSettingsTest` (`ptz_pad_style`), `PtzManagerTest.CommandsForAGivenCameraLeaveTheSelectionAlone` (home per camera); `PtzJoystick.qml` rendered and its moves checked with Qt's `qml` tool (dead zone, full right, up, stop at the centre, clamped diagonal, stop on release); app run offscreen with the joystick setting: no QML warnings |
| IP camera input settings and PTZ camera address shown (user request 2026-12-14: after adding, only the name was left): *IP Camera Settings…* in the input menu (name, RTSP address, user name; empty password keeps the stored one, a new one reconnects); PTZ Controller shows host:port of the selected camera and in its list | Done (checked by the user 2026-12-14) | `PtzCamera.EndpointShowsHostAndPort`; app offscreen (temporary hooks, removed): dialog with the input's values and "Unchanged" password, PTZ status "192.0.2.20:8080 · Connecting…" and list "Stage Cam — 192.0.2.20:8080" |
| Still clicks (user report 2026-12-14; log: 0 lost packets, clock 0.015 %, ~31 timestamp gaps of ~19 ms ahead per 10 s): the camera stamps its AAC sound (MPEG4-GENERIC, 48 kHz) on a 20 ms grid, so every 15th packet steps two frames; `rtpmp4gdepay` took that for interleaving and reordered frames (a click every 0.32 s; also found at multiples of 0.32 s in the user's replay buffer). `audio::AacRtpTimestamps` rewrites the RTP timestamps before the depayloader to follow the frames while sequence numbers continue (camera time again after lost packets or > 3 frames off) | Done (checked by the user with the real camera 2026-12-14: sound clean) | `AacRtpTimestamps.*` (5 tests: frame length from the config, frames from the AU headers, 20 ms grid followed incl. wrap-around, correct streams unchanged, resync after loss or jump); test server with 20 ms-grid timestamps: click spikes every 0.32 s before, 1 at the start after; no regressions with jitter 150 ms, clock −240 Hz, 2 % loss (spikes only at lost packets) |
| Fewer clicks but some left (user report 2026-12-14; no breaks in the log after the start): lost packets made the compensator speed up to its limit (2 % loss on a test server: up to 62 breaks per 10 s). Lost packets are now reported by the jitter buffer (`do-lost`) and filled with silence of their length; the log notes gaps, lost and late packets per 10 s and the camera's sound clock per minute, to tell network loss from the camera's own sound | Done (superseded by the AAC timestamp fix below; checked by the user 2026-12-14) | Test servers: 2 % audio packet loss: 0 breaks after the start (lost packets logged); clock +0.5 % / −0.5 %: 0 breaks, clock logged as +0.503 % / −0.499 %; uneven stamps and 150 ms jitter: breaks only in the first 10 s; `DriftCompensator.*` incl. gap and restart counts |
| Clicks again with a re-added and another IP camera (user report 2026-12-14): no breaks in the log after the start, so inside the input. Cause: the camera's sound clock differs from the computer's; `audiorate` filled or cut 100 ms at a time (shown with a test server 0.5 % slow: 2 fills of 100 ms in 45 s). Now `audio::DriftCompensator` resamples by the measured drift (linear interpolation, at most 2 %, ratio smoothed over 0.5 s, differences worked off over 2 s) in a probe before the sound appsink, with even timestamps | Done (checked by the user 2026-12-14) | `DriftCompensator.*` (5 tests: no change without drift, ±0.5 % and 0.02 % followed within 10 ms over 60 s with ±3 ms jitter and no jump in a tone, even output timestamps with ±20 ms jitter, restart after a gap, limit); app with local RTSP servers: 0 breaks for clock +0.5 %, −0.5 %, uneven stamps; 150 ms network jitter: breaks only in the first 10 s |
| Crackling sound of the IP camera (user report 2026-12-14): pictures and sound leave the input at their time (sync, receive latency) instead of at network arrival; unevenly stamped camera sound made even (`audiorate`); the audio engine logs breaks of an input's sound | Done; checked by the user with the camera (2026-12-14): no clicks heard in 2–5 min, no break in the log over 4 min (the try before `audiorate`: 1–4 breaks of ~30 ms per 10 s) | Local RTSP server with 0–60 / 0–150 ms jitter after the payloader (scratch tool, gst-rtsp-server + netsim): 174 breaks in 70 s before, 9 in the first 10 s after and none later; a server stamping its sound unevenly: 69 before, 0 with `audiorate`; video 30/30 fps; `IpCameraTest` (loopback) passes |

Full `ctest`: 347 tests; all pass (9 hardware/performance/NDI tests skipped) except
`OutputSinkTest.StreamsOverSrtToLocalListener`, which failed in all three full runs on
macOS on 2026-12-12. It uses only `SampleHub`, `GstOutputSink` and its own SRT receiver,
none of which M7e changed; it is listed as flaky since 2026-12-11 and passed on Linux CI
for M7d.
Finding during the app run: copies of the user's project share its project id, so the
app read the stored stream key, and macOS asked for keychain access (the rebuilt binary
is not the one the user allowed); the run waited on that prompt. Later runs used a copy
with a new project id.

## M7d: NDI: Implemented (needs NDI runtime for validation)

Chosen by the user (2026-12-12) as the next M7 part. The GStreamer NDI plugin is
installed; the NDI runtime is not (it is the user's install, not shipped).

| Acceptance criterion | Status | Verified by |
|---|---|---|
| NDI input: video and audio of a network source, as an input like a camera | Implemented, needs hardware validation | `buildNdi` pipeline; `InputDefinitions.NdiInputNeedsASourceNameAndCarriesVideoAndAudio`, `InputsPersistence.NdiInputIsSavedAndReloaded` |
| Discovery of NDI sources | Implemented, needs runtime | `DeviceMonitor::Kind::NdiSource`; starts only from *Add Input › NDI Source* |
| Reconnection when a source disappears | Implemented, needs runtime | Error → Disconnected, retry every 3 s |
| NDI output of Program (video + master audio) | Implemented, needs runtime | `Container::Ndi` in `GstOutputSink`; `NdiOutputTest` (7 tests: config, rename, invalid name, no project, failure, format change, project close, shutdown) |
| Clear message without the runtime | Done | `NdiTest.WithoutTheRuntimeInputsOutputsAndDiscoveryExplainWhatToInstall` (input, output, discovery) |
| NDI sources not listed as cameras/microphones | Done | `NdiTest.ProviderIsKeptOutOfGenericDeviceMonitors` |
| Loopback send/receive | Pending | `NdiTest.LoopbackSendsAndReceivesVideoAndAudio` with NDI Tools installed and `FUSION_TEST_NDI=1` |
| UI | Done | Offscreen screenshot: NDI button in the header; NDI submenu and Output Settings section load without QML errors (smoke test) |
| A source off the network: no failing receiver every 30 s, back at once (2026-12-28) | Done (checked with the Mac's Fusion closed and opened again) | Seen on Windows: with the Mac's Fusion closed, the input logged "Pipeline error … Could not demultiplex stream" at every try (each built a receiver that timed out). Now, from its first lost connection, the input starts NDI discovery (`GstInputSource::setNdiMonitor`, the application's `DeviceMonitor::Kind::NdiSource`); tries while discovery does not list the source build no receiver (a real try every 10th slow one, 5 min), and the input connects on `deviceAdded`. User check 2026-12-28 (first build, discovery only while offline): 3 min 21 s offline without a failing receiver, connected in the same second the source was listed again ("is on the network again; connecting", running 0.3 s later). Existing input tests pass; the NDI loopback test needs `FUSION_TEST_NDI=1` |
| Even sound from a source over Wi-Fi (fixed 2026-12-26) | Done (Mac → Windows and Windows → Mac) | Sound from the Mac's Fusion broke 1–22 times in 10 s (arrival up to 115 ms after its timestamp, queues of 3 frames). Now sync at timestamp + 150 ms (`kNdiJitterTime`), queues of 600 ms. User check on Windows: 10 min Mac → Windows on Program, 2 breaks of 30 ms, arrival 176–179 ms (sound) / 186–191 ms (picture), 60 fps, sound clean by ear. User check on the Mac: 11.5 min Windows → Mac, 3 breaks of 30–34 ms, arrival 178–179 ms / 190 ms, master 4 ms, sound clean by ear, the app ended normally. Not covered by an automated test (the loopback test needs `FUSION_TEST_NDI=1`) |
| Getting the runtime (asked by the user 2026-12-24): Windows installer task that downloads NDI's runtime installer; *Get NDI Runtime* in Add Input and Output Settings | Implemented; installer task needs a check with the installer | `NdiTest.TheRuntimeDownloadIsOfferedOnlyWhenTheRuntimeIsMissing`; NDI output checked on Windows with NDI Tools 6 (2026-12-24) |

## Diagnostics after the lag report (2026-12-12): Implemented

The user reported lag after a few minutes. Logs: two runs hung at shutdown in
"Finishing output replay buffer" (their replay folders 50452 and 52368 stayed in the
cache); the next run was slow before anything was on air. Not reproduced offscreen (90 s
idle, 4 min with Scene 1 on air: Program 60 fps, RAM stable about 400 MB, clean exit;
two of the user's clips were not readable from the test session).

| Item | Status | Verified by |
|---|---|---|
| Health line every 30 s (CPU, RAM, Program, UI, per-source pipeline/display fps) | Done | `HealthReport` tests; app run (offscreen): lines every 30 s |
| Shutdown watchdog (per-step budget, logged, forced exit) | Done | `ShutdownWatchdog` tests; app run with a simulated 60 s hang: ended after 8 s with "Shutdown hung in step replay buffer" in the log file |
| Stale replay folders removed at start | Done | `ReplayWorkDirectories` test; app run removed the 2 leftover folders |
| Cause of the replay-buffer shutdown hang | Fixed 2026-12-13 | End-of-stream waited for the live audio mixer under overload; see "Fixed (2026-12-13)" above and `OutputSinkTest.FinishesWhenTheVideoStopsComingAndTheAudioQueueIsFull` |
| Windows: process left after "Shutdown complete" with an NDI input | Fixed 2026-12-26 (needs a few more closes with NDI by the user) | Seen 4 times on the user's laptop with an NDI input from a Mac on Program. Stack (cdb, non-invasive): one thread in `ExitProcess` → `LdrShutdownProcess` → `Processing.NDI.Lib.x64.dll` (DllMain) → `WaitForSingleObject`, forever. The watchdog cannot help there (its thread is already ended). Now `ShutdownWatchdog::endWithoutLibraryCleanup`: after main's objects are destroyed the process ends with `TerminateProcess` (also `forceExit`, as `std::_Exit` goes through `ExitProcess`). `ShutdownWatchdogDeathTest.*` |

Full `ctest`: 305/305 on macOS. Windows process check (`OpenProcess`) not built yet.

## M7c: Audio routing and channel processing: Implemented (user check by ear pending)

Chosen by the user (2026-12-11) as the next M7 part ("advanced audio routing").

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Buses Master, A, B with fader, mute, meter, limiter | Done | `AudioEngineTest.ChannelRoutedToBusAIsHeardThereAndNotOnMaster`, `LimiterKeepsTheBusBelowTheCeiling`; `MixState.BusFactorsFollowRoutingAndMonitorBus` |
| Per-channel routing to any set of buses | Done | Engine and mixer tests above; `AudioMixerTest.RoutingProcessingAndBusesReachEngine` |
| Stream and recording take a chosen bus | Done | `StreamingManagerTest.StreamsTheChosenAudioBus`, `RecordingManagerTest.RecordsTheChosenAudioBus` |
| Monitor hears a chosen bus | Done | `MixState` tests; `AppSettingsTest` (`audio_monitor.source`, unknown value falls back to master) |
| Pan, delay 0–500 ms | Done | `PanToTheLeftSilencesTheRightSide`; `ChannelDelayPostponesItsAudio` (300 ms measured 306 ms) |
| Noise gate, 3-band EQ, compressor | Done | `ChannelDsp` (7 offline tests: EQ response, neutral settings, compressor ratio, gate closing and opening, pan, limiter ceiling) |
| Noise suppression | Deferred | No suitable element in the GStreamer build (decision D13); listed in Open items |
| Settings saved, migrated and exported | Done | `RoutingFiltersAndBusesPersist` (including filter rows deleted with their input), `RoutingAndFiltersAreExported`; migration 0008 |
| UI | Done | Offscreen screenshot: channel strip (pan, AFV, FX, MS/A/B), Bus A/B strips, LIM, Hear combo; Output Settings audio source combos |
| Sound check by ear (filters, buses on a stream) | Pending | User |
| Input channels per channel (2026-12-29, user's request: a Maono P2's "In 1/2" has the microphone on In 1, heard on the left only): Stereo, Left only (mono), Right only (mono) in the FX dialog, applied first (before the gate and pan); the FX button lights up; saved as an `audio_filters` row of kind `channels` (older versions ignore it), exported as `channels` | Implemented | `ChannelDsp.OneInputChannelPlaysOnBothSides`, `ChannelAudio.InputChannelNamesAreStable`, `RoutingFiltersAndBusesPersist`, `InputChannelsOfANewerVersionPlayBothSides`, `RoutingAndFiltersAreExported`; checked by the user with the P2 (2026-12-31: two microphones on "In 1/2" as two inputs, Left only / Right only, each moves only its channel, heard on both sides) |
| Add Input › Audio › Channels (2026-12-31, after the two-microphone check): Stereo (one input), Input 1 only (left, mono), Input 2 only (right, mono), or Inputs 1 and 2 (two inputs, two microphones); one side is named "Input 1 · <device>" / "Input 2 · <device>" and gets the matching input channels (`application::makeAudioInputs`, `InputListModel::addAudioInput(…, sides)`); the device is opened once per input (WASAPI shared mode allows it) | Implemented | `AudioInputSides.OneOrTwoInputsTakeTheirSides`, `AudioInputSides.NamesAreStable`, `AudioSettingsTest.TwoMicrophonesOfOneStereoInputPersist`; needs a check in the native app (dialog) |

Full `ctest`: 295/295 on macOS (8 hardware/performance tests skipped).
`OutputSinkTest.StreamsOverSrtToLocalListener` failed in several runs alone on
2026-12-11 (known flaky, see Open items; no output code changed in M7c).

## M7b: Fullscreen output and multiview: Implemented (needs hardware validation)

Asked by the user (2026-12-11): show Program or a multiview fullscreen on an extended
display. No milestone covered it; it became the second M7 part.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Program fullscreen on a chosen display | Implemented, needs hardware validation | *View › Fullscreen Program On ›* lists every connected display (size, "this window", "main display"); `OutputWindow.qml` opens on that screen fullscreen; one display only here |
| Multiview: Preview, Program, all inputs; labels, tally, audio meters, connection status | Done | App run (offscreen, copy of a project): multiview window screenshot shows both layouts with labels, tally borders and input status |
| Layouts | Done | Standard (Preview and Program large, inputs below) and Grid (equal tiles); saved in the machine settings (`AppSettingsTest`) |
| Window mode | Done | *Program in a Window*, *Multiview in a Window* |
| Close: Esc, menu, window close, display unplugged, project closed | Done (unplug needs hardware validation) | `DisplayOutputModel::onScreenRemoved` closes the output and tells the user |
| Output is not opened at start | Done | The output is opened only from the menu |
| Extra monitors do not disturb the main window | Done | `SwitcherViewModel` keeps several Preview and Program sinks; the input sinks already allowed several |
| Fullscreen opens on the chosen display (user check) | Done | Checked by the user on a second display (2026-12-11) after the fix |
| Closing the main window closes the output and quits | Done | App run (offscreen): output open, main window closed, process exits with 0 |
| Program monitor clip transport, monitors aligned (user request) | Done | Screenshot: both bars at the same height, Program bar empty without a clip |
| Display stays awake while the app runs (user request) | Done on macOS; Windows/Linux need validation | `pmset -g assertions` shows `PreventUserIdleDisplaySleep` from the app while it runs, gone after exit; Linux build in Docker |

## M7a: Instant replay, slow motion, ISO recording, MP4 copies: Implemented (user check pending)

Decisions chosen with the user (2026-12-11, D12): M7 starts with replay + ISO (no
external SDK or hardware); the replay buffer is encoded segments on disk.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Rolling replay buffer | Done | `OutputSinkTest.RollingSegmentsJoinIntoAPlayableClip` (old segments deleted, start times reported, joined clip decodes); `ReplayManagerTest.BuffersTheProgramInRollingSegments` |
| Replay selection (IN/OUT, last n seconds), duration | Done | `ReplayManagerTest.MarkInAndOutCutsTheCoveringSegmentsIntoAClip`, `InstantReplayTakesTheLastSeconds`, `ReplayStartIsClampedToTheBuffer`, `RefusesWithoutBufferOrMarkIn` |
| Slow motion, playback speed | Done | `GstInputsTest.ReplayPlaysItsRangeAtTheChosenSpeed` (600 ms range: 612 ms at 100 %, 1207 ms at 50 %); `SpeedAppliesToTheReplayInput` |
| Back to the previous source when a replay ends (chosen by the user 2026-12-24, after frozen replays on Windows) | Done | `ReplayReturnTest` (8 tests: return with the project transition, latest source, operator switched away, option off, replay that did not play, source removed, clips not switched) |
| Replay transition to Program | Done | Replay is an input: CUT/AUTO/Take; app run (offscreen, copy of a project): replay cut from the buffer, taken to Program at 50 %, Program title "Replay" (screenshot) |
| Replay storage management | Done | Buffer bounded by `max-files`; at most 20 clips (`KeepsAtMostTheNewestClips`); work folder removed when the project closes and at exit (`ClosingTheProjectStopsTheBufferAndRemovesClips`; checked after the app run) |
| ISO recording | Done | `OutputSinkTest.IsoRecordingTakesTheInputsSamples`, `SilentAudioTrackWhenTheSourceHasNoAudio`; `RecordingManagerTest.RecordsMarkedInputsAsIsoFilesWithTheProgram`, `IsoFailureDoesNotStopTheRecording`; app run: program and ISO file 1080p60 H.264 + AAC, ~9.9 s each (ffprobe) |
| Remux MKV → MP4 | Done | `OutputSinkTest.RemuxesMatroskaToMp4` (same frame count), `RemuxReportsAMissingFile`; `RecordingManagerTest.ConvertsFinishedMatroskaToMp4`; app run: both MP4 copies have the MKV's frame counts |
| Unsupported hardware reported clearly | Done | Missing `splitmuxsink` or encoder → replay buffer error in the panel and dialog (`BufferFailureIsReported`) |

Needs a check in the native app: Replay panel (IN/OUT, REPLAY LAST, speeds, Take) with a
camera, the Output Settings ISO and MP4 options, playing ISO and MP4 files in a player.

## M6: Streaming and recording: Done

Decisions chosen with the user (2026-12-11, D11): stream keys in the OS keychain; MKV as
default recording format (MP4 available); a separate encoder per output; hardware
encoder by default with x264 as fallback.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Live stream starts and stops correctly | Done; user-checked with YouTube (native app, camera, 2026-12-11) | `OutputSinkTest.StreamsOverSrtToLocalListener`, `StreamsOverRtmpToLocalServer` (ffmpeg as RTMP server, received FLV decoded); `StreamingManagerTest.*`; app run (offscreen, copy of a project): SRT stream from the real program output received, 1080p60 H.264 + AAC (ffprobe: 229 frames in 3.8 s) |
| Recording can be started and stopped | Done | `RecordingManagerTest.*`; app run: REC started and the file finished at exit |
| Recording files can be played | Done | `OutputSinkTest.RecordsPlayableMatroska`, `RecordsPlayableMp4`, `RecordsWithSoftwareEncoder` (decoded to the end, video + audio); app recording: ffprobe 1920×1080 60 fps H.264, AAC 48 kHz stereo, 242 frames in 4.04 s |
| Errors are logged | Done | Every failure goes to `fusion.output` and the error dialog; `FailedConnectionReportsErrorWithoutStreamKey`, `NeverLogsTheStreamKey` |
| Resource usage is monitored | Done | `ResourceMonitor` tests; CPU/RAM in the status bar; stream bitrate and dropped frames |
| RTMP, SRT output | Done | See above; RTMPS uses the same `rtmp2sink` path (TLS), needs a check with a real service |
| Recording profiles, MP4, MKV | Done | `OutputSettings.PersistWithProjectAndExportWithoutKey`, recording tests |
| Hardware encoding | Done on macOS (`vtenc_h264_hw`); NVENC/QSV/AMF/VA/MF need hardware validation | `OutputSinkTest.EncoderSelectionFindsAnEncoder` |
| A/V sync of encoded output (open from M5) | Done for the encoder path | Recorded audio and video tracks start and end within 30 ms (bound 100 ms) |

Checked by the user in the native app (2026-12-11): Output Settings with a stream key,
STREAM to YouTube (picture received live), REC saved to the Movies folder. Still open:
RTMPS and other services, hardware encoders other than VideoToolbox.

## M5b: Clip playback controls: Implemented (user check pending)

Added at the user's request after M5 (vMix-like clip handling; not in the original
roadmap, placed before M6 because clips must start on air, not before). Decisions
(2026-12-11, D10): auto play on by default; pause and rewind when off air; controls under
Preview and on tiles; videos in scenes follow the same rule; cameras and other live
sources always run.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Clips open paused on their first frame (thumbnail) | Done | `GstInputsTest.VideoFileStartsPausedOnFirstFrame`; offscreen screenshot (0:00, −0:36, play icon on the tile) |
| Play, pause, restart, seek, loop, end on last frame | Done | `VideoFilePlaysAndHoldsLastFrameWithoutLoop`, `VideoFilePauseAndSeek`, `VideoFileLoops` |
| Auto play on air, pause and rewind off air (inputs and scenes, CUT and AUTO) | Done | `PlaybackDirectorTest.*` (8 tests) |
| Audio and loop on/off from the clip controls | Done | Same settings as the Audio Mixer M button and the loop option; `ClipOptionsChangeWithoutRestart`, `ChangingClipOptionsDoesNotRestartIt` |

Needs a check in the native app: the transport bar and tile controls, CUT/AUTO with
clips (start exactly on air), clips inside scenes.

UI polish (user request, 2026-12-11): Scene Editor restyled (small sliders, check boxes,
− / + steppers, compact buttons) and responsive (stacked layout below 460 px); Audio
Mixer scroll bar visible on overflow. Checked with offscreen screenshots of both
layouts; ctest 206/206. Then the same controls across the whole app (Transition, Inputs,
Scenes, Audio Mixer, Welcome, dialogs); offscreen screenshots of the workspace, Welcome
and the project dialog. Needs a check in the native app (stepper hold-to-repeat, typing,
drop-down pop-ups, dialogs).

Open finding: `AudioEngineTest.MasterFaderScalesMix` timed out once waiting for the
test tone in 9 stress runs (media suites 3× in parallel); not reproduced standalone or in
the 8 other runs. To investigate.

Tests: 156 unit tests, 49 integration tests (+8 opt-in), 1 smoke test; all pass.

## M5: Audio engine: Done (microphone needs hardware validation)

Design chosen with the user (2026-12-11, decision D9): sources are video-file audio,
audio inputs (microphone / interface) and the test-pattern tone; per-channel
audio-follows-video switch; one master bus; headphone/speaker monitoring with a device
choice. Monitoring was first off by default; after the native check the user chose on
by default (system default output).

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Multiple inputs | Done (automated); microphone needs hardware validation | `AudioMixerTest.StartsEngineAtProjectRateWithChannelsOfInputsWithAudio`, `AudioEngineTest.ChangingChannelSetRebuildsAndKeepsRunning`; app with a copy of the user's project: video-file audio and test tone metered side by side (offscreen screenshot) |
| Levels shown | Done | `AudioEngineTest.ToneOnAirReachesMasterAndChannelMeter`, `MutedChannelIsSilentOnMasterAndMeter`, `MasterFaderScalesMix` (−20 dB measured ± 2 dB); meters in the Audio Mixer panel |
| A/V in sync | Done for the mixer path; end-to-end check in M6 | Audio and video are both stamped on arrival in one time base; input-to-master latency 1–9 ms (`InputAudioReachesMasterWithLowLatency`, bound 120 ms); video files decode audio and video against the same clock. Sync of encoded output can only be measured once encoding exists (M6) |
| An input that stops sending does not delay the mix (fixed 2026-12-26) | Done (user check on the Mac 2026-12-26: NDI source failing, stopped and back, guest muted; master −1 to 8 ms instead of 51 ms, music smooth by ear) | Seen in the user's log: while an NDI input failed again and again, or a guest's microphone was muted, the master left the mixer 51 ms late (normally 4 ms). The stalled channel is now filled with silence. `AudioEngineTest.InputThatStoppedSendingDoesNotDelayTheMix`: the other input's latency 9–10 ms with both running, 58–59 ms after one stopped before the fix, 18–20 ms after it, 8–10 ms when it came back; left out on the macOS CI runner with the other real-time audio tests (99–5418 ms there; agreed with the user) |
| No blocking in audio callbacks | Done | `AudioEngineTest.MasterKeepsRunningWhileUiThreadIsBlocked` (≥ 35 of ~50 blocks while the UI thread sleeps 500 ms); gains evaluated on the mixer thread; meters stored by the bus sync handler; UI polls levels at 20 Hz |

Also done: AFV following Program inputs and visible layers of the Program scene,
AFV fades during AUTO (`AfvFadeOutFollowsTransitionTiming`), solo as pre-fader listen on
the monitor only, monitor branch (tested with `fakesink`; a failing device falls back
to running without monitor), settings persistence and migration 0005
(`AudioSettingsTest.*`, `AudioMigration.*`), monitor settings in `settings.json`.

Native check (user, 2026-12-11, 1080p60 project with two video files, the camera in a
2-layer scene on Program): monitor heard on Bluetooth headphones (soundcore V20i),
meters, mute and AFV of the Program scene's layers as expected.

Still to check in the native app: the
built-in microphone (macOS asks for microphone permission), fader/meter feel, AFV
during CUT/AUTO by ear. External microphones and audio interfaces need hardware
validation.

Not in M5 (later work, M7 "advanced audio routing"): more buses, EQ/compressor,
per-channel delay, pan.

Tests: 148 unit tests, 46 integration tests (+8 opt-in), 1 smoke test; all pass locally
(macOS); test media suites repeated 5× under parallel load without failure.

## M4: Scenes and compositing: Done

Design chosen with the user: a scene is a switcher source like an input (vMix model,
decision D8); editing by properties panel, layout presets and drag/resize on the Preview
monitor.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Multiple sources composited | Done | `SceneSourceTest.LayersStackBottomToTop`, `SameInputInTwoLayers`, `OpacityAndVisibility`, `CropRemovesPartOfTheSource`, `ChromaKeyRevealsLayerBelow` (colours measured in pixels) |
| Layer order works | Done | `SceneSourceTest.LayersStackBottomToTop` (reorder while running), `ScenesTest.LayerOrderPersists` |
| Scene switching works | Done (automated); native check pending | `SceneSourceTest.SceneGoesToProgramLikeAnInput`, `SceneManagerTest.*` (scene on Preview/Program/transition, removal, format change) |
| Transforms persist | Done | `ScenesTest.ScenesAndLayersPersist` (geometry, opacity, crop, chroma key round trip), `ScenesMigration.ProjectFromSchemaVersionThreeOpensWithoutScenes` |

Also done: live editing without rebuilding the pipeline (`PositionAndSizeChangeLive`),
structural edits rebuild it (`AddingLayerRebuildsAndRestarts`), layout presets, Scenes
panel and Scene editor panel, layer boxes on the Preview monitor (offscreen screenshot
checked: boxes, selection, resize handle, editor layout).

Needs a manual check in the native app (video is black offscreen): drag/resize on the
Preview monitor, chroma key on real footage, CPU use with a 1080p60 scene on Program
(the scene is composited twice, see D8).

Native check (user, 2026-12-11, 1920×1080 @ 60 fps project, two video files and a test
pattern): a 2-layer scene (full-screen video + PiP video) shows correctly on Program after
CUT. Program output reached only 33.2 of 60 fps with the scene on Program: the CPU
compositor composites the scene and then Program again (D8). Next step: measure and
reduce compositing cost (e.g. skip the second pass when a scene is on Program alone,
or move compositing to the GPU, D7).

Performance fix (2026-12-11). Cause: compositors left the pixel format open, chose AYUV,
and each 1080p frame was converted back on a single thread; even the program output
alone reached only 37 fps. Now everything blends in NV12 (AYUV only for chroma-keyed
scenes). `PerformanceTest` on this Mac (debug build, 1920×1080 @ 60, two 1080p60
test-pattern inputs):

| Scenario | Before | After |
|---|---|---|
| Black on Program | 34 fps, 2.2 cores | 60 fps, 0.6 cores |
| Input on Program | 27 fps, 2.6 cores | 60 fps, 0.7 cores |
| 1-layer scene on Program | 19 fps, 3.6 cores | 59 fps, 0.7 cores |
| PiP scene on Program | 20 fps, 4.6 cores | 60 fps, 1.1 cores |
| PiP scene with chroma key on Program | — | 60 fps, 2.4 cores |

App check with a copy of the user's project (video file + test pattern, 2-layer scene
on Program, offscreen): status bar 60.0 / 60 fps. The second compositing pass of a scene
on Program costs little (0.70 vs. 0.66 cores for an input), so it stays (D8).

Native check after the fix (user, 2026-12-11, 1080p60 project with two video files, a
test pattern and the MacBook camera; 2-layer scene with PiP on Program): status bar
60.2 / 60 fps.

User check of the scene on Program at 60.2 / 60 fps completed M4.

Not in M4 (later work): nested scenes, layer rotation, borders/shadows, scene
thumbnails, JSON import of scenes.

Tests: 125 unit tests, 29 integration tests (+1 opt-in hardware test), 1 smoke test;
all pass locally (macOS) and the build has no warnings (`-Werror`).

## M3: Live switcher: Done

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Preview and Program are independent | Done | `SwitcherTest.PreviewSelectionDoesNotChangeProgram`, `CutSwapsPreviewAndProgram`; Program is rendered by its own pipeline |
| Cut works reliably | Done | `ProgramOutputTest.CutSwitchesProgramInput` (< 500 ms), `SwitchNeverShowsStaleInput`, `CutHasNoBlackGap`; 5 consecutive runs without failure |
| Fade works reliably | Done | `ProgramOutputTest.FadeBlendsFromProgramToPreview` (mid-fade mix measured in pixels), `SwitcherTest.AutoFadeRunsForTheConfiguredDuration`, `CutDuringFadeCompletesIt` |
| Switching does not freeze the UI | Done by design, not measured | CUT/AUTO only change state on the UI thread; fades advance in the compositor's streaming thread; pipeline state changes on the program executor |
| Output frame rate is monitored | Done | `ProgramOutputTest.RendersBlackAtProjectRateWithoutInputs` (30 ± 4 fps), `ProgramOutputStats.ReportsDegradedOutputAfterTwoSlowSeconds`; status bar shows measured / target fps |

Also done: transition type and duration stored in the project (migration `0003`),
keyboard shortcuts (1–9 Preview, Enter Cut, Space Auto), red/green tally on input tiles,
"Cut to Program" in the input context menu. Native render checked: Preview shows live
input, Program renders black until the first switch, status bar shows 31.5 / 30 fps
shortly after start.

Manual check on 2026-12-11 (user, 1920×1080 @ 60 fps project with a video file and a
test pattern): Preview, tally and transition controls worked, but the Program output
rendered no frames for the whole session (log: "0 of 60 fps"). Not reproducible in 45
later automated and app runs. Fixed by creating the compositor with `force-live` and
adding a stall watchdog that restarts the output after 3 s without frames
(`ProgramOutputStats.RecoversAfterThreeSecondsWithoutFrames`); new tests
`RendersFullHdAt60Fps` and `StartsReliably`.

Repeat check after the fix (user, 2026-12-11, same 1080p60 project): CUT and AUTO work,
Program shows video at 60 fps. Still open: CPU use with several 1080p inputs. Note: on
hosted CI runners (2 vCPU, debug build) the CPU compositor reaches only ~33 of 60 fps at
1080p60, so 1080p60 needs a reasonably fast machine until a GPU path exists (D7).

Tests at the end of M3: 103 unit tests, 19 integration tests (+1 opt-in hardware test),
1 smoke test.

## M7m: MIDI controller (2026-12-25): Implemented (needs a check with a controller or a virtual port)

Asked by the user (2026-12-25, "M7 yang masih pending bisa kita angsur juga?"; MIDI first, on
the Mac). The user has no controller: virtual ports (IAC Driver on macOS, loopMIDI on
Windows) or a phone app over network MIDI stand in. Decisions: the system's own MIDI APIs
(CoreMIDI, winmm) instead of a library such as RtMidi (no dependency; no Linux yet); the
port and the mappings belong to the machine (application settings), not to a project, so no
`midi_mappings` table.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Note and control messages read from a port's bytes (running status, real-time bytes between, other messages skipped) | Done | `MidiMessage.*` |
| Mappings of CUT, AUTO, Preview 1–9, master fader and mute, channel 1–8 faders and mutes; kept in settings.json, broken entries skipped | Done | `MidiMapping.*`, `AppSettingsTest.MidiPortAndMappingsAreKept` |
| Buttons act once per press (notes, or controls rising past 64); faders follow their control (0–127 over the fader's range) | Done | `MidiMapper.*` |
| Learn mode: the next button pressed or fader moved is mapped; a trigger does one thing | Done | `MidiMapper.LearnTakesASuitableMessage`, `MidiController.LearnMapsTheNextButton` |
| Port of this machine chosen in *Settings › MIDI Controller*; opened again when it is plugged in later | Done | `MidiController.ChosenPortIsOpenedWhenItComesBack`; offscreen screenshot of the page |
| macOS: messages of a CoreMIDI source reach the controller; the port goes and comes back | Done | `MidiInputTest.MessagesOfAVirtualSourceReachTheController` |
| Windows: winmm ports | Implemented | Builds on CI; needs a check with loopMIDI or a controller |
| Commands work the switcher and the mixer | Implemented | Needs a check in the native app (IAC Driver) |

## M7o: Virtual camera, Windows 11 (2026-12-26): Implemented (installer check pending)

Asked by the user on Windows (2026-12-26, "apakah kita bisa langsung jadikan camera
external? tanpa NDI Webcam?"), after Program reached Teams through the NDI output and NDI
Webcam. Decisions: Media Foundation virtual camera (`MFCreateVirtualCamera`, session
lifetime, current user) with a media source of our own (`integrations/virtualcam`,
`fusion_vcam.dll`); Windows 11 only (Windows 10 has no such API); picture only (a virtual
microphone would be a signed audio driver: for sound, the master output can go to a virtual
audio cable the user installs, e.g. VB-CABLE, or NDI Webcam Audio). The component runs in
Windows' camera service (Frame Server, Local Service account): it creates the shared memory
("Global\" name, readable and writable by interactive users) and reads the newest of three
frames; the application opens it and writes Program only while an application shows the
camera. Formats offered: 1920 × 1080 and 1280 × 720 at 30 and 60 fps, NV12 (the other
application chooses); dark grey while Fusion sends nothing.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| The camera "Fusion Live Studio" in other applications, with the Program picture | Done (dev build) | User check 2026-12-26: shown in Teams; log "Virtual camera: an application shows it" (three times as the dialog opened), Program 60 fps, no camera service error. CPU 100–119 %, about as without the camera (through NDI Webcam: 147–168 %) |
| Start/stop, device status | Done | CAMERA button in the header (Windows only): off, starting, on (tooltip: ready or shown), error with the reason; off at every start; stopped at exit (shutdown step "virtual camera") |
| Configurable resolution and FPS | Done (by the other application) | 4 media types; `VirtualCameraTest.OffersAColourCaptureStreamIn1080pAnd720p`; Program is scaled (bilinear, black borders for another shape) |
| Media source behaves as Windows expects (events, stream state, rate, token, shutdown) | Done | `VirtualCameraTest.*` (4 tests: the DLL loaded into the test process without registration): grey before the first picture, then Program's colour at 720p, sample duration and token, 10 samples at 30 fps take 300–1000 ms, stop and shutdown |
| Shared memory and scaling | Done | `VirtualCameraFrames.*` (4 unit tests) |
| Fusion's own camera not offered as an input (Program inside itself) | Done | `DeviceMonitor::isOwnVirtualCamera`; `VirtualCameraListing.TheOwnCameraIsNotOfferedAsAnInput`. Found in the user's check: the camera list had "Fusion Live Studio (Windows Virtual Camera)" |
| Installer registers the component (all-users installation), uninstaller removes it | Implemented, needs a check with the installer | `fusion_live_studio.iss` (`regserver`, `IsAdminInstallMode`); `package.ps1` copies the DLL, `check_package.ps1` checks it needs only Windows DLLs |
| Clear message without Windows 11 or without the component | Done | `VirtualCamera::unavailableReason`; shown in an error dialog and the button's tooltip |
| macOS, Linux | Not built | macOS needs a CoreMediaIO camera extension signed with a paid Apple Developer account; Linux v4l2loopback later |

The dev build's component was registered by hand (`regsvr32`, with the user's consent) from
`apps/desktop/build/debug`; `regsvr32 /u` removes it.

## M7n: Remote guest, part 2: the guest sees and hears the show (2026-12-26): Implemented (needs a check with a phone)

Asked by the user (2026-12-25, "iya boleh, mulai Tahap 2 setelah #55 dan #56 merge"), with
the scope proposed for it: mix-minus return sound, Program back to the guest, ON AIR on the
guest page, camera and microphone choice on the page, the guest's camera quality chosen
by the host, two guests at once. Decisions: the return feed is sent on the same streams
(sendrecv), on the payload types of the browser's offer (webrtcbin's answer drops a
stream whose payload type differs: checked with a prototype); Program is sent back small
(640 wide, VP8 at 0.8 Mbit/s, at most 30 fps) to leave room for the guest's picture; the
mix-minus is the master (with its fader and AFV) without the guest's own channel, made in
the audio engine per remote guest input; a guest added or removed builds the audio
pipeline again (a short break in the sound, only then; since 2026-12-27 the mix-minus joins the running mix, see below); on air is told to every source
by the `PlaybackDirector` (Program, visible layers, both sides of a transition); the page
asks every second.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| The audio engine publishes a mix-minus per remote guest: the master without the guest's own sound, with the master fader | Done | `AudioEngineTest.RemoteGuestHearsTheMasterWithoutItsOwnSound`, `MixState.MixMinusLeavesOutTheGuestAndKeepsTheMasterFader`, `AudioMixerTest.RemoteGuestGetsAMixMinus` |
| Two guests: each hears the other, not themselves | Done | `AudioEngineTest.TwoGuestsEachHearTheOtherButNotThemselves` |
| The guest receives Program (640 wide) and its mix-minus | Done | `RemoteGuestTest.GuestSeesProgramAndHearsItsMixMinus` (GStreamer guest) |
| A guest whose first picture does not come is asked for a keyframe every second until it does; the log names how long the first picture took (seen 2026-12-27 with an Android phone that joined again: no picture for 76 s while it sent; not reproduced in a second try) | Done; cause of the phone's case open | `RemoteGuestTest.MissedFirstKeyframeIsAskedForUntilThePictureComes` (the first 40 picture packets never arrive); the next phone check shows the timing in the log |
| A return stream the answer does not send is reported (seen once on the Linux CI, GStreamer 1.24, 2026-12-26: no return picture or sound at all for 10 s; not reproduced on this Mac in 23 runs, also with the return feed starting after the answer) | Diagnostics added; cause open | `GuestOfferTest.ReadsWhatTheAnswerSends`; the log warns "the answer does not send Program / the mix-minus back"; the test prints the answer when nothing comes back. The test allows 2 sound breaks in 2 s (the Linux runner broke it 2–3 times, 2026-12-26; why is open too) |
| The mix-minus reaches the guest without breaks, also when it arrives in bursts (broken sound found in the first phone test) | Done | `RemoteGuestTest.GuestSeesProgramAndHearsItsMixMinus` (continuous decoded sound); needs a check with a phone |
| A link opened on another device: the call moves there, the first page says so | Done | `RemoteGuestTest.GuestWhoLeavesCanJoinAgain` (status `replaced`) |
| Return feed together with NACK (#58): Program reaches a browser that offers retransmission; the return sound stays unbroken | Done | `RemoteGuestTest.BrowserGuestJoinsAndLeavesFromTheGuestPage` (failed after merging #58: answer had `ssrc-group:FID 0`), `RemoteGuestTest.GuestSeesProgramAndHearsItsMixMinus` (NACK taken off the sound's transceiver), `RemoteGuestTest.LostPacketsAreAskedForAgainAndBringANewKeyframe` (also on GStreamer 1.24, Linux CI) |
| Switching to the back camera on a phone | Implemented | First phone test: NotReadableError (two cameras at once); old camera now closed first; needs a check with a phone |
| The guest page plays the show and shows ON AIR | Done | `RemoteGuestTest.BrowserGuestJoinsAndLeavesFromTheGuestPage` (Chromium of Qt WebEngine) |
| A guest page that only sends (version 0.3) still works | Done | `RemoteGuestTest.GuestWhoLeavesCanJoinAgain`, `GuestOfferTest.*` |
| The host chooses the guest's camera quality (480p, 720p, 1080p) | Done | `RemoteGuestTest.GuestSeesProgramAndHearsItsMixMinus` (answer), `RemoteGuestInputTest.CameraQualityChosenByTheHost` |
| Sources are told when they are on air | Done | `PlaybackDirectorTest.SourcesAreToldWhenTheyAreOnAir` |
| Two guests at once, each in their own input; one leaving does not end the other's call | Done | `RemoteGuestTest.TwoGuestsAtOnceEachInTheirOwnInput` |
| Camera and microphone choice on the page (front/back on a phone), also during the call | Implemented | Needs a check with a phone |
| Echo: the show's sound from the guest's speaker in their microphone | Implemented | Browser echo cancellation; needs a check with a phone (headphones advised on the page) |
| Quality choice in the Remote Guest dialog | Implemented | User check on Windows 2026-12-28 with the Android app: 1080p chosen, the guest joined again; more load on an unsteady Wi-Fi (guest 13–24 fps, sound gaps up to 98 in 10 s, against 9–23 at 720p); the size sent was not in the log yet (next row) |
| The guest's picture in the log: size when it changes, pictures/s and kbit/s 10 s after the first picture, then every 30 s (2026-12-28) | Implemented | `RemoteGuestTest.GuestPictureSizeRateAndBitRateAreInTheLog` (fake guest: 640x360, 31.3 pictures/s, 84 kbit/s). User check on Windows 2026-12-28 with the Android app at 1080p: the phone began at 360x640, went down to 320x180 (351 kbit/s) and reached 1920x1080 (3338 kbit/s) only after a minute, as the picture looked: the phone's WebRTC starts low and lowers the size first; see the Android app's start bit rate |
| The guest finds its bandwidth at once: the answer takes the offer's transport-wide congestion control header extension (`a=extmap … transport-wide-cc-extensions-01`; before, the answer had `transport-cc` feedback but no extmap, so the guest got no reports) (2026-12-28) | Done | `RemoteGuestTest.AnswerTakesTheGuestsCongestionControlExtension` (fails without the fix; passes with either the codec preferences or the answer's own extmap line, which GStreamer 1.24 on the Linux CI needs: it left the extension out despite the preferences). User check on Windows 2026-12-28 with the Android app at 1080p: 4253 kbit/s in the first 10 s and 4584 kbit/s over the next 30 s (before: 319 kbit/s, 360x640), no packets lost. The phone still sent 540x960 for 46 s before 1080x1920: its WebRTC raises the size slowly, a matter for the Android app |
| A remote guest input added or removed no longer breaks the sound (reported by the user 2026-12-27: the show's sound and the guest's return broke at every add or remove). Its mix-minus joins or leaves the running mix instead of a new audio pipeline | Done | `AudioEngineTest.GuestsJoinAndLeaveTheMixWithoutInterruptingIt` (longest master pause 21 ms, the new mix-minus at 80–120 blocks a second), `AudioEngineTest.ChannelAddedWhileRunningIsHeard`; needs a check in the native app. Master output and monitor: the next row |
| Master output and monitor switched on or off, moved to another device, failed and tried again, a chosen device listed or plugged in again, a new system default: only the output's branch behind a fixed tee is opened or closed; the audio pipeline is not built again (reported by the user 2026-12-27: the sound broke at every switch). The audio pipeline runs on the system clock | Done | `AudioEngineTest.OutputsSwitchedWhileRunningDoNotInterruptTheMaster` (three rounds; longest master pause 22 ms, no restart), `AudioEngineTest.OutputDeviceThatStopsTheStreamDoesNotStopTheMaster` (both sinks fail their stream: the master goes on, both come back, the warning goes), the output tests adapted (they wait for the branch); checked in the native app on the Mac (2026-12-27: monitor and master output switched ten times, no break heard, no rebuild in the log); needs a long check (the devices follow the system clock) and one on Windows |
| A guest whose sound does not come still brings its picture (seen 2026-12-27 with a phone: its microphone sent nothing after the input was removed and added again; the input stayed "starting" with no picture and the guest heard nothing back). The guest's appsinks no longer wait for each other | Done | `RemoteGuestTest.GuestWithoutSoundStillBringsItsPicture` (failed before the fix), `RemoteGuestTest.NewGuestInputAfterARemovedOneGetsPictureAndMixMinusFromTheEngine`; needs a check with a phone |
| The guest's sound follows the computer's clock (seen 2026-12-27 with a phone: "broke 1–9 time(s) in 10 s", jumps of 30–48 ms, up to 63 in a call; network jitter up to 80 ms and holds up to 100 ms were absorbed by webrtcbin, a sender clock 0.5–1 % off was not). The IP camera's drift compensation now also runs on the guest's sound | Done | `RemoteGuestTest.GuestWhoseClockRunsFastIsHeardWithoutJumps`, `…RunsSlow…` (a guest clock 1 % off: its sound's time stamps 0 ms off the blocks' lengths over 6 s; without the fix 35–40 ms. Measured on time stamps: arrival times drifted the same way, but a busy macOS CI runner hands blocks on in bunches of up to 100 ms); phone (2026-12-27): its sound clock 0.59 % slow, no break in a call of over 2 minutes (before: 1–9 every 10 s); listening still to do |
| The drift compensator does not take a jitter buffer's timestamps for a clock (issue #79, 2026-12-28: on Windows a phone's guest sound clock said 2.041 %, the 2 % limit). Found with a fake guest: webrtcbin's jitter buffer slews its timestamps by about 110 ms in the first second, and after a hold longer than its 200 ms latency jumps ahead 0.5 s and slews back 300 ms; the compensator trusted 1 s and caught up within 2 s, so the ratio stayed at 0.98 for 8 s at every start and all the time with holds. Now: measured from 2 s after a start, trusted after 10 s, kept across restarts, catch-up at most 0.3 % over 10 s; the log gives the measured clock | Done | `DriftCompensator.TimestampsThatSettleAtTheStartAreNoClock`, `…HoldsOfTheNetworkAreNoClock`, `…ARestartKeepsTheMeasuredClock`; fake guest with 300 ms holds every 2.3 s (temporary probe, not committed): ratio 0.997–1.000, before 0.981–1.000 at 0.98 most of the time; `RemoteGuestTest.*`, `IpCameraTest.*` pass. Sound lost at holds over the latency (about 0.2 s each, not counted as lost or late) is a next step; needs a check with a phone |
| The guest's picture in H.264 where the phone encodes it in hardware (2026-12-28: the phone of the checks has no hardware VP8 encoder; in software VP8 it lowered its picture to 270x480 within 10 s at 1080p and was at 540x960 after 77 s). Desktop: an offer with H.264 (packetization-mode=1) before VP8 gets that payload first in the answer (webrtcbin answered only the return feed's VP8), if an H.264 depayloader and decoder are installed; Program goes back as VP8. Android: `org.webrtc.GuestVideoEncoderFactory` (any hardware H.264 encoder, e.g. `c2.mtk.avc.encoder`; WebRTC's own factory takes only `OMX.qcom.`/`OMX.Exynos.`), the offer names H.264 first when it has one | Implemented (needs a check with a phone) | `RemoteGuestTest.GuestSendingH264IsDecodedAndStillSeesProgram` (fake guest with x264enc offering H.264 then VP8: answer `102 96`, decoded by `vtdec_hw` on macOS, Program back; fails without the answer change: frames 0); `CodecOrderTest` (Android); `RemoteGuestTest.*` pass |
| The guest's packets lost or too late are in the log (seen 2026-12-27: while the guest's sound jumped by 200–650 ms, its line said "0 packet(s) lost, 0 too late" because webrtcbin's jitter buffers were not looked at). webrtcbin's RTP manager is watched as rtspsrc's; a jitter buffer's media comes from the payload demuxer after it when its own caps name only the SSRC | Done | `RemoteGuestTest.LostSoundPacketsOfTheGuestAreInTheLog` (every tenth sound packet lost: "50 packet(s) lost", "sends its sound as OPUS at 48000 Hz"); the IP camera tests unchanged |
| The guest link as a QR code in the Remote Guest dialog (QR Code beside Copy), for the phone's camera or Fusion Live Camera (2026-12-27, Android part 2) | Implemented | `GuestLinkQrTest.*` (modules, finder patterns, too long a text); needs a scan with a phone in the native app |
| Sound devices of this computer follow the computer's clock (user's logs 2026-12-28, OBSBOT Tiny 2 microphone about 0.01 % slow: mix lag crept 1 ms per 10 s up to about 50 ms, the camera's sound jumped by 30 ms every five minutes, also with the master output off; 2026-12-29, Maono P2 inputs: 3 → 37 ms). A probe before the audio appsink of camera sound and Audio Device inputs (`followComputerClock`) gives the `DriftCompensator` each block's arrival on the monotonic clock; "sound clock" in the log once a minute | Done | `LocalSoundClock.SlowSoundCardIsResampledToTheComputersClock` (a card 0.2 % slow falls 20 ms behind in 10 s without the fix; the rate is the least-squares slope of all blocks' arrivals since 2026-12-30, as single late blocks failed it on the macOS CI runners); user's check on Windows: 10 min with the P2's two inputs, mix 2–4 ms throughout, sound clock -0.009 %, no breaks; the OBSBOT still to run again with it |
| An output device's second error no longer stops the audio engine (user's log 2026-12-29, Maono P2 sound card on Windows: its control software rearranged its devices while the master output played on one; wasapi2sink reported "Failed to write to device" twice, the first was handled as a failed output, the second stopped the whole engine: no mix, no meters, the master output's device choice ignored until a restart). Errors of the master output's and the monitor's branches now never stop the mix | Done | `AudioEngineTest.MasterOutputComesBackAfterItsDeviceFailed` and `MonitorComesBackAfterItsDeviceFailed` post the error twice, as wasapi2sink does (both fail without the fix: engine status Error, no master); user check on Windows 2026-12-29 with the sound card: the same two errors while its software rearranged its devices, the master output back after 1 try (about 2 s), the mix and meters went on |
| Audio inputs come back after drop-outs (user's log 2026-12-29, Maono P2 on Windows: "tries again … 4 of 5" after minutes of sound, then given up for good; while the "Realtek ASIO" driver was the master output, the P2's WASAPI input could not be opened at all). The tries after an error start again once the sound has kept coming for 2 s (before: only a picture reset them); after the quick tries an audio device is tried every 10 s, status Disconnected, instead of Error; every retry timer start names its interval (a 10 s start no longer slows later quick tries) | Done | `AudioDeviceInputTest.SoundCardThatDropsOutAgainAndAgainComesBackEveryTime` (7 drop-outs; fails at the 6th without the fix), `AudioDeviceInputTest.SoundCardTakenByAnotherProgramComesBackOnceFree` (fails without the 10 s tries: stays in error); needs a check with the sound card |
| An output moved to another device while the mix runs gets the mix's latency (user's check 2026-12-29, Windows: the monitor on the laptop's speakers stayed silent after the "Realtek ASIO" driver had been chosen, until a restart; the debug log showed the new sink synced with latency 0, its writes 36 ms behind the device's read position after a clock correction, and digital silence in a WASAPI loopback of the speakers). Before the tee feeds the new branch, its sink gets the latency a query on it would give (the tee's live latency plus the sink's processing deadline and render delay, at least the pipeline's) | Done | `AudioEngineTest.MonitorSwitchedOnWhileTheMixRunsPlaysWithThePipelinesLatency` (blocks reach the sink 11 ms after their running time without the fix, the pipeline's 80 ms with it); needs a check with the speakers |
| Device lists keep their order between scans (user's check 2026-12-29: the monitor menu chose a sound card's playback channel instead of the ASIO driver clicked; the scans list devices in varying order, and the menu, not told of a change, kept the old one). Devices that stay keep their places, new ones come last | Done | `GstInputsTest.PolledDeviceListsStayStable`, `GstInputsTest.RescanListsTheDevicesAgain` (both failed on Windows with the sound card's many devices, pass with the fix) |
| ASIO drivers are listed without loading them (Windows, 2026-12-29). Proven with the user's Maono P2 in use by the dev app: a device listing with only GStreamer's ASIO provider broke the P2's input and headphone output off (AUDCLNT_E_DEVICE_INVALIDATED 0.2 s later), one with only WASAPI did not. GStreamer's `asiodeviceprovider` (loads every driver to list it, again after every USB event) gets rank NONE; `fusionasiodeviceprovider` (`asio_devices.cpp`) lists HKLM\SOFTWARE\ASIO (name, CLSID), its elements are `asiosrc`/`asiosink` with `device-clsid` and channels `0,1`; "Realtek ASIO" is left out (`isHiddenAsioDriver`) | Implemented | `AsioDevices.RealtekAsioIsLeftOut`, `AsioDevices.DeviceListsDoNotLoadTheDrivers` (GStreamer's provider not used, Fusion's is; every ASIO device makes an element for channels 0,1); run while the dev app played the P2: no break. Checked by ear 2026-12-30 with the Maono P2: Fusion wrote the master to its ASIO output in time (GStreamer debug log: no late samples), but nothing was heard on HP Out, nor from a test tone by `gst-launch` alone; while its ASIO driver ran (an ASIO input), the P2's Windows outputs went silent too, and came back when the input was removed; its ASIO input worked. A limit of the P2's driver: use its Windows devices. Needs: a card with a full ASIO driver (e.g. Focusrite Scarlett) checked by ear; a channel choice for ASIO (other pairs) later |
| Every pair of an ASIO driver's channels as an input or output (user request 2026-12-31, Maono P2: OTG Input, Stream Out, other outputs over ASIO; names as the driver gives them, chosen by the user over generic pair numbers). *Add Input › Read ASIO channels* (`ui::AsioChannelsModel`) loads each listed driver once on a thread of its own (COM, single-threaded apartment; `media::readAsioChannels`, refused while Fusion uses the driver: `asioDriverInUse`), keeps the names in `settings.json` (`asio_channels`), and the device lists show one device per pair (`audio::asioChannelPairs`: "In 1"+"In 2" → "In 1/2"); the first pair keeps the driver's name as its id. After a read both lists follow at once (`DeviceMonitor::rescan` lists the monitor's devices itself: the input list had kept the old ones until the next start) | [ ] | `AsioChannelPairs.*` (P2's names, odd channel, unnamed channels), `AppSettingsTest.AsioChannelNamesAreKept`, `AsioDevices.KnownChannelsReachBothDeviceLists` (failed before the rescan fix). Checked with the user's Maono P2 (2026-12-31): names read, the pairs listed; input "OTG Input 1/2" (channels 8,9) heard; master on "HP Out 1/2" (0,1) heard; master on "Stream Out 1/2" (2,3) and "Chat Out 1/2" (4,5) opened without error but not heard, and no ProStudio strip moved: on the P2 these are the Stream and Chat mixes, which applications read (Maono's guide lists them as inputs); Fusion's sound reaches them through the Windows devices "Playback 1/2", "3/4", "5/6". 2027-01-01, build with all open PRs: master on "OTG Out 1/2" (8,9) was heard on a phone on the OTG port as its microphone in a call (the caller heard Fusion), with "Maono ASIO · OTG Input 1/2" and two WASAPI microphones running; every pair switched to and back, clean log. For a caller: monitor (Bus A) to "OTG Out 1/2", the caller's input off Bus A (mix-minus). Other sound cards (Scarlett): not yet checked |
| The monitor and the master output play the mix sooner (2026-12-29, user: a P2 microphone on the monitor "a little late"). Measured with a click sound card: capture → audio hub 1 ms, master mix 12 ms, monitor's sink 82 ms (pipeline latency 80 = silence source 10 + mixer latency 40 + output block 10 + sink deadline 20). Now mixer latency 20 ms (resync threshold 15), output sinks' processing deadline 10 ms (also inside autoaudiosink), silence blocks 5 ms: latency 45 ms, monitor 47 ms. Sound devices open with WASAPI's `low-latency` (DeviceMonitor for inputs and chosen outputs, the sink inside autoaudiosink for the default output) | Implemented | `MonitorLatency.SoundCardToMonitor` (rows per stage in its output; latency ≤ 50 ms, monitor within 15 ms of it with FUSION_PERF=1); the default output (wasapi2sink on Windows' default device, no IAudioClient3) took a 200 ms buffer, the P2's HP Out by name 22 ms: low-latency sinks ask for buffer-time 20 ms (user's check 2026-12-30: the monitor on the default output was "still late", on HP Out not); `AudioEngineTest.*`, `RemoteGuestTest.*`, `IpCameraTest.*`, `PlaylistInputTest.*`, `CameraSoundTest.*`, `AudioDeviceInputTest.*` pass with no "broke" line in their logs; user's check on Windows (2026-12-29, Maono P2 In 1/2 on its HP Out, Stream Out muted): 40/20 ms "better, still a delay"; with low latency "hardly noticeable"; no breaks, mix −1 ms; still to check: a guest over Wi-Fi and an NDI source for breaks |
| An ASIO output plays silence before it stops (2026-12-31, user: "strange sound" in the headphones after Master out and Monitor were switched off; with the Maono P2). Cause, from GStreamer's ASIO code: the driver object keeps running while an ASIO input of the same card uses it, an asiosink that stops leaves its last blocks in the driver's output buffers and nothing clears them; a playing asiosink clears its ring buffer behind the driver. Fusion now drops the sound at an ASIO output sink's pad and lets it play silence for 150 ms before it stops (`silenceAsioSink` in `detachOutputBranch` and `teardown`). A first version paused the sink instead: the dev app hung when the master was switched off (a paused sink holds the queue's thread in preroll, and stopping the queue waited for it) | [x] | User's check on Windows (2026-12-31, P2): with an ASIO input, master on "Maono ASIO" switched off → strange sound; ASIO input removed → silent (driver closed). with the fix (ASIO input running, master on "Maono ASIO", monitor on HP Out): master and monitor switched off and on again several times, silent after each switch-off, no hang |
| An output whose sound device stopped taking sound is taken away without a hang (2027-01-01, Windows dev with the Maono P2: the ASIO input was removed while the master played on "Maono ASIO", then the master was moved to "HP Out 1/2"; no output joined any more and closing hung in step audio mixer until the watchdog). Cause, from the stacks: removing the last ASIO input closes the driver, the asiosink's ring buffer is never read again and holds the master queue's thread in `gst_audio_ring_buffer_commit`; `detachOutputBranch` stopped the queue first, which waits for that thread. It now stops the branch from the sink back to the queue (the sink's stop releases the thread). Test `AudioEngineTest.OutputWhoseDeviceStoppedTakingSoundIsTakenAway` (a fake sink that waits an hour per block; fails without the fix) | [x] | User's check on Windows with the P2 (2027-01-01, dev build of the fix): ASIO input added, master on "Maono ASIO", the input removed, the master moved to "HP Out 1/2": the output opened 0.8 s later, the mix went on, the sound came back (user); closing took 0.5 s. The same steps before the fix: no output joined and closing hung |
| Audio latency Normal / Low / Lowest (2027-01-01, user request after a Focusrite Scarlett 2i2 on Windows: microphone → headphones about 60–65 ms over ASIO; issue #106). `core::AppSettingsData::audioLatency` ("normal" / "low", Settings › Application › Sound), `AudioEngine::setLowLatency` (a change rebuilds the engine), `EngineTiming` in `gst_audio_engine.cpp`: Normal 55 ms (silence 5 + mixer 30 + output block 10 + deadline 10; resync 25, stall 30), Low 35 ms (mixer 20, block 5, deadline 5; resync 15, stall 20), Lowest 15 ms (silence 2.5, mixer 8, block 2.5, deadline 2; resync 6, stall 8), `audio::Latency`; on Lowest an input whose blocks are longer than 5 ms (`EngineTiming::largeBlock`) is played its block's length later (at most 25 ms). `ChannelMix::networkSound` (`application::soundComesOverNetwork`: NDI, IP camera, remote guest) gets a 25 ms allowance on Low and Lowest. Test `AudioEngineTest.LowLatencyPlaysTheMixSoonerAndKeepsTheNetworksAllowance` (15 ms lowest, 35 ms low, 55 ms normal, network channel played 25 ms later, 10 ms blocks played 10 ms later on Lowest); unit tests of the setting and of the network flag | [x] | User's check on Windows (2027-01-01, Focusrite Scarlett 2i2, microphone on "Focusrite USB ASIO · Input 1/2", master on its Output 1/2): Low joined the outputs at 35 ms (Normal 55), "ASIO better"; WASAPI "Speakers (Focusrite)" still clearly late (Windows' mixer and the driver's buffer come on top). Under load (a clean release build of the app, 156 s, Fusion's CPU up to 134 %): no break, no restamp, the microphone's 2501 blocks per 10 s all on time, mix timing at most 3 ms (once 7 ms as the build ended), Program 60 fps. At 20 ms (same setup): outputs joined at 20 ms, "ASIO much better", WASAPI outputs still late; under a clean release build (148 s, CPU up to 139 %) no break, mix timing at most 9 of the 10 ms allowed. Lowest at 15 ms (Maono P2 over ASIO, In 1/2 in 2.7 ms blocks, master on its HP Out): under a clean release build (175 s, CPU up to 152 %) no break, no restamp, mix timing at most 3 ms of the 8 ms allowed; monitor on the laptop's Realtek speakers and headphones (WASAPI) clean at 15 ms, its microphone array too (small blocks, played at once). "Realtek ASIO" (shown for the test only) droned as an output: its first open failed each time and its buffer looped until Fusion opened it again 1 s later; it stays hidden. Final check of the pushed build (3503fcb, 2027-01-01): master on the laptop's Realtek speakers (WASAPI) joined at 15 ms on Lowest; a clip on Program played 20 ms later for its blocks (plus its own 50 ms delay), the Realtek microphone 10–11 ms later (blocks of about 10.7 ms), the P2's microphone over ASIO at once; mix timing at most 3 ms, no break; the user heard it clean. Needs a check on macOS |
| WASAPI exclusive outputs (Windows, 2027-01-01, user request: outputs on Windows' shared sound stayed late on Lowest). `audio::OutputSettings::exclusive` / `MonitorSettings::exclusive`, `core::AppSettingsData::masterOutExclusive` / `monitorExclusive` (`master_output.exclusive`, `audio_monitor.exclusive`), `media::MediaDevice::exclusiveCapable` (device.api wasapi2, outputs only), `GstAudioEngine::makeOutputSink` sets wasapi2sink's `exclusive` for a device chosen by id; a failure of an exclusively opened output opens it shared 0.5 s later (`fallBackToShared`) until its settings change; `watchExclusiveRates` compares an exclusive sink's clock (`provided_clock` internal time) with the system clock every 4 s and opens it shared when it is more than 0.5 % off (`kMaxExclusiveDrift`, `rateDrift`). A device opened shared by the clock check gets a new engine (`reopenShared`; every output stops about 0.3 s, also an ASIO monitor); unticking the box of a device that kept its rate only opens its own output again: reopened shared within the running pipeline, the Realtek speakers stayed rough and quieter, then silent, until the engine was built again (latency changed). Refused devices are remembered: `core::AppSettingsData::exclusiveRefusedDevices` (`exclusive_refused_devices`), `AudioEngine::setExclusiveRefused` / `exclusiveRefused`, `AudioMixer::exclusiveRefusedDevice`; the mixer shows "plays shared"; ticking the box again forgets the device. Test `AudioMixerTest.RemembersDevicesThatRefusedExclusiveMode`. Check 2027-01-01: the Realtek chip was steady 3 min (0.079 %) then −3.07 %, another time −13.76 % after 6 s; each time opened shared and clean after the rebuild (mix 0–4 ms, no breaks); the rebuild holds the UI about 1.6 s (two devices opened on the UI thread, as on a latency change). Fixed in the same PR: `DeviceMonitor::createElement` makes a wasapi2 device's element from the listed device (`addressedById`) instead of asking WASAPI for every endpoint again; opening an output took about 850 ms on the UI thread (the Program view stood still), now 1–3 ms, also for a rebuild (user's check: switching outputs on and off, exclusive on and off). Exclusive applies only to `exclusiveCapable` devices (it was measured on an ASIO output chosen with the box still ticked). The box is unticked when the output is switched off or moved to a device that cannot be exclusive (`AudioMixerModel::keepsExclusive`; user request 2027-01-02: back on the Realtek speakers with the box still ticked the sound was rough until it was unticked and ticked). Mixer panel: an *Exclusive* box next to each output's device where the device can be. Tests `AppSettingsTest.ExclusiveOutputsAreOffByDefaultAndKept`, `AsioDevices.OnlyWindowsOwnOutputsCanBeExclusive`, `ExclusiveOutput.DeviceClockThatDoesNotKeepItsRateIsRefused` | [ ] | Measured silently on the laptop's Realtek speakers (gst-launch, low-latency): shared buffer 1056 frames (22 ms), exclusive 240 frames (5 ms). User's check (2027-01-01, Lowest): faster on both; Maono P2 HP Out exclusive (144 frames, 3 ms) clean, no clock correction; Realtek speakers exclusive rough ("like a speaker driven too hard"): GStreamer corrected its clock by 20 ms 1–2 times a second, after 40 s 24–25 times a second (1956 in 2 min). Needs hardware validation (listening check, fallback when the device is busy) |
| Refreshed look of the whole application (2027-01-02, user request: a flat broadcast mixer with a dB scale, in the colours of a mock-up, for the whole application; then everything in a second mock-up, a precise mixer, and a fixed place for messages so the faders do not move). `Theme.qml`: cooler surfaces, `radiusLarge` 8 px, `onColor`, `solo`, meter colours, `tint()`; `Panel`: title on the panel surface over a thin line; `MonitorView.badge` (PREVIEW / PROGRAM); `InputTile`: red tint on Program, green on Preview, level meter (`peakDb`, from `AudioMixerModel.peakOf` via `InputsPanel.mixer`); `OutputButton.iconName` and tinted on state (STREAM green, REC red; NDI, CAMERA, FULLSCREEN, PTZ with icons); `AudioMixerPanel`: strips in fixed sections (`nameHeight`, `knobsHeight`, `buttonsHeight`) so buses and channels line up, `DbScale` left of the meters, `DbStepper` under each fader (− / + 0.5 dB, typed level), `Fader` moves 0.5 dB per wheel notch (`increase()`/`decrease()`, the model's binding stays), button rows flush with the strip, `MeterPair` (peak hold 1.5 s, clip lamp at 0 dBFS, click to clear), `Theme.monoFont` instead of "Menlo" (14 places) and tabular digits (`font.features` tnum) in the status bar and dB fields, `FlatDialog` (title and buttons over thin lines, 8 px corners), `SettingsGroup` as a card, tinted choice with a bar in the settings page list, Add Input and the Playlist and Slideshow lists, `--screenshot-open` (`Main.openForScreenshot`), on-air strip red frame and tint, master blue bar, solo yellow; outputs in a `GridLayout` (`OutputName`: switch, icon, name) with the loudness card over both rows; an info line of fixed height for the engine's status, "plays shared" and outputs on the same device; Exclusive boxes always in place on Windows; `TransitionPanel`: quick duration buttons 0.5 s / 1 s / 2 s under Duration (lit when in use); small screens: the monitor row leaves the mixer its `comfortableHeight` (strips at least `minStripHeight` 250, else the mixer scrolls), the monitor row's minimum is the transition panel's height without replay, output names shrink (36–104 px) before the loudness card; `--screenshot-size`, checked at 1366×768 and 1366×700 (80 % and 100 %) and 1920×1040. `LoudnessReadout`: values over the bar. Checked with `--screenshot` of a demo project with neutral names (test patterns, outputs off) | [x] | Unit tests and `desktop_smoke_test` pass; no QML warnings in the log. User's check on the laptop (2027-01-02): look approved; dev session clean, Program 60/60 fps, UI 63–82 fps (as before the change) |
| Outputs not 200 ms late after an audio engine rebuild (macOS; 2027-01-02, user's check of Low and Lowest with a Maono P2: the sound came late) | GStreamer's latency calculation includes osxaudiosink's 200 ms ring buffer (a silent gst-launch check: 260.9 ms given, 60.9 ms from the sink's own path); `onDoLatency` (the pipeline's `do-latency`, `#ifdef __APPLE__`) gives the outputs the sound's latency plus their deadline. Test `MonitorLatency.DevicesWithLongBuffersAreNotLateAfterARebuild` (macOS): 235 ms before, 35 ms after. User: Low with no delay; Lowest breaks now and then at the start (Core Audio gives the P2 10 ms blocks, Lowest waits 8 ms), so it stays "ASIO only" | Done |
| Latency test waits for a settled value (2027-01-02: CI on Linux failed twice on #113 with 34 ms on Lowest, code the same as #111's, which passed) | `monitorLatency` in `test_audio_engine.cpp` reads every 50 ms while the inputs keep sending and takes the value once it has stayed for 300 ms; every value read is printed. If CI still reads about 34 ms as the settled value, Linux' audio sink adds its own buffer as osxaudiosink did on macOS, and the engine's own latency calculation (`onDoLatency`) would be needed on Linux too | Done (CI to confirm) |
| Only installed ASIO drivers are listed (Windows, 2027-01-01: after Windows installed a new Realtek driver, "Realtek ASIO" was still named in HKLM\SOFTWARE\ASIO, but its COM class was gone; as the master output it failed at every try, GStreamer: "Failed to find matching device"). `media::asioDriverInstalled` (HKEY_CLASSES_ROOT\CLSID\<clsid>\InprocServer32, as GStreamer's ASIO elements check) leaves such drivers out of the device lists and `listedAsioDrivers`; the log names them | [x] | `AsioDevices.OnlyInstalledDriversCount` (invalid and unregistered CLSIDs are not installed, a registered class is, every listed driver is installed); `AsioDevices.*`, `AudioDeviceInputTest.*` pass |
| Only ASIO drivers whose sound card is plugged in are listed (Windows, 2027-01-02, user request with 0.6.0: the P2 unplugged, a Scarlett 2i2 plugged in, "Maono ASIO" still listed) | `audio::asioDevicePresence` (pure, unit-tested): the driver's brand, the first word of its name, among the devices on a hardware bus by maker and name: Connected, Unplugged or Unknown (no device of the brand ever: listed). `asio_devices.cpp` reads the devices with SetupAPI (present ones and all; enumerators USB, PCI, HDAUDIO, BTHENUM, BTHLE, so Focusrite's ROOT\FOCUSRITEUSBNEW does not count), leaves out Unplugged drivers unless in use, and `refreshAsioDevices` lists the provider's devices again when the set changes; the audio device monitors call it when their WASAPI devices change. Focusrite Thunderbolt ASIO follows the Focusrite devices (listed while a Scarlett is plugged in). An unplugged sound card's driver leaves the list also while in use: a Scarlett unplugged and plugged in again with the master output on its ASIO driver crashed Windows (FocusriteUsbSwRoot.sys, bugcheck 0x50, 2027-01-02). `GstAudioEngine` lets an ASIO output go (opened on the default output, `outputSinkIsAsio`) when its device leaves the list and opens it again when it returns; an audio input stops through its existing `onDeviceRemoved`; a camera whose sound device leaves the list is opened again without it (`onAudioDeviceRemoved`). User's dev check 2027-01-02: Scarlett unplugged and plugged in again with the master output on Focusrite USB ASIO: let go, back on ASIO, no crash | Done (needs hardware validation: P2 plugged in and out; an ASIO input unplugged) |
| Audio keeps its priority while other applications are busy (Windows, 2026-12-30; the user's note: the sound of a guest broke up while builds ran on the same laptop). The streaming threads of the audio engine and of inputs with sound get a raised priority on GStreamer's stream-status "enter" and their previous one back on "leave" (`media::applyAudioThreadPriority`, `applyInputThreadPriority` in the bus sync handlers): time critical for the mix and sound-only inputs, highest for inputs with sound and pictures; process power throttling (execution speed and timer resolution) off at startup (`power::keepFullSpeedInBackground`). First tried with MMCSS ("Pro Audio"/"Playback"): with a full build running, the mix had no break, but a clip input broke up (up to 304 restamps in 10 s) and with MMCSS on input threads the app aborted when a clip's d3d11 decoder made a thread ("Error setting new thread priority" from GLib, which copies the creator's priority) | Implemented | `AudioEngineTest.MixingThreadsHaveAudioPriorityWhileTheMixRuns` (9 threads raised, 0 after stop), `AudioEngineTest.InputWithSoundHasMediaPriorityWhileItRuns` (3), `AudioThreadPriority.ARaisedThreadCanMakeThreads`, `ProcessSpeed.PowerThrottlingIsOffAfterTheRequest`; checked by ear on the user's laptop with a USB sound card (2026-12-30): with a clean build of the app running (2 min, Fusion at 74-77 % CPU), a clip on Program and two microphone inputs of the same device had no break and no restamp (before, with only the mix raised: the clip up to 304 restamps in 10 s, the microphone 2-4); the mix stayed at -2 ms, Program 60 fps; longer sessions not yet |
| A sound card with more than two unpositioned channels can be an audio input (macOS, 2027-01-01; user's check with a Maono P2: adding the P2 as an input failed five times with "streaming stopped, reason not-negotiated"). macOS lists the P2's inputs as four channels with channel-mask 0; audioconvert cannot mix such channels down to stereo without a matrix. The input (and a camera's sound from such a device) now takes channels 1 and 2 as left and right by a mix matrix; the log says so. Needs hardware validation with the P2 on the Mac | Implemented | `AudioDeviceInputTest.FourChannelSoundCardWithoutPositionsGivesItsSound` (a fake four-channel card; it failed the same way before the change) |
| The Metal tests of browser and text inputs fit the macOS CI runner's time (2027-01-01: `browser_metal_tests` ran 114 s before the page sound tests, 119.9 s with them, and timed out at 120 s on `main` after they were merged). Split into `browser_metal_tests` (BrowserInputTest.*) and `text_metal_tests` (TextInputTest.*), each with 120 s; the same tests run | Done | macOS CI job |
| An output switched on beside another device is not late (macOS, 2027-01-01; user's check with a Maono P2: the microphone on the monitor about 200 ms behind the same microphone on the master out, and still behind after the master out was switched off). The first output joined with 55 ms of latency, the second with 255 ms: `latencyForNewBranch` took the pipeline's latency, which includes osxaudiosink's 200 ms ring buffer once a device plays. A joining output now gets its own path's latency (the mix plus its deadline); the log names it ("Output monitor-out joins the mix with 55.0 ms of latency"). The difference heard on 2026-12-30 between the P2 and the MacBook speakers was most likely this too. On Windows the same happened with a smaller gap (WASAPI's 20 ms buffer). Needs hardware validation (P2 on the Mac, and Windows) | Implemented | `MonitorLatency.OutputSwitchedOnBesideAnotherDeviceIsNotLate` (a first output that reports a 200 ms buffer: the monitor beside it played at 261 ms before, at 60 ms now) |
| Web page tests pass on a Windows PC with a graphics card (2027-01-01): 13 of 41 failed locally (Chromium had no graphics context on the offscreen platform). `test_main.cpp` (Windows) runs page tests on the minimal platform with Direct3D when DXGI finds a hardware adapter; CI runners (none) keep offscreen. Found on the way: a presentation on air could not be converted again on Windows (the shown PDF was kept open); documents are read into memory (`document::loadPdf`) | Done | `ctest -R "BrowserInputTest|TextInputTest|PresentationInputTest"`: 40/41 on the RTX 4070 laptop (was 28/41); `PresentationInputTest.ANoticeIsShownAndReloadConvertsAgain` back in Windows CI. `BrowserInputTest.ClicksForwardedFromAnotherWindowReachThePage` failed on Windows on every platform: the test built the release before the press was delivered (an event takes the device point's state when made), so the release lost the press's grab; each event is now made just before it is sent. It passes with the minimal and offscreen platforms and runs in Windows CI again (clicks in the app worked: user's check 2027-01-01, YouTube played) |
| The monitor and the master output play the mix sooner (2026-12-29, user: a P2 microphone on the monitor "a little late"). Measured with a click sound card: capture → audio hub 1 ms, master mix 12 ms, monitor's sink 82 ms (pipeline latency 80 = silence source 10 + mixer latency 40 + output block 10 + sink deadline 20). Now mixer latency 30 ms (resync threshold 25), output sinks' processing deadline 10 ms (also inside autoaudiosink), silence blocks 5 ms: latency 55 ms, monitor about 57 ms (at 20/15 ms: latency 45, monitor 47, but a remote guest over Wi-Fi clicked: its 20 ms Opus blocks often come a block late, up to 54 restamps in 10 s, user heard small clicks, 2026-12-30; at 30/25 ms restamps only where the guest's sound itself had gaps). Sound devices open with WASAPI's `low-latency` (DeviceMonitor for inputs and chosen outputs, the sink inside autoaudiosink for the default output) | Implemented | `MonitorLatency.SoundCardToMonitor` (rows per stage in its output; latency ≤ 60 ms, monitor within 15 ms of it with FUSION_PERF=1); the default output (wasapi2sink on Windows' default device, no IAudioClient3) took a 200 ms buffer, the P2's HP Out by name 22 ms: low-latency sinks ask for buffer-time 20 ms (user's check 2026-12-30: the monitor on the default output was "still late", on HP Out not); `AudioEngineTest.*`, `RemoteGuestTest.*`, `IpCameraTest.*`, `PlaylistInputTest.*`, `CameraSoundTest.*`, `AudioDeviceInputTest.*` pass with no "broke" line in their logs; user's check on Windows (2026-12-29, Maono P2 In 1/2 on its HP Out, Stream Out muted): 40/20 ms "better, still a delay"; with low latency "hardly noticeable"; no breaks, mix −1 ms; still to check: a guest over Wi-Fi and an NDI source for breaks |
| A browser input's page sound continues across uneven arrivals (user's check 2027-01-01, Windows: a YouTube video in a browser input crackled, "broke 11–28 time(s) in 10 s", jumps of 42 ms, two 21 ms blocks of `page_sound.js` at once). The mix plays it 100 ms later and continues blocks up to that late; stall fill after 100 ms. Other inputs unchanged | Implemented (needs a listening check) | `AudioEngineTest.UnevenSoundWithJitterAllowanceContinuesWithoutBreaks` (skipped where its feeder oversleeps past 90 ms between bursts: the macOS runners gave 110 ms jumps) (six 10 ms blocks every 60 ms: an input without the allowance breaks, the page input does not), `SoundJitter.PageSoundOnly` |
| A browser input's page sound bypasses the UI thread (user's check 2027-01-01, Windows: with the 100 ms allowance still "stopped coming" every 5–20 s, more often with Fusion in front, at every minimize/maximize/window switch; the UI thread drew at 143 fps). `PageSoundServer`: minimal WebSocket server (RFC 6455 handshake, masked client frames, ping/close) on 127.0.0.1, random token path, own thread; the page names its frame first so socket and console blocks stay one stream; console fallback where CSP refuses. Meters: no 60 ms animation (it never ended), read every 33 ms | Implemented (needs a listening check with YouTube) | `PageSoundServer.*` (handshake with RFC 6455's example key, frame name, samples, wrong token refused), `BrowserInputTest.PageSoundComesThroughTheLocalSocket`, `BrowserInputTest.PageSoundFallsBackToConsoleMessagesWhenTheSiteRefusesTheSocket` |
| A browser input's page sound is made off the page's main thread (user's check 2027-01-01: with the socket still "stopped coming" every 15–30 s, "still breaks often"). `page_sound.js`: AudioWorklet `fusion-tap` (blob module, Trusted Types policy where enforced) makes 1024-frame blocks on the audio thread → MessagePort → Worker with the WebSocket; fallbacks: worklet via main thread (no Worker), ScriptProcessor (no worklet), console (socket refused; in a Worker a blocked socket neither opens nor closes: 3 s timeout). The way is logged once per input | Implemented (needs a listening check with YouTube) | `BrowserInputTest.PageSoundComesThroughTheLocalSocket` ("worklet and worker"), `...FallsBackToConsoleMessagesWhenTheSiteRefusesTheSocket` ("socket refused"), `PageSoundWithoutWorkletComesFromTheMainThread` (CSP without blob: → script processor) |
| The page sound's worklet loads on sites with strict policies (user's check 2027-01-01: YouTube refused the blob worklet, AbortError, "script processor on the main thread"; its three CSPs include a host allowlist for scripts). `PageSoundSchemeHandler` serves `page_sound_tap.js` at `fusion-sound://page/tap.js` (scheme: Secure, ContentSecurityPolicyIgnored, CorsEnabled, FetchApiAllowed; Host syntax; installed on each view's profile); blob stays the fallback. Local file pages may not load other schemes (localContentCanAccessRemoteUrls off, unchanged); tests switch it on with `FUSION_TEST_LOCAL_PAGES_REMOTE` | Implemented (needs a listening check with YouTube) | `BrowserInputTest.PageSoundUnderAStrictPolicyIsMadeByTheWorklet` (YouTube-like policies: host allowlist, nonce + 'strict-dynamic', Trusted Types) |
| Windows: a page's sound that passes the page's main thread gets 250 ms (user's check 2027-01-01, release build: with the worklet relayed by YouTube's main thread, worker refused, one 137 ms gap about once a minute, confirmed in a recording; Mac: none heard, so it keeps 100 ms). `WebPageRenderer` emits `PageRenderer::soundJitterChanged(250)` (Windows only) for every way but "worklet and worker"; `GstInputSource` tags the blocks (`media::withSoundJitter`); `GstAudioEngine` allows the larger of the tag and the mix state's jitter | Implemented (needs a listening check on Windows with YouTube) | `SampleHub.SoundJitterTravelsWithTheBlock`, `AudioEngineTest.SoundCarryingALargerJitterAllowanceGetsIt` (16 blocks every 160 ms: the untagged page breaks, the tagged one does not), `BrowserInputTest.PageSoundWithoutWorkletComesFromTheMainThread` (Windows: "played 250 ms later"), `PageSoundComesThroughTheLocalSocket` (keeps 100 ms) |
| The real timing of an input's sound is in the log (user, 2027-01-01: "this must be logged, so the real delay is known, not the one set by hand"; two gaps of 43 and 70 ms in a recording came while the browser input's delay was changed, which was not logged). `AudioMixer` logs every change of a channel's delay with its old value; `GstAudioEngine` logs the total it plays a channel later, with delay and jitter allowance, at its first block and at every change | Done | `AudioMixerTest.DelayChangesAreLogged`, `AudioEngineTest.SoundCarryingALargerJitterAllowanceGetsIt` (one line: 250 ms, delay 0, allowance 250) |
| A browser input's page sound starts with its first picture, and on Windows the main-thread allowance is 400 ms (user's check 2027-01-02, 0.6.0 release with YouTube: sound about 1 s before the picture; breaks at the start and once after 5 min, jumps 255–270 ms, just over 250 ms). `WebPageRenderer::deliverSound` drops blocks until `onFirstPicture` (or 30 s without a picture); `kMainThreadSoundJitterMs` 250 → 400 | Implemented (user's check 2027-01-02, release build with YouTube, a few minutes: sound after the picture; breaks only in the first 10 s, none afterwards, also while a sound card was plugged in and out; a longer listening check is pending) | `BrowserInputTest.PageSoundWithoutWorkletComesFromTheMainThread` (Windows: "played 400 ms later"), the page sound tests (sound after the first picture) |

## M7n: Remote guest, part 1: local network (2026-12-25): Implemented (needs a check with a phone or a second computer)

Asked by the user (2026-12-25, "lanjut kerjakan remote guest bertahap"). Parts agreed: 1.
local network (this part); 2. the guest page chooses camera and microphone, and the guest
sees and hears Program (mix-minus); 3. guests over the internet (needs a TURN/relay
server: hosting and cost to decide first). Decisions: GStreamer's `webrtcbin` (ICE by
libnice: `libnice-gstreamer` on macOS, installed with the user's consent); the app's own
small HTTPS server (Qt `QSslServer`) serves the guest page and takes its offer by POST,
without WebSocket (non-trickle: both sides send all their candidates at once); browsers
open the camera only on secure pages, so the server has a self-signed certificate made
with OpenSSL (kept in the app's data folder, readable only by the user, made again before
it expires); the guest confirms it once. One guest per input; the link's secret part is the
input's `guest_token` (16 random bytes); the server listens only while a remote guest input
runs. The guest's name is not logged.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Guest page served at the input's link only; unknown links, bad requests refused | Done | `RemoteGuestTest.WaitingInputServesItsPageOnlyAtItsLink`, `HttpRequestTest.*` |
| Certificate made once and kept (readable only by the user); used again when it cannot be made | Done | `RemoteGuestTest.CertificateIsKeptForTheNextStart` |
| A guest's picture and sound reach the input (video and audio hubs), Running with the guest's name | Done | `RemoteGuestTest.GuestCallBringsPictureAndSoundUntilTheHostDisconnects` (GStreamer guest, VP8 and Opus) |
| A real browser joins from the guest page (camera and microphone, its own offer) and leaves | Done | `RemoteGuestTest.BrowserGuestJoinsAndLeavesFromTheGuestPage` (Chromium of Qt WebEngine with its test devices) |
| Disconnect by the host; the guest's page learns it; the input waits again | Done | `RemoteGuestTest.GuestCallBringsPictureAndSoundUntilTheHostDisconnects` |
| A guest who leaves can join again; joining again during the call takes its place | Done | `RemoteGuestTest.GuestWhoLeavesCanJoinAgain` |
| Lost packets (Wi-Fi) are asked for again (NACK); after a loss no damaged picture, a keyframe is asked for at once | Done | `RemoteGuestTest.LostPacketsAreAskedForAgainAndBringANewKeyframe` (fixed 2026-12-26: on Windows a phone's picture showed damaged blocks until the next keyframe; after the fix the user saw a clean picture with the phone, decoder `nvvp8dec`) |
| A lost connection ends the call after 10 s unless it comes back | Implemented | Needs a check with a phone (Wi-Fi off and on) |
| Add Input › Network › Remote Guest, the dialog with the links and Copy, tile menu (Guest Link…, Disconnect Guest) | Done | User's check on Windows 2026-12-26: link, join, fade to Program, Disconnect Guest, join again |
| Phone (Safari, Chrome) and second computer on the same network | Partly checked | User's phone on Windows 2026-12-26: works; picture 30 fps after the first seconds; the sound breaks up in the first 10 s of a call (open) |
| Windows and Linux | Implemented | Builds on CI (OpenSSL and GStreamer WebRTC optional: without them the input says why) |

## A1: Android camera, part 1 (2026-12-27): Implemented (needs a check with a phone)

Asked by the user (2026-12-27: a phone's camera shown in Fusion; NDI first asked, WebRTC
chosen after the recommendation: full NDI needs 100–150 Mbps over Wi-Fi, NDI|HX probably
needs a paid SDK, and bundling the NDI SDK in a GPL app needs an exception). Name *Fusion
Live Camera*, application id `io.github.fusionlivestudio.camera` (user's choice). The app
joins a remote guest input exactly as the guest page does (`apps/desktop/src/guest`): no
desktop change. Kotlin, Jetpack Compose, `stream-webrtc-android` (libwebrtc), OkHttp. The
desktop's guest server always listens on every address, so a call between the app and the
desktop was not run by Claude (guest ports are never opened on the user's network from
Claude's runs): the user checks it with a phone.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Guest link read from typed or shared text (https only, `/guest/<22-character token>`, IPv6 in brackets); token never logged in full | Done | `GuestLinkTest.*` |
| Host's answer and status read as the desktop writes them; its error messages shown | Done | `GuestApiTest.*` |
| Host certificate trusted on first use, pinned per host and port; an unknown or changed one stops the call until the user accepts it (fingerprint shown) | Done (first use) | `GuestApiTest.FingerprintIsSha256InHexPairs`; phone check 2026-12-27: trusted once, later joins without asking; a changed certificate not tried yet |
| Camera (back first) and microphone to the host: one bundle, sendrecv, VP8 and Opus first, offer after ICE gathering (at most 3 s), picture size and bit rate from the answer | Done, one case open | Phone check 2026-12-27 (Android 16, over the user's Wi-Fi): 1280×720 at 30 fps after the bandwidth estimate rose (640×360 → 960×540 → 1280×720 in about 20 s), the desktop showed 28–30 fps. VP8 is encoded in software (libvpx) on that phone. Once, after leaving and joining again, the desktop showed no picture for 76 s while the phone sent (not repeated in a second try; the desktop now asks for a keyframe and logs the first picture's timing, #68). The desktop logged the phone's sound breaking 5–6 times in 10 s at the start of a call, then 2 |
| Program and mix-minus from the host; ON AIR from the status every second; replaced link and ended call explained; leave tells the host | Done (picture, ON AIR, leave) | Phone check 2026-12-27: Program 640×360 at 30 fps with 0 packets lost; ON AIR while on Program (user, log); leave and join again logged on both sides. Hearing the show without echo not confirmed yet |
| Front/back camera, microphone mute, show sound mute; screen stays on; landscape; the show's sound on the loudspeaker or headphones | Done (camera switch, microphone mute) | Phone check 2026-12-27: front and back camera switched in about 0.2 s during the call; microphone muted and unmuted. The front camera fell to 15 fps in a dim room (capture range 5–30 fps) |
| CI: build, unit tests, lint (warnings as errors) | Done | `.github/workflows/android.yml`; local run on the Mac |
| Statistics in the log every 5 s (frames encoded and sent, size, encoder, keyframes, PLI and NACK from the host, Program decoded, sound packets) and the call's events (call number, on air, camera switch, end) | Done | `adb logcat FusionCall:V`; used in the phone check |

## A1: Android camera, part 2: QR code of the guest link (2026-12-27): Done (checked with a phone)

Asked by the user (2026-12-27, "lanjut kerjakan Android part berikutnya"). The desktop shows
the guest link as a QR code (branch `feature/guest-link-qr`, Project Nayuki's qrcodegen,
MIT); the app scans it with CameraX and ZXing (Apache-2.0; not ML Kit, which is
proprietary). A fixed 30 fps camera range and H.264 were looked at and not done in this
part: WebRTC's Camera2 capturer chooses the frame rate range itself (a low minimum, so the
picture stays bright in dim light; a fixed 30 needs a capturer of the app's own), and the
desktop takes only VP8 from guests (H.264 needs a desktop change first).

| Acceptance criterion | Status | Verified by |
|---|---|---|
| The QR code of a guest link is read from a camera picture (rows wider than the picture); a picture without one, or too small a buffer, gives nothing | Done | `QrDecoderTest.*` |
| Scan QR code on the first screen: the back camera, the first guest link found fills in the link; other QR codes are passed by; Cancel and Back return; the camera permission is asked for when scanning | Done (scan and join) | Phone check 2026-12-27 (Android 16 phone, desktop's QR Code of #69 on the Mac's screen): the code was read within about 2 s, the link filled in, Join; twice, both calls fine (first picture of the guest 1–3 ms after its first packets, no keyframe requests; Program 640×360 with nothing lost; ON AIR). The phone's camera gave 18–28 fps in the evening light (range chosen by WebRTC, see above) |

### Android A1, part 3: mutes per call, portrait (2026-12-27)

Asked by the user after the phone tests ("tambahkan mode portrait"; a mute of the last call
was still on after joining again, for the microphone and the show). Portrait as an upright
9:16 picture, chosen by the user.

| Acceptance criterion | Status | Verified by |
|---|---|---|
| Every call starts with the microphone and the show's sound on; the log says when either is muted or on | Done | Phone (Android 16, 2026-12-27): muted, left and joined again; the next call sent about 57 sound packets a second from its start, the buttons back to "Mute microphone" and "Mute the show" |
| The app turns with the phone: upright, the host gets an upright picture (Program with bars at the sides), sideways 16:9; the phone turns the picture itself (the offer leaves out the video orientation extension) | Done | `SdpTest.*`; phone (2026-12-27): 360x640 and 640x360 as the phone turned, up to 1080x1920 at 16–20 fps upright; the host showed it upright |

## Deferred M7 parts (2026-12-12)

Decided with the user after M7f ("Tunda dan catat dulu ketiganya, nanti akan
dikembangkan di Windows saja terlebih dahulu"). The user's development Mac has no code
signing identity and only the Command Line Tools (no Xcode).

| Part | Specification | Notes for the Windows work |
|---|---|---|
| Virtual camera | 4.14: Program output, configurable resolution and FPS, start/stop, device status; native platform integration | Built for Windows 11 on 2026-12-26 (see "M7o: Virtual camera"). Notes from 2026-12-12: Windows 11: Media Foundation virtual camera (`MFCreateVirtualCamera`) with a media source COM component; Windows 10: DirectShow source filter. macOS needs a CoreMediaIO Camera Extension signed with an Apple Developer account (paid) and Xcode; legacy DAL plug-ins no longer load. Linux: v4l2loopback + `v4l2sink`. A stop-gap on any platform: the NDI output with NDI Tools' virtual input |
| Remote guest | 4.12: remote video and audio, guest preview, mute, disconnect, guest on Program; WebRTC | Part 1 (local network) built on 2026-12-25 and part 2 (return feed, ON AIR, device choice) on 2026-12-26 on the Mac (see "M7n: Remote guest"); internet needs a TURN/relay server (decide hosting and cost first) |
| MIDI controller | Integration list, `midi_mappings` table | Built on 2026-12-25 (see "M7m: MIDI controller"): system APIs instead of a library (CoreMIDI, winmm), mappings in the application settings |

## Open items carried forward

- Hardware validation: USB webcam, USB HDMI capture card, unplug/replug, external
  microphone and audio interface.
- CI: run the macOS job manually (Actions → CI → Run workflow) before releases.
- Measure UI responsiveness and CPU use with several 1080p inputs (performance tests),
  including the CPU compositor for Program (decision D7).
- Move project file I/O off the UI thread once projects contain scenes and inputs.
- JSON configuration import in the UI.
- Windows and Linux builds (Qt ≥ 6.5 required).
- LGPL FFmpeg build and codec licensing review before any distribution.
- Flaky test: `OutputSinkTest.StreamsOverSrtToLocalListener` sometimes receives no
  frames on macOS (about 1 run in 5–8) while the sink reports running; cause not found
  yet. Passes on Linux.
- Audio: noise suppression and echo cancellation need a DSP library (decision D13).
- NDI: validate with NDI Tools installed (loopback test, a real NDI camera or OBS/vMix
  sender, NDI output seen in NDI Studio Monitor); macOS local-network permission prompt.
- Shutdown hang in "Finishing output replay buffer" (2026-12-11, twice in the native
  app): fixed 2026-12-13 (end-of-stream to each source without waiting); the shutdown
  watchdog stays as a safety net.
- Lag after a few minutes (scene with two clips, fullscreen output): read the `Health:`
  lines of the next occurrence.
- Flaky test: `SceneSourceTest.AddingLayerRebuildsAndRestarts` failed once in a full
  parallel run in Docker (Ubuntu 24.04, 2026-12-11); it passed 5 of 5 runs alone.
