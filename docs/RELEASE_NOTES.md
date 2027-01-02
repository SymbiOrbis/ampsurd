This is a public beta. Please test it and report problems via GitHub Issues.

Windows warning: this beta is NOT code-signed yet (signing through the
SignPath Foundation is in progress). Windows 11 Smart App Control blocks
unsigned software and offers no per-app exception, so the installer only
runs with Smart App Control turned off. On some Windows versions it cannot
be turned back on without reinstalling Windows. If that matters to you,
wait for the signed release.
SmartScreen may also show "Windows protected your PC": More info, Run anyway.

Feedback: please share your experience in [GitHub Discussions](https://github.com/SymbiOrbis/ampsurd/discussions/1)
("AMPSURD beta feedback") or report bugs as [Issues](https://github.com/SymbiOrbis/ampsurd/issues).
If you like AMPSURD, a star on GitHub helps a lot: it's how a small
open-source project qualifies for free code signing, so Windows stops
blocking it.

macOS: AMPSURD-macOS.pkg (macOS 10.15 Catalina or newer, Apple Silicon and Intel) is signed and
notarized (Developer ID: Radovan Glovna): double-click it and install. The first start of the app asks for
access to the audio input: allow it, or AMPSURD hears no guitar (the camera is asked for only when you use
VIDEO in the player).

## Next version (not released yet)

- Player: REPEAT (like REAPER's toggle repeat). Drag on the time ruler above the tracks over a part: it plays over
  and over while PLAY runs (the REPEAT button switches it off / on, a right-click on the ruler clears it). A plain
  click on the ruler still moves the playhead. Recording is never repeated.
- REC SESSION: REC now records and overdubs audio as usual while a session runs (takes, punch-ins, silence over a
  part) - the session films all of it. Video takes still wait until STOP SESSION.

## AMPSURD 0.9.52 (beta)

- Player: REC SESSION (next to EDIT VIDEO). Records the chosen SCREEN (and / or the camera, with the screen box /
  SWAP as set) with everything AMPSURD plays - live playing, PLAY, jumps, REAMP on / off, every tone change - until
  you press STOP SESSION. Your tracks stay as they are. Saved as "AMPSURD session <date>.mp4" in Recordings.
  Choose the screen in the camera window (VIDEO).

## AMPSURD 0.9.51 (beta)

- Player: REC over a part while REAMP is on records what you play now (e.g. silence over a noisy part) - REAMP
  goes off for that track. Before, REC recorded the reamped DI, so the old part came back. PRINT still records
  the reamped sound.

## AMPSURD 0.9.50 (beta)

- Every take keeps its DI: the dry guitar as it came in is recorded with it, in exactly the same place (mono, full
  resolution, about 11 MB per minute). With TWO PLAYERS, player 2's too. SAVE AS -> DI ONLY (DRY GUITAR) saves it
  as a file, from the song's start - for reamping in a DAW, for a collaborator or for MATCH TONE.
- REAMP (on each player track): playback sends the track's DI into AMPSURD instead of your live guitar - change
  amps, EQ, IRs and effects and hear the take with the new sound right away. The take itself is silent meanwhile.
- PRINT: plays the whole track's DI through the current sound once and makes that the take; the old take stays under
  it (Ctrl+Z / Cmd+Z). STOP cancels. REC records your live playing (REAMP goes off for that track).
- Takes recorded before 0.9.50 have no DI: REAMP and PRINT work for new takes.
- The recorder opens in its own window (RECORDER): bigger, and the main window keeps the amps and GLOBAL in view.
  DOCK puts it back into the centre (remembered).
- Player: the waveforms show both sides - a take panned to the right no longer looks thin.
- Saving a video is faster when the song is long: only the part of the song the video needs is mixed (a 2 s take
  in a long song took 28 s, the sound mixed for the whole song first).
- The log tells a paused computer apart: when all amps are held up by the same time at once (on several cores),
  it says "the computer paused AMPSURD" (a driver, power saving or another program) and how to find the driver -
  before, such dropouts were "a sudden spike: its own work, or a driver".

## AMPSURD 0.9.49 (beta)

- MATCH TONE (top bar): load a recorded guitar sound (the reference), and AMPSURD finds the closest capture among the
  captures on your computer, with its INPUT, an AMPSURD IR and an IR EQ. Most exact with the DI of the same
  recording (e.g. a collaborator's DI + final sound, or a multitrack with a DI track); it also works with your own
  playing of the part, or with only the reference. LISTEN switches between the reference and the result on the same
  notes; APPLY loads it into a slot (Ctrl+Z undoes it); SAVE AS TONE keeps it. Details: docs/MATCH_TONE.md.
- MY GUITARS (in MATCH TONE): record your guitar once (about 1 1/2 minutes, AMPSURD shows what to play). MATCH TONE
  then fits a found sound to your guitar, or uses it when there is no DI.
- Player less dense: one row under the tracks instead of two. The metronome's settings (tempo, TAP, time signature,
  sound, volume, count-in) and OFFSET open from the button next to CLICK; SAVE AS (with format, sample rate and
  content), BOUNCE and PROJECTS are in the FILE menu; the REC hint is behind "?". The tracks got the room.
- Save tone from the slot: a disk icon next to GATE on every loaded amp.
- From the HiMMP study (Heaviness in Metal Music Production, University of Huddersfield), all off by default and kept
  in presets - GLOBAL -> LOW END:
  - TIGHT LOW: palm mutes stop booming, open chords stay full - the lows (below FREQ, 100 - 250 Hz) are turned down
    by at most AMOUNT (0 - 6 dB, default 3) when they get loud; SENS sets how easily. With a reduction meter. Two
    players: each has their own.
  - LOW MONO: everything below MONO BELOW (80 - 200 Hz, default 120) in mono and centred, the width stays above it -
    useful when amps are panned L / R.
- MONO (master row, next to the output): hear the mix in mono to check it. Red while on. In the app only what you
  hear (not in recordings or saved files); in a DAW the plugin's output. Not saved.
- Reverb: a LOW CUT (50 - 500 Hz, default 150 Hz) so the reverb does not muddy the low mids - presets made before
  0.9.49 also get 150 Hz. The default decay is now 1.5 s (was 2.2 s; HALL also 1.5 s).
- Global EQ preset "Metal Mix (low cut 70 Hz)": a low cut at 70 Hz, everything else flat.

## AMPSURD 0.9.48 (beta)

- Video player (camera window, EDIT, CLIPS): a jump to a later point goes straight to the picture there - the picture
  no longer rushes forward and then freezes while the sound plays on.
- Long video takes stay in sync: the camera and screen run on the computer's clock, the sound on the audio
  interface's. AMPSURD now measures the small difference while recording and corrects the picture times when playing
  and saving (before, a take of an hour could drift by a few tenths of a second).
- A full or too slow disk no longer breaks a take silently: before VIDEO starts, AMPSURD checks the free space (too
  little: it does not start; little: it says about how many minutes fit). If the camera or the screen picture cannot
  be written, a message says so at once (the sound goes on recording). If the disk could not keep up with the sound,
  the missing moment is filled with silence so the rest stays in time, and a message says how much.
- Saving a video (Mac) no longer waits forever when the disk is full: it stops with a message and keeps the recorded
  files, so it can be saved again after freeing space.
- Screen in the video: when the screen is made smaller by an uneven step (for example a 4K screen), thin lines and
  letters are averaged properly and no longer flicker.

## AMPSURD 0.9.47 (beta)

- Videos with the screen: the screen is no longer slightly squashed, and thin lines and letters are no longer partly
  lost. It is recorded in its own shape (a 1080p screen 1:1), and with SWAP it is drawn 1:1 into the saved video.

## AMPSURD 0.9.46 (beta)

- The amp slot's EDIT or IR button is red while that part is open (like CLOSE), instead of white.

## AMPSURD 0.9.45 (beta)

- DRUMS: real recorded drums instead of the synthesised ones - the "Big Rusty" one-shots (CC0 public domain,
  stereo): kick, snare, hi-hat, open hat, two toms, crash, ride bell. Resampled to 44.1 / 48 / 96 kHz as needed;
  the patterns, grooves and saved files stay the same.
- DRUMS: a level knob for every drum (next to its name in the drum editor, -30 ... +6 dB, double-click = 0 dB), saved
  with the song; VOL still sets all drums together.
- Every EQ (amp EQ, IR EQ, Global EQ) has a VOLUME fader on the right: it raises or lowers the whole curve (-12 ... +12
  dB, after AUTO LEVEL). It is part of EQ presets, COPY / PASTE, tones and presets; FLAT resets it; EXPORT IR includes it.
- IR ATTACK: the knob now turns the other way - fully right = the full attack (0 ms, the IR as it is, the default),
  turned left = softer (up to 5 ms).

## AMPSURD 0.9.44 (beta)

- Tempo and meter changes within a song: TEMPO on the CLICK lane (or a click on the CLICK lane at a bar) adds a change
  from that bar on (BPM + 2/4 ... 12/8, EVEN). The click, the drums, the CLICK / DRUMS lanes and saved files follow
  them; bar 1 is the metronome row. Undo with Ctrl+Z; saved with the project.
- IMPORT MIDI (TEMPO menu): takes the tempo and time signatures of a MIDI file - a click track or a song exported from
  your DAW (the notes are ignored). Tempo events inside a bar are moved to the nearest bar start.
- Drum editor: drag the right edge of a SONG box to give that one bar more or fewer beats (2-8 in 4/4), e.g. a single
  5/4 bar; the bars after it keep their meter. The box shows its beat count; Ctrl+Z takes it back.
- IR ATTACK knob in the IR editor (per amp): softens the pick attack of the cabinet without changing its EQ - the
  highs arrive up to 5 ms later than the lows (phase only). 0 = the IR as it is. Saved in presets and tones.
- EXPORT IR in the IR editor: saves the amp's IR as you hear it - ATTACK included - as a 24-bit WAV into
  Documents / AMPSURD / IRs. When the IR EQ is on, it is part of the file too ("+ EQ" in the name). SAVE IR on the
  AMPSURD IRs map includes the ATTACK and the IR EQ too.
- Player: more room for the tracks - the title row is merged into the transport row (time and state next to the
  buttons, CLOSE at its right), the hints moved to the status place under the timeline.
- Player: an X on the DRUMS lane deletes the whole drum track (patterns and song) after asking; tempo changes stay;
  Ctrl+Z brings it back.
- Drum editor: SONG is its own framed panel with bigger explanations and bigger, numbered bar boxes.

## AMPSURD 0.9.43 (beta)

- Windows camera: AMPSURD used the camera's own current setting first (since 0.9.38) - a webcam left at 640x480 was
  recorded at 640x480 although it can do 1280x720. Now AMPSURD's best size (up to 1280x720, 24+ fps) is tried first
  when it is larger; the camera's own setting comes right after it (phone / virtual cameras that send an empty picture
  at the larger size still work). A SIZE chosen in the camera window still wins.
- Player: a DRUMS track (above BACKING) - build a drum rhythm yourself. EDIT DRUMS (or a click on the track) opens
  the drum editor: up to 8 patterns (A-H) of 1-4 bars, a step grid with KICK, SNARE, HI-HAT, OPEN HAT, two TOMs,
  CRASH and RIDE (16 steps a bar in 4/4). Click a step = NORMAL, again = ACCENT, again = off; right-click = SOFT; drag
  to paint. 12 factory GROOVES to start from (rock, half-time, metal double kick, gallop, blast beat, punk, shuffle,
  funk...), SWING (16ths or 8ths), VOL. SONG: a box per bar says which pattern plays there (+ 4 BARS, FILL TO SONG
  END). Tempo and beats per bar come from the metronome row. The sounds are made by AMPSURD itself.
- The drums play with the song (also while recording) but are never recorded into your guitar track. IN SAVED FILES
  (on by default): SAVE AS and saved videos contain them. BOUNCE never takes them (they stay their own track). Every
  drum edit can be undone (Ctrl+Z), and the drums are part of the project (PROJECTS).

## AMPSURD 0.9.42 (beta)

- Windows: saving into a deep folder works again. Export pack (and saving a preset, a tone, an EQ preset or a built
  AMPSURD amp) failed with "Could not write ..." when the path was about 247 characters or longer - the temporary
  file AMPSURD wrote first got a longer name than Windows' classic 259-character limit. Now any length works (also
  far beyond 260 characters).
- When saving fails, the message says why - the folder does not exist, the path or a name is too long, the file is
  open in another program, it is read-only, there is no permission (incl. Windows' Controlled folder access / macOS
  privacy settings) or the drive is full - and what to do.
- Video window, SCREEN BOX: the box now sits on the camera picture itself. Resizing or maximising the window no longer
  makes it bigger or smaller against the picture, and it can no longer be dragged over the black bars beside the
  picture (the saved video has no bars, so a box there was moved and looked different). What you see is what is saved.
- New BOX: S / M / L next to SWAP: the box at a quarter, a third or half of the camera picture's width (dragging its
  corner still sets any size). Any time, also while recording.
- EDIT tab: the picture now shows the screen box (and SWAP) where the saved video will have it, so you can check it
  before SAVE MP4. A box moved or resized after a take applies to the whole take - SAVE MP4 again to get it.
- Player: a new CLICK track above BACKING shows the metronome's bars and beats. Its button decides whether the click
  is part of what you save: NOT IN FILES (default - heard, never saved) or IN SAVED FILES (SAVE AS audio and saved
  videos contain the click while the metronome is on, exactly on the beat). BOUNCE never takes the click - it stays
  its own track. The choice is remembered on this computer.

## AMPSURD 0.9.41 (beta)

- Video window, new CLIPS tab (like Clipchamp): put your saved videos (or any video file) on a timeline with a
  PICTURE lane and a SOUND lane. S splits at the playhead, drag clips to move them (picture and sound together, or
  on their own after UNLINK / with Alt), drag a clip's edge to shorten it, Delete removes it, FADE IN / FADE OUT in
  0.5 s steps (a fade over another clip blends into it). PLAY / Space plays the timeline, UNDO / REDO work, SAVE MP4
  makes a new video in Documents / AMPSURD / Recordings. The timeline is saved with the project (PROJECTS).
- Saved videos are easy to edit in other programs (Resolve, Clipchamp): a keyframe at least every 2 seconds (before:
  one keyframe for the whole video, so editors froze on longer takes), and High profile H.264 where the encoder
  takes it (smaller files at the same quality). Applies to videos saved from now on.
- A camera that stops during a video take (unplugged, or switched off by its own power saving) no longer cuts the
  saved video: the video lasts as long as the recorded sound, and where the camera has no picture it shows the screen
  recording full size (or black). The camera window says CAMERA LOST at once (it stays until the camera is back or
  the take ends); AMPSURD looks for the camera every 3 s and records with it again when it is back. Saving says
  where the camera picture ends.
- Older takes: open their saved MP4 in CLIPS (ADD VIDEO lists your saved videos) - it has the picture, the screen
  box and the sound.

## AMPSURD 0.9.40 (beta)

- Video: AMPSURD now plays videos with its own player instead of the system's video player. A second screen on a
  docking station went dark when a video started playing (0.9.39 only moved this from STOP to PLAY); the system
  player is not used any more.
- Video: after switching cameras during a take, PLAY (camera window and EDIT) plays the whole take from where you
  put it - before it played only the first camera's seconds and jumped back to the start.
- Video: saved videos play with their sound in the camera window (the sound comes through AMPSURD).
- Player: PROJECTS. Every recording is kept as a project by itself (backing track, tracks, levels, video take, cuts,
  camera switches, other pictures) in Documents / AMPSURD / Recordings / Projects. PROJECTS (next to BOUNCE) opens
  any of them again - also after AMPSURD was closed - or starts a NEW PROJECT. Ctrl+Z goes back.

## AMPSURD 0.9.39 (beta)

- Camera window: the video player is no longer opened the moment a video take stops (only when you press PLAY).
  A second screen on a docking station could go dark at STOP and stay dark until unplugged; this is the most
  likely cause. Not confirmed yet - please report if it still happens.

## AMPSURD 0.9.38 (beta)

- Cameras work more reliably, especially phone and virtual cameras (DroidCam, OBS Virtual Camera, Camo ...):
  - Windows: AMPSURD first tries the camera's own setting (what most apps use), then other sizes.
  - Windows and Mac: a camera that sends only a plain picture (all green or all black - no video in it) is detected.
    On Windows the next size is tried; if nothing helps, the camera window says what to check (lens cover, the phone
    app's size, another app using the camera).
  - New SIZE menu next to the camera: AUTO, or a fixed size (Windows) / SMALLER (Mac). It is remembered per camera and
    can be chosen even when a camera did not start.
  - Clearer messages in the camera window when a camera gives no picture.
- Not tested with real cameras yet.

## AMPSURD 0.9.37 (beta)

- Fixed (Windows): phone cameras such as DroidCam showed only a green picture. They send empty pictures at the sizes
  their phone app is not set to; AMPSURD now notices that and tries the next size by itself (it says so in the log). If every
  size is empty, it tells you to set the size in the phone app.

## AMPSURD 0.9.36 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.
Every earlier version stays downloadable on the Releases page: to go back, install the older version over this one.

New:
- **Video editor:** the camera window has two tabs, RECORD and EDIT. EDIT is a video editor where everything is a
  button: the picture at the playhead (as the saved video will show it), a timeline with pictures, cuts and other
  pictures; |< / -5 s / < FRAME / PLAY / FRAME > / +5 s / >|; MARK START / MARK END (or drag across the timeline);
  CUT, BLACK, RE-FILM, RE-FILM + SOUND, SHOW (CAMERA 2, a re-filmed part, a phone video), ADD VIDEO; click a cut or
  a picture to select it, then move its start / end by one picture, change it, PREVIEW the join or REMOVE it;
  UNDO / REDO and SAVE MP4 right there; a line under it says what to do next.
- **EDIT VIDEO** button in the player: opens the editor at the playhead.
- Corrections (punch-ins) have a small X button to remove them (UNDO brings them back) - no right-click needed.

Not tested with real cameras / videos yet (Windows and macOS builds pass their tests).

## AMPSURD 0.9.35 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.
Every earlier version stays downloadable on the Releases page: to go back, install the older version over this one.

New in 0.9.35 - basic video editing in the player (please test - not tried with real cameras yet):

- A VIDEO lane under the tracks when the take has a video, with small pictures of the video. Drag across it to
  choose a part, then:
  - cut it out - picture and sound (the video gets shorter) or the picture only (black, the sound goes on);
  - RE-FILM it (video punch-in): the take plays from 3 s before the part and the camera films it again - picture
    only, or picture + sound (the armed tracks are punched in there too);
  - show another picture there: CAMERA 2, a RE-FILM, or a video from a phone.
- CAMERA 2 in the camera window: a second camera that films with the first one during a video take. Afterwards
  choose on the VIDEO lane where its picture is shown.
- Add a video (phone, another camera): right-click the VIDEO lane. It is lined up with the take by its sound.
  If it is a little off, right-click it on the lane to move it by 1/30 s.
- Right-click a cut or another picture on the lane to change or remove it. Ctrl+Z undoes every step; nothing is
  deleted from your files. PLAY shows the edits (also in the camera window); SAVE AS... with MP4 VIDEO saves the
  video with them, and after a RE-FILM the video is saved again automatically.
- Camera window: IN SCREEN REC switch (off by default). On = the camera window is seen in screen recordings
  (AMPSURD's SCREEN, and on Windows also OBS and other recorders).
- Windows: phone videos in HEVC (newer iPhones) need Microsoft's free "HEVC Video Extensions"; H.264 videos work
  without them.

## AMPSURD 0.9.34 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.34:

- Seven factory EQ presets in the EQ PRESETS menu of every EQ (amp, IR and Global EQ): In Your Face, Metal Rhythm -
  Tight, Tighten Lows, Less Fizz, Lead - Mid Push, Classic Scoop (solo, not mix-ready), Mix-Ready Clean-Up.

## AMPSURD 0.9.33 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.33:

- Video takes can be corrected like audio takes: play the video take (in the player or with PLAY in the camera
  window), REC punches in a correction at that moment - also silence over a mistake - and REC again punches out. The
  picture stays as it was, only the sound changes. When you STOP, the video is saved again with the corrected sound,
  as a new MP4; the earlier video stays.
- Fixed: the INPUT and OUTPUT sliders at the bottom were too short since the ENHANCE button (0.9.32).
- The AMPSURD IRs map's heading says 0 = the cap's centre (it still said 25 = cap edge).

## AMPSURD 0.9.32 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.32:

- ENHANCE (new button next to DOUBLER): quick help for a dull tone. ON switches all three parts on at once - SPARKLE
  (new high harmonics and a little air), PICK (a clearer pick attack, only at the start of each note) and MUD (less
  boom around 300 Hz, more while chords build it up). Each part can be switched off or turned down; AMOUNT sets all
  three together. No extra latency; off, the sound is exactly as before.
- Video takes: the camera can be changed during a take. The camera that is recording keeps going until the new one
  records, then the video cuts over to it - no frozen picture, no gap. A camera of another shape is fitted into the
  picture (black bars). If the new camera cannot be started, the take goes on with the old one. In the camera
  window, PLAY of the last take shows the first camera only; the saved video has them all.

## AMPSURD 0.9.31 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.31:
- AMPSURD IRs: mic positions 0 - 20 mm (the dust cap) added - every row now runs 0 .. 100 mm (21 boxes), brighter
  towards the centre. Calculated with the same position formula as the rest; 25 - 100 mm sound exactly as before.
  Presets and tones with an AMPSURD IR keep their sound and point. EXPORT ALL writes 189 IRs.
- Amp builder: tone sweeps may start with any channel name, e.g. CH2plus_T00_ref_all_noon.

## AMPSURD 0.9.30 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.30:
- Video takes: STOP (the camera window's button, the player's STOP / REC, Space) ends a running video take at once,
  whatever else is going on; closing the camera window during a take stops and saves it.
- Saving a video shows its progress (SAVING THE VIDEO... 42 %) in the camera window and the player.
- The camera window's REC / STOP button, blinking sign and title stay up to date with the player closed; the window
  is repainted less often while recording (lighter for a maximised window).
- The log notes REC / STOP presses, each video save (start, progress, saved / failed and why) and moments when
  AMPSURD's window did not respond for more than 2 seconds.

## AMPSURD 0.9.29 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.29:
- A video take stopped while the player panel is closed (Space, or STOP in the camera window) is now finished and
  saved right away - before, the camera and the screen kept recording and the video was only saved after opening
  the player again.
- Closing AMPSURD while a video is recording or still being saved no longer loses it: AMPSURD says it is saving
  and closes by itself when the video is saved (QUIT NOW closes anyway).
- Camera window: a big blinking RECORDING sign (and a blinking red frame and the window title) while a take is
  recorded; a TRACKS row with ARM for each track (also while recording) and INPUT 2 LISTEN / MUTED.
- TWO PLAYERS always starts switched off; loading a preset no longer switches it on or off.

## AMPSURD 0.9.28 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.28:
- AMPSURD IRs map: a row you grab gets a white frame (it stays for about 1.5 seconds after you let go,
  then fades). When you slide a row left / right, your chosen point moves with it, at its exact place in its
  box, so it keeps its sound (if its position slides off the map, the point stops at the edge). When you
  move a row up / down, the other rows jump to their new places.
- Loading a pedal opens the folder you last picked a pedal from (remembered after a restart), or
  Documents the first time - no longer the folder of an old pack.

## AMPSURD 0.9.27 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.27:
- Windows: VIDEO cameras are opened with Media Foundation (the camera system that the Windows Camera app uses).
  The camera's own formats are read and one is chosen automatically, so cameras that only offer 1920 x 1080 (for
  example a Canon EOS camera in its USB webcam mode) are no longer refused. Virtual cameras that only exist for
  DirectShow (such as OBS Virtual Camera) still work through the old way, now with their own sizes. A camera counts
  as open only when its first live picture has arrived. Not yet tested with real cameras.
- Clearer camera messages: "in use by another app" and "Windows does not let AMPSURD use the camera" only when
  Windows reports exactly that; otherwise "The camera could not be started" - the log (footer -> LOG) lists the
  cameras, their formats, the chosen one and the error codes. After a failure, the camera can simply be chosen again.
- EDIT: a loaded pedal's name is a wide button with a drop-down arrow - click it for the pedal menu (load another,
  remove, show the file). The amp's GATE moved to its own row (AFTER THE AMP) to make room.

## AMPSURD 0.9.26 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.26:
- Create Frankenstein is mono: while it plays, the amps' PAN settings are ignored (both sides get the same sound). The PAN controls are greyed out meanwhile; PAN works again as soon as Frankenstein is switched off.

(nothing yet)

## AMPSURD 0.9.25 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.25:
- Mac: AMPSURD no longer closes right after starting on macOS 27 when Bluetooth is on. macOS now asks once whether AMPSURD may use Bluetooth (only to find Bluetooth MIDI controllers and audio devices) - "Don't Allow" is fine.

## AMPSURD 0.9.24 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.24:
- Amp builder: when the loud part of a tone sweep clips, the quiet part is used instead of stopping the build. Only a
  sweep that clips even in its quiet part still stops it.
- Video takes: REC starts a new video take a few seconds after the last one ends - the MP4 of the last take is made in
  the background meanwhile (before, REC did nothing until it was saved, which takes about as long as the video).

## AMPSURD 0.9.23 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.23:
- Fewer pops while recording video with several amps: the video work runs below the audio; Windows' own encoder uses fewer threads; when the screen can only be recorded the slow way (some docking-station screens) it is recorded at 1280 x 720, 10 pictures a second.
- A dropout during a video take says so in the log, with tips.
- Full screen stays on when you click another window or screen; the title bar with its buttons and Options stays, the taskbar too.

## AMPSURD 0.9.22 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.22:
- SAVE AS starts at WAV 24-bit (was 16-bit CD quality).
- The screen's live picture in the camera window is sharper (SWAP shows it large).
- The screen box in the saved video keeps the shape it had on screen, also when the camera window was maximised or resized.

## AMPSURD 0.9.21 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.21:
- Fix (Windows): videos with SWAP showed the screen with a green band on top and its colours shifted down.

## AMPSURD 0.9.20 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.20:
- Every track has its own strip: VOL and PAN knobs (the backing gets a balance knob), a level meter, the input it
  records (click to choose), LOAD (backing) / LISTEN-MUTED (INPUT 2), and ARM at the right.
- ARM while recording: switch one track off or on during a recording - only that track stops / starts recording.
- SWAP videos are much sharper: the screen is recorded at up to 1920 x 1080 and the video is saved at up to
  1080p when SWAP was used.
- The screen box keeps its shape when the video window is maximised.
- A "2 PLAYERS" button above the tracks.

## AMPSURD 0.9.19 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.19:
- TWO PLAYERS (settings menu): two guitarists, each with their own amps - P1 / P2 on every amp card. Player 2 plugs
  into the second input of the interface. Both go through the same effects (gate, EQ, delay, reverb...). The
  player records PLAYER 1 and PLAYER 2 on their own tracks, together, into one song or video. The tuner follows
  the player who plays.

## AMPSURD 0.9.18 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.18:
- Full screen button in the window's title bar (between - and X); EXIT FULL SCREEN button while in full screen.
- Video window: a bar under the video to jump to any place; SWAP (screen large, camera in the box - also while
  recording); a maximise button.
- INPUT 2 LISTEN / MUTED: switch off hearing INPUT 2 (a microphone near the speakers would feed back); it is still
  recorded.
- SCREEN BOX: problems are now shown and logged; the screen is recorded in a slower, compatible way when the fast
  one does not work, and with Windows' own video encoder when the graphics card's fails.

## AMPSURD 0.9.17 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.17:
- FULL SCREEN (app): F11 (on a Mac also Ctrl+Cmd+F) or the settings menu; Esc leaves it.
- Each amp has its own NOISE GATE: GATE on the amp's card (lit = on); THRESHOLD and DECAY in EDIT, after the amp.
  The NOISE GATE at the bottom still works on the whole sound.
- VIDEO: SCREEN BOX - record a screen of your computer with a video take, shown as a box over the camera picture.
  Show or hide the box any time (also while recording), drag it and resize it. Windows 10 / 11, macOS 12.3 or newer
  (macOS asks once for the permission to record the screen).
- PLAYER: a second recording track, INPUT 2 - a mic, a keyboard or another instrument on another input of your audio
  interface (click INPUT 2 to choose the input). Each track has an ARM switch: GUITAR is armed from the start, INPUT 2
  when you arm it. Record both together, or the guitar first and INPUT 2 later (GUITAR's ARM off). Own VOL and PAN.
- VIDEO takes start where the playhead is (click in the timeline), not only at the song's beginning.
- PLAYER keys: R or Ctrl+R (Cmd+R on Mac) starts recording (also a video take), Space stops it.
- CLOSE in the middle section (EDIT, IR, IR map, GLOBAL, PLAYER, ROOT, DOUBLER, LOG) is red, like an active MUTE.
- LOG: each dropout now says where the time went - for each amp its pedals, capture (GAIN captures), tone + cabinet
  IR and EQ, plus mixing, input / PITCH, effects and output (the biggest parts first).

## AMPSURD 0.9.16 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.16:
- Copy tone / Paste tone in an amp slot's right-click menu: the whole tone of that amp (capture or AMPSURD amp,
  pedals, IR, EQs, INPUT / OUTPUT, ECO) into another slot - without saving a file. Works between AMPSURD windows.
  The target keeps its mix share and PAN; one Undo step.
- Save tone: SAVE AS... - choose the folder and name yourself (SAVE still saves straight into Documents/AMPSURD/Tones).
- LOG: a dropout where AMPSURD's audio thread was busy the whole time is now called a sudden spike (its own work or
  a driver interrupting it) instead of "the computer paused AMPSURD".

## AMPSURD 0.9.15 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.15:
- The AMPSURD IR map has its own names: speakers BRIT 30, HEAVY 77 and BAYOU, microphones DYN, DYN WIDE and RIBBON
  (no brand names). Presets made with the old names load exactly as before; exported IR files get the new names.

## AMPSURD 0.9.14 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.14:
- The new AMPSURD logo: larger in the top bar, and the new app icon (standalone app, installer).

## AMPSURD 0.9.13 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.13:
- An AMPSURD amp with GAIN between two recorded positions plays its two captures on two CPU cores when one is
  free (the sound is exactly the same). With one or two amps this gives the computer more room at small buffers;
  with five busy amps nothing changes.

## AMPSURD 0.9.12 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.12:
- The LOG tells more about each dropout: how long AMPSURD really worked on the block, and how long it waited for a
  helper core. "the computer paused AMPSURD" = Windows / macOS gave the time to something else (another program,
  power saving, a driver); otherwise AMPSURD itself was too slow and a larger buffer or ECO helps.

## AMPSURD 0.9.11 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.11:
- PEDAL 1 / PEDAL 2 buttons on the slot: turn the pedals before the amp on / off without opening EDIT (lit = on).
- The global EQ: "EQ OFF" and the hint text no longer run under the EQ PRESETS button.

## AMPSURD 0.9.10 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.10:
- Full amp names: a long name (e.g. "Framus Cobra + Gerhat Screamer CH3") is shown completely on the slot - the
  text gets smaller instead of ending in "...". The tooltip no longer covers the expanded name.
- AMPSURD amps recorded from the lowest gain (lowest capture at 8:00 or below): GAIN goes down to 7:00 and fades
  to silence below the lowest capture, like the amp's own knob.
- AMPSURD amp builder checks every capture first (loads and plays, timing, similarity to its neighbours,
  duplicates, gain order, clipped tone sweeps). If anything is wrong, the amp is NOT built and the report says
  which capture and why.
- LOG window: a short log shows from the top, CLEAR also resets the dropout summary.

## AMPSURD 0.9.9 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.9:
- LOG: click DROPOUTS (or CPU) in the footer, or settings menu -> Show log. Every dropout is listed with what was
  going on at that moment (loading an amp, measuring, calculating an IR, GAIN between two recorded positions ...),
  whether AMPSURD or the audio driver was late, and the likely cause. Problems are listed too (files not found,
  captures / IRs that could not load, audio settings changes, update check errors). COPY, SHOW FILE, CLEAR; the file
  is Documents / AMPSURD / Logs / AMPSURD_log.txt - easy to send.
- AMPSURD amps: GAIN shows the amp knob's clock position (9:00 ... 15:00).
- AMPSURD IR map: greyscale boxes (light = bright, dark = dark) with clearer steps; drag a row sideways right on its
  boxes to slide it (a click still chooses the point).

## AMPSURD 0.9.8 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.8:
- AMPSURD IR map: every box shows its mic position (mm). Rows can be slid left / right (drag a row's name sideways
  or use its < > arrows) and moved up / down (drag the name) - e.g. a bright V30 + SM57 next to a darker
  V30 + R121 at another position. A row runs 25 -> 100 -> 25 mm, so it can be slid endlessly without a jump. The
  centre of a box = that IR alone, anywhere else = the boxes around it blended. RESET ROWS = the normal map. Presets
  keep the map; older presets sound exactly as before.
- AMPSURD amps: the GAIN knob turns only over the recorded positions (e.g. 9:00 to 3:00), no dead travel.
- AMPSURD amps: hovering the amp's name shows the whole name (the knobs hid part of it).

## AMPSURD 0.9.7 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.7:
- AMPSURD amps (.ampsurdamp): turning GAIN keeps the volume steady between the recorded positions too. Before, the
  blend of two differently distorted captures could be up to about 1 dB quieter halfway between them; the captures
  are now lined up more precisely (to a fraction of a sample) and the blend is made louder by exactly what it loses.
- Build an AMPSURD amp from recordings: sweep file names may start with the channel number (CH1_T00_ref_all_noon).

## AMPSURD 0.9.6 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.6:
- AMPSURD amps (.ampsurdamp): the amp's INPUT in EDIT now keeps the amp's loudness at any GAIN setting. Before, this
  was measured only at the GAIN the amp had when it loaded, so after a big GAIN move turning INPUT could change the
  volume slightly. Now it is measured again in the background shortly after GAIN stops moving.

## AMPSURD 0.9.5 (beta)

**Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the standalone app.
**macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio Unit. Installing over an
older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.5:
- Fix (standalone app, above all on macOS): file dialogs (Save as, Import / Export pack, LOAD NAM ...) could not be
  typed into or browsed - the name could not be changed and only Documents could be used. AMPSURD kept taking the
  keyboard back for its player shortcuts while a dialog was open.

## AMPSURD 0.9.4 (beta)

Fifth public beta. **Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the
standalone app. **macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio
Unit. Installing over an older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.4:
- AMPSURD amps (.ampsurdamp): an amp with real knobs - GAIN moves smoothly between captures of the amp at different
  gain settings, BASS / MID / TREBLE are the amp's measured tone controls. Load it like a NAM. Make your own from
  recordings (settings menu -> "Build an AMPSURD amp from recordings...", docs/AMPSURD_AMP.md).
- TONES (.ampsurdtone): save one amp's whole sound - capture, pedals, cabinet IR (also AMPSURD IRs), its EQ and the
  IR's EQ, INPUT / OUTPUT - under a name, and load it into any amp with one click (EDIT -> TONES, right-click a
  slot, LOAD NAM, or drop the file on a slot). The rest of the rig stays as it is.
- Pedals before an amp are visible on the slot: one frame behind it per pedal, like a stack of paper (a bypassed
  pedal's frame is dimmed).

## AMPSURD 0.9.3 (beta)

Fourth public beta. **Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the
standalone app. **macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the VST3 plugin and the Audio
Unit. Installing over an older version is fine: presets and recordings (Documents/AMPSURD) stay untouched.

New in 0.9.3:

- AMPSURD IRs: AMPSURD's own 4x12 cabinet IRs - 3 speakers (V30, DV77, SWAMP) x 3 microphones (SM57, R121,
  MD421) x mic positions from 25 to 100 mm - on one map (IR -> AMPSURD IRs). Click, drag or just hover to
  hear them; between the dots AMPSURD calculates the sound in between, like moving the mic. Save any point
  as a WAV, or export all 144. Synthetic (calculated) IRs, no recordings; presets remember the point.
- Pedals before an amp: up to two captures (boost, overdrive, preamp...) in front of each amp (EDIT ->
  BEFORE THE AMP), each with ON and LEVEL. The amp's alignment and level match include them.
- EQ PRESETS on every EQ: save a curve under any name and load it into any EQ (factory curves to follow).
- EQ COPY is easy to get rid of: CANCEL COPY, Ctrl+Z, Esc, or it ends by itself after 20 s; a copy ends with
  its paste.
- New A2 captures load in their full version by default (ECO = Lite is one click away).
- Metronome: even at its loudest it no longer pushes the guitar down - the click is mixed after the safety
  limiter, into the headroom the guitar leaves (before, every loud click turned the whole mix down).
- Fixes: FRANKENSTEIN shows itself with one press (it could switch on and off unseen behind another view);
  on macOS the pack import / export dialog could not be clicked; a recorded VIDEO take could not be played
  in the camera window on Windows ("Can't create window").

## AMPSURD 0.9.2 (beta)

Third public beta. **Windows 10 / 11 (64-bit):** AMPSURD-Windows-Setup.exe installs the VST3 plugin and the
standalone app (with player / recorder). **macOS 10.15 or newer:** AMPSURD-macOS.pkg installs the app, the
VST3 plugin and the Audio Unit. Installing over an older version is fine: your presets and recordings
(Documents/AMPSURD) stay untouched when you update or uninstall.

New in 0.9.2:
- EQ COPY / PASTE between any EQs (amp, IR, Global).
- Guitar input: choose the input of your interface the guitar is plugged into (e.g. the guitar jack of a
  Focusrite Scarlett Solo is input 2) - in the settings menu, or in the app's new Audio / MIDI Settings
  window (Options), which lists the inputs one by one. If only the other input has a signal, AMPSURD
  offers "GUITAR ON INPUT 2? USE INPUT 2" (one click). In a DAW: input 1 or 2 of the track.
- ROOT (EXPERIMENTAL): makes the lowest note of a power chord deeper - a clean, compressed low layer
  under the amps (PARALLEL / POST / SUB, GROWL, BASS EQ). Off by default. Feedback welcome.
- "CREATE FRANKENSTEIN" is now just "FRANKENSTEIN".
- NOISE GATE always at hand: its meter, THRESHOLD and DECAY sit above INPUT at the bottom, visible while
  you edit amps and mix. The centre area shows GLOBAL by default: TUNER, Global EQ and the effects.
- Player: PAN for your guitar - the take is recorded where you pan it (stereo layering: record left,
  BOUNCE, record right). One undo history for everything: Ctrl+Z / Ctrl+Y also take back / redo recordings,
  BOUNCE and deleted tracks. GUITAR VOL also sets your guitar on the monitors while
  recording.
- VIDEO takes (standalone app), for spontaneous ideas: film yourself with the computer's camera while you
  play - every take is saved automatically as an MP4 with AMPSURD's sound (GUITAR + BACKING or GUITAR ONLY)
  in Documents / AMPSURD / Recordings, and a notice says so. Record as many as you like, one after another;
  WATCH + PLAY shows the last take or any saved video right in the camera window. VIDEO is new and still has
  known problems with recording - it is being fixed; please report what happens on your computer.
- Blending amps keeps their tone: a 50:50 blend used to sound slightly darker than either amp alone (the
  highs of different amps partly cancel). AMPSURD now measures this per frequency band - also while you play,
  including your amp EQs - and corrects it with a slowly adapting, automatic EQ on the blend (one amp alone:
  no change).
- DOUBLER (EXPERIMENTAL): double tracking from one guitar - 1 to 3 "second takes" left and right, each with
  its own timing, pitch and tone (TIGHT, LEVEL, WIDTH, LOW MONO, CHARACTER). No extra latency. Off by
  default. Feedback welcome.
- SAVE AS can also save a pack (.ampsurdpack: the preset with its NAM captures and IRs) - choose it under
  "Save as type" (Windows) or "Format" (macOS).
- Fixed download names, so a link to the newest version always works.
- MUTE next to BYPASS: the whole output to silence (red while on). Player: delete a track with the X before
  its name (asks first); CLEAR TAKE removed.
- Metronome: sharper HI-HAT click (or BEEP) and VOL up to +12 dB.
- Fix: a burst of invalid audio from a driver could silence AMPSURD until it was restarted.
- macOS: app, VST3 and Audio Unit (macOS 10.15 Catalina or newer, Apple Silicon and Intel), signed and
  notarized by Apple. First macOS release: please report how it works on your Mac.

Highlights: up to five NAM captures blended (any NAM architecture), Create Frankenstein (TONE / NOTES),
per-amp EQ / PAN / cabinet IR with IR EQ, per-amp INPUT (loudness kept automatically) and OUTPUT,
Global EQ, gate + tuner, delays / reverb / flanger / PITCH (re-tuning), input calibration, ECO (A2 Lite,
the default like in TONE3000), MIDI footswitches (program change, MIDI learn), preset packs
(.ampsurdpack), undo / redo, A/B compare, safety limiter (never above -1 dBFS), standalone player /
recorder with punch-in corrections and crossfaded edits, presets.

Downloads (the same names in every release): AMPSURD-Windows-Setup.exe, AMPSURD-Windows.zip (VST3 + app, no
installer), AMPSURD-macOS.pkg, AMPSURD-macOS.zip (app, VST3, Audio Unit).

Earlier: 0.9.4 (2026-10-30) - AMPSURD amps (.ampsurdamp), tones (.ampsurdtone), pedals shown as stacked frames.
0.9.3 (2026-10-29) - AMPSURD IRs, pedals before an amp, EQ presets, easier EQ COPY, Full A2 by default.
0.9.2 (2026-10-24) - first macOS release, VIDEO takes, blend tone, DOUBLER, SAVE AS pack, MUTE.
0.9.1 (2026-10-17) - metronome, moving amps by drag and drop, typed PAN, left / right OUTPUT meter,
UNDO / REDO arrows.
