# AMPSURD — Development Log

(Project renamed from MONSTROSITY to AMPSURD on 2026-10-07; older entries were renamed too.)

Newest entry first. Each entry: implemented / files / tested / known issues / build / next.

---

## 2027-01-02 — REPEAT; audio REC during REC SESSION - Claude (Opus 5.5)

- Owner: "the option to use the original recorder for sound regardless of whether a rec session is running" (to
  show overdubbing / a silent correction) and "select a certain part of the audio recording and have it playing in a
  loop (in reaper button is called toggle repeat)".
- PlayerPanel::recordPressed: while a session runs, VIDEO no longer makes REC a video take (videoTakes = VIDEO on and
  no session) - REC records / punches in the armed tracks as with VIDEO off; the session films it.
- PlayerRecorder REPEAT: setLoop / clearLoop / setRepeat; the process() wrapper notices the song crossing the part's
  end while PLAY runs (not when PLAY starts after it), silences the rest of the block (and the following blocks until
  the jump) and triggers an AsyncUpdater; the jump = setPositionSeconds(from) on the message thread (passes end and
  start again, like a click); poll() does a late jump itself. Never while recording. The gap at the jump = the rest of
  one block + the read-ahead refill (a few ms) - not sample-seamless like REAPER.
- UI: REPEAT button after STOP (lit while on; transport buttons 76 px); Timeline: drag on the ruler = the part (REPEAT
  switches on), a click = go there as before, right-click = REPEAT / clear / start at the part; the part drawn red on
  the ruler and faint over the lanes (grey while REPEAT is off).
- recorder_test REPEAT (0.5 - 1.0 s repeated, never past it, takes unchanged). Run by CI.

---

## 2027-01-02 — Release 0.9.52 - Claude (Opus 5.5)

- Owner: "yes" (publish REC SESSION as 0.9.52). 0.9.52 = 0.9.51 + REC SESSION. Windows files to be signed by the owner.

---

## 2027-01-01 — REC SESSION: a screen / camera recording of a whole session with AMPSURD's sound - Claude (Opus 5.5)

- Owner: since 0.9.51 REC switches REAMP off, so a REAMP showcase could not be recorded; a demo mode was approved
  ("yes please"), then specified: "record an ongoing screensharing session with sound, during this session switch to
  reamp, jump back within the recording, show the functionality while the audio and video output would still be
  recorded until I stop it". So it is not tied to REC / PLAY at all.
- PlayerRecorder: startDemoSound / stopDemoSound - process() (now a wrapper of processImpl) writes the player's final
  output (after its limiter and the clicks = what is heard) every block, whatever the transport does, to "Session
  sound <date>.wav" (stereo 32-bit float, threaded writer under writerLock, try-lock on the audio thread); the wall
  clock of the first sample is kept. demoAudioLeadSeconds = first sample + output latency (half the device latency +
  limiter) - the picture's first frame + SOUND OFFSET (the same reasoning as attachVideo).
- PlayerPanel: REC SESSION / STOP SESSION button (blinks red while recording) after EDIT VIDEO: the camera and / or
  the chosen SCREEN record (screen only = the screen file is the picture; camera + screen = the box / SWAP as set);
  the player stays free (PLAY, jumps, REAMP, audio takes with VIDEO off); video takes wait until STOP SESSION.
  Stopping: the button, closing the camera window, quitting. Saved with muxVideoToMp4 to "AMPSURD session
  <date>.mp4" in Recordings on a low-priority thread. No take, no clip, no undo step.
- recorder_test SESSION RECORDING: the WAV = the output as heard sample by sample, tracks unchanged, lead sane.
  Not tested with a real screen / camera (CI builds Windows / macOS; Linux has no video). Long sessions: the
  interface vs computer clock is measured over the session (audio samples / wall time) and corrected like a take
  (Overlay::clockRate, from 60 s, within 500 ppm).

---

## 2027-01-01 — Release 0.9.51 - Claude (Opus 5.5)

- Owner: "once reamp was off, it behaved as expected. please publish corrected version now". 0.9.51 = 0.9.50 + REC with
  REAMP on records the live guitar. Windows files to be signed by the owner.

---

## 2027-01-01 — REC with REAMP on records the live guitar - Claude (Opus 5.5)

- Owner (0.9.50, screenshot: correction 2 over 1:47-1:54): "I have recorded a silent part over a part with noise to
  eliminate it. I can still hear the original recording". Cause: since 0.9.50 REC on a track with REAMP on recorded
  the reamped DI ("a PRINT by hand") - the DI of the old take, so the noise was recorded again.
- PlayerRecorder::liveForRecording(t) (record() and ARM while recording): REAMP off for that track, and a pass started
  while reamping (no latency compensation) is ended and started again, so the punch lines up like any correction.
  The player says "REAMP off: REC records what you play now". PRINT unchanged.
- recorder_test: REC WITH REAMP ON (punched silence over 3 notes with REAMP on: silent, later note kept). Run by CI
  (no local GUI build in this container).

---

## 2026-12-30 — 0.9.50: DI with every take, REAMP, PRINT, the RECORDER window - Claude (Opus 5.5)

- Owner: always record the DI, play it back through AMPSURD while tweaking; the recorder in its own window ("agree
  with all 3 points, please implement and publish along with the earlier fixes").
- PlayerRecorder: process() gets di1 / di2 (rawBuffer / rawBuffer2: the selected input before INPUT); per lane a
  32768-sample ring of the raw input; each pass writes "<pass> DI.wav" (mono 32-bit float) with the DI delayed by
  AMPSURD's latency, so DI sample k = the guitar that made take sample k (same skip, same clips). The composite DI is
  rendered with the same clips / fades (renderComposite(..., di)); takes without DI files -> no DI. REAMP: the
  processor asks readReamp() before processing each block and plays the DI (read AMPSURD's latency ahead) instead of
  the live input; the take is muted; poll() re-positions it when the latency changes. PRINT: a pass of the whole
  track with compensation 0 (AMPSURD's output already on the timeline), from 2 s before it, punched [start, end) when
  the song passes the end (poll), ARM restored; STOP cancels. REC with REAMP on records with compensation 0 too.
  SAVE AS -> DI ONLY writes the DIs (mono, from 0, no limiter; player 2 as "<name> P2").
- UI: strips 60 px wider: REAMP over PRINT per player track (DI column), tooltips when a take has no DI. RECORDER
  window (RecorderWindow: the panel non-owned, its place / size remembered), DOCK / WINDOW button next to CLOSE
  (setting "recorderDocked", default: window); keys forwarded from the panel. Tests run docked.
- Tests: recorder_test DI (saved alone, mono, notes exactly on the clicks), REAMP (the note at 0.5 s with the
  backing click, nothing doubled), PRINT (a new clip, notes exactly in place, DI kept); all earlier tests pass.
- Not tested by a person: REAMP / PRINT with real amps and latency, the window on Windows / macOS (the test display
  cannot open windows).

---

## 2026-12-30 — Waveforms of both sides; export loudness checked - Claude (Opus 5.5)

- Owner: PLAYER 2's waveform much slimmer than PLAYER 1's at about the same volume. Cause: Timeline drew only channel
  0 (AudioThumbnail::drawChannel(..., 0, ...)); takes are recorded with their PAN, so a take panned right looked
  thin. Now both channels are drawn on top of each other (takes, passes, the backing).
- Owner: saved recordings quieter than what AMPSURD plays at VOL 0 dB. Checked: the playback (PlayerRecorder::process:
  backing x VOL x balance + takes x VOL + drums, limiter, clicks after it) and the export / video sound
  (renderTimeline: the same gains, the same limiter) are the same mix; recorder_test PLAYBACK / LAYERS / the export
  cases confirm the levels. During playback AMPSURD also plays the live guitar (and PLAYER 2 with LISTEN) on top - not
  in the file. Asked the owner how the file was compared (another player / Windows volume vs ASIO) and for its peak.

---

## 2026-12-27 — Next version: faster video saving in long songs, clearer dropout causes - Claude (Opus 5.5)

- Owner's 0.9.49 log (Windows 11, 48 kHz / 512): the 12 min video take saved fine, the clocks differed by -208 ppm
  (152 ms by the end - now corrected). Saving a 2 s take took 28 s ("sound mixed in 26.7 s"): renderMix mixed the
  whole song (backing from 0 to its end). Now PlayerRecorder::videoMixWindow(video length) = the video's part of the
  timeline with 2 s either side; renderMix(..., window) renders only that (SessionStream::seek for the backing).
  recorder_test PART OF THE SONG: 0.6 - 1.5 s alone = the whole mix's samples (difference 0.00000).
- ~25 dropouts of 65 - 110 ms, most with the pedals of all five amps at ~31 ms each in the same block (normally under
  1 ms) - logged as "a sudden spike: its own work, or a driver". describeDrop now: if one part took more than
  twice the block on 3 or more amps (or on all of them) at once -> "the computer paused AMPSURD - all N amps were
  held up by at least X ms ... a driver (USB, Wi-Fi, graphics), power saving or another program; LatencyMon ...".
  ui_snapshot LOG check (all held up -> paused; one slow amp -> not). Owner: released with the next version.
- Not tested on Windows by a person: the faster save; whether LatencyMon finds the driver.

---

## 2026-12-25 — 0.9.49: HiMMP study features (TIGHT LOW, LOW MONO, MONO, reverb LOW CUT, Metal Mix EQ) - Claude (Opus 5.5)

- Owner: features from the HiMMP study (https://himmp.net/findings/09-guitars-bass.html, 07-meta-instrument.html,
  10-spatial.html), all off by default, in presets.
- core/TightLow: Lr4Split (two RBJ Butterworth sections per band; low + high = allpass, flat; no latency);
  TightLow (detector on the low band of both sides, power with 5 ms attack / 100 ms release, threshold from SENS =
  -10 - 0.3 x SENS dBFS, 4:1 with a 6 dB soft knee, limited to AMOUNT, 2 ms gain smoothing, 20 ms crossfade on / off,
  bit-exact when off); LowMono (lows summed to mono, highs untouched, crossfade, bit-exact when off).
- Processor: parameters tlOn / tlAmount (0-6, 3) / tlFreq (100-250, 180) / tlSens (0-100 %, 50) / lowMonoOn /
  lowMonoFreq (80-200, 120) / fxRevLowCut (50-500, 150); fxRevDecay default 2.2 -> 1.5 s (HALL type default too).
  Order: amps -> ROOT -> TIGHT LOW (own per player) -> gate -> ENHANCE -> DOUBLER (its LOW MONO: its takes) ->
  effects -> OUTPUT -> LOW MONO (per player bus) -> limiter -> bypass / player -> MONO check (not a parameter; skipped
  for the app's offline renders) -> output. Reverb: 12 dB/oct high-pass on its input.
- UI: FX page LOW END (TIGHT LOW and LOW MONO switches, AMOUNT / FREQ / SENS / MONO BELOW, a reduction meter), the
  tab lit while either is on; MONO in the master row (red while on; the buttons there a little narrower); reverb LOW
  CUT row; factory EQ preset "Metal Mix (low cut 70 Hz)".
- Tests: tools/lowend_test (off bit-exact; AMOUNT 0 flat within 0.0 dB 40 Hz-5 kHz; palm-mute signal -2.8 dB at
  AMOUNT 3 / -5.6 dB at AMOUNT 6 with the highs unchanged; open chord -0.26 dB; no clicks when acting / switched
  every 0.2 s; CPU 0.2 % of a core; LOW MONO L = R well below FREQ, highs unchanged, flat; reverb LOW CUT -10.6 dB at
  80 Hz, 1 kHz unchanged, decay 1.5 s); ui_snapshot (defaults, preset round trip, MONO not saved, MONO L = R, the
  app's offline renders stay stereo, the LOW END page). fx_test still passes.
- Not tested on real hardware / by ear: whether SENS 50 % is right for real palm mutes through real captures (the
  test signals are synthetic), the sound of LOW MONO with real panned amps, MONO in a DAW.
- ROADMAP: the study's later items (RECORD DOUBLE / quad tracking, DOUBLER L/R DIFFERENCE, kick sidechain ducking,
  a split-band bass preset with Frankenstein).

---

## 2026-12-25 — 0.9.49: MATCH TONE, MY GUITARS, a less dense player, SAVE TONE icon - Claude (Opus 5.5)

- Owner: tone matching like TONE3000's Search by Audio but from the own captures ("let's include this into ampsurd"),
  a guitar "digital twin", "release everything together"; the player's recording section too dense; saving tones
  from the slot not obvious. Implemented:
  - core/ToneMatch (framework independent): onsets alignment (5 ms, then 1 ms; confidence >= 8 = the same take),
    long-term 1/3-octave spectra (8192 Welch, active frames), the AMPSURD IRs tried in the spectrum, IR EQ fit (8
    bells + cuts, iterative on ParametricEq::magnitudeDb), dynamics = output-vs-DI level slope on steady 20 ms blocks
    with the IR + EQ applied per band (a cabinet changes it), two passes (all captures 6 s x 3 drives, Lite;
    best 6 x 16 s x 7 drives around their best + 1 dB either side, the best IR row every 5 mm), worker threads,
    cancel; refit() for another guitar's DI; closeness %.
  - plugin/ui/MatchTone: the window (MATCH / MY GUITARS), file reading + resampling, candidates (.nam, AMPSURD amp
    steps), tone XML for APPLY / SAVE AS TONE (INPUT = match gain - master INPUT), listening (renderChain: capture,
    IR, IR EQ; both at -20 dBFS), guitar profiles (Documents/AMPSURD/Guitars: WAV + .ampsurdguitar with the level).
  - Processor: a raw guitar input tap (AbstractFifo) for recordings; a preview voice that replaces the output (10 ms
    fades); calibrationTrimFor(info).
  - Header: MATCH TONE button (preset box 190, PLAYER / REC 124 wide). Player: one row under the tracks (CLICK, the
    settings button showing "120 BPM 4/4 HI-HAT", beats, messages, ?, FILE); the metronome settings + OFFSET in a
    sheet; SAVE AS asks format / rate / content. Slot: DiskButton (SAVE TONE) next to GATE.
- Files: core/include/ampsurd/ToneMatch.h, core/src/ToneMatch.cpp, tools/match_test.cpp, plugin/ui/MatchTone.h/.cpp,
  PluginProcessor.h/.cpp, PluginEditor.h/.cpp, ui/Components.h/.cpp, tests/ui_snapshot.cpp, CI, docs/MATCH_TONE.md.
- Tested: match_test ALL PASS on Linux (A2 found at its drive with the same speaker x mic, IR + EQ within 0.6 dB,
  other playing, refusal, cancel); ui_snapshot MATCH TONE window / APPLY / input tap / listening; recorder_test.
  Not tried by a person with real recordings, guitars or a big library; the window itself was not opened here (the
  test display has no XInput) - its view was.

---

## 2026-12-24 — 0.9.48: video robustness review fixes - Claude (Opus 5.5)

- Owner: review the video functions for future bugs; then "Please fix everything and publish" ("no bugs and no
  potential breaking points"). The 7 findings, all fixed:
  1. Mac saving (VideoMux_mac composeScreenBox, ArrangeWriter_mac): waiting for isReadyForMoreMediaData could loop
     forever when the writer had failed (disk full). Now a timed wait (30 s / writer not Writing), append results
     checked, cancelWriting + "Saving the video stopped: ... The recorded files are kept".
  2. Clock drift: PlayerRecorder measures audio samples against computer time per audio block while recording
     (gaps >= 500 ms and offline left out); measuredClockRate() = audio s / computer s, used when >= 60 s and
     within 500 ppm (clockRateFrom). Stored as Overlay::clockRate (project "clockRate" in SCREEN, limited
     0.999-1.001). finishVideoTake converts the CAMERA 2 / part / screen offsets and keys; VideoMux_win / _mac
     scale camera, parts, screen and non-imported angles; VideoView::Segment.rate in playback (imported phone
     videos: 1).
  3. Take sound on a slow disk: the threaded writer's buffer 1<<20; a refused write is remembered and paid with
     silence before the next block (the rest stays in time); onDiskProblem message with the seconds lost.
  4. Camera / screen frames not written (WriteSample failed / Mac writer Failed): one message per take, VIDEO
     STOPPED / SCREEN RECORDING STOPPED notices; the sound goes on.
  5. Free space before VIDEO: under 300 MB refused, under 2 GB a "about N minutes" notice.
  6. Test: VIDEO JUMPS (recorder_test, Win / Mac CI): a real H.264 file, seek + nextFrom forward / back / near the
     end, the picture within a frame of the jump and next() following on.
  7. scalePlane: non-integer steps are area-weighted (whole-number weights in 1/size steps); integer steps and the
     same-size copy as before. Test: 1-px stripes at 1.5x stay an even grey.
- Files: PlayerRecorder.cpp/.h, ScreenOverlay.cpp/.h, VideoMux_win.cpp, VideoMux_mac.mm, ArrangeWriter_mac.mm,
  VideoCapture_win.cpp, ScreenCapture_win.cpp, ScreenCapture_mac.mm, Components.cpp, CameraWindow.cpp, VideoView.cpp/.h,
  tests/recorder_test.cpp; version 0.9.48.
- Tested: Linux recorder_test ALL PASS (CLOCKS, area average); Windows / macOS by CI. Not tried in a real long take
  or with a full disk by a person.

---

## 2026-12-24 — Video jumps: straight to the picture - Claude (Opus 5.5)

- Owner (Windows, 0.9.47): jumping to a later point while a video plays - the sound goes on, "the image first
  accelerates and then gets frozen". Cause: VideoView seeks, Media Foundation starts at the keyframe before the
  playhead (up to 2 s earlier; the file's start for videos before 0.9.41), and VideoView showed every picture from
  there at once (the rush); when the keyframe was more than 1 s back, its "too far behind" rule seeked again after
  each picture - back to the same keyframe, over and over (the freeze).
- Fix: FrameReader::nextFrom(from, t, budget) - the pictures before the playhead are decoded but not converted or
  shown (Windows: samples dropped before pictureOf; Mac: buffers released before the copy, the one found is held for
  next()); VideoView uses it after a seek and does not seek again while it is still catching up (a 400 ms budget per
  step, so a one-keyframe video still moves on). Jumps back still seek at once.
- Tested: Linux build + recorder_test ALL PASS (Linux has no video decoding, so the fix itself is only compiled
  there); Windows / Mac via CI. Not tried with a real video by a person yet.

## 2026-12-19 — Release 0.9.47 - Claude (Opus 5.5)

- Owner: "ok, pls publish". 0.9.47 = 0.9.46 + the screen-shape fix in videos.

## 2026-12-19 — Screen in videos: no squash, no lost lines - Claude (Opus 5.5)

- Owner (0.9.45 video in VLC, SWAP, screenshot): "the video is squashed a bit", "the EQ curve is not fluent and part
  of the text on the buttons is missing". Cause: recordSize rounded the screen DOWN to multiples of 16 in each
  direction separately - a 1080p screen was squeezed into 1920 x 1072 (8 rows merged away, 0.7 % flatter), and the
  SWAP picture (720p camera -> 1906 x 1072) scaled it once more (14 columns merged).
- Fix: recordContent (ScreenOverlay): the screen scaled by one factor, centred, the frame rounded UP to 16-multiples
  (1080p -> 1:1 in 1920 x 1088, 4 black rows above / below); Windows (DXGI + GDI, pointer position too) and Mac
  (ScreenCaptureKit at the content size) draw into that place; a running recording keeps its frame size; outputSize
  allows 1088 so SWAP draws the screen 1:1; scalePlane copies when the size is the same.
- Tests: recorder_test SCREEN SHAPE (7 screen sizes, shape error < 0.3 %, SWAP 1:1, exact copy) + updated sizes; ALL
  PASS. Not tried on Windows / Mac by a person; videos recorded before keep their 1072 rows.

## 2026-12-18 — Release 0.9.46 - Claude (Opus 5.5)

- Owner: "please publish it". 0.9.46 = 0.9.45 + the red EDIT / IR button.

## 2026-12-18 — EDIT / IR button red while open - Claude (Opus 5.5)

- Owner (screenshot of slot 5 with a white EDIT): "please color the currently edited item in the slot red instead of
  white, as is the case with the close button". SlotComponent: EDIT and IR use the theme's "redWhenOn" (as MUTE), so
  the open one is red with white text. ui_snapshot 60 PASS (2 known capture-dependent FAILs), 03 shot checked.

## 2026-12-16 — Drum levels, EQ VOLUME, ATTACK knob direction; release 0.9.45 - Claude (Opus 5.5)

- Owner: "a volume knob to each drum" -> drums::Song.levelDb (8 values, saved as "levels", older songs 0 dB),
  Sequencer::hit(..., level), the audition plays at the level; DrumEditor: a rotary knob right of each name (name
  column 136 px), -30 ... +6 dB, one undo step per drag, the changed dB under the name. The drum track's X keeps the
  levels (like VOL). Tests: recorder_test DRUM LEVELS (-6 dB = -6.00 dB, saved), ui_snapshot DRUM LEVELS (19m shot).
- Owner asked whether AMPSURD has two intensities: answered (three: SOFT 45 %, NORMAL 75 %, ACCENT 100 %, today one
  sample scaled) and offered soft / hard samples from the pack for SOFT / ACCENT - waiting for the files / his OK.
- Owner: "add to every parametric EQ on the right side a volume fader with which the whole EQ curve can be raised or
  lowered" -> ParametricEq::setOutputGainDb (after AUTO LEVEL, smoothed, -12 ... +12 dB; 0 dB + flat still
  bit-identical); parameter <eq>_eqOut for all 11 EQs (amp, IR, Global; Engine eqOutDb / irEqOutDb / globalEqOutDb,
  0 when the EQ is off); EqGraph: a vertical fader (VOL) right of the plot, the curve and its points drawn with it;
  EQ presets ("volume", older files 0 dB), COPY / PASTE, FLAT, EXPORT IR / SAVE IR (applyEqToIr outDb); Theme draws
  vertical sliders. Tests: engine_test EQ VOLUME (+6.000 dB, -6.000 dB flat, back to 0 = bit-identical), ui_snapshot
  EQ VOLUME (preset, paste, old preset, fader).
- Owner: the ATTACK knob reversed - right = 0 ms (full attack, the default), left = softest. IrPanel: knob value =
  5 - ms via juce::ParameterAttachment (the parameter is unchanged, old presets / tones keep their sound). ui_snapshot
  IR ATTACK checks the direction.
- Release 0.9.45 (owner: "please implement everything and publish"): the CC0 drum samples + the above.
- Tested on Linux: engine_test, recorder_test, ir_test ALL PASS; ui_snapshot 60 PASS, 2 FAIL (AMPSURD AMP, ENHANCE -
  the same with and without these changes, capture-dependent). Not tried by a person; Windows / Mac via CI.

## 2026-12-16 — DRUMS: the owner's CC0 samples - Claude (Opus 5.5)

- Owner sent 8 "Big Rusty" one-shots (medium, 48 kHz / 24-bit stereo, CC0): "please use these". Stored losslessly as
  FLAC in plugin/assets/drums (bit-identical to the WAVs, 4.5 MB instead of 8.3 MB), embedded with the other assets;
  README there + THIRD_PARTY.md row.
- Drums.h/.cpp: Kit is stereo (sound / soundR); Kit::make loads the samples (decoded once), resamples them once per rate
  (windowed sinc, Blackman, 64+ taps, 1024-phase table; vs soxr: -81 dB RMS difference at 44.1 kHz), one gain for the
  kit (kick peak 0.95, as the synthesised kick; no drum above 0.98), 10 ms fade at the end. The pack's balance between
  the drums is kept; the gentle pan positions still apply. The synthesised kit stays as the fallback (make(sr, true)).
- Mapping: KICK = Kick, SNARE = Snare Edge, HI-HAT = Closed Hat, OPEN HAT = Open Hat, TOM HIGH = Tom 15, TOM LOW =
  Floor Tom 22, CRASH = Crash, RIDE = Ride Bell.
- Tested: recorder_test ALL PASS (new check: samples used at 44.1 / 48 / 96 kHz, crash 10.01 s, real stereo; grid,
  swing, tempo changes, saved mixes unchanged). A demo of all 12 grooves rendered and sent to the owner. Not heard by
  the owner in AMPSURD yet; not built on Windows / Mac yet (CI).

## 2026-12-15 — Release 0.9.44 - Claude (Opus 5.5)

- Owner: "yes please" to publishing. 0.9.44 = tempo / meter changes + IMPORT MIDI, SONG panel, bar length by dragging,
  IR ATTACK + EXPORT IR (ATTACK + IR EQ), taller player tracks, X for the drum track. Version bumped (CMakeLists,
  AMPSURD.iss), RELEASE_NOTES section, released with build-windows.yml publish_release=true.

## 2026-12-15 — EXPORT IR with the IR EQ; player less dense; delete the drum track - Claude (Opus 5.5)

- Owner: the IR EQ in exported IRs, no choice - "if its on, it should be part of the export". AmpsurdProcessor::
  irEqForExport (EQ ON and not flat) + applyEqToIr (ParametricEq at the bands at once via reset(), AUTO LEVEL included,
  0.5 s room, cut at -100 dB + 64 samples, faded). exportIr and CabIrMatrix SAVE IR use it; "+ EQ" in the file name.
  ui_snapshot EXPORT IR + IR EQ: a +8 dB bell at 400 Hz -> 7.75 dB vs 4 kHz in the file (curve 7.91).
- Owner (screenshot of the player with a video take): "this is much too dense" - the three audio lanes were ~7-14 px.
  PlayerPanel: the header row is gone - time + state in the transport row after EDIT VIDEO, CLOSE at its right; the hint
  (REC / armed tracks) now in the status place of the save row (a status message wins); "Recordings are lined up
  automatically (x ms)" moved to OFFSET's tooltip; backing name: on its lane already; gaps 6/2 -> 4/4. Editor: the player
  panel takes 10 px more above and 8 px below (narrower gaps). The audio lanes get ~+44 px together.
- Owner: an X for the drum track, deleting it only after confirmation. Timeline delDrums (DeleteBox in the DRUMS lane's
  strip, column 6 like the others), askDelete(kConfirmDrums) shows DELETE / CANCEL over the DRUMS lane (28 px high);
  PlayerPanel::onDeleteDrums keeps the tempo changes and VOL, one undo step. ui_snapshot DELETE DRUMS.

## 2026-12-15 — IR ATTACK knob + EXPORT IR - Claude (Opus 5.5)

- Owner: "please build the attack knob but ensure that an IR can be exported including this setting".
- core softenIrAttack(ir, fs, ms) (Convolver.h): phase only in the FFT domain, group delay = 0.5 ms + ms x
  (1 - cos(pi f / 8 kHz)) / 2 (8 kHz and above: + ms). First try (0 delay for the lows, log-shaped 250 Hz - 5 kHz) rang
  before t = 0 (not causal) and lost up to 4 dB of lows when cut - the 0.5 ms common delay + the smooth linear shape make it
  causal: magnitude within 0.003 dB in third octaves (ir_test), a bright pick through a cab at 4 ms: peak -10.9 dB, same
  energy. 0 ms = the IR untouched (no extra delay). IR up to ms + 3.5 ms longer.
- Parameter sN_irAttack (0-5 ms, 0.1 steps, default 0) - in presets and .ampsurdtone automatically. adoptIr applies it to
  every IR (file / AMPSURD / sample-rate change); the timer (updateIrAttack) rebuilds the slot's IR on the loader thread when
  the knob differs from what was built (one job at a time per slot; crossfaded by IrSlot; the slot is re-measured).
- IrPanel: ATTACK knob (double-click 0) with its value text, EXPORT IR button -> AmpsurdProcessor::exportIr: the source IR
  (file: its own rate; AMPSURD IR: session rate at the exported set's level - setGain moved to CabIrModel::exportGain) with
  the ATTACK, 24-bit mono WAV, "<name> ATTACK 3.0ms.wav" in Documents / AMPSURD / IRs, never clipped. CabIrMatrix SAVE IR
  also applies the amp's ATTACK. Whole-set EXPORT stays the original set.
- Tests: ir_test IR ATTACK (2 checks), ui_snapshot IR ATTACK (rebuilt with 3 ms, UI, export = softened IR within 1.2e-7,
  tone file keeps it). Not heard by a person yet.

## 2026-12-15 — Bar length by dragging a song box's edge; IR attack question - Claude (Opus 5.5)

- Owner: keep "drag the last box to extend the song"; wants to shorten / prolong one bar by any number of beats by
  dragging the box's right edge. DrumEditor: right 5 px of a song box = resize cursor; dragging 10 px = 1 beat, 2..8 beats
  in quarters (2..16 eighths, max 32 steps a bar). drums::withBarBeats(base, changes, bar, beats) writes a tempo change
  at that bar + one at bar + 1 restoring the old meter, then drops changes that repeat the state before them (dragging back
  removes them). One undo step per drag. Box shows its beat count bottom-right where it differs from bar 1.
  Extra beats play the pattern's steps there (empty in a 4/4 groove) - not wrapped. Tests: recorder_test BAR LENGTH,
  ui_snapshot BAR LENGTH (19k).
- Owner question (ChatGPT text): synthetic IRs with "slower" attack (phase / dispersion keeping the magnitude). Answered
  with a proposal (ATTACK knob = allpass dispersion on the cab, or 3 IR variants per cab); waiting for his decision.

## 2026-12-15 — Tempo / meter changes, IMPORT MIDI; SONG panel - Claude (Opus 5.5)

- Owner: the drum SONG was too hidden and its text too small - "separate the song visually as its own thing". DrumEditor:
  SONG = a framed panel (red title, bar count, its buttons + 4 BARS / FILL TO SONG END / CLEAR SONG on the title row,
  12.5 px explanation), boxes 40 px wide with bar numbers, a red "+" box. Ideas for adding bars sent (click the empty space,
  SONG LENGTH number, INSERT / DUPLICATE) - waiting for his choice. His multi-select idea: dropped by him.
- Owner asked whether the tempo can change within a song and whether a MIDI click track can be imported; proposal
  (tempo map on the CLICK lane + IMPORT MIDI) approved: "yes please".
- Drums.h: TempoChange (bar, bpm = clicks a minute, beats, compound, unit for showing the meter) in Song::tempo
  (published, undo, project with the drums; "tempo" property bar:bpm:beats:unit[:c]); normalisedTempo; TempoMap (the
  metronome row + the changes: segments with start sample / first click / grid; barStart, barAt, gridAtBar; fixed array,
  build() does not allocate - audio thread). A change at bar 0 replaces the metronome row (only a MIDI import writes one,
  when the row cannot show the meter / tempo). tempoFromMidi: tempo + time-signature meta events -> changes per bar
  (click = the denominator's note, 6/8 compound; tempo events inside a bar moved to the nearest bar start, counted).
- PlayerRecorder: tempoAudio rebuilt when the metronome row / the song / the rate change; ClickSynth::render and
  drums Sequencer::render take the map (sequencer: bar by bar, each with its grid); count-in = the tempo / meter of the
  bar where recording starts (countInMap), the free click = the metronome row (freeMap); MixSpec carries the map (clicks
  + drums in saved files); drums length via the map; setTempoChanges / getTempoChanges / tempoMap().
- UI: CLICK lane drawn per segment with "BAR n: BPM meter" markers; TEMPO button in the CLICK strip and a click on the
  CLICK lane = menu (change at that bar - dialog BPM + 2/4..12/8 / EVEN, remove, the list, IMPORT MIDI..., remove all);
  DRUMS lane bars follow the map; drum editor: the shown pattern's grid = where it plays first.
- Tests: recorder_test TEMPO CHANGES (map, clicks in random blocks on 120 4/4 -> 60 3/4 with accents, drums 14 kicks
  exactly, tree round trip), IMPORT MIDI (4/4 120 -> bar 3 7/8 at 180 eighths -> bar 5 280, one moved event), in the
  player (length 5 s) - ALL PASS. ui_snapshot TEMPO CHANGES (button, 8.625 s, undo; shot 19j) PASS; the 4 known
  capture-dependent failures unchanged. Not tested: a real DAW-exported MIDI file, the dialog / file chooser by hand.

---

## 2026-12-14 — Release 0.9.43 - Claude (Opus 5.5)

- Owner: "yes" (publish the camera size fix + DRUMS as 0.9.43). Windows files to be signed by the owner.

---

## 2026-12-14 — Camera recorded at 640x480 although it can do 1280x720 - Claude (Opus 5.5)

- Owner: "the resolution of the video is very bad". His files (linked computer): AMPSURD video 2026-12-14 22-10-29.mp4
  = 640x480, 2.0 Mbit/s; the camera file Video 2026-12-14 22-07-53.mp4 640x480 (the screen file 1920x1072 is fine).
  Log: Microsoft LifeCam Cinema advertises YUY2 1280x720 30 fps, its own current setting is 640x480 30 fps, and since
  0.9.38 (cameras in general) AMPSURD tries the camera's own setting first -> 640x480. The saved video takes the
  camera's size (no SWAP), so the whole video was 640x480.
- VideoCapture_win.cpp: when AMPSURD's best ranked format (>= 24 fps, up to 1280x720) is larger than the camera's own
  setting, it is tried first and the own setting right after it (DroidCam & co.: a flat picture at the larger size is
  skipped after 2 s, then the own setting). SIZE (user) still first. macOS unchanged (the system picks the format).
- Workaround until the next version: SIZE 1280x720 in the camera window. Not tested with a camera (CI builds).

---

## 2026-12-14 — DRUMS track + drum editor (not released yet) - Claude (Opus 5.5)

- Owner: "how hard would it be add a new UI with a midi drum roll where the user can build a basic drum rhythm? The
  drum sound would likely have to be generated by you initially" - answered (1-2 days, DRUMS track, step grid,
  synthesised kit), then "Please implement everything as soon as it makes sense. Don't worry about the drum sounds."
- player/Drums.{h,cpp} (platform-independent): Song = 8 patterns (A-H, 1-4 bars, 8 drums x 32 steps a bar, velocity
  off / SOFT / NORMAL / ACCENT, SWING 16ths / 8ths) + a pattern per song bar (-1 silent; a run of the same pattern
  steps through its bars) + VOL (-8 dB default); toTree / fromTree; Grid from the metronome (4 steps a click, 6/8 and
  7/8: 2 - the click is the eighth; EVEN = 4/4); 12 factory grooves; Kit = 8 sounds synthesised once per sample rate
  (kick: falling sine + beater click, tanh; snare: two tones + band-passed noise; hats / crash / ride: six square
  oscillators (analogue drum machine) + noise through filters; toms: sine with a pitch drop), gentle stereo placement;
  Sequencer: hits at their exact sample (block-size independent), 24 voices, a new hit of the same drum / a closing
  hi-hat fades the old one out in 3 ms from its own sample.
- PlayerRecorder: drums edited on the message thread, published as an immutable copy (spin lock, try-lock on the
  audio thread, old copies freed on the message thread); played before the limiter while the song runs (after the
  recording is written - never in a take), tails ring out when stopped, auditions; length = the last bar that plays;
  in renderTimeline / SAVE AS / video while IN SAVED FILES (default on, remembered), never in BOUNCE; undo snapshot and
  project (DRUMS child) carry them.
- UI: Timeline DRUMS lane (15 px, the CLICK lane 15 px too, so BACKING / GUITAR / INPUT 2 keep ~18 px): bars with their
  pattern letter, EDIT DRUMS, click = the editor at that bar's pattern. ui/DrumEditor.{h,cpp}: a window of its own
  (always on top, like the camera window): PATTERN A-H (* = has hits), BARS, GROOVES, CLEAR, COPY TO, SWING + 8THS,
  VOL, IN SAVED FILES, PLAY / STOP; the grid (click / right-click / drag, drum name = hear it, the playing step framed);
  SONG boxes (click / drag = the shown pattern, right-click menu: pattern, silent, insert, remove, to the end), + 4 BARS,
  FILL TO SONG END, CLEAR SONG. Every change = a player undo step (slider drags: one).
- Tests: recorder_test DRUMS (kit sounds, finite, end in silence; kicks on the grid within the 1 ms attack, identical
  in 64 / 4096 sample blocks, ACCENT louder, SWING 100 % = the triplet place; a 2-bar pattern over song bars 1 2 _ 1 2;
  save / read back; in the player: 4 s song from drums alone, heard while recording, not in the take, in the saved
  mix from 0:00, project round trip, undo) ALL PASS; ui_snapshot DRUMS EDITOR (click / accent / drag / right-click /
  song boxes / undo / length; shots 19g-19i) PASS, the 4 known capture-dependent failures unchanged.
  AMPSURD_DRUM_DEMO=<wav> renders all grooves (sent to the owner as MP3).
- Not done yet: own drum samples (WAV) per drum, MIDI export / e-drum input, triplet grids.

---

## 2026-12-14 — Release 0.9.42: CLICK track; long paths + screen box published - Claude (Opus 5.5)

- Owner: "another track above the backing track where just the metronome plays. The user should be able to decide
  whether it should be part of the recording or not. Please implement and publish all changes including the previous
  ones regarding the video box."
- PlayerRecorder: the click sound moved into ClickSynth (one per grid: live, and one per saved file) and
  mixClickInto (soft limit, only into the headroom left to -1 dBFS - as heard). New setClickInFiles: renderTimeline
  adds the clicks after its limiter, made for the timeline position minus the limiter's look-ahead (on the song's
  grid, bar 1 = 0:00) - SAVE AS (with / without backing) and saved videos (renderMix). Only while the metronome is
  on; never in BOUNCE (ExportOptions::withClick false: the click stays its own track). Off by default; remembered on
  the computer (settings "clickInFiles").
- Timeline: a 22 px CLICK lane above BACKING (bars red and numbered, beats grey; "metronome off" text when off), its
  strip: CLICK + the button IN SAVED FILES / NOT IN FILES. The audio lanes share the rest as before.
- Tests: recorder_test CLICK TRACK IN SAVED FILES (4 clicks in the saved mix, 2-3 samples after their beats = the
  1 ms attack; metronome off = none) + all earlier ALL PASS; ui_snapshot CLICK TRACK (button, 19f shot) - the 4 known
  capture-dependent failures unchanged.
- Owner asked about a MIDI drum roll; answered (DRUMS track, step grid, synthesised kit) and he approved: next.

---

## 2026-12-13 — SCREEN BOX on the camera picture - Claude (Opus 5.5)

- Owner: the screen box was far too big in a saved video; in the camera window he had moved it into the corner (partly
  over the black bar beside his 4:3 LifeCam picture) and EDIT showed no box. Approved the fix (4 points).
- Cause: the box was stored in parts of the window's preview area (bars included). A resized / maximised window or a
  narrower camera picture made it bigger against the picture; a box on the bars was pushed into the picture when
  saving; EDIT drew only the camera file.
- VideoCapture::getPictureAspect() (Windows: the size in use; macOS: the first picture of PictureWatch). CameraView:
  cameraPictureArea() (camera shape fitted in the preview); boxRect = x, y, width in parts of the camera picture (height
  from the box's shape), kept inside it (also the drag limits); keys get the picture's aspect, so boxInPicture maps 1:1;
  SWAP's large screen fitted into the camera's shape like the saved video; BOX: S / M / L combo (25 / 35 / 50 %, grows
  from the corner nearest the edge, CUSTOM after a drag); setting screenBoxPic (the old screenBoxRect is ignored).
  VideoEditor: a second StillFrames for the screen recording; stopped, the picture shows the box / SWAP as saved.
- Tests: ui_snapshot SCREEN BOX ON THE PICTURE (4:3 picture in a wide window: box inside, limits = the picture, same
  place / size after the window grew, S / M / L). Not tested: real cameras / screens, the EDIT box (needs Windows /
  macOS video decoding).

## 2026-12-12 — Long paths when saving (Export pack failed on Windows) - Claude (Opus 5.5)

- Owner (Windows): Export pack failed with "Could not write C:\RG\Muzika\Ampsurd\Ampsurdamp files\_AMPSURD Packs\AMPSURD
  Metal Pack\...\999. Artists' tone pick - Radovan Glovna (The Black Death Ensemble)-Active PUs.ampsurdpack" and asked for
  the exact cause, long-path support, errors that say why, and a test.
- Exact cause: the target is 249 characters (folder 158) - it fits Windows' classic limit (MAX_PATH 260 = at most 259
  characters). exportPack wrote through juce::TemporaryFile(packFile), which creates "<name>_temp<hex of a random
  int>.ampsurdpack" in the same folder: 249 + 5 + up to 8 = up to 262 characters, so FileOutputStream's CreateFile
  (plain path) failed and os.openedOk() was false -> "Could not write <target>". Any target of 247-259 characters
  failed this way (from 252 almost always); targets >= 260 failed anyway. The same pattern was in the amp builder
  (AmpProfileFile::build); presets / tones / EQ presets wrote the plain path (fail from 260).
- New plugin/SafeFile.{h,cpp} (juce_core only): writeSafely(target, writer, error, what) - the folder must exist; the
  data goes into ".~ampsurd-<8 hex>.tmp" next to the target (same drive: a rename, the folder's permissions apply),
  opened by its own stream (Windows: CreateFileW with the "\\?\" / "\\?\UNC\" long form, CREATE_NEW; macOS / Linux:
  open O_EXCL), flushed to disk, then MoveFileExW(REPLACE_EXISTING | WRITE_THROUGH) on the long forms / rename();
  the temporary file is removed on any failure. explainWriteError(): path or name too long (206, 123 with a name > 255,
  ENAMETOOLONG), folder missing (3 / ENOENT), in use (32, 33, or access denied while the file cannot be opened
  exclusively), read-only file, a folder with that name, no permission (5 / 1314 / EACCES / EPERM - Controlled folder
  access / macOS Privacy & Security hints), write-protected / read-only drive, drive full; otherwise the system's text
  + code. Each message: cause, the path, what to do. Also existsLong / sizeLong / readLong / deleteLong /
  createDirectoryLong.
- Used by exportPack, the amp builder, savePreset (new optional error out-param; SAVE and SAVE AS show it), saveTone,
  saveEqPreset (the EQ dialog shows it). Not changed: reading (captures / IRs / packs at > 259 characters still go
  through JUCE's plain paths); no longPathAware manifest (it needs Windows' LongPathsEnabled and does nothing for the
  plugin in a DAW).
- Tests: recorder_test LONG PATHS (Linux ALL PASS): a pack at a 249-character path (the owner's shape) written and
  readable, no temporary file left; a 451-character pack path written and replaced + a 444-character preset (folders
  created with createDirectoryLong); missing folder / a 312-character name / (Windows) a file held open by another
  writer give the right message; the code texts. ui_snapshot: TONES, EQ PRESETS, SAVE AS, AMP BUILDER CAPTURE CHECK
  pass (the 4 known capture-dependent failures unchanged). Windows / macOS: CI.

---

## 2026-12-12 — Website: contact form, AI prompt maker, 0.9.41 features, partner refund rule - Claude (Opus 5.5)

- index.html: new Contact section (email, subject menu "I want to join the AMPSURD revolution" / "I have
  questions..." / "Other" + own subject, message pre-filled "Hi Rado, ... Regards,") sending through a new
  contact.php on the Webglobe hosting (PHP mail() to contact@ampsurd.com, Reply-To = sender; no third-party service;
  honeypot, 3 s time check, max 5 messages per hour per hashed address, header injection blocked).
- index.html: "Ask an AI" prompt maker (question + optional system / standalone-or-plugin -> a copyable prompt telling
  the AI to read ampsurd.com, faq.html, RELEASE_NOTES, Releases, README, Discussions, Issues and answer only from
  them). Runs in the browser only.
- index.html: 0.9.33-0.9.41 features added (video editor EDIT + CLIPS, PROJECTS, video punch-in, CAMERA 2, CAMERA
  LOST + reconnect, keyframes, camera SIZE menu), "Newest version: 0.9.41" line, Contact in the nav and footer.
- partners.html: everyone gets an affiliate link (50 %); 10,000+ followers get the pack free; everyone else buys it and
  gets the full price refunded after the 3rd sale through their link.
- Tested locally (php -S + fake sendmail, Playwright): validation, sending, no-JS redirect, rate limit, copy prompt,
  390 px width without side scrolling. Not tested: mail() on Webglobe itself - send one test message after upload.
- Owner to check: whether a Gumroad buyer keeps access to the pack after a refund.
- faq.html (owner: the AI prompt points to the Q&A - make it complete): updated from the 2026-11-10 page (48 -> 61
  questions): new topic "Video takes and the video editor" (recording, where videos are, SCREEN BOX / SWAP / IN SCREEN
  REC, switching cameras + CAMERA 2, phone / virtual cameras + SIZE, CAMERA LOST, sound corrections, EDIT, CLIPS, other
  editors + re-saving old videos in CLIPS, docking-station screen); INPUT 2, Two players, PROJECTS; ENHANCE; Metal Pack
  (was "five amps, EUR 19.95"); bug report / contact form; 0.9.41 note; nav Partners / Contact (wraps on phones).
  Checked in Chromium: search, all # links exist, 390 px without side scrolling.

---

## 2026-12-10 — Release 0.9.41: CLIPS (a Clipchamp-like timeline) - Claude (Opus 5.5)

- Owner (on 0.9.40): "Can I open a video recorded with the app and edit it?" then "please do that. also add editing
  options like in clipchamp. Shortcut S for easy splitting and same options to move the track (video + audio) around
  together or individually. Also blend in or fade in ... 0,5 second increments".
- Rebuilding old takes from the Takes folder was offered but NOT done: the exact picture / sound timing of old takes
  was not stored, so they would come out of sync. Their saved MP4s (picture + screen box + sound) open in CLIPS.
- New: player/Arrange.{h,cpp} (clips model: sources, clips in PICTURE / SOUND lanes, links, split, move, trim,
  remove, unlink / link, fades in 0.5 s steps, top clip, snapping, project tree, SoundReader = the timeline's sound
  mixed with fades at 48 kHz); player/ArrangeRender.{h,cpp} (SAVE MP4: 30 pictures a second put together bottom to
  top with fades / blends, the sound alongside; platform writer ArrangeWriter_win.cpp = Media Foundation sink writer
  NV12 + AAC, ArrangeWriter_mac.mm = AVAssetWriter picture + WAV, then AVMutableComposition export, _none for Linux);
  ui/ClipEditor.{h,cpp} (the CLIPS tab: picture, transport, ADD VIDEO menu of saved videos, SPLIT / DELETE / LINK,
  FADE IN / OUT, ZOOM, UNDO / REDO, SAVE MP4 with progress + STOP SAVING, SHOW; lanes with thumbnails, drag to move /
  trim, Alt = alone, snapping; keys S, Delete, Space, arrows, Home / End, Ctrl+Z / Ctrl+Y).
- PlayerRecorder: the clips timeline is in the undo snapshot and in the project (CLIPS child); isEmptyProject and
  projectFiles know it. VideoView segments carry the clip's fades (the playing picture darkens; a cross-fade shows as
  a fade in the player, blended in the saved MP4). CameraWindow: third tab CLIPS.
- Tested (Linux): recorder_test ALL PASS incl. 4 new CLIPS tests (model, sound mix with fades / 44.1 kHz / gap,
  SAVE MP4 composition with fake pictures: from black, blend, gap, 180 pictures, 6 s sound; project + undo).
  ui_snapshot: CLIPS tab picture checked, S splits the selected clip (ENHANCE / AMPSURD AMP fails are the old
  capture-dependent ones).
- Keyframes (owner's bug report with the analysis of his take "AMPSURD video 2026-12-10 08-29-23.mp4": H.264 Baseline
  1280x720, 30 fps CFR, 5.5 Mbit/s, ONE keyframe in 3254 frames; the 930 MB take the same - Resolve / Clipchamp froze):
  new player/H264Win.h (MF_MT_MAX_KEYFRAME_SPACING on the output type + ICodecAPI AVEncMPVGOPSize = 2 x fps after
  SetInputMediaType, MF_MT_MPEG2_PROFILE High with a fallback to the encoder's default when AddStream /
  SetInputMediaType refuse it) used by VideoMux_win (the saved MP4), ScreenCapture_win, VideoCapture_win (H.264 path;
  WMV gets the keyframe spacing only) and ArrangeWriter_win. macOS: player/H264Mac.h (AVVideoMaxKeyFrameIntervalKey
  2 x fps, AVVideoMaxKeyFrameIntervalDurationKey 2.0, High profile when canApplyOutputSettings, no frame reordering)
  in VideoMux_mac (compose pass), ScreenCapture_mac, ArrangeWriter_mac. The Mac's last step used to re-encode with
  AVAssetExportSession (keyframes not ours): now ampsurd::mac::writeMp4 copies the H.264 as it is and encodes only the
  sound (AAC 48 kHz, 192 kbit/s); every take goes through the compose pass (one encoding instead of two).
  tests/Mp4Keyframes.h reads stsz / stss / mdhd / avcC; recorder_test: the reader on a hand-made MP4 (Linux PASS) and
  on Windows / macOS CI a 12 s CLIPS SAVE MP4 + a take saved by VideoMux from it must have >= duration / 2.5 keyframes
  and no gap over 61 pictures (prints the profile). Result on CI (run 48629870621): Windows - 360 pictures / 12 s, 12 keyframes, longest gap 30
  pictures (keyframe every 1 s), profile 100 (High), both for CLIPS SAVE MP4 and the VideoMux take; macOS - 6
  keyframes, longest gap 60 pictures (every 2 s), profile 100 (High), both. Before: 1 keyframe per file. Camera / screen recording files cannot be
  made on CI (no camera / screen) - not tested there.
- Camera stopped mid-take (owner: take 2026-12-10 08-36-09, Canon "Digital Camera" = EOS R50 over USB; the camera
  file ended after 597 s, screen + both WAVs ran 33:36, the saved MP4 was cut to the camera). His log: 08:46:07
  "reading failed: 0xC00D3EA2" (MF_E_VIDEO_RECORDING_DEVICE_INVALIDATED) + "The camera was disconnected." - the device
  went away by itself after ~10 minutes (not an AMPSURD encoder error, size or time limit; most likely the camera's
  own auto power off / power saving, or a USB drop). The 10 s "CAMERA PROBLEM" notice was the only sign; the take
  went on. Fixes: (1) CameraView::watchCamera - a take whose camera is no longer open shows "CAMERA LOST AT hh:mm:ss"
  until the camera is back or the take ends (status line says why and what to check, log line), looks for the
  camera by name every 3 s and records with it again through the camera-switch path (a new camera part); (2) saving:
  PlayerRecorder::videoTakeEndSeconds (end of the last recorded clip, video time) -> muxVideoToMp4(minVideoSeconds):
  the video lasts as long as the sound; where no camera picture exists (after its end, or a gap > 0.5 s between
  camera files) Windows / macOS write pictures of the screen recording full size (read also when its box was never
  shown) or black, at the frame rate, with cuts respected; saveVideo probes the camera files and says "the camera
  picture ends at m:ss of m:ss" in the log, the status and the camera window. (3) recorder_test: the take end of a
  33:36 take = 2016 s (Linux PASS); on Windows / macOS CI a 4 s camera + 8 s screen + 10 s sound must give a >= 9.8 s
  video showing the camera at 2 s and the screen at 6 s. CI PASS: Windows 10.03 s (camera at 2 s, screen full size
  at 6 s), macOS 10.03 s (the same). Not tested: a real camera unplugged and plugged back in.
- NOT tested: real decoding / playing / saving on Windows and macOS (no such system here). Known: the player shows a
  cross-fade as a fade from black (the saved MP4 blends); sound clips have no waveform yet.

## 2026-12-09 — Release 0.9.40: AMPSURD's own video player; PROJECTS - Claude (Opus 5.5)

- Owner (0.9.39): the docked screen went dark when he pressed PLAY in the camera window (so the system video player
  itself - juce::VideoComponent, DirectShow's video window - is the trigger, not STOP). A 34:41 take with a camera
  switch at 0:09 played only 9 s (the player opened only the first camera file; its length stopped playback and
  PLAY at a later position fell back to 0:00). Saved videos played without sound in the camera window. He wants to
  come back to any recording project, also after AMPSURD was switched off.
- Own player: VideoTools FrameReader (Windows: Media Foundation source reader, RGB32; macOS: AVAssetReader BGRA),
  ui/VideoView (a plain component; a decoding thread shows the picture whose time has come by a clock: the song
  position for the take, the saved video's sound position for a saved video). Segments = which file when: camera
  parts, other pictures (USE), picture-only cuts (black). CameraView: no juce::VideoComponent any more (also for the
  other pictures); the take's length = the song's length in video time (all cameras).
- Saved video sound: VideoTools openSoundReader (an AudioFormatReader over Media Foundation / AVFoundation, decoding
  piece by piece, jumps on seek: player/VideoSound.h) -> PlayerRecorder::playFileSound (read-ahead track mixed before
  the safety limiter while the song is stopped).
- PROJECTS: PlayerRecorder getProject / openProject (an undo step; positions converted to the current rate; missing
  files named, the rest opens) / newProject. PlayerPanel saves about every 2 s when something changed
  (Recordings/Projects/AMPSURD project <date>.ampsurdproject); a new file when the state shares no recorded file with
  the last one. PROJECTS button: NEW PROJECT + the last 40 projects.
- Files: player/VideoTools.h, VideoTools_win.cpp, VideoTools_mac.mm, VideoTools_none.cpp, VideoSound.h (new),
  PlayerRecorder.h/.cpp, ui/VideoView.h/.cpp (new), CameraWindow.h/.cpp, Components.h/.cpp, tests/recorder_test.cpp.
- Tested (Linux): recorder_test ALL PASS incl. new SAVED VIDEO SOUND (sample-exact reads after jumps, played through
  the player, silent after STOP), OWN VIDEO PLAYER (segments after a camera switch), PROJECTS (opened at another
  rate, NEW + open identical, undo, missing file named). ui_snapshot: PROJECTS button in the save row. CI: Windows +
  macOS builds and tests. NOT tested: the real picture decoding / playback (needs Windows / macOS with a video), the
  dock screen with the new player.
- Next: owner test - the long take with the camera switch, PLAY anywhere, a saved video with sound, the docked screen,
  PROJECTS after a restart.

---

## 2026-12-08 — Release 0.9.39: a docking-station screen dark at STOP - Claude (Opus 5.5)

- Owner (0.9.37): main screen recorded, the camera window on the second screen; that screen goes dark right when STOP
  is pressed and stays dark until unplugged / restarted; the screen is on his docking station. His log: at 21:28:49 the
  LifeCam (also on the dock) dropped out (0xC00D3EA2) and desktop duplication lost the screen at the same second - the
  dock itself reset. Earlier (2026-11-13) the same dock's screen went dark with full screen (kiosk) mode.
- What AMPSURD did at STOP on that screen: 1-2 s later the camera window opened the system's video player
  (juce::VideoComponent = DirectShow with the EVR / VMR-7 renderer, a native Direct3D / DirectDraw video window) on the
  finished camera file, only to know its length for the bar under the video. Most likely trigger (not proven).
- Change (plugin/ui/CameraWindow.*): the length is read with ampsurd::video::probe (Media Foundation source reader /
  AVAsset, no window, no renderer); the video player is created only at PLAY (it already loaded itself there). The bar
  works before PLAY as before. The log says "Video player opened for <file>" each time one is created.
- Not tested with the dock (CI builds only). If it still happens: the log shows whether a player was opened.

## 2026-12-07 — Release 0.9.38: cameras in general (Windows + macOS) - Claude (Opus 5.5)

- Owner: "Why is it that every new source of video creates a problem? ... check the issue in general". Cause: AMPSURD
  (Windows) always chose the camera's format itself and ignored the camera's own setting; real webcams cope, virtual /
  phone cameras often send a real picture only at their own setting (R50 1080p only, OBS not a Media Foundation
  device, DroidCam empty frames at other sizes). Proposed 1-4 + a test list; owner: "Yes".
- Windows (VideoCapture_win.cpp): the order is SIZE (user) > the camera's own current media type (read before
  anything is set; not when < 24 fps or > 1920x1080) > the ranking as before. Flat pictures of any colour (new
  player/PictureCheck.h: a 16x12 sample grid within +-4) are waited out for 2 s (cameras starting send black), then
  that size is skipped (at most 4 flat sizes, 6 failures); all flat = the first one shown anyway + a message naming
  what to check. DirectShow: SIZE as exact min = max size first; the first 2 s are checked too (message only).
  Messages for "could not be started" / "sent no picture" name what to check. Start timeout 20 s.
- macOS (VideoCapture.cpp): JUCE gives AVFoundation no size (only the High / Medium preset), so SIZE = AUTO / SMALLER
  (Medium). After the preview starts, a listener checks the pictures for 3 s (then removed: JUCE's pictures come from a
  still-picture output); only flat ones = the message. The "could not be started" message names the privacy setting.
- Camera window: SIZE menu next to the camera (AUTO + the sizes the camera offers, largest first; remembered per
  camera in videoCameraSize_<name>, the offered sizes in videoCameraSizes_<name> so a size can be chosen when the
  camera did not start); choosing one opens the camera again; disabled during a take; a SIZE that gave no picture says
  "AUTO is used". CAMERA 2 uses the same per-camera SIZE. Camera problems: a red notice over the picture + the status
  line (now 2 lines).
- Not done: a frozen-picture check (OBS showing a still scene sends identical pictures legitimately).
- Files: plugin/player/PictureCheck.h (new), VideoCapture.h/.cpp, VideoCapture_win.cpp, ui/CameraWindow.h/.cpp,
  ui/Components.cpp, tests/recorder_test.cpp.
- Tested: Linux - recorder_test ALL PASS (new CAMERA PICTURE CHECK: flat green / black found, a dark noisy room and a
  green backdrop not); ui_snapshot builds (camera window). Windows / macOS: CI builds only. NOT tested with cameras.

## 2026-12-07 — Release 0.9.37: DroidCam green picture (Windows) - Claude (Opus 5.5)

- Owner: "with droid cam i get a green background, no image in ampsurd. in the PC app i see the picture".
- Log: DroidCam Video opened with Media Foundation at YUY2 1280x720 30 fps, "live: first picture" - so the pictures came,
  but empty (zero YUV = flat green). DroidCam sends a picture only at the size its app is set to (free: 640x480).
- Fix (plugin/player/VideoCapture_win.cpp): isEmptyPicture() (one flat green over a 15x11 sample grid; a real green
  backdrop has noise). After the first picture the camera is watched ~1.2 s; empty only = that size is skipped (all its
  frame rates) and the next size is tried. All sizes empty = the first format is used anyway with a message to set the
  size in the phone app. Start timeout 8 -> 15 s.
- Tested: Windows / macOS CI build only. Not tested with DroidCam (owner).

---

## 2026-12-05 — Release 0.9.36 + Session 6f: the video editor (camera window EDIT tab) - Claude (Opus 5.5)

- Owner: "I'm missing user-friendly operation ... buttons instead of remembering keyboard shortcuts ... the video pop-up
  window to become the main video editor, so that cuts are easily possible there and can be reviewed". Proposal
  (RECORD / EDIT tabs, buttons for everything, guide line, EDIT VIDEO in the player) approved: "Yes, please do, and
  publish it right away".
- plugin/ui/VideoEditor.h/.cpp (new): picture at the playhead from StillFrames (VideoThumbs.h/.cpp: one large picture
  on a background thread, the newest wish wins) with CUT / BLACK / the other picture's name shown on it; a timeline of
  the whole take (ruler, pictures, blue other-picture blocks, hatched CUT / black BLACK, the marked part, the
  selected item, the playhead; click = go / select, drag = mark, drag the selected item's edges, wheel = zoom);
  buttons: |<, -5 s, < FRAME, PLAY / STOP, FRAME >, +5 s, >|; MARK START, MARK END, CLEAR MARK, ZOOM - / + / FIT; CUT,
  BLACK, RE-FILM, RE-FILM + SOUND, SHOW (list of the take's other pictures + my camera), ADD VIDEO; for the selected
  cut / picture: START < / >, END < / > (1/30 s), MAKE IT BLACK / MAKE IT A CUT or SYNC < / >, PREVIEW (3 s before to 3 s
  after, stops by itself), REMOVE / MY CAMERA; UNDO, REDO, SAVE MP4; the guide line + the last message.
- CameraWindow: RECORD / EDIT tabs (EDIT disabled while a take or RE-FILM films; the window grows to 880 x 800 at most
  within the screen when EDIT opens); the take's video player plays in the editor's picture area; a RE-FILM started in
  EDIT shows RECORD while it films and returns to EDIT (refilmDone). macOS FrameGrabber: exact picture for large
  pictures (tolerance 0 above 200 px wide), the lane's small pictures stay near.
- Player: EDIT VIDEO button (opens the camera window at EDIT, at the playhead); the VIDEO lane's strip says so; an X
  button on every correction removes it (UNDO brings it back).
- Tests (Linux): ui_snapshot VIDEO EDITOR PASS twice (tabs, MARK START / FRAME > x6 / MARK END by the buttons, CUT,
  END > x3 = +0.1 s, MAKE IT BLACK, REMOVE, SHOW CAM 2, SYNC > = +1/30 s, MY CAMERA, UNDO x9 back to the start; shot
  20e); the other failures are the known capture-dependent ones (AMPSURD AMP x3, PACK). recorder_test ALL PASS.
  The picture and playing need Windows / macOS (CI builds only): not tested with a real camera file.
- Owner asked for further suggestions: 13 proposed (see ROADMAP 3k6), waiting for his choice.

---

## 2026-12-04 — Release 0.9.35 + Session 6e: VIDEO editing phases 2 + 3 - Claude (Opus 5.5)

- Owner: "implement everything (phases 2 and 3), publish it, then we test; keep copies of earlier versions so that
  changes can be reverted". Earlier versions: every release stays on GitHub Releases (tags v0.9.x), and the code
  before the video work is kept as branch keep/before-video-editing (= 0.9.34). Inside the app, every video edit is an
  undo step and no file is deleted.
- Model (VideoEdit.h): ANGLES = other pictures of the take (camera2 / refilm / imported) with their start in camera
  video time; USES = parts where an angle is shown instead of the take's camera (addUse replaces what it covers;
  angle -1 = the camera again). Edit = cuts + angles + uses, handed to the muxers.
- Phase 2, RE-FILM (video punch-in): drag a part on the VIDEO lane > RE-FILM (picture only, or picture + sound). The
  take plays from 3 s before; the camera records a new file; with the sound the armed tracks are punched in / out
  at the part's edges (30 Hz timer, ~33 ms). The new file is placed by the wall clock of PLAY's start
  (PlayerRecorder::cameraTimeOfWallClock, the same sync as a take's first frame), shown for the part, and the video
  is saved again ~2.5 s after the end. STOP / REC ends it early (the part up to there).
- Phase 3:
  - CAMERA 2 in the camera window (off by default; its picture next to the first one): records with the video take;
    the file becomes angle "CAM 2" (start = difference of the two first-frame wall clocks; no undo step of its own).
  - Add a video (right-click the lane, or a part > Add a video...): its sound (VideoTools::readSound, 8 kHz mono) is
    lined up with the take's mix (findSoundOffset: note onsets in 5 ms steps, FFT cross-correlation, then 1 ms
    around the match; "sure" = how much the best match beats the next one). Phone videos are turned upright
    (Windows MF_MT_VIDEO_ROTATION, macOS preferredTransform).
  - Pictures on the VIDEO lane (VideoThumbs: a background thread, VideoTools::FrameGrabber - MF RGB32 / AVAssetImage
    Generator), the lane is 30 px high now. Other pictures shown as blue blocks with their name; right-click: the
    camera again / 1/30 s earlier / later / remove completely.
  - The camera window plays the take with its other pictures (a second muted VideoComponent, kept within 0.25 s;
    also the cameras that took over when the camera was switched during a take - before only camera 1 was shown).
  - Muxers: Windows AngleReader (seeks when > 3 s ahead), macOS AngleReader (a new AVAssetReader from the place); the
    other picture fitted into the saved picture, the screen box drawn over it.
- Files: VideoEdit.h/.cpp, VideoTools.h + _win.cpp / _mac.mm / _none.cpp (new), VideoMux.h/_win/_mac/_none,
  PlayerRecorder.h/.cpp, ui/VideoThumbs.h/.cpp (new), ui/Components.h/.cpp, ui/CameraWindow.h/.cpp, tests.
- Tests (Linux): recorder_test VIDEO OTHER PICTURES arithmetic (uses, lining up: 1.7167 s found for 1.7170 s with a
  duller, noisier copy - sure 0.82, unrelated sound 0.03; turning 90 / 180 / 270), on the take (undo / redo / no
  step), RE-FILM sync - ALL PASS. ui_snapshot VIDEO LANE (19v with CAM 2) PASS. Windows / macOS: CI builds only.
- NOT tested: anything with real cameras / phone files (Windows and Mac); two cameras at once on one computer (USB
  bandwidth); HEVC on Windows needs the HEVC Video Extensions; the turn direction of phone videos on Windows
  (MF_MT_VIDEO_ROTATION read as clockwise) is a guess until a real portrait phone video is tried.

---

## 2026-12-04 — Session 6d: VIDEO lane (cuts) + IN SCREEN REC - Claude (Opus 5.5)

- Owner: basic video editing in the player - a video track, cut parts out (the user chooses: picture + sound, or
  picture only), export. Phase 1 implemented (branch wip/video-track):
  - plugin/player/VideoEdit.h/.cpp (new, platform-independent): cuts in camera video time; normalise (same kind
    joined, a picture + sound cut wins over a picture-only one), frame fate (keep / black / drop), saved time,
    cutAudio (the sound's parts cut out with 5 ms fades, new start).
  - PlayerRecorder: the take's cuts (setVideoCuts = one undo step; gone with the video), song <-> video time.
  - Timeline: a thin VIDEO lane under the tracks when the take has a video (film strip, CAM 1 / CAM 2 where the
    camera was switched). Drag across it = a menu: "Cut picture + sound" / "Cut picture only (black)". Drag a cut's
    edges; right-click a cut = remove / change its kind. Ctrl+Z undoes.
  - PLAY skips picture + sound cuts (in the player and in the camera window, which shows black in picture-only cuts).
  - SAVE AS... MP4 VIDEO applies the cuts: VideoMux_win (frames dropped / black, re-timed, sound cut) and
    VideoMux_mac (the same in the compose pass, which now also runs when there are cuts only). The log lists the cuts.
- Owner: the camera window should be recordable by screen recorders, the user decides (off by default). IN SCREEN REC
  switch on the CAMERA row (remembered): off = the window (and the box) left out of screen recordings while a SCREEN
  is chosen (as before); on = included (Windows: SetWindowDisplayAffinity NONE - also OBS etc. see it; macOS: taken
  out of AMPSURD's own capture filter).
- Tests (Linux): recorder_test VIDEO CUTS arithmetic + on the take (undo / redo / no step when unchanged) PASS;
  ui_snapshot VIDEO LANE (19v) + IN SCREEN REC PASS. Windows / macOS: CI build; real video export with cuts NOT yet
  tried on a real camera file - owner test needed.
- Not in phase 1: frame thumbnails in the lane, moving a camera switch point (only ~1 s of overlap is recorded),
  video punch-in (phase 2), two cameras at once / phone video synced by sound (phase 3). Cuts apply to the saved
  video only, not to audio exports.

---

## 2026-12-03 — Release 0.9.34 - Claude (Opus 5.5)

- Owner: "please publish the version with the EQ presets" - 0.9.34 published (seven factory EQ presets). Windows files to be
  signed by the owner.

---

## 2026-12-03 — Session 6c: Marshall JCM800 amp (AMPSURD HG6) - Claude (Opus 5.5)

- Owner collected the 11 JCM800 NAMs (RunPod, 400 epochs, ESR 0.0014-0.0074; 14:00 = the repaired recording 0.0046).
  Built "AMPSURD HG6 Capture.ampsurdamp" like HG5 (one-off script, not in the repo): all 11 captures pass the check,
  every EQ sweep's loud part distorted -> the quiet part used, references 0.62 dB apart, GAIN 7:30-17:00 from silence
  at 7:00, loudness -5.9 dB from GAIN 2 to 8, tone filters fine. Neighbour similarity is lowest 13:00-15:00 (0.93 /
  0.89) - the raw recordings show the same, so it is the amp. Metadata Marshall / JCM800 + notice in every NAM and in
  amp.xml; READ ME like HG5 (189 IRs). Written to the owner's Marshall JCM800 folder and the Metal Pack folder.
  Not heard by ear.

---

## 2026-12-03 — Session 6b: seven factory EQ presets - Claude (Opus 5.5)

- Owner: add "In Your Face" (his file, unchanged) and six curves from his list to plugin/assets/eq. Written as
  .ampsurdeq: band 1 = low cut (off = 20 Hz), band 10 = high cut (off = 20 kHz), Q 0.707 for both (12 dB/oct, the slope
  is fixed), the listed bells in bands 2.., bands = bells + 2 (hidden bells flat at their default frequencies).
  Embedded by the existing CMake glob (BinaryData), listed by name in every EQ's EQ PRESETS menu.
- ui_snapshot FACTORY EQ PRESETS: 7 of 7 listed, 21 of 21 loads right (amp EQ 2, IR EQ 2, Global EQ: band count, cut
  frequencies, first bell's gain, EQ on). The other ui_snapshot failures are the known capture-dependent ones.

---

## 2026-12-03 — Session 6a: several corrections in one recording session (test) - Claude (Opus 5.5)

- Owner: "please test if repeated audio punch ins and outs / corrections are possible in one recording session".
  recorder_test 9b: a 6 s take; ONE playback pass with three punch-ins / outs (330 / 440 / 550 Hz) - all three heard
  where recorded; a second pass with the R key (the editor's REC path) punching 660 Hz inside the 440 Hz correction and
  silence over 5.0-5.4 s - both heard, the earlier corrections kept, 5 corrections in all; every join crossfaded (largest
  step 0.0205 <= 0.0281). Finding: one UNDO step = one playback pass with all its punches (the 2nd pass goes as a whole,
  then the 1st), not one punch. ALL PASS.

---

## 2026-12-02 — Release 0.9.33 - Claude (Opus 5.5)

- Owner: "please make and publish a new version right away" - 0.9.33 published (corrections on video takes, INPUT /
  OUTPUT sliders). Windows files to be signed by the owner. ui_snapshot: the IR map click test placed the click by whole
  pixels per box (21 boxes do not divide the width) - now by the exact box centre; ENHANCE check threshold 2 %.

---

## 2026-12-02 — Session 5z9: corrections on video takes; master row; website screenshots - Claude (Opus 5.5)

- Owner asked whether a video take's sound could be edited before saving (silence over a mistake, corrections);
  proposed punch-in like on audio takes with the video saved again as a new MP4 after each correction; owner: "yes,
  that is exactly the idea, please make and publish a new version right away".
- PlayerPanel::recordPressed: on a video take that is playing / paused (or with VIDEO off) REC is a normal punch-in
  (the old refusal "a correction would not match the picture" is gone); VIDEO on + stopped still starts a new video
  take. A punch-in clears savedTakeVideo (a new take asks before throwing the corrected sound away) and sets
  videoCorrectionPending; checkVideoTake() saves the video again (saveVideo(): a new timestamped MP4, the earlier
  one stays) once the player is stopped, the composite is rendered and nothing else is saving. Quitting waits for it
  (videoWorkPending; endVideoTakeForQuit stops the player). Corrections can also be made while the camera window's
  PLAY shows the take.
- Found while making website screenshots (first local GUI build in this container: minimal stand-in headers for
  Xrandr / Xinerama / Xcursor / XInput2 in ~/xh, JUCE loads the libraries at run time): since ENHANCE the INPUT /
  OUTPUT sliders were only 84 px (the value box inside left almost no track) - back to 108 px, buttons 2-8 px
  narrower; the IR map heading still said "25 = CAP EDGE" -> "0 = CAP CENTRE".
- Tests: recorder_test ALL PASS (new VIDEO CORRECTION: silence punched into a take with a camera file - before 0.200,
  in the correction 0.00000, after 0.200, the camera file kept). ui_snapshot ENHANCE check fixed (it compared runs of
  different lengths = different note positions). Not tested with a camera.
- Website: Metal Pack section (HG1-HG6 + OD1-OD8, 22 amps / 236 NAMs, EUR 39.95, coming soon), ENHANCE, video takes,
  189 IRs, new screenshots without brand names (an HG1 amp in the slot), effects screenshots removed; new
  partners.html (artists' signature tones with half of the net proceeds via affiliate links, sponsored offers for
  shops / brands, sales).

---

## 2026-12-02 — Release 0.9.32 - Claude (Opus 5.5)

- Owner: "yes please, thank you" (camera change during a video take + ENHANCE) - 0.9.32 published. Windows files to be
  signed by the owner.

---

## 2026-12-02 — Session 5z8: ENHANCE (quick help for a dull tone) - Claude (Opus 5.5)

- Owner asked whether an enhancer would make sense as a button next to ROOT / DOUBLER / FRANKENSTEIN; answered with
  SPARKLE / PICK / MUD + AMOUNT; owner: "Please implement this" - for users who do not want to work with EQs and IRs,
  everything on in one go, each part removable. Name: ENHANCE (owner; a generic word for this kind of effect).
- core Enhancer (docs/ENHANCE.md): SPARKLE = exciter (2 kHz band normalised by its level, the curve's distortion only,
  added above 3 kHz) + air shelf 4.5 kHz; PICK = transient shaper on the presence band (fast vs. slow power above
  1 kHz); MUD = dynamic cut at 300 Hz (steady when the tone is muddy as a whole, more while it builds up above the
  tone's 3 s usual share). Stereo-linked, no latency, off = bit-identical and idle, 20 ms fades.
- Plugin: parameters enhOn / enhAmount / enhSparkleOn / enhSparkle / enhPickOn / enhPick / enhMudOn / enhMud; after the
  gate, before DOUBLER and the effects; player 2 has its own. ENHANCE button in the master row (input / output blocks
  200 px, LIMIT room 66 px, to make room); EnhancePanel: ON, AMOUNT, SPARKLE / PICK / MUD buttons + sliders, what each
  part does now.
- Tuning on the NAM Core example captures through a dark AMPSURD IR (synthetic chords / notes): the first MUD with a fixed
  share limit cut nearly all the time on two of three captures - now relative to the tone's own usual share; PICK
  listening to the whole sound missed the attacks of a compressed high-gain capture - now above 1 kHz.
- Tests: tools/enhance_test (new, CI on both OSes) ALL PASS; ui_snapshot ENHANCE check written (opens from the master
  row, brighter when on, SPARKLE off less bright, off again as before) - compiled here, not run (no X11 headers in
  this container; CI builds it). Not listened to.

---

## 2026-12-02 — Session 5z7: changing the camera during a video take - Claude (Opus 5.5)

- Owner: "I was not able to switch to a different camera while recording video" - asked whether the picture must
  freeze or the first camera can run until the second is ready; approved the second ("Yes, let's try that").
- VideoCapture (both platforms): open / record / stop split into per-camera helpers (openInto, startInto, stopImpl,
  closeImpl, implOpen) and a shared part (player/VideoCapture_common.inl). switchWhileRecording(index): the new camera
  is opened and starts its own file while the old one keeps recording (blocking like a normal open: the window waits,
  the old camera's own threads keep writing); then it becomes the camera, the old one is stopped 1 s later (or at the
  next switch / STOP). getRecordedParts(): every camera file of the take with its first picture's wall clock. A failed
  switch closes the new camera and leaves the take alone (notice + status + log).
- Camera window: the camera picker stays enabled during a take; a switch replaces the preview at once (before the old
  camera is released), notice "CAMERA: <name>". Takes: the later files go into the take's Overlay.cameraParts (start =
  camera time of their first picture), with the screen box or alone; kept with the take's undo state; log line.
- Saving: Windows (VideoMux_win) reads the files one after another and cuts to the next at its first picture (the
  overlap is dropped); a later camera is decoded to NV12 and fitted into the first camera's size (bilinear, black
  bars). macOS (VideoMux_mac composeScreenBox) the same in BGRA; with camera parts the compose pass runs also
  without a screen box. Screen box / SWAP work as before on top.
- Not done: PLAY of the last take in the camera window still plays the first camera file only (the saved MP4 has all).
- Tested: Linux - VideoCapture.cpp compiles with and without the camera path; new recorder_test CAMERA SWITCH maths
  (which file plays when, kept in the take's state, a 4:3 camera fitted into a 16:9 take) run on its own: PASS.
  Windows / macOS code: CI builds only. NOT tested with real cameras (none here).

---

## 2026-12-01 — Release 0.9.31 - Claude (Opus 5.5)

- Owner: "yes, please implement and publish" - 0.9.31 published. Windows files to be
  signed by the owner.

---

## 2026-12-01 — Session 5z6: AMPSURD IRs 0 - 20 mm; Diezel Herbert amps (HG5) - Claude (Opus 5.5)

- Owner: "Can we add the missing IRs from 0 to 20 mm?" -> answered (the position formula of make_irs.py works below
  25 mm: brighter towards the cap, ~+4 dB at 5 kHz at 0 mm vs 25 mm), owner: "yes, please implement and publish".
- core CabIrModel: kMinMm 0 (kSetMinMm 25 = the original 144-file set), kColumns 21, kPeriod 40 (a row runs
  0 .. 100 .. 0); new ref prefix "ampsurd-ir4:"; "ampsurd-ir3:" (16-box map) still read: same sound, the layout
  moved onto the new map (point x + 5; each row's offset = x - q, q = its old place along the row -> same mm at the
  point in every row). Old "ampsurd-ir2:" points land on box (mm / 5). CabIrMatrix: period 40 when sliding;
  exported WAV level from the original 144 (0 mm exports peak at -0.55 dBFS); EXPORT ALL 189.
- Tests: cab_ir_test ALL PASS (new: old 16-box refs -> same sound and positions; 0 .. 20 mm finite, brighter, named
  P000mm..P020mm); ui_snapshot IR map checks moved to the 21-box map (not run here - no X11 headers in this
  container; CI runs it).
- Diezel Herbert (Mk I): 31 captures trained on RunPod (ESR 0.002 - 0.040); tone sweeps checked (T00/T13 within
  0.4 dB, CH2minus 1.3 dB). CH2plus 16:00 re-recording had inverted polarity (corr -0.78 with the first take; the
  builder saw "2.1 ms late") -> flipped back and retrained. Release folder "AMPSURD HG5 Captures" (CH1, CH2 MINUS,
  CH3; CH2 PLUS after the retraining): metadata (name, Diezel / Herbert, notice) in every NAM, maker / model / notice
  in amp.xml, READ ME like HG4; CH2 MINUS fades from silence (silenceFrom 0).

---

## 2026-11-30 — Session 5z5: Diezel Herbert recording projects; builder accepts CH2plus_ / CH2minus_ - Claude (Opus 5.5)

- Owner: recording projects for the Diezel Herbert (Mk I) like the earlier ones (the source from the beginning, every
  track the same 0..end). Made from the 5 Nov AMPSURD_NAM_captures.RPP / tone sweeps kits: "Diezel Herbert NAM
  captures.RPP" (11 GAIN positions 7:30-17:00) and "Diezel Herbert tone sweeps.RPP" (T00-T13), folders CH1, CH2minus,
  CH2plus (channel 2's +/- voicing switch), CH3; Mid Cut off, V2 (Master Volume 2) off. Saved to the owner's
  NAMs\Diezel Herbert folder. CH1 has no gain knob (Volume only): owner asked whether one NAM is enough - answered
  yes, asked whether to change the project.
- Builder (AmpProfileFile): a sweep name's channel prefix is any "ch..." token before "Tnn" (was "ch" + digits only),
  so CH2plus_T00_ref_all_noon is read. Tested: ui_snapshot AMP BUILDER CAPTURE CHECK PASS (4 known failures as before).

---

## 2026-11-30 — Release 0.9.30 - Claude (Opus 5.5)

- Owner: "please publish latest version" - 0.9.30 published. Windows files to be
  signed by the owner.

---

## 2026-11-29 — Session 5z4: STOP during long video takes, video saving visible in the log - Claude (Opus 5.5)

- Owner (0.9.29): "after a longer recording the stop button does not react at all ... now I could close but the
  recording doesnt seem to have been saved". His log + folders: take 20:49:51 - 21:18:45 (28:54, 52045 camera
  pictures, 25050 screen pictures, 88 box states, window maximised: preview shape 2.45); no MP4 by 21:24, nothing in
  the log after 21:18:46 (saves never wrote anything to the log). The 29-minute take at 14:12 (0.9.28) has no MP4
  either. Shorter takes the same evening were saved. The camera window could only be closed when no take was
  running, so the take had ended at 21:18:45 - why STOP did not act earlier is NOT known (no log of the presses).
- Changes: a running video take is stopped at once by REC / STOP in the camera window, REC / STOP in the player,
  the player's STOP and Space (before every other check - before, a busy player refused REC / STOP); closing the
  camera window during a take stops + saves it (camera closed 3 s later); the camera window is refreshed also with
  the player panel closed (REC / STOP text, blink, title); no full-window repaint every tick while recording.
- Log: every REC / STOP press with the state, "the player stopped recording", each save (size of the camera file,
  sound mixed in N s, every 10 %, saved in m:ss / FAILED and why), and "AMPSURD's window did not respond for N s"
  (editor timer gap > 2 s). Save progress shown as SAVING THE VIDEO... N %.
- Files: plugin/ui/Components.h/.cpp, plugin/ui/CameraWindow.cpp, plugin/PluginEditor.h/.cpp.
  Tested: Linux build, ui_snapshot (only the 4 known capture-dependent failures). Not run with a camera.

---

## 2026-11-29 — Release 0.9.29 - Claude (Opus 5.5)

- Owner: "please publish the corrected ampsurd version. thanks" - 0.9.29 published. Windows files to be
  signed by the owner.

---

## 2026-11-29 — Session 5z3: video takes: saved when stopped with the player closed, quitting waits, blinking REC + tracks in the camera window, TWO PLAYERS off at start - Claude (Opus 5.5)

- Owner: "I have recorder a 25 minute long video. I could switch of that recording screen and the video did not
  get stored." His log + Takes folder: take 15:29:57, the sound stopped 15:53:21 (STOP / Space with the player panel
  closed), but the camera kept recording until the camera was switched off at 15:54:29 (44180 pictures) and the
  screen until 16:02:02, when the app was closed - "Screen box attached" is the last log line (the player's
  destructor), the save never started. The raw files are intact (Video / Screen / Take / Track / Input 2 track
  2026-11-29 15-29-57 / 15-53-2x).
- Cause: the "STOP ended the video take" check ran only in PlayerPanel::refresh(), which the editor calls only while
  the player panel is shown. New PlayerPanel::checkVideoTake(), called every tick also while the panel is closed.
- Quitting (X, Alt+F4, system quit) while a video take records, waits for its camera file or its MP4 is being made:
  the take is ended, a box says the video is being saved and AMPSURD quits by itself when it is saved; QUIT NOW (the
  video is lost) / DON'T QUIT. (AmpsurdWindow::closeButtonPressed -> systemRequestedQuit, QuitWhenVideoSaved.)
- Owner (same afternoon): "the stop button did not react" (same cause - the take was never finished; a REC / STOP
  press on a stopped take that still records now finishes it), "clear indication on the pop up window that
  recording is in progress, it could blink" - the camera window's RECORDING m:ss tag is bigger and blinks (500 ms,
  like the main window's REC button), a red frame around the picture blinks with it, the window title says
  "RECORDING m:ss"; "the option to mute inputs / arm and unarm recording from there" - a TRACKS row: ARM GUITAR /
  INPUT 2 (PLAYER 1 / 2; while recording = that track punches in / out) and INPUT 2: LISTEN / MUTED (window 678 px
  high); "2 player mode should NOT be default" - the twoPlayers parameter is no longer taken from presets or the last
  session (restoreState keeps the current value; it starts off).
- Rescue of the lost take for the owner: ffmpeg command from the raw files (camera WMV + screen MP4 at +0.30 s in a
  fixed box + Take / Input 2 take, the latter delayed 94.525 s from the file lengths; no backing).
- Files: plugin/ui/Components.h/.cpp, plugin/ui/CameraWindow.h/.cpp, plugin/PluginEditor.h/.cpp,
  plugin/PluginProcessor.cpp, plugin/standalone/StandaloneApp.cpp.
  Tested: builds (Linux); not run with a camera (Windows / Mac CI builds it).

---

## 2026-11-28 — Release 0.9.28 - Claude (Opus 5.5)

- Owner: "release pleas ethe latest version" - 0.9.28 published. Windows files to be
  signed by the owner.

---

## 2026-11-28 — Session 5z2: pedal file dialog remembers its folder

- Owner: "always when i open the pedal menu, i am redirect to some old pack folder. Can you ensure the app
  remembers the last visited pedal folder or starts with something neutral?"
- PedalChain::chooseFile now starts in the settings value `lastPedalFolder` (saved when a pedal is picked in
  the dialog), else in Documents. It no longer starts in the current pedal's / amp's folder (often a pack folder).
- Files: plugin/ui/Components.cpp. Tested: builds; ui_snapshot unchanged (dialog itself not opened in tests).

---

## 2026-11-28 — Session 5z: AMPSURD IRs map - frame, point follows its row, rows jump - Claude (Opus 5.5)

- Owner: a grabbed row framed in white (may vanish at once or after a few seconds); a chosen point moves with
  its row left / right at its exact place in the box; other rows jump when one is moved up / down.
- plugin/ui/CabIrMatrix.*: white 2 px frame around the held row (name + boxes) while held (name pressed,
  sideways drag on the boxes, < > arrows flash it); stays 1.5 s after release, fades over the last 0.4 s.
  setOffset(): the chosen point in the slid row (lround(y) == row) moves by the slide; if that place is off
  the map, the same position further along / mirrored (the row repeats every 30 boxes) is used, otherwise it
  stops at the edge. moveRow(): every row animates from its drawn place to its new one (260 ms ease-out with
  overshoot). Driven by a juce::VBlankAttachment (the IR timer stays 30 Hz).
- Tests: ui_snapshot 38 PASS + the 4 known capture-dependent FAILs; the rows test now checks the point goes
  along (45 mm kept, x 4 -> 6; x 14.3 -> 11.3). New shot 22c_ampsurd_irs_row_held.png (frame checked). The
  up / down jump is time based and was not seen moving (only the code path ran).
- Not released.

---

## 2026-11-26 — Release 0.9.27 - Claude (Opus 5.5)

- Owner: "make it please more apparent and publish all changes" - 0.9.27 published. Windows files to be
  signed by the owner.

---

## 2026-11-26 — Session 5y: pedal menu visible; test-build releases - Claude (Opus 5.5)

- Owner (screenshot): the pedal's menu "behind this vertical bar" is hidden too much. Cause: in EDIT the pedal row
  (BEFORE THE AMP, two pedals, AMP -> GATE / THRESHOLD / DECAY) is ~790 px wide, so each pedal had ~108 px: LEVEL and ON
  took it all and the name button (= the menu) shrank to a sliver. Now two rows: BEFORE THE AMP (pedals, each name at
  least 112 px) and AFTER THE AMP (GATE, THRESHOLD, DECAY); the EQ graph is 34 px lower. A button that opens a menu
  draws a drop-down triangle at the right (LookAndFeel property "menuArrow"; the embedded Inter subset has no arrow
  glyph); the tooltip starts with "Click: pedal menu ...". Checked in ui_snapshot shots 23 / 04 (the 4 known
  capture-dependent failures unchanged).
- The owner could not download Actions artifacts (only when signed in to GitHub). build-windows.yml got a test_build
  input: a pre-release "test-<commit>" (--prerelease --latest=false; the update check reads its tag as 0.0.0). The first
  test run was cancelled because the owner asked to publish everything (0.9.27).

---

## 2026-11-26 — Session 5x: Windows camera via Media Foundation (Canon EOS R50, OBS Virtual Camera) - Claude (Opus 5.5)

- Owner: Canon EOS R50 (USB webcam mode, live in the Windows Camera app) and OBS Virtual Camera listed but "The camera
  could not be opened (in use by another app, or no permission)"; the regular webcam works.
- Traced: CameraWindow -> VideoCapture::open(index) -> juce::CameraDevice::openDevice(index, 320, 240, 1280, 720) =
  JUCE's DirectShow camera (juce_CameraDevice_windows.h), device picked by its position in the DirectShow list.
  selectVideoSize() accepts only a capability inside 320x240..1280x720 (largest area, fps and format ignored); a camera
  offering only 1920x1080 (Canon documents 1920x1080 30 fps for the R50's webcam mode; OBS Virtual Camera at a 1080p
  canvas) has none, so the constructor returns before the camera is touched, openDevice gives nullptr without any
  code, and AMPSURD showed its guessed "in use / no permission" text. (Most likely root cause - fits both failing
  cameras; not yet confirmed on the owner's PC, the new log will show the advertised formats.)
- New plugin/player/VideoCapture_win.cpp (VideoCapture.cpp stays for macOS / Linux): list from Media Foundation
  (MFEnumDeviceSources, device path = symbolic link as the stable id) + DirectShow-only cameras from JUCE's list
  (matched by name); opened with MFCreateDeviceSource + source reader (advanced video processing -> RGB32 for the
  preview, MJPEG / YUY2 / NV12 converted). All advertised formats logged; order: >= 23.5 fps, then the largest size up
  to 1280x720 (as before), else the smallest larger one, fps nearest 30, NV12 > YUY2 > MJPG. Open = the first live
  picture arrived (8 s limit); a failing format -> the next (up to 6); E_ACCESSDENIED = permission, sharing violation /
  busy / device in use / preempted / HW MFT failed to start streaming = in use, invalidated / not connected = gone -
  each with its own message; anything else "The camera could not be started (the log has the details)" + the code in
  the log. Own preview component (software images, 30 Hz). Video takes: Media Foundation sink writer, WMV3 at up to
  1280x720 like before (fallback H.264 MP4), first-frame time from the sample's capture time stamp.
- Fallback: DirectShow-only cameras, or Media Foundation failing for another reason -> JUCE DirectShow with the size
  range widened (1280x720, 1920x1080, any); its DirectShow formats logged (own probe); open only with a picture (6 s).
- Switching releases the old session first (thread ended, source shut down; a source that blocks is shut down to end
  the read); a failed open leaves nothing open and clears the picker, so the same camera can be chosen again; a camera
  that stops later shows why and is released. macOS: same messages / retry / log lines (JUCE gives no codes there).
- Log (category Video): camera list with backends, device path, formats, the chosen one, codes, take start / end.
- Tested: Windows (MSVC) + macOS CI builds and tests green (run 45889359871), Linux build. NOT tested with any camera
  (no camera here): the owner tests the build (R50, webcam, switching, OBS Virtual Camera).

---

## 2026-11-25 — Release 0.9.26 - Claude (Opus 5.5)

- Owner: "1 - grey out, 2 - yes" - 0.9.26 published. Windows files to be
  signed by the owner.

---

## 2026-11-24 — Session 5w: tuner P1 / P2 chosen by hand; AMPSURD capture names - Claude (Opus 5.5)

- Owner: the tuner title "TUNER - PLAYER 1/2" switched on its own (it followed the louder input) and ran under
  MUTE OUTPUT. Now the title is just "TUNER"; with TWO PLAYERS active a P1 / P2 button (same style as the amp slots'
  P1 / P2) sits next to it and chooses whose guitar the tuner listens to. No automatic switching (tunerEnv removed);
  default P1, the choice stays while TWO PLAYERS is on/off. Switching clears the shown note.
- tools/nam_training/rename_to_ampsurd_names.py: one-off tool that gave the release pack AMPSURD's own names
  (HG1 Mesa Dual Rectifier, HG2 EVH 5150 III, HG3 Peavey 6505+ 112, HG4 Framus Cobra; OD1..OD8 pedals); the real gear
  is only named as "captured from" in READ ME / notice / gear_make + gear_model. Weights and amp data unchanged
  (checked: 194 NAMs, 17 amps, the artist pack).

## 2026-11-25 — Session 5w: PAN greyed out in Frankenstein - Claude (Opus 5.5)

- Owner: "1 - grey out, 2 - yes" - the amps' PAN slider, value and label are greyed out while Create Frankenstein is
  on (tooltip says why); the setting comes back when it is switched off. Then released (see above).

---

## 2026-11-24 — Session 5v: Create Frankenstein is mono - Claude (Opus 5.5)

- Owner: "Frankenstein should only be mono". Engine: in TONE mode the split uses each amp's level gain without PAN
  (left = right); in NOTES mode every amp is centred while the routing is active. PAN settings are kept and work again
  when Frankenstein is off; switching uses the existing 30 ms Frankenstein crossfade / NOTES dip.
- engine_test "PAN + Frankenstein": left = right = mono output for PAN 0/0, -60/+60, -100/+100 (diff 0 after the fade-in).
  The MIX loudness check fails (0.87 dB) with the Cobra captures used here - the same without this change.
- Not changed: the PAN knobs stay visible in Frankenstein (they just have no effect there).

## 2026-11-21 — Session 5u: Peavey 6505 run stopped (RunPod credit), RunPod cost check - Claude (Opus 5.5)

- 6505+ 112 combo: 32 recordings checked (CH1 rhythm / crunch (7:30 empty, removed) / lead; all fine; 16:00 = 17:00 on
  the rhythm sets). Tone sweeps: CH1 usable (crunch on, ~8:00, quiet sweep used, references 1.46 dB apart); lead
  sweeps re-recorded at PRE minimum and reamp -20 dB (CH3_T*): cuts now -13 (mid) / -10 dB (treble), mid max +1 dB,
  references 0.95 dB. 6505+ has independent EQ per channel (manual).
- Training run (11 x 3 asked) rented only 8 machines and all stopped at 21:11 local: RunPod balance reached zero
  (-$0.15). No .nam finished - the run is lost (recordings stay on Drive).
- Owner asked where his $40 went: billing explorer = runs since 8 Nov ($4.9 + $5.0 + $15.5 + $8.2 + ~$6). Machines did
  switch off; my estimates were wrong - 3 trainings on one GPU took 3.5-4 h (finish times of the .nam files), 2 take
  ~1-1.5 h. train_amp.ps1 default -PerMachine 2 (was 3). Advice: top up >= $20, rerun 16 x 2 (~$12-15).
- Rerun rented 8 machines again, machines 9-11 refused (400 Bad Request; likely an account spend-rate / machine
  limit). Owner: limit future work to 8 machines - train_amp.ps1 caps -Machines at 8 and says how many recordings are
  left for the next run. Owner topped up $50. Morning: 24 of 32 done, the last 8 (lead 10:00-17:00) on 4 x 2.
- Owner approved a shared work queue (option 2 of 2): pod_job.sh no longer gets fixed parts - SLOTS (= -PerMachine)
  workers per machine each claim the next recording that is neither finished (.nam on Drive) nor taken (claims/<rec>__
  <pod>_<k>; after marking, wait 20 s, the earliest mark wins, the others give it up; flock on the machine), train it
  (train_batch.py --tag _w<k>), upload at once, and take the next until the queue is empty; then the machine switches
  off. train_amp.ps1: default -Machines 8 (cap 8), empties claims/ before a run, ETA = current recordings + waiting
  recordings / (machines x 2) x time per recording (eta file now "<left> <per recording>"); per-recording summaries in
  NAMs/summaries/. Tested here with a fake rclone / trainer: 3 machines x 2 on 7 recordings - each trained exactly once,
  all workers ended. Not yet run on RunPod.
- 6505 done (old fixed-parts job, PC on): 32 captures; ESR rhythm 0.005-0.011, crunch 0.007-0.016, lead 0.014-0.039.
  Built Peavey 6505+ 112 CH1 RHYTHM (7:30-17:00), CH1 CRUNCH (8:00-17:00), CH2 LEAD (7:30-17:00): rhythm / crunch
  with the CH1 sweeps (references 1.46 dB apart), lead with the re-recorded CH3_T* sweeps (0.95 dB). Saved to the
  owner's "6505 112 combo 60w" folder. Window quirks seen: "33/35 of 32 trained" (Drive can hold two files with the
  same name - an upload raced the last one) and "epoch 400/400" shown for ~35 min before the end.
- Overdrives (first run with the shared queue, 17 recordings on 8 machines): the window showed "starting" for 40 min
  although the machines trained (pod log: "training 1 takes DigiTech Bad Monkey BOOST.wav" 3 min after start). Cause:
  status() read the name with 'training [^ ]* (' - pedal file names contain spaces, so no status was written. Fixed
  (name up to " (<E> epochs"); applies to machines started from now on. Training itself unaffected.
- Overdrives done (17 trained, ~2.5 h, the queue gave the 17th to a free slot): ESR 0.0002-0.0039. Final folder
  "Ampsurd Pedal Capture Overdrives" (16 + the 2 Gerhat TONE3000 captures, both Klon "K" mod captures left out), metadata
  with settings / description / per-maker notice, READ ME - Overdrive pedals.txt; sent as Overdrives final.zip into _Final.

## 2026-11-18 — Session 5t: Framus Cobra CH3 recordings; training script moved to RunPod API v2 - Claude (Opus 5.5)

- Owner sent CH3.zip (Framus Cobra CH3, 11 recordings 7:30-17:00). Checked: right length, no clipping (peak -2.3 dB),
  constant timing (start = end, 23-25 samples), replicate ESR 0.0001-0.0024 except 7:30 0.0089 (a 0.8 dB level drift
  between start and end - warm-up; 0.0004 after level match), little below 15 Hz (0.01-0.4 %).
- train_amp.ps1 uploaded the recordings, then failed: "rest.runpod.io" no longer resolves (also at 8.8.8.8). RunPod
  moved to REST API v2 (https://api.runpod.io/v2). Ported train_amp.ps1 (list = {pods:[...]} and inactive ones left out;
  create: image / disk / env / cmd / cloud / gpu {id, count, minVcpuCountPerGpu}, one GPU type per request, tried in
  order; response gpu.id / cost; a network error no longer says "check the API key"), pod_job.sh and
  finish_and_upload.sh (DELETE /v2/pods/{id}, stop = POST /v2/pods/{id}/action {"action":"stop"}). Written from the v2
  docs, not run from here (RunPod is not reachable from the Claude workspace) - the owner's run is the test.
- The v2 run works (4 machines: 3x A40 $0.59/h, 1x L4 $0.69/h; machine 4 at epoch 145 after 33 min), but the PC window
  showed "epoch 0/400" and "6 of 11 trained". Causes: the epoch was read only as "Epoch N/400", which the progress
  bar does not print; rclone lsf --include "*.nam" also listed folders (status/ + the machines' _work_* folders), and
  upload / -Collect copied the trainer's checkpoints in nams/_work_* too. Fixed (owner: "yes"): epoch from "Epoch N"
  or the newest checkpoint of the current lightning_logs/version_N, whichever is further (tested with a mock folder);
  --files-only and "/*.nam" (top level) everywhere. Applies to runs started from now on.
- CH2 (11 recordings 7:30-17:00) checked before training: all fine (replicate 0.0002-0.0022, no clipping, little
  below 15 Hz). Trained the same evening, 4x A40.
- 2026-11-19: owner sent the 22 .nam files + the Cobra tone sweeps (CH1-3, T00-T13). ESR CH2 0.015-0.051, CH3
  0.010-0.040 (high gain). Framus Cobra CH3.ampsurdamp built (7:30-17:00, fade from 7:00; 9 sweeps used the quiet
  version) and saved to the owner's Framus Cobra folder. CH2 refused by the builder: NAM's gain estimate 7:30 0.25 >
  8:00 0.19 (tolerance 0.05) - the recordings' levels rise in order (rms -36.5 / -32.8 / -30.8 dB), so the names are
  right; the estimate wobbles near clean. Owner chose to include all 11 ("yes, please build it"): built once with the
  gain-order check switched off in a local copy (repo unchanged; the check runs only when building). Saved next to CH3.
- 2026-11-20/21 Framus Cobra CH1: 11 recordings checked - 7:30 / 8:00 / 10:00 had level changes inside the file
  (replicate 0.03 / 0.15 / 0.35: 10:00 first ~10 s +4 dB, 8:00 first ~80 s -2..-3 dB); owner re-recorded 8:00 and 10:00
  (now 0.004 / 0.001) and left 7:30 out. Trained 10 on RunPod; ESR 0.003-0.009 up to 14:00, 0.022-0.023 at 15-17.
  Framus Cobra CH1.ampsurdamp built (8:00-17:00, fade from 7:00; 5 sweeps used the quiet version), saved to the
  owner's Framus Cobra folder.
- Owner: "gainy noise" at Cobra CH1 GAIN 8:00-9:00 when the guitar goes quiet, gone at 10:00 (mix2/mix3 clips, gate
  off). Noise = tones at 1550 / 1950 Hz (50 Hz mains harmonics) in the input; level -75 dB at 8:00, -79 at 9:00, -97 at
  10:00. Cause: the AMPSURD amp evens the volume over GAIN (calibrateMorph: each step raised to the noon capture's
  loudness) - 8:00 is ~16 dB quieter than noon, so its hum is raised too; and the 8:00/9:00 captures pass ~9 dB more
  of that range at very low levels. Checked against the real recordings (training input rendered through the
  captures, 1.4-2.1 kHz by input level): model = real within 0.0-1.4 dB at 8:00/9:00 (-2.5 dB at 10:00 for the
  quietest frames) - the captures are faithful, the real amp does the same. No retraining; advised finding the hum
  source (guitar volume down / cable out / USB, ground) and the gate.
- Framus Cobra CH1 v2.ampsurdamp (owner: start at 10:00, below only rising volume): captures 10:00-17:00 + CH1 sweeps,
  silenceFrom=0 added by hand - GAIN 7:00-10:00 fades from silence up to the 10:00 capture. Saved next to CH1.
- Owner: v2 "is better". Mesa Dual CH1 CLEAN noisy at 8:00 too: 8:00 capture removed from the 14 Nov file (GAIN line and
  .nam out of amp.xml / the zip; silenceFrom=0 was already set) - GAIN now fades from 7:00 up to 9:00. Saved as
  Mesa Dual\CH1\Dual CH1 CLEAN.ampsurdamp (also over the old copy in Mesa Dual\_Final).
- Dual CH2 RAW: 8:00 removed the same way (9 Nov file, silenceFrom=0 already set) - GAIN fades 7:00 -> 9:00. Replaced
  in Mesa Dual\_Final.
- Owner asked for a kept table of which NAMs each final amp holds, and the NAMs next to the amps in subfolders, named
  "<amp> <CH> <MODE> GAIN hhmm.nam". Mesa done: the 8 finals in _Final\Ampsurd Amp Capture Mesa Dual Rectifier 100W Head
  ("Dual CH2 RAW old" skipped) unpacked, 81 NAMs copied out of the .ampsurdamp files themselves into "<amp> NAMs"
  folders + "_NAM list Mesa.csv" (GAIN, new / original name, TONE3000 or RunPod, ESR, checksum); delivered as
  Mesa NAMs.zip for the owner to unpack. Table kept in the project as claude/FINAL_AMPS.md.
- Owner approved new folder names and asked for all 3 amps: "<Amp> NAMs" (Mesa Dual Rectifier / Framus Cobra /
  EVH 5150 III) with subfolders "<Amp> <CH> [MODE]"; 14 finals, 145 NAMs, one zip + csv per amp placed in each amp
  folder in _Final for the owner to unpack. Framus Cobra CH1 in _Final is v2 (10:00-17:00).
- Naming check of _Final (146 .nam) found: short Mesa amp names, "Framus Cobra CH1 v2" shown, mixed folder spelling,
  a leftover "Dual CH2 RAW old", pedal typo. Owner approved fixes + legal metadata with terms of use (free for own
  music incl. commercial; files not to be sold / redistributed). Owner uploaded _Final.zip; returned as _Final new.zip
  (written next to _Final on the PC): renamed folders / amp files / shown names / pedals, metadata + notice in all 146
  loose NAMs and all NAMs inside the 14 amps, maker / model / notice in amp.xml, NOTICE.txt per folder. Checked: weights
  identical to the originals, amp NAMs = loose copies, all 14 amps pass ampsurd_amp_check. Tool kept as
  tools/nam_training/finalize_release_folder.py. Saved tones pointing at the old _Final amp paths will not find them.
- Owner plans to sell the captures: "free of charge" in the terms replaced by "... including commercial releases, without
  paying any royalties or further fees to AMPSURD." Folder rebuilt, sent again as _Final new.zip.

## 2026-11-17 — Release 0.9.25 - Claude (Opus 5.5)

- Owner: (Bluetooth fix, asked to release as 0.9.25) "yes please" - 0.9.25 published. Windows files to be
  signed by the owner.

---

## 2026-11-17 — Session 5s: macOS 27 Bluetooth crash - Claude (Opus 5.5)

- Owner sent a Mac crash report: AMPSURD 0.9.24, macOS 27.2 (Mac17,2), closed 15 s after launch. EXC_CRASH (SIGABRT),
  namespace TCC: "must contain an NSBluetoothAlwaysUsageDescription key". Crashing thread is TCC's reply queue, so the
  caller is not in the report; AMPSURD's own code uses no Bluetooth - most likely CoreMIDI (Bluetooth MIDI) or the
  CoreAudio device list.
- Owner approved the fix ("yes please"): plugin/CMakeLists.txt BLUETOOTH_PERMISSION_ENABLED TRUE + text (JUCE writes
  NSBluetoothAlwaysUsageDescription into Info.plist on macOS too). Checked: cmake picks it up; Linux standalone builds.
  Not tested on macOS 27 - released as 0.9.25 for the owner to try.

## 2026-11-15 — Release 0.9.24 - Claude (Opus 5.5)

- Owner: "(asked whether to publish the video REC fix + builder change as 0.9.24) "Yes please."" - 0.9.24 published. Windows files to be
  signed by the owner.
- Website (index.html) reviewed against the release notes 0.9.10-0.9.23: Two players and video takes linked in the
  top "New:" line; added PEDAL 1 / 2 and P1 / P2 on the slot, COPY / PASTE TONE, guitar input choice, INPUT 2
  LISTEN / MUTED, video from the playhead + seek bar, F11 full screen. FAQ not changed.
- Dual CH1 PUSHED.ampsurdamp built (owner: "please treat 07-09 with 0 to 100% volume of 09"): the 9 retrained
  captures 9:00-17:00 (8:00 left out, -40.6 dB) + the CH1 tone sweeps; silenceFrom=0 added to amp.xml by hand, so GAIN
  fades from silence at 7:00 up to the 9:00 capture. Builder notes: the all-noon references differ by 1.03 dB;
  treble 15:00 / max used the quiet sweep. Saved to the owner's Mesa Dual\CH1 folder; not yet played by the owner.

---

## 2026-11-14 — Session 5r: a new video take while the last one is saved - Claude (Opus 5.5)

- Owner: "Once I have stopped recording video, I cannot restart recording." His log + Recordings folder: a 24-minute
  take (22:23-22:46) whose MP4 (662 MB) took until 22:51 to make; startVideoTake() refused REC the whole time
  (videoSaving), and the earlier REC press during saving only said "not saved yet - press again within 3 s". Twice
  he restarted the app right after a save.
- Fix (plugin/ui/Components.cpp / .h): saving = mixing the sound (seconds; `videoMixing` blocks REC, the take's files
  must stay) + making the MP4 from that copy on a low-priority thread (`videoSavesRunning`, `videosBeingSaved`).
  REC during the MP4 counts the take as saved (no REPLACE prompt) and starts a new take; the finished save of the old
  take only updates the status line while a new one records; the camera window's "SAVING THE VIDEO..." is cleared
  when the new take starts. Several MP4s can be made at once.
- Tested: Linux build + recorder_test ALL PASS. Video exists only on Windows / macOS: untested there (CI builds).
  Risk to watch: making an MP4 while recording uses CPU (low priority) - dropouts in the log during such a take.

## 2026-11-14 — Session 5q: amp builder uses the quiet sweep when the loud one clips; CH1 capture checks - Claude (Opus 5.5)

- Owner: the loud part of a tone sweep may clip - the quiet sweep (20 dB lower) is there for that. AmpProfileFile
  build(): peaks measured separately before / after 13.5 s; a clip in the loud part -> ToneSweep::analyse(...,
  forceQuiet = true) and the report says "the loud sweep clips - the quiet one was used"; only a clip in the quiet
  part still stops the build. docs/AMPSURD_AMP.md.
- Owner's Mesa Dual CH1 CLEAN amp built with it (GAIN 8:00-17:00, BASS / MID / TREBLE 5 positions each; treble
  15:00 and max from the quiet sweep; references differ by 1.03 dB) and delivered.
- Capture checks for the owner: list of captures by trainer (.nam metadata: TONE3000 vs rented NAM trainer) - Claude
  Doc + claude/CAPTURE_TRAINING.md (20 rented, 129 TONE3000). CH1 recordings consistent (length, timing, replicate
  ESR <= 0.003); PUSHED 11:00-17:00 carry 15-23 % of their energy below 15 Hz (others < 1 %) - matches the poor
  training there (ESR 0.05-0.16). Delivered high-passed copies (4th-order Butterworth 25 Hz, causal so the timing
  blips stay put) for retraining.
- PUSHED retrained from the filtered copies on RunPod (5 machines x 2, 400 epochs, ~65 min, ~$3). ESR 8:00-11:00
  0.001-0.004 (was 0.004-0.053), 12:00 0.035 (0.101), 13:00-17:00 0.066-0.076 (0.12-0.16): all better, the top
  settings still weaker than the rest. PUSHED 8:00 still -40.6 dB.
- Website (index.html, outside the repo): player section updated for 0.9.17-0.9.23 - INPUT 2, track strips (VOL /
  PAN / ARM, punch a track in / out while recording, R / Space), WAV 24-bit default, SCREEN BOX + SWAP, full screen
  button, a new TWO PLAYERS block, a noise gate per amp; both player screenshots rendered again (AMPSURD_WEB_SHOTS;
  the headless DROPOUTS counter painted out); old "New" tags removed. Checked in Chromium at 1280 / 390 px (no
  sideways scroll). The owner uploads it to /public_html.
- CI: the release Mac job takes 56-60 min; the session's CI watcher cancelled anything past 55 min as "stuck" -
  limit raised to 100 min (3 needless Mac restarts of the 0.9.23 release).
- Tested: ui_snapshot AMP BUILDER CAPTURE CHECK PASS (loud-only clip builds with the quiet sweep, a clip in both
  stops); amp_profile_test ALL PASS. ui_snapshot has 5 capture-dependent failures with the current attachment
  captures (MUTE, PEDALS, AMPSURD AMP FROM SILENCE, AMPSURD AMP, PACK) - the same 5 on main without this change.

---

## 2026-11-14 — Release 0.9.23 - Claude (Opus 5.5)

- Owner: "Please implement and publish all changes" - 0.9.23 published. Windows files to be
  signed by the owner.

---

## 2026-11-14 — Session 5p: video takes lighter on the CPU - Claude (Opus 5.5)

- Owner: "Please implement and publish all changes" (the full screen fix + the two proposals against pops in video
  takes with several amps).
- Video below the audio: the Windows screen thread runs at THREAD_PRIORITY_BELOW_NORMAL, the macOS screen queue at
  QOS_CLASS_UTILITY - the amps' helper threads come first.
- Windows' own (software) H.264 encoder for the screen: 2 worker threads, fastest setting (ICodecAPI
  AVEncNumWorkerThreads / AVEncCommonQualityVsSpeed 0). The graphics card's encoder is unchanged.
- The slow GDI way (desktop duplication gives no picture - his docking-station screen): at most 1280 x 720 and 10
  pictures a second (recordSize(..., light), kLightFramesPerSecond); a recording already running keeps its size.
- A dropout during a video take names it in the log ("at the same time: a video take ... if it pops: ECO on some
  amps or buffer 1024 while filming").
- Not done (not asked yet): removing the video viewer for OPEN VIDEO.
- Tested (Linux): recorder_test ALL PASS (VIDEO SIZE: the GDI way 1280x720); Windows / macOS code built by CI only;
  not tested on his PC.

---

## 2026-11-13 — Session 5o: full screen that stays - Claude (Opus 5.5)

- Owner (0.9.22, Windows, two screens on a docking station): the maximised window goes back to normal by itself as
  soon as anything on the other screen is clicked; the window's - / full screen / X buttons and the Options button
  (top left) are then gone; the second screen often went dark (docking station reconnected). F11 too, until anything
  else is touched.
- Cause: full screen used JUCE's kiosk mode (title bar hidden, the window covering the whole monitor). JUCE on
  Windows ends kiosk mode whenever the app loses focus (WM_ACTIVATEAPP) - without telling AMPSURD, so the title bar
  stayed hidden. A borderless window covering a whole monitor is also what Windows treats as a full-screen app
  (display mode / "fullscreen optimisations"); likely what upset the dock's screen (not proven).
- Fix: full screen = the window fills the screen's usable area (Displays::userArea: the taskbar / Dock stays), title
  bar, its buttons and Options kept; no kiosk mode, nothing ends it but the user (the same button, a double click on
  the title bar, F11, Esc). The EXIT FULL SCREEN button is gone (the title bar's button does it). Same on macOS.
- Owner asked whether video on a separate core would stop the pops during video takes with several amps. His log:
  the blocks take ~10-11 ms of 10.7 ms (512 samples) with 4 amps (AMPSURD amps with GAIN between two recorded
  positions = two captures each) even without video; the screen is recorded the slow way (GDI fallback: desktop
  duplication gives no picture on his setup). Video already runs on its own threads; answered with options, asked.
- Tested (Linux): ui_snapshot - FULL SCREEN fit PASS, only the 3 known capture-dependent failures. Not tested on
  Windows / macOS yet.

---

## 2026-11-13 — Release 0.9.22 - Claude (Opus 5.5)

- Owner: "Please implement and publish all changes" - 0.9.22 published. Windows files to be
  signed by the owner.

---

## 2026-11-13 — Session 5n: SWAP preview sharper, box shape in the video - Claude (Opus 5.5)

- Owner (0.9.21): "screen recording still showing that extremely low resolution during recording, that swapped did
  not get included in the final record - no screen recording just camera".
- Checked his files through the bridge (log, Screen 2026-11-13 07-08-29.mp4, AMPSURD video 2026-11-13 07-09-40.mp4):
  the screen file is sharp (1920x1072, 972 pictures, colours right - the 0.9.21 fix works); the saved MP4
  (1906x1072) HAS the screen: in the box until ~0:38, then SWAP (screen large, camera in the box) to the end.
  Open: how he watched it - WATCH "Last take" plays the camera take only (with AMPSURD's live sound), never the
  screen; the saved MP4 is in WATCH's list. Asked him.
- Low resolution while recording: the live screen picture (makePreview) was at most 480 px wide - fine for the
  small box, blurry as SWAP's large picture. Now up to 1280 px.
- The box in the video was much wider than on screen (3.3:1 instead of 16:9, the screen letterboxed in it). The
  box's states are stored in units of the preview area, and the video used the preview area's shape at SAVE time
  for all of them. Now each box state stores its own area shape (BoxKey.aspect); a resize / maximise during a take
  adds a new box state; moving the box after a take stores the box as shown (normalisedBox, not the raw dragged
  rect). The log's "Screen box attached" line now also shows the shapes.
- Owner: "change the resolution from 16 kilohertz to 24 kilohertz to match as default with any output or recording,
  including video" (= 16 -> 24 bit). The save format now starts at WAV 24-bit (was WAV 16-bit (CD)). Already 24 / 32
  bit before: the takes (32-bit float), BOUNCE (32-bit float), macOS video's mix (24-bit before AAC). Video sound is
  AAC (lossy, no bit depth): Windows' AAC encoder takes only 16-bit input and at most 192 kbit/s - already used at
  its best (48 kHz, 192 kbit/s); nothing to change there.
- Tested (Linux): recorder_test ALL PASS (new: BOX SHAPE - a 16:9 box from a 2.4:1 preview stays 1.78 even when the
  window has another shape at saving). Not tested on Windows / macOS yet.

---

## 2026-11-13 — Release 0.9.21 - Claude (Opus 5.5)

- Owner: "Yes" - 0.9.21 published (SWAP video colours fixed). Windows files to be signed by the owner.

---

## 2026-11-12 — Session 5m: SWAP video colours fixed - Claude (Opus 5.5)

- Owner (testing 0.9.20, screenshot of a saved SWAP video): "the screen recording looks weird, broken" - a green
  band at the top of the screen picture and every colour shifted down (the logo and the red CLOSE button doubled).
- Cause: the screen is now recorded at 1920x1080 (0.9.20; before <= 1280x720, a multiple of 16). The H.264 decoder
  gives 1080-row pictures in a buffer padded to 1088 rows without saying so in the media type, so the colour (UV)
  plane was read 8 rows too early.
- Fix (Windows, VideoMux_win.cpp copyNv12): the plane height is taken from the locked buffer's real size
  (IMF2DBuffer2::Lock2DSize). And the screen is now recorded at multiples of 16 (ScreenOverlay::recordSize:
  2560x1440 -> 1920x1072, < 1 % shape change), so no padded rows exist at all. macOS reads BGRA with its own row
  size and was not affected by the padding; the size change applies there too.
- Tested (Linux): recorder_test ALL PASS (expectations 1920x1072). Not tested on Windows yet - CI builds it.

---

## 2026-11-12 — Release 0.9.20 - Claude (Opus 5.5)

- Owner: "yes" - 0.9.20 published (track strips, ARM while recording, sharper SWAP video, box shape, 2 PLAYERS
  button). Windows files to be signed by the owner.

---

## 2026-11-12 — Session 5l: track strips, ARM while recording, sharper SWAP video, box shape - Claude (Opus 5.5)

- Owner (testing 0.9.19):
  - "The resolution of the screen video is extremely low when swapped": the screen was recorded at <= 1280x720 and
    then fitted into the CAMERA's frame size (often 640x480). Now: the screen is recorded at up to 1920x1080
    (bitrate up to 8 Mbit/s); a take with SWAP is saved bigger - the camera's proportions at up to 1080 pixels high
    (ScreenOverlay::outputSize: 640x480 -> 1440x1080, 1280x720 -> 1920x1080), the camera scaled up smoothly
    (scaleBilinear), the screen at its own detail. Windows: NV12 at the bigger size into the H.264 writer; Mac: the
    BGRA compose pass at the bigger size. Takes without SWAP keep the camera's size.
  - "(the guitar)" in the input menu -> "(guitar)" / "(player 1)".
  - Track strips (left of each track: BACKING, GUITAR / PLAYER 1, INPUT 2 / PLAYER 2): name + the input it records
    (click: choose - the guitar input too), VOL knob, PAN knob (backing: a new BALANCE), an upright meter, LOAD
    (backing) / LISTEN-MUTED (INPUT 2), ARM at the right, the delete X. The row of VOL faders under the tracks is
    gone (OFFSET moved to the bottom row); the three lanes have the same height. Interpretation of "move the
    recorder to the right": the ARM (record) switch moved to the right end of the strip.
  - ARM while recording: switching a track's ARM off / on while recording punches that track alone out / in at that
    moment (PlayerRecorder::setArmed); the other track goes on; everything off = playback goes on.
  - The LISTEN / MUTED button is now in INPUT 2's strip (was in the faders row, which he did not see).
  - The screen box keeps its shape when the camera window is maximised (its height follows from the picture's
    proportions; the saved key stores the box as shown).
  - TWO PLAYERS easier to find: a "2 PLAYERS" button above the strips, and an item in INPUT 2's input menu.
- Tested (Linux): recorder_test ALL PASS (new: ARM WHILE RECORDING, VIDEO SIZE; old "ARM locked while recording"
  check removed); ui_snapshot. Not tested on real hardware: the bigger SWAP video (Windows / Mac encoders at 1080p),
  the strips with a real interface, maximised camera window.

---

## 2026-11-12 — Release 0.9.19 - Claude (Opus 5.5)

- Owner: "yes" - 0.9.19 published (TWO PLAYERS). Windows files to be signed by the owner.

---

## 2026-11-12 — Session 5k: TWO PLAYERS - Claude (Opus 5.5)

- Owner: two guitarists, each with their own set of captures, one recording (with or without video). Approved the
  proposal: a PLAYER 1 / PLAYER 2 switch per amp, shared effects, no extra mic track.
  - Settings menu: "Two players". On: player 2 plays into the other input (standalone: the input chosen as INPUT 2 -
    asked for if none is chosen; in a DAW: the second input channel). Every card shows P1 / P2 (nobody on P2 yet:
    amps 4 + 5). Frankenstein is off and greyed meanwhile.
  - Engine: SlotSettings.player, EngineSettings.twoPlayers, process(in, L, R, n, s, in2, out2L, out2R). Each amp
    plays its player's guitar; mix law, SOLO and the blend tone EQ per player (amps of one player sum to 100 %);
    the global EQ on both outputs (second instances).
  - Processor: player 2 gets the same INPUT gain, PITCH, global gate, flanger / delays / reverb, OUTPUT, limiter,
    BYPASS / tuner mute (second instances, same settings; ROOT / DOUBLER: player 1 only). The tuner follows the
    player who plays (the other one 3x louder: switch), its title says PLAYER 1 / PLAYER 2.
  - Recorder: player 2's finished sound is the INPUT 2 track's live source (renamed PLAYER 2; GUITAR = PLAYER 1):
    recorded with its PAN, heard always (LISTEN off = not), at its VOL while recording, lined up with AMPSURD's
    latency like the guitar. Audio export / BOUNCE / video mix both tracks as before.
  - Not part of tones (the P1 / P2 setting belongs to the rig, like PAN); stored in presets.
- Files: core Engine.h/.cpp, PluginProcessor.*, RigControl.cpp, PlayerRecorder.*, PluginEditor.*, ui/Components.*, tests.
- Tested (Linux): engine_test TWO PLAYERS (player 1 alone = bit-identical to one player, no leaks between the
  outputs, player 2 through their amp, SOLO within a player); recorder_test TWO PLAYERS (player 2 heard, each player
  on their own track, both exactly on the clicks); ui_snapshot 19d_two_players.png (P1 / P2, Frankenstein greyed,
  tuner on player 2). Not tested with a real two-input interface and two guitars.
- CPU: player 2 adds a second set of effects (delay / reverb...) and its amps; the five amps are shared.

---

## 2026-11-12 — Release 0.9.18 - Claude (Opus 5.5)

- Owner: "Yes, please" - 0.9.18 published (full screen button, video window SWAP / seek bar / maximise, INPUT 2
  LISTEN, screen recording fixes). Windows files to be signed by the owner.

---

## 2026-11-12 — Session 5j: full screen button, video window SWAP / seek bar / maximise, INPUT 2 LISTEN, screen fix - Claude (Opus 5.5)

- Owner (testing 0.9.17 on Windows):
  - "F11 doesn't work - please add the direct option": the window's title bar now has a FULL SCREEN button between -
    and X (also a double click on the title bar). Full screen has no title bar, so an EXIT FULL SCREEN button sits
    in the free strip beside AMPSURD (Esc still works). Under Xvfb F11 did not reach the app either (no window
    manager focus), the menu item worked; the cause on his PC is unknown (laptop Fn key? focus?) - the button does
    not depend on keys.
  - Video window: a bar under the video (click / drag = go anywhere; dragging moves the picture, the sound joins at
    the end of the drag; stopped: PLAY starts there; the time is shown as m:ss / m:ss). The chosen video is loaded
    in the background when stopped, so the bar works before the first PLAY.
  - SWAP button (next to SCREEN BOX): the screen large, the camera in the box; again = back. Any time, also while
    recording: a key per change (BoxKey.swapped). Box hidden + SWAP = the screen alone. Saving: composeNv12 /
    composeBgra (ScreenOverlay) for Windows / Mac. Live: the screen picture fills the preview (ScreenPictureView),
    the camera preview sits in the box, the box is then only a draggable frame (transparent).
  - The video window has a maximise button (all title bar buttons; limits raised).
  - INPUT 2 LISTEN / MUTED button (player, next to the INPUT 2 meter): a mic on INPUT 2 fed back through the
    speakers. MUTED = not monitored, still recorded. Remembered (AMPSURD.settings "input2Listen").
  - "The screen capture did not get merged, only camera output was saved": his Recordings/Takes folder (read via the
    linked computer) has NO screen file at all - the screen recording never started writing, and its error went
    nowhere (ScreenCapture::onError was not connected). Fixed / hardened:
    - errors shown in the player and the camera window, and kept in the log (Video); a take saved without the
      screen says so and why; "Screen recorded: N pictures" / "Screen box attached" notes in the log;
    - REC waits up to 3 s for the first screen picture instead of failing at once;
    - the H.264 encoder: the graphics card's first, Windows' software encoder if that fails;
    - desktop duplication failing or giving no picture in 2 s: GDI screen copies instead (slower, work everywhere).
    The real cause on his PC is still unknown - the log will tell on the next test.
- Files: PluginEditor.*, standalone/StandaloneApp.cpp (AmpsurdWindow), ui/CameraWindow.*, ui/Components.*,
  player/ScreenCapture*.{h,cpp}, player/ScreenOverlay.*, player/VideoMux_win.cpp, VideoMux_mac.mm,
  player/PlayerRecorder.* (input2Listen), tests.
- Tested (Linux): recorder_test ALL PASS (new: INPUT 2 MUTED, SCREEN SWAP maths); ui_snapshot: FULL SCREEN exit
  button placement, SCREEN SWAP (20c_camera_swap.png); the same 3 capture-dependent failures as before.
  Not tested on real hardware: full screen button, GDI / software-encoder fallbacks, SWAP with a real camera, the
  bar with real videos, maximised video window.

---

## 2026-11-12 — Release 0.9.17 - Claude (Opus 5.5)

- Owner asked for the link: 0.9.17 published (INPUT 2 track, keys, video takes from the playhead, SCREEN BOX, gate per
  amp, full screen, red CLOSE, dropout breakdown in the log). Windows files to be signed by the owner.

---

## 2026-11-12 — Session 5i: SCREEN BOX for video takes; a noise gate per amp - Claude (Opus 5.5)

- Owner: combine the camera picture with a recording of a chosen screen, the screen in a box that can be moved and
  resized; camera large by default; the box can be removed / added any time, also while recording.
  - Camera window: SCREEN (choose a screen / NO SCREEN) + SCREEN BOX (show / hide, any time). The box shows the screen
    live; drag = move, lower right corner = resize (keeps the screen's proportions). Position remembered.
  - Recording: the camera and the screen go into their own files (screen: H.264 MP4, max 1280 x 720, 15 fps, with
    the mouse pointer). Every change of the box during the take (shown / hidden / moved) is a key with its time.
    When the MP4 is saved the box is drawn into the camera picture (from the keys; screen frame = the newest at that
    moment). A screen chosen during a take is recorded from then on. Moving the box after a take moves it for the
    whole take (SAVE AS... MP4 VIDEO saves again). UNDO keeps the screen with its take.
  - The camera window (and the box) are left out of the screen recording (Windows 10 2004+: display affinity;
    macOS: ScreenCaptureKit filter).
  - Windows: DXGI desktop duplication + Media Foundation (screen file), the box drawn in NV12 while re-encoding.
    macOS 12.3+: ScreenCaptureKit (weakly linked; older macOS: SCREEN disabled) + AVAssetWriter; saving = a
    compose pass (BGRA) to a temporary picture file, then the existing export with the sound.
  - New files: player/ScreenOverlay.* (portable maths: keys, box in the picture, area-average scaling, BGRA->NV12,
    drawing), player/ScreenCapture.h + _common/_win/_mac/_none. Linux tests: AMPSURD_FAKE_SCREEN=1 test screen.
  - Tests: recorder_test SCREEN BOX maths PASS; ui_snapshot SCREEN BOX PASS (20b_camera_screen_box.png).
  - NOT tested: real screen capture / combined MP4 on Windows and Mac (only compiled in CI). The owner must try it.
- Owner: a full screen mode for the app. Standalone: F11 (Mac also Ctrl+Cmd+F) or settings menu "Full screen";
  Esc leaves it. The window covers the whole screen (JUCE kiosk mode, no title bar / Options button - Audio / MIDI
  settings stay in the settings menu); AMPSURD is scaled to fit and centred (any screen shape), the window's size
  and place come back afterwards. In a DAW nothing changes. ui_snapshot FULL SCREEN fit PASS (19z_full_screen_16x9.png);
  the real full screen not tried on Windows / Mac.
- Owner: an additional noise gate per amp with an indication on the card.
  - Engine: a NoiseGate per path; listens to the guitar going into that amp, silences the amp's sound after its
    chain (in addition to the global NOISE GATE). Off by default; when off and fully open it does not run.
  - Parameters s1..s5 gateOn / gateThreshold (-96..-20 dB, -70) / gateDecay (5..2000 ms, 120): saved in presets
    and tones.
  - UI: GATE on the amp's card next to ECO (lit = on, click switches); EDIT, after the amp: AMP -> GATE, THRESHOLD,
    DECAY.
  - Tests: engine_test AMP GATE PASS (the note passes, the hiss after it -57.7 dB -> silent); frankenstein_test,
    recorder_test ALL PASS; ui_snapshot 40 PASS + the 4 known capture-dependent failures.

---

## 2026-11-12 — Session 5h: player INPUT 2 track, R / Ctrl+R / Space - Claude (Opus 5.5)

- Owner: record a second input (mic, guitar, keyboard...) both together with the guitar and one after the other;
  input 1 pre-armed, the second armable; REC with R and Ctrl+R, STOP with Space while recording, also video takes.
- PlayerRecorder: two recording tracks (0 = GUITAR = AMPSURD's output, 1 = INPUT 2 = the interface's other input, raw).
  Each track has its own clips / punch-ins / composite / VOL / PAN / ARM. GUITAR is armed at start, INPUT 2 by hand.
  REC records the armed tracks; tracks recorded together = one undo step. An armed INPUT 2 is heard (VOL, PAN) and
  recorded with its PAN. INPUT 2 is lined up without AMPSURD's latency (device + limiter + OFFSET only). ARM cannot
  change while recording. Export / video / BOUNCE mix both tracks; GUITAR ONLY / GUITAR + BACKING are now WITHOUT
  BACKING / WITH BACKING. A video take replaces the armed tracks only.
- Processor: the other input channel goes to the player as INPUT 2 when it is chosen (sanitised like the guitar).
  Standalone: INPUT 2 = any input of the interface, chosen by clicking INPUT 2 in the timeline (menu of the device's
  inputs); both device inputs are opened, the guitar stays the guitar (rank stored as before). Setting "playerInput2"
  in AMPSURD.settings. The "Guitar on input 2?" hint is off while INPUT 2 is in use.
- UI: timeline with three tracks (BACKING, GUITAR, INPUT 2), ARM circle (red = armed), PAN per track, X per track,
  INPUT 2 VOL + meter (live input while armed). Rows a little more compact; the backing's REMOVE button is gone (its X
  does it). R / Ctrl+R (Cmd+R on Mac) = REC and open the player; Space = STOP while playing / recording; the camera
  window forwards its keys to the same handler.
- Tests: recorder_test ALL PASS (new: INPUT 2 together - both tracks' notes exactly on the clicks, ARM defaults,
  monitoring only when armed, ARM locked while recording; INPUT 2 after the guitar - guitar take kept and heard;
  UNDO / BOUNCE; keys Ctrl+R, R, Space). ui_snapshot: new 19c_player_input2.png + PLAYER INPUT 2 PASS, DELETE BOXES
  updated to three tracks; the 4 known capture-dependent failures (lstm.nam) unchanged. Standalone builds on Linux.
- Not tested: a real audio interface with two inputs (Windows / Mac); the camera window keys with a real camera.
- Owner (same night): a video take always started at the song's beginning. Now it starts at the playhead (the vertical
  line; while playing: where the song is), from the player or the camera window alike. The sync (frame 0 on the
  timeline), the camera PLAY and the MP4 (sound before frame 0 is cut) already worked from any position. Not tested
  with a real camera here.

---

## 2026-11-10 — Session 5g: CLOSE is red - Claude (Opus 5.5)

- Owner: the CLOSE button of the middle section red, like MUTE when active. New button property "redAlways" (Theme.cpp:
  red fill, white text, a bit brighter on hover); set on every CLOSE of the middle section: amp EDIT, IR editor, IR map,
  GLOBAL (back to Frankenstein), PLAYER / REC, ROOT, DOUBLER, LOG. Checked on the snapshot (03_edit_slot2.png).

---

## 2026-11-10 — Session 5f: website Q&A page - Claude (Opus 5.5)

- Owner: the dropout advice as part of an extensive, searchable Q&A on the website. New faq.html (single file next to
  index.html, same look): 48 questions in 7 topics (getting started, amps and sound, tones / presets / files, dropouts
  and clicks, buffer and latency, player and recording, help); live search with highlighting, topic chips, "#" link
  per question (faq.html#latencymon opens it). Buffer table + chart at 48 kHz (the audio settings already show 48 kHz
  values: 256 samples = 5.3 ms). index.html: Q&A in the menu, links from the log section and the beta box.
  Checked in Chromium at 1280 px and 390 px (search, links, no sideways scroll). Not in the repo (the website files
  live outside it); the owner uploads index.html + faq.html to /public_html.

---

## 2026-11-09 — Session 5e: the log shows where a dropout's time went - Claude (Opus 5.5)

- Owner (approved "yes, please do"): for each dropout, which part took how long. Engine::BlockTimes (core): per amp
  pedals / capture (GAIN captures on an AMPSURD amp) / tone + cabinet IR / EQ + alignment, all amps together, and the
  mixing (mix law, blend tone, Frankenstein, global EQ); a steady_clock read around each part (about 25 reads a block).
  The processor adds input + PITCH, effects (gate, ROOT, DOUBLER, flanger, delays, reverb) and output (limiter,
  bypass, player), summed over a host block that is split in pieces. EventLog::Drop carries it; describeDrop lists the
  five biggest parts (largest first, from 0.1 ms), notes when the amps ran side by side on several cores, and the time
  outside all parts (settings, MIDI, meters) when it is at least 0.5 ms and 10 % of the block.
- Files: core/include/ampsurd/Engine.h, core/src/Engine.cpp, plugin/EventLog.h, plugin/PluginProcessor.h/.cpp,
  tests/ui_snapshot.cpp (new LOG: WHERE THE TIME WENT - the engine really measures amp 2, and the text).
- Tested (Linux): ui_snapshot 38 PASS with wavenet / lstm / my_model; AMPSURD AMP and PACK fail with these example
  captures exactly as on the code before this change (lstm is below the -37 dB rule). engine_test, frankenstein_test
  pass. Not yet seen in a real dropout on the owner's PC. Windows: a driver interrupting the audio thread is counted in
  whatever part was running then, so a spike in one part can still be a driver.
- Next: release with this when the owner asks; the owner sends the log of the next dropout.

---

## 2026-11-09 — Session 5d: Dual amps (CH2 + CH3); Copy / Paste tone - Claude (Opus 5.5)

- Dual Rectifier: checked the owner's final batch (CH2 RAW / VINTAGE / MODERN, CH3 MODERN as before; a CH3 VINTAGE +
  RAW zip first was the OLD set, the corrected one followed; 42 EQ sweeps, 14 per channel, refs within 0.4-0.6 dB).
  Built six AMPSURD amps "Dual CH2/CH3 RAW/VINTAGE/MODERN" (temporary names): captures all pass, CH2 RAW 7:30 left out
  (-39.9 dB), GAIN from silence everywhere; CH2 sweeps: loud part distorted -> quiet part used; CH3: loud part.
  Not committed (owner's files). Not heard by ear here.
- CH1 (first rented-GPU batch): PUSHED 8:00 -40.3 dB (below -37: the build would stop); PUSHED 11:00-17:00 validation
  ESR 0.05-0.16 (CLEAN 0.007-0.034, PUSHED 8-10 0.004-0.007) - same A2 model size as TONE3000, cause unknown
  (asked for the input file to measure recording consistency); CH1 sweeps T11 / T12 clip in the loud part only -
  proposed: use the quiet part instead of stopping (NOT approved yet).
- Owner: Copy / Paste a whole tone from the slot's right-click menu. AmpsurdProcessor::copyTone / pasteTone through
  a clipboard .ampsurdtone in the temp folder (works between instances), copiedToneName for the menu text
  ("Paste tone (name)"); the target keeps its mix share / PAN like loading a tone; one undo step.
  ui_snapshot 38 PASS (new COPY / PASTE TONE).
- Owner: let users choose where a tone is saved. Save tone dialog: SAVE (Tones folder, as before) + SAVE AS... (the
  system's save window, starting in the Tones folder with the name; asks before replacing). Tones saved elsewhere
  load via LOAD NAM / "Load a tone from a file" / drag and drop (the quick list shows the Tones folder only).
  ui_snapshot 38 PASS (the dialog itself is not driven by the tests).
- Owner's log (0.9.15, 256 samples, one Dual amp + pedal + IR file): 46.6 ms block, "AMPSURD itself worked 45.2 ms",
  driver missed buffers, 3 more within a second; the whole PC had frozen just before. The old fallback rule still
  said "the computer paused AMPSURD" - fixed: busy the whole time = "a sudden spike - its own work, or a driver
  interrupting it" (Windows counts interrupt / DPC time to the interrupted thread). Approved next: per-part timing
  of a dropout block (pedals, GAIN captures, IR, effects) to tell which part took the time.
- Release 0.9.16 (Copy / Paste tone, SAVE AS..., the log text). ui_snapshot 38 PASS.

---

## 2026-11-08 — Session 5c: NAM training on rented GPUs (one command) - Claude (Opus 5.5)

- TONE3000 training cap reached (until 1 Dec). Local CPU training (owner's Ryzen AI 9 HX 470, no NVIDIA) far too
  slow. Chosen: rented GPUs on RunPod with the official trainer neural-amp-modeler 0.13 (A2 / SlimmableContainer,
  400 epochs like TONE3000). Local result checked: same format as TONE3000 files, loudness + gain in the metadata,
  the AMPSURD builder loads it. The TONE3000 sweep is the NAM standard v3 input (trainer's hash check).
- tools/nam_training: train_batch.py (batch like the trainer window, --part/--parts), setup_gdrive.py,
  finish_and_upload.sh (CH1 by hand tonight), and the one-command solution: train_amp.ps1 on the owner's PC
  (uploads recordings to Google Drive "AMPSURD training\<amp>", rents machines via the RunPod REST API - cheapest
  suitable GPU, 3 trainings per machine, image runpod/pytorch:1.5.0-cu1281-torch280-ubuntu2404 - reports every
  5 minutes with time left, downloads the .nam files at the end) + pod_job.sh on each machine (installs, trains
  its share, uploads every 4 minutes, switches itself off when done / on errors / after 8 h).
- Measured (RTX PRO 4000, 12 vCPU): ~22 min per capture alone, ~62 min with three side by side (CPU-bound, ~1.3x
  throughput). More machines help, bigger GPUs do not.
- Tested end to end by the owner: "Test" amp, 2 recordings, 20 epochs, 1 machine (RTX A5000 $0.27/h) - trained,
  uploaded to Google Drive, switched itself off. Fixed on the way: rclone notices stopping PowerShell, machine
  count with one machine, browser login started by rclone config create (config_refresh_token=false).
- Open: rclone's shared Google Drive client id is being retired in 2026 - set up the owner's own client id.
  CH1 (Dual Rectifier, CLEAN + PUSHED, 20 captures) trains tonight on the first machine.

---

## 2026-11-08 — Session 5b: capture checks for the Dual Rectifier sets; builder loudness rule - Claude (Opus 5.5)

- Owner's Dual Rectifier captures: CH3 RAW (10, no 7:30) / VINTAGE (11) and CH2 RAW / VINTAGE / MODERN (11 each).
  Builder check: all pass. Found by hand: CH3 VINTAGE 9:00 is quieter than 8:00 and matches RAW 9:00 (-32.2 vs
  -32.1 dB, NAM gain 0.008 vs 0.009) - recorded / trained in the wrong mode; the owner re-records CH3 (cause: amp
  master at ~1/4, "too cold" for this amp). The check missed it (NAM gain fell 0.039 -> 0.008, below the 0.05
  limit): a relative gain / loudness order check was proposed, NOT approved yet.
- Owner rule: loudness at least -37 dB. AmpProfileFile build(): below 8:00 a quieter capture is left out (GAIN fades
  from silence to the first that passes), from 8:00 up it is a fault that stops the build. docs/AMPSURD_AMP.md.
- On the owner's sets: CH2 RAW 7:30 (-39.9) left out, 8:00 (-36.98) passes; CH3 RAW 8:00 (-41.8) stops; the rest
  and the EVH sets unchanged.
- Tested: ui_snapshot 37 PASS (CAPTURE CHECK: too quiet 7:30 left out, too quiet 8:00 stops).

---

## 2026-11-07 — Session 5a: no trademarks in the app and on the website; release 0.9.15 - Claude (Opus 5.5)

- Owner: replace all protected names in the product and on the website (after a talk about trademarks; captures
  and TONE3000 terms checked separately, e-mail to TONE3000 sent by the owner).
- CabIrModel names (display only - refs are row numbers, so presets are unchanged): speakers V30 / DV77 / SWAMP
  -> BRIT 30 / HEAVY 77 / BAYOU, mics SM57 / MD421 / R121 -> DYN / DYN WIDE / RIBBON; export file tags
  BRIT30 / HEAVY77 / BAYOU and DYN / DYNWIDE / RIBBON ("AMPSURD-412-BRIT30-DYN-P045mm"). Map: speaker column
  68 px (HEAVY 77 fits). Amp builder example "EVH 5150 III Red" -> "My Amp CH3". Code comments, tests, UI_SPEC
  follow. Kept: test data file names (tests/data/ampsurd_irs, the owner's original set), docs/ampsurd_irs
  (the owner's generator), history in DEVLOG / RELEASE_NOTES.
- Website: IR map text with the new names; Amp Pack list without brand names (descriptions instead); footer:
  trademark note (VST - Steinberg, Apple / macOS / Audio Unit, Windows, "other product names ...") replaces the
  old amp-names note; all 21 screenshots re-rendered.
- Tested: ui_snapshot 37 PASS; map shot checked by eye; site at 1280 px and phone (no horizontal scroll).

---

## 2026-11-07 — Session 4z: the new AMPSURD logo; release 0.9.14 - Claude (Opus 5.5)

- Owner's logo package (Inter Bold outlines, lying "B" + "p" bowl glyph, red #D23C42; icon on #303134).
- Top bar: HeaderBar draws assets/brand/ampsurd_logo.svg (juce::Drawable) 176 px wide (was 24 pt text), the
  capitals centred on the buttons' middle line, the "p" stem below; the old text stays as a fallback.
- App icon: assets/icon/icon_1024.png, icon_256.png (JUCE ICON_BIG / ICON_SMALL) and ampsurd.ico (installer) from
  the package. Version 0.9.14.
- Website (outputs/index.html): the brand text -> the inline logo SVG (currentColor = red, height 40-78 px),
  favicon -> the icon SVG, screenshots 01, 06 and 16b re-rendered with the new top bar. Checked at 1280 px and
  on a phone (no horizontal scroll).
- Tested: ui_snapshot 37 PASS (new HEADER LOGO).

---

## 2026-11-07 — Session 4y: an AMPSURD amp's two GAIN captures on two cores - Claude (Opus 5.5)

- Owner approved (after the dropout talk): an AMPSURD amp between two GAIN positions plays its upper capture on a
  free core. With 5 busy amps nothing changes (every core already has an amp); with 1-2 amps the slowest part of
  the chain (pedals -> two captures -> IR) gets about one NAM-time shorter.
- ParallelRunner side jobs: offer(fn, ctx, index) / finish(handle) from inside a job, 16 runner-owned side slots
  (state 0 free / 1 filling / 2 offered / 3 running / 4 done), no allocation, no locks. finish() runs the job itself
  if no core took it, else spins until done (audio thread: counted in waitedMsTotal for the log). current():
  thread-local runner of the running job. run(..., sideWork): with side work possible even one job is published
  so idle helpers wake, and helpers without a job of their own watch for side work until the block is done (only
  then - no spinning for plain captures). The audio thread helps with side work while it waits.
- CaptureModel::processMorph: both steps needed -> upper step offered (runUpperStepJob), lower step here, then
  finish. Engine: sideWork = any running path with an AMPSURD amp (CaptureSlot::activeIsMorph).
- Tested: ui_snapshot 36 PASS (new TWO GAIN CAPTURES ON TWO CORES: bit-identical to one core over 400 blocks with
  GAIN moving, a helper took the upper capture in 368 of 400). Soak test 3 min with the CH3 amp: finite output, but
  this container has too few cores for helper threads, so the real-time gain is NOT measured here - the owner's
  PC will show it (CPU / DROPOUTS, the log's "waited ... for a helper core").

---

## 2026-11-07 — Session 4x: EVH CH3 amp; dropout log with real run time; release 0.9.12 - Claude (Opus 5.5)

- Built "EVH 5150 III CH3.ampsurdamp" (no boost, 11 captures 7:30-17:00, from silence, capture check passed).
- Owner: crackle when a chord rings out; LOG: 22.6 ms and 44.7 ms blocks (128 samples, 2.7 ms), also while not
  playing, with the driver missing buffers at the same moments - looks like the computer pausing AMPSURD, but the
  clock time alone cannot tell. Owner approved measuring it.
- core ThreadCpuClock: how long the calling thread really ran (Windows x64: QueryThreadCycleTime against __rdtsc;
  macOS / Linux: CLOCK_THREAD_CPUTIME_ID). ParallelRunner::waitedMsTotal: the audio thread's spin-wait for jobs a
  helper core had started. DropWatch records both (Drop::ranMs, helperWaitMs); describeDrop writes "AMPSURD itself
  worked X ms of it[, waited Y ms for a helper core]" and names "the computer paused AMPSURD" (ran < half the
  block time and <= its budget) or "paused one of AMPSURD's helper threads" (waited > half).
- Tested: ui_snapshot 35 PASS (new: a busy 30 ms ran ~27 ms here, a 30 ms sleep ~0 ms; the three log texts).
  The Windows clock path is only compiled in CI - not tested on Windows yet: the owner's next log will show it.
- Owner suggestion collected (ROADMAP): "REPLACE IR" -> "ADD / REPLACE IR".

---

## 2026-11-06 — Session 4w: PEDAL on/off buttons on the slot; EQ text overlap - Claude (Opus 5.5)

- Owner: turn pedals on / off right on the main slot. SlotComponent: PEDAL 1 / PEDAL 2 toggle buttons (attached to
  sN_ped1On / ped2On), shown only for loaded pedals, lit = on, tooltip names the pedal. Plain capture: name area
  40..130, pedal names line above the buttons (150..168), IR line unchanged. AMPSURD amp (knobs): no room for the
  names line - the names are in the buttons' tooltips.
- Owner: "EQ OFF" overlapped the EQ PRESETS button. EqGraph::controlsTrim: the top text row stops 10 px before
  EQ PRESETS / the bands box (the old fixed 150 px trim predated the EQ PRESETS button).
- Also built "EVH 5150 III CH2.ampsurdamp" (no boost, 11 captures 7:30-17:00, from silence, capture check passed).
- Tested: ui_snapshot 34 PASS (new PEDAL BUTTONS ON THE SLOT: shown, click on / off, placement); shots 09 and 23b
  checked by eye.
- Released as 0.9.11 (owner asked for the newest version); Windows signing by the owner.

---

## 2026-11-06 — Session 4v: full amp names on the slot; release 0.9.10 - Claude (Opus 5.5)

- Owner: long AMPSURD amp names were cut ("Framus Cobra ...") and the tooltip covered the expanded name.
- FilenameLayout::fit (Components.h/.cpp): tries 21 pt down to 13 pt (up to 4 lines) until the whole name fits;
  draw() uses it. SlotComponent::getTooltip returns nothing while the name is expanded.
- Tested: ui_snapshot 33 PASS, new names-fit check ("Framus Cobra + / Gerhat Screamer CH3" 16 pt, "EVH 5150 III
  CH1 + / Gerhat Screamer" 19 pt, "EVH 5150 III CH1" 21 pt); web shot 19 with the real CH3 amp checked by eye.
- Build: version 0.9.10 (CMakeLists, AMPSURD.iss, build_pkg.sh), released through CI; Windows signing by the owner.
- Next: build the re-recorded EVH amps (11 positions, clean + boosted) when the owner uploads them.

---

## 2026-11-06 — Session 4u: AMPSURD amps from silence; first full-range EVH amp - Claude (Opus 5.5)

- Owner's re-recording session: high-gain captures failed TONE3000's "Inconsistent Tone" (replicate ESR 0.016-0.018
  > 0.01). Analysis of CH1 14:00 vs 7:30: no noise (SNR 57 dB), no shift, no glitch; the whole repeated section
  differs evenly and the end is 0.4 dB quieter -> power-stage / Captor drift at half volume on a 100 W head. Lower
  volume fixed it (all captures train). 7:00 is practically silent, 7:30 too quiet to train, 7:45 trains.
- Owner: GAIN should start from silence. Builder sets silenceFrom="0" when the lowest capture is at 8:00 or below;
  the slot fades (t², -12 dB half way) between 7:00 and the lowest capture. docs/AMPSURD_AMP.md. ui_snapshot: all
  pass (33) incl. FROM SILENCE (7:45 full, 7:22 -11.8 dB, 7:00 silence; a 9:00 set keeps its range). In the next
  release (the app must have it to play the fade; older AMPSURD versions ignore the attribute and start at 7:45).

## 2026-11-05 — Session 4t: the amp builder checks every capture and stops on a faulty one - Claude (Opus 5.5)

- Owner asked whether 0, 2, 4, 6, 8, 10 would be enough for a full-range GAIN. Leave-one-out test on the EVH
  recordings (amps from 9/11/13/15 only, blended 10/12/14 vs the real captures): tone within ~0.05-0.4 dB, the
  largest differences where the sound changes fastest (low gain on clean channels, top of CH3). Advice: denser at the
  low end (0,1,2,3,4,6,8,10), 2-hour steps enough for high-gain / boosted channels. ampsurd_amp_check got
  --render <knob> <out.wav> [<capture.nam> <out2.wav>] for such comparisons.
- The test exposed a faulty capture in a delivered amp: EVH CH2 + Gerhat 13:00 is 3.5 ms early (170 samples) and only
  0.4 similar to its neighbours (others 0.85-0.98) -> the calibration delayed it, its blends lost 64 % power.
- Owner: "always check the integrity and quality of the provided NAMs" + "if there is a faulty capture, just stop
  building". Builder: checkCaptures() (load, finite, not silent, timing / similarity vs neighbours with >= 3 captures,
  the same capture twice by hash or content, falling NAM gain estimate) + clipped sweeps + duplicate positions -> the
  build stops with the files and reasons. All nine real amps: only that capture flagged. docs/AMPSURD_AMP.md section.
  ui_snapshot: all pass (32) incl. the new CAPTURE CHECK test. In the next release (the app's builder); the
  delivered EVH CH2 + Gerhat amp should be rebuilt once that capture is re-trained.

## 2026-11-04 — Session 4s: six EVH 5150 III AMPSURD amps - Claude (Opus 5.5)

- Owner's recordings: 3 channels x 7 gain captures, once clean and once with the Gerhat Screamer; one set of 14
  tone sweeps per channel (screamer off, gain minimum) used for both versions (the tone stack sits after the boost).
- Checks: NAM gain metadata rises with every step and is higher with the boost (no swapped files); all sweeps
  48 kHz / 27 s / 24-bit, peaks <= -0.7 dBFS; T00 vs T13 within 0.15-0.38 dB; CH3 saturates at gain minimum
  (quiet sweep only ~5 dB below the loud one).
- Built with ampsurd_amp_build, checked with ampsurd_amp_check: every capture loads, loudness across GAIN 2..8 within
  0.05 dB (0.9.7 compensation), all tone filters fine. Sent to the owner (not committed). Not heard by ear yet.

## 2026-11-03 — Session 4r: website update; two log fixes - Claude (Opus 5.5)

- Owner: update the website (single-file index.html). New sections: AMPSURD amps, the AMPSURD IR map, pedals before
  every amp, TONES, the log, MIDI footswitches; specs (AMPSURD amps, calculated IRs, ~2-3 ms latency, log), macOS
  10.15+, old "New" tags removed. All screenshots rendered again (AMPSURD_WEB_SHOTS; new: 18 IR map with a slid row,
  19 pedal + AMPSURD amp in the slots - AMPSURD_WEB_AMP = a demo .ampsurdamp, 20 pedals in EDIT, 21 log), WebP.
- Log fixes found while making the shots: the log window scrolled a short log to its last line (now: a short log
  from the top, a long one to the newest entry; again after a resize); CLEAR also forgets dropouts still being
  counted for the "N more" line. ui_snapshot: all pass. In the next release.

## 2026-11-01 — Session 4q: the LOG (dropouts with reasons, problems); release 0.9.9 - Claude (Opus 5.5)

- Owner approved the log. plugin/EventLog: the audio thread writes a small record per block that took longer than
  it lasts (lock-free ring, 128); the processor's timer turns them into lines with the background work that
  overlapped (activities: loading a capture / pedal / IR, measuring, drive curve, AMPSURD IR calculation), amps
  whose GAIN sits between two recorded steps, CPU, grace (not counted) and a likely cause. Standalone: the driver's
  own missed buffers get a line (and whether AMPSURD was in time). Dropouts within 1 s of a listed one are summed up.
  Problems: slot / IR / pedal status becoming missing / error, audio setup changes, update check failure. START
  line with version, wrapper, host, OS, rate / buffer. File Documents/AMPSURD/Logs/AMPSURD_log.txt (> 1 MB at start
  -> _old).
- UI: ui/LogPanel overlay (COPY, SHOW FILE, CLEAR, CLOSE, Esc); footer click on DROPOUTS / CPU; settings menu item 41.
- ui_snapshot: all pass (31) incl. LOG (dropout text, storm summary, missing IR, panel, file).
- Release 0.9.9 (+ GAIN clock, greyscale map, rows dragged on the boxes).

## 2026-11-01 — Session 4p: GAIN as clock, greyscale IR map, rows dragged on the boxes - Claude (Opus 5.5)

- Owner: GAIN reads as the amp's clock position ("9:00" .. "15:00", 5-minute steps; typing "15:00", "3:00" or a
  0..10 number works) - parameter text, so hosts show it too.
- IR map boxes in greyscale: light = bright (cap edge), dark = cone, stronger steps; text dark on light boxes.
- On the boxes: a click chooses; dragging sideways slides that row (whole boxes, the chosen point stays); dragging
  up / down moves the point. Names still slide / move rows, < > still step.
- ui_snapshot: all pass (30), incl. mouse drag on the boxes and click, GAIN clock text. DOUBLER test is flaky (failed
  once with side/total 0.023, passed twice after with 0.23 / 0.31) - its threshold should get a margin.
- Not released yet. Proposed to the owner: an event log (dropouts with reason, problems) - awaiting his yes.

## 2026-11-01 — Session 4o: GAIN only over the recorded range; release 0.9.8 - Claude (Opus 5.5)

- Owner: GAIN of an AMPSURD amp turns only 9:00 .. 3:00 (the recorded range); amps recorded wider later get the
  wider travel automatically (the range comes from each file's steps: CaptureModel::getMorphMin / Max ->
  SlotStatus gainMin / gainMax -> the knob's range; a value outside is pulled in). ui_snapshot: all pass.
- Release 0.9.8 (IR map rows, full name on hover, GAIN range).

## 2026-11-01 — Session 4n: IR map with sliding / movable rows; full amp name on hover - Claude (Opus 5.5)

- Owner: rows of the AMPSURD IR map slide left / right (endless) and move up / down; mm number in every box; boxes
  stay aligned; a box's centre = the pure IR, anywhere else = blended.
- core CabIrModel: CabPoint pair form (row at mm + rowB at mmB, weight t, blended in dB) and the map layout (order,
  offset per row, point x / y in box units). A row runs there and back (25..100..25, period 30 boxes) so sliding never
  jumps from bright to dark. Ref "ampsurd-ir3:...;x,y;order;offsets"; old "ampsurd-ir2" refs load on the default map
  and sound bit-identical. cab_ir_test: 4 new checks.
- CabIrMatrix: boxes with the mm number (shaded brighter towards the cap edge), row names with < > arrows; dragging a
  name sideways slides the row in whole boxes, up / down moves it; RESET ROWS; the chosen point stays on the screen
  and its sound follows the rows; presets keep the map.
- Slot: hovering the (short) name of an AMPSURD amp shows the whole name over the knobs; moving off it shows the knobs.
- Local GUI builds work again in this container (missing X11 headers taken from GitHub mirrors into
  ~/tools/xh/inc, -isystem). ui_snapshot: all pass (30). Two old checks adapted: the map-corner check (pair form) and
  the amp BASS check (test tone 12 dB lower: the compensated GAIN blend of the two very different test captures put
  it into the output limiter).

## 2026-11-01 — Session 4m: steady GAIN between steps (sub-sample alignment + compensated blend), release 0.9.7 - Claude (Opus 5.5)

- Owner approved the fix for the ~1 dB dips between gain steps (session 4l).
- core: MorphStep::delay is fractional (whole samples + first-order Thiran allpass; integer delays stay exact) and
  MorphStep::pairLoss = 1 - rho of the step and the next, measured at 50/50; the blend gain 1/sqrt(1 - 2w(1-w)·
  pairLoss) restores the power at every weight. The calibration moved from the plugin into
  CaptureAnalyzer::calibrateMorph (plugin cache key "|v2", 4 values per step; ampsurd_amp_check uses it too).
- First try used 4w(1-w) and overshot (+1.5 dB) - the measured losses matched the uncompensated dips exactly
  (0.454 -> -1.05 dB predicted vs -1.1 dB), so the formula was fixed to 2w(1-w).
- Result on the Framus Cobra amps: CH1 / CH2 / CH3 within 0.1 dB from GAIN 2 to 8 in 0.5 steps (before: up to
  0.4 / 1.1 / 1.0 dB dips). amp_profile_test: sub-sample delay, blend gain, calibrated morph keeps the loudness.
- Release 0.9.7 (also contains the CH-prefix builder fix). Not yet heard by ear.

## 2026-11-01 — Session 4l: first real AMPSURD amps - Framus Cobra + Gerhat Screamer, 3 channels - Claude (Opus 5.5)

- Owner's recordings (7z): NAMs named G*_gain_HHMM-00n (n = channel; NAM's own gain estimate rises with n), 42
  rendered sweeps CH1..3_T00..T13. G2 (10:00) only for CH2 -> CH1 / CH3 have 6 gain steps (9, 11-15).
- New dev tools (option AMPSURD_BUILD_AMP_CLI, off by default, juce_core / audio_formats only - no GUI libraries
  needed): ampsurd_amp_build (the plugin's builder from the command line) and ampsurd_amp_check (loads an amp like
  AMPSURD: each capture, level / timing / polarity calibration, loudness across GAIN, tone filters).
- Findings: CH2 / CH3 saturate even at gain minimum (quiet sweep only ~5 dB below the loud one instead of 20) - the
  curves are valid if the amp's EQ sits after its distortion (usual). CH3_T00 was 4 dB quieter than T13 and all other
  CH3 sweeps (same shape): left out, CH3 uses T13 alone. CH1 / CH2 references agree within 0.9 dB.
- Check: all captures load and play, filters fine. Loudness across GAIN after calibration: CH1 within 0.2 dB; CH2 /
  CH3 dip up to ~1 dB at some in-between positions (blend of two differently distorted captures + whole-sample
  delays). Possible improvement (owner to decide): fractional-sample alignment / loudness-compensated blend.
- Not yet heard by ear. Amps sent to the owner (not committed).

## 2026-11-01 — Session 4k: channel number in recording track names - Claude (Opus 5.5)

- Owner: both REAPER projects get the channel in front of each track name (CH1_G1_gain_0900, CH1_T00_ref_all_noon)
  and record monitoring off on every track (his files had it on again). Files sent, original names, unzipped.
- Builder: a leading "CHn_" in a sweep file name is ignored (it already ignored it in NAM names: only "gain_HHMM"
  is looked for). ui_snapshot uses CH1_ names for one capture and one sweep. In the next release.

## 2026-11-01 — Session 4j: release 0.9.6 - Claude (Opus 5.5)

- Owner: publish. Version 0.9.6 (CMakeLists, AMPSURD.iss, build_pkg.sh), RELEASE_NOTES 0.9.6, release by the
  workflow. Next: owner signs the Windows files (sign_release.ps1 -Version 0.9.6).

## 2026-11-01 — Session 4i: amp INPUT compensation follows GAIN (AMPSURD amps) - Claude (Opus 5.5)

- Owner approved. The per-amp INPUT keeps the amp's loudness through an INPUT -> loudness curve. For an AMPSURD amp
  the curve was measured at the GAIN position at load time, so after a big GAIN move the level while turning INPUT
  could be a little off (the sound itself was right).
- Now the curve remembers the GAIN it was made at; 400 ms after GAIN stops moving (by 0.25 or more) it is made again
  in the background at the new position (loadSlotModel already sets the morph to the current GAIN). A curve that
  finishes while GAIN moved on is made again. The old curve keeps working meanwhile.
- Files: plugin/PluginProcessor.h/.cpp (DriveCurveState::ampGain, timer debounce, getDriveCurveAmpGain),
  tests/ui_snapshot.cpp (AMPSURD AMP INPUT test).
- Tested: compiles in CI (Windows + macOS). The new ui_snapshot check (AMPSURD AMP INPUT) is written but could not run
  here (this container has no JUCE Linux libraries); run it on the next local build. Next release: 0.9.6.

## 2026-11-01 — Session 4h: recording kit for AMPSURD amps - Claude (Opus 5.5)

- Owner plans 7 gain captures per channel (9-15 o'clock, boosted by a screamer), 3 channels. Tone sweeps: screamer
  off, gain at minimum, per channel (5150 III: one EQ per channel) - 7 NAMs + 14 WAVs per channel, 63 files.
- Sent a REAPER project (AMPSURD_amp_recording.zip): 63 recording tracks named like the files (folders CH1-CH3), a
  REAMP OUT track with the NAM test file / sweep under each region, 63 named regions saying what to set, notes.
- Builder: sweep file names may carry REAPER take numbers ("-001", " (2)"). CI green.
- Open (owner to decide): Farina deconvolution (distortion separated) + a third, quieter sweep for hot channels.

## 2026-10-31 — Session 4g: release 0.9.5 - Claude (Opus 5.5)

- Owner: publish the dialog fix. Version 0.9.5, RELEASE_NOTES 0.9.5, release by the workflow. Next: owner signs the
  Windows files (sign_release.ps1 -Version 0.9.5); the Mac tester checks Save as / Import pack in the standalone app.

## 2026-10-30 — Session 4f: macOS standalone dialogs could not be typed into / browsed - Claude (Opus 5.5)

- Mac tester (M5, newest macOS, 0.9.2): in Logic (plugin) Save as / renaming works; in the standalone app SAVE AS
  keeps the default name and only saves into Documents (no typing, no browsing) - the same as the earlier "Import
  pack dialog cannot be clicked".
- Cause: the standalone editor took the keyboard focus every timer tick (30 Hz) when no component had it (for the
  player's Space / R / W). With a native dialog in front, grabKeyboardFocus() made AMPSURD's window key again, so the
  dialog lost the keys all the time. The plugin has no player, so it never grabbed - which is why Logic worked.
- Fix: grab only while AMPSURD's own window is focused, the app is in front and no modal window (name prompts) is
  open. Applies to every dialog (Save as, packs, LOAD NAM, IR, tones, EQ presets, builder) and the camera window.
  Not testable here (no Mac GUI); the tester checks. The 150 ms delay after menus (session 3z) stays (harmless).

## 2026-10-30 — Session 4e: release 0.9.4 - Claude (Opus 5.5)

- Owner: publish (also Windows). Version 0.9.4, RELEASE_NOTES 0.9.4 (AMPSURD amps, tones, stacked pedal frames),
  release made by the workflow. Next: owner signs the Windows files (installer/sign_release.ps1 -Version 0.9.4).

## 2026-10-30 — Session 4d: AMPSURD amp (.ampsurdamp) - Claude (Opus 5.5)

- Owner: a new format with real amp knob behaviour, recognised alongside .nam, .ampsurd presets / packs and tones.
- docs/AMPSURD_AMP.md. Core: CaptureModel::makeMorph (GAIN: the two captures around the knob blended, per-step
  level / polarity / delay; morphPair), ToneSweep (the owner's sweep file bit-identical, analysis with loud / quiet
  choice), ToneStack (interpolated curves, minimum-phase FIR). Engine: per-slot tone-stack IrSlot after the amp
  (empty = untouched), SlotSettings::ampGain -> CaptureSlot::setMorphPosition. Plugin: AmpProfileFile (zip read /
  unpack to a cache folder, builder from a folder of recordings), AmpsurdProcessor::loadSlotModel (every place that
  loads a slot's model: load, re-measure, INPUT curve, pedal re-measure; steps measured once per file / rate / ECO and
  cached), params sN_ampGain / Bass / Mid / Treble, updateToneStacks() in the timer. UI: rotary knobs under the name
  on the slot (only the measured tone knobs), LookAndFeel::drawRotarySlider, LOAD NAM / drop accept .ampsurdamp,
  settings menu "Build an AMPSURD amp from recordings...".
- Tests: amp_profile_test (new, CI), ui_snapshot AMPSURD AMP (build from synthetic recordings -> load -> BASS max
  +8.2 dB at 80 Hz vs the measured +8.8 dB at 60 Hz, GAIN steps differ, preset keeps knobs). All suites pass.
- Not testable here: real recordings of the owner's amp (sheet + sweep file sent).

## 2026-10-30 — Session 4c: AMPSURD tones (.ampsurdtone) - Claude (Opus 5.5)

- Owner: a new file format for ONE tone - an amp-only capture + IR + EQs + effects / levels of that amp - without
  the rig's general settings, to save and open quickly.
- .ampsurdtone (XML "AMPSURD_TONE" v1): capture, pedal 1 / 2, IR (file or "ampsurd-ir2:" AMPSURD IR) by path (found
  again by name next to the tone or in the AMPSURD folders, like presets) + every parameter of that amp without its
  slot number (ECO, INPUT / OUTPUT, the amp's EQ, IR ON and the IR's EQ, pedal ON / LEVEL). Not in it: mix share,
  PAN, MUTE / SOLO, alignment, Global EQ / effects. AmpsurdProcessor::saveTone / loadTone (pedals first, then the
  capture, then settings and IR; one undo step), getToneFolder() = Documents/AMPSURD/Tones.
- UI: EDIT -> TONES (saved tones = one click to load, "Save this amp's tone as..." with a name, load from a file,
  open the folder); slot right-click -> Tones...; LOAD NAM also opens .ampsurdtone; a tone dropped on a slot loads.
- ui_snapshot TONES test (save amp 1 with pedal + AMPSURD IR + EQs, load into amp 3: identical, amp 3's PAN kept,
  wrong file refused). All tests pass with / without the player.
- Owner: stay with 2 pedals; show them on the slot as stacked frames (stack of paper), a bypassed one dimmed but
  visible; a tone must hold everything of the slot. Frames: Content::paintPedalStacks (4 px per pedal up / left,
  clipped so only the top / left edges show; bypassed = dimmed + dashed). Tones hold every parameter of the amp's
  chain (pedals, IR + IR EQ, EQ, ECO, INPUT / OUTPUT); rig placement (fader, PAN, MUTE / SOLO, alignment) stays out.
  ui_snapshot PEDAL FRAMES test.

## 2026-10-29 — Session 4b: loud click vs guitar, video playback, release 0.9.3 - Claude (Opus 5.5)

- Owner (test build): IR map fine (the earlier problems were an older build); "guitar tone and click track on its
  loudest setting don't mix well"; "recorded video cannot be played" ("The video cannot be played: Can't create
  window"); publish a new version with the new mic order.
- Metronome: the hi-hat at +12 dB peaked at ~4 (!) and the player's safety limiter turned the whole sum down on
  every click (measured: the guitar -10.9 dB). Now the clicks are made into their own block, delayed by the
  limiter's look-ahead (timing unchanged: recorder_test click / take alignment still exact), soft-limited
  (0.7 tanh) and added AFTER the limiter only into the headroom left to -1 dBFS (PlayerRecorder::mixClicks). The
  guitar is no longer turned down (-0.9 dB in the test window, mostly the click itself). recorder_test: new check.
- VIDEO playback (Windows): juce::VideoComponent::load() needs the component inside a window (DirectShow opens a
  native child window in the top-level peer); it was loaded before being added -> "Can't create window".
  CameraView::loadPlayback() adds it first, then loads (both the last take and saved videos). Not testable here
  (no Windows camera); the owner checks.
- Version 0.9.3 (CMake, AMPSURD.iss / build_pkg.sh examples), RELEASE_NOTES 0.9.3 (everything since 0.9.2),
  release made by the workflow. Next: owner signs the Windows files (installer/sign_release.ps1 -Version 0.9.3).

## 2026-10-29 — Session 4a: AMPSURD IRs mic order - Claude (Opus 5.5)

- Owner: on the IR map, order the mics per speaker SM57 - R121 - MD421 (was SM57 - MD421 - R121).
  CabIrModel::micOfRow / rowOf map the map row to the model's mic; between two rows the neighbours are now
  SM57 / R121 and R121 / MD421. Presets now write "ampsurd-ir2:<row>,<mm>"; the "ampsurd-ir:" refs of the
  2026-10-28 test builds still load (same speaker, nearest mic). cab_ir_test (288 files, names, old refs) and
  ui_snapshot pass.

## 2026-10-28 — Session 3z: tester fixes, AMPSURD IRs, pedals before the amps, EQ presets - Claude (Opus 5.5)

- Owner's list of the day (ROADMAP 3m-3q) + a Mac tester (M4 Pro, macOS Tahoe, Audient EVO8): pack import dialog
  could not be clicked; FRANKENSTEIN needed ~5 presses; "phasey" blend with several amps; latency "the same
  as my plugin". Owner: implement everything, no significant latency on any modern PC / Mac.
- FRANKENSTEIN: the button switched Frankenstein on / off while EDIT, IR, the player, ROOT, DOUBLER or GLOBAL
  covered it (so nothing seemed to happen). Now: on + shown -> off, otherwise on AND shown
  (AmpsurdEditor::frankensteinPressed). ui_snapshot FRANKENSTEIN button test.
- macOS file dialogs: pack import / export and "Load NAM..." from a menu open 150 ms after the menu has closed
  (a dialog opened inside the menu's callback can stay unclickable on macOS). Not reproducible here (Linux);
  the tester should confirm.
- Phasey blend: automatic alignment checked at 44.1 / 48 / 96 kHz (same offset and polarity within 0.014 ms,
  ui_snapshot ALIGN AT ANY RATE). Nothing wrong found; different mics / cabinets cannot be aligned by a delay
  (REVIEW 2.3). Asked for the tester's captures / an EDIT screenshot.
- Full A2 by default: "Load A2 captures as Lite (ECO)" off unless the user switched it on before.
- EQ COPY: one paste per copy (all buttons back to COPY); CANCEL COPY on the copied EQ (button 100 px), Ctrl+Z
  (undo takes back the copy first), Esc, or 20 s. ui_snapshot EQ COPY test extended.
- EQ PRESETS (button in every EQ graph): factory curves embedded from plugin/assets/eq/*.ampsurdeq (empty until
  the owner chooses them), the user's own in Documents/AMPSURD/EQ, "Save this EQ as..." (name), load = one undo
  step. ui_snapshot EQ PRESETS test.
- AMPSURD IRs: the owner's synthetic set (AMPSURD_IRs v6, make_irs.py) ported exactly to core/CabIrModel
  (cab_ir_test: all 288 files, largest difference 6e-8; 5 reference files in tests/data). Any point between the
  grid (rows blended in dB, position continuous), any sample rate, ~7 ms per IR. CabIrMatrix overlay (IR ->
  AMPSURD IRs): rows speaker x mic, columns 25-100 mm, click / drag / HOVER TO LISTEN (no undo steps: the
  processor's irPreview flag) / SNAP TO GRID, SAVE IR (= the owner's file to 1 LSB), EXPORT ALL 144. Presets
  store "ampsurd-ir:<row>,<mm>", packs need no file. loadCabIr() + adoptIr() (shared with file IRs).
- Pedals before the amps (serial chain step 1): Engine pedals[slot][2] (CaptureSlots before the amp: crossfaded
  ON / bypass, smoothed LEVEL, a bypassed pedal does not run = bit-identical), params sN_ped1On/Level,
  sN_ped2On/Level, loadPedal / removePedal, the amp measured through its pedals (load, re-measure, INPUT curve via
  a new `pre` hook in CaptureAnalyzer::driveCurve), input calibration into the first active pedal, latency incl.
  pedal resampling, presets (pedal1Path / pedal2Path), packs, undo, REMOVE. UI: EDIT row "BEFORE THE AMP"
  (PEDAL 1 -> PEDAL 2 -> AMP: name / load / drop, ON, LEVEL), slot line "name ->". engine_test (bypass
  bit-identical, on changes the sound, no click when switched on), ui_snapshot PEDALS test.
- Latency (ui_snapshot LATENCY): AMPSURD adds 2.2 ms at 48 kHz (8-sample aligner + 1 ms FREE headroom + 1 ms
  limiter look-ahead), 2.8 ms at 44.1 kHz (resampling to the captures' 48 kHz), 2.5 ms at 96 kHz; +5 ms with
  PITCH. CPU (ampsurd_bench here, a slow cloud core): one Full A2 ~9 % of a core, five ~50 %; AMPSURD spreads
  the amps over several cores - 64-128 sample buffers are realistic on a modern PC / Mac.
- Also: .gitignore let tests/data/ampsurd_irs/*.wav through (CI cab_ir_test had found 0 files).
- Tests here: ui_snapshot with / without AMPSURD_FORCE_PLAYER (all PASS), recorder_test, tone_test, engine_test,
  cab_ir_test. Not testable here: macOS dialogs, real listening (IR map, pedals).

## 2026-10-24 — Session 3y: release 0.9.2 (Windows + macOS) - Claude (Opus 5.5)

- Owner: publish the installers for Mac and Windows (VIDEO recording still has problems - details pending).
- Version 0.9.2 (CMakeLists, examples in AMPSURD.iss / build_pkg.sh); RELEASE_NOTES: a 0.9.2 section with
  everything since 0.9.1 (VIDEO marked as having known recording problems; first macOS release); README:
  macOS .pkg available now. Release made by the workflow (workflow_dispatch publish_release on main): normal
  release "AMPSURD 0.9.2 (beta)" with AMPSURD-Windows-Setup.exe, AMPSURD-Windows.zip, AMPSURD-macOS.pkg,
  AMPSURD-macOS.zip. Next: owner signs the Windows files (installer/sign_release.ps1 -Version 0.9.2).

## 2026-10-24 — Session 3x: video takes for spontaneous ideas - Claude (Opus 5.5)

- Owner: after a saved video take, REC asked REPLACE? (it only meant the take in the player - the MP4 is never
  overwritten) and it was unclear whether saved videos can be watched in the window; the feature is for
  spontaneous ideas only, so SAVE MP4 can go, but a notice after recording that the video is saved is wanted.
- PlayerPanel: remembers which take's camera file was saved (savedTakeVideo); REC on a saved video take starts a
  new take at once (status: where the previous one is). REPLACE? only for a take that would be lost (audio
  take, failed save).
- Camera window: SAVE MP4 removed (SAVE AS -> MP4 VIDEO in the player still exists); notice over the picture:
  "SAVING THE VIDEO..." -> green "VIDEO SAVED: <name>" for 6 s (red if it failed); WATCH box: "Last take (with
  AMPSURD's sound)" + the saved videos in Recordings, newest first (re-read after a save and every ~2 s); PLAY
  plays the chosen saved video with its own sound (the player stays stopped); SHOW FILE reveals the chosen
  video. Window 600 x 590.
- Tested (Linux, no camera): ui_snapshot with and without AMPSURD_FORCE_PLAYER - all PASS, new check CAMERA
  WINDOW (no SAVE button, WATCH = last take + the .mp4 files in Recordings: 0 and 1 file); 20_camera_window.png
  with the notice. recorder_test ALL PASS. Not testable here: recording and playing real videos (owner, Windows).

## 2026-10-24 — Session 3w: fixed download names, normal releases, website material — Claude (Opus 5.5)

- Owner: ampsurd.com downloads straight from GitHub. Release files now have the same names in every release:
  AMPSURD-Windows-Setup.exe (Inno OutputBaseFilename), AMPSURD-Windows.zip (VST3 + AMPSURD.exe),
  AMPSURD-macOS.pkg, AMPSURD-macOS.zip (app + VST3 + AU, signed and stapled). The release job creates normal
  releases (--latest, no --prerelease; "beta" stays in the title / notes), so
  https://github.com/SymbiOrbis/ampsurd/releases/latest/download/<name> always gives the newest.
- sign_release.ps1: downloads AMPSURD-Windows.zip (older releases: the two versioned zips), signs, builds
  AMPSURD-Windows-Setup.exe (an older tag's versioned installer name is renamed), uploads the fixed names and,
  for an old-style release, deletes its unsigned versioned files.
- Check for updates: unchanged logic (newest by version tag from /releases; asset names and the
  pre-release flag do not matter) - parsing moved to latestFromReleases(), ui_snapshot test with a normal
  release with fixed names, an older pre-release and a draft -> 0.9.2.
- Docs: README, BUILD_WINDOWS / BUILD_MACOS, CODE_SIGNING, RELEASE_SIGNING, RELEASE_NOTES.
- Note: v0.9.1 (published as a pre-release with versioned names) does not answer the /latest/download links;
  they work from the next release on (or if v0.9.1 is changed - asked the owner).
- Website material: tests/ui_snapshot has a web shots mode (AMPSURD_WEB_SHOTS=1 AMPSURD_FORCE_PLAYER=1,
  `ui_snapshot <dir> <a.nam> <b.nam> <c.nam>`): a demo rig (the three NAM Core example captures under honest
  names, a synthetic demo cabinet IR, mix 40/35/25, pans L30/C/R30, Global EQ, gate), the whole window and
  precise 2x crops of each feature (slots, GLOBAL, tuner, gate / output row, header, EDIT EQ, COPY / PASTE, IR,
  delay, reverb, pitch, Frankenstein, ROOT, DOUBLER, player with backing, take and metronome, preset menu drawn
  with AMPSURD's look). 18 PNGs in website/screenshots/, plain-language texts in website/FEATURES.md (checked
  against the code / tooltips). Camera window not shot (no camera here).

## 2026-10-24 — Session 3v: macOS signing + notarization in CI — Claude (Opus 5.5)

- Owner: Apple Developer account (Individual, Team 93DWMMFZ87, valid until 2027-10-24) and the repository
  secrets exist; sign and notarize the macOS build.
- CI (macos job): new step imports both .p12 (secrets trimmed of whitespace / CR LF, base64-decoded) into a
  temporary keychain (random password, partition list for codesign / productbuild), finds the identities
  "Developer ID Application/Installer ... (93DWMMFZ87)", writes the notary key (.p8) to the runner's temp
  folder; without the secrets (forks / PRs) a notice and the old unsigned build. A last step (always) deletes
  the keychain and the key files.
- installer/macos/build_pkg.sh: with AMPSURD_SIGN_APP the bundles are signed (inner code first, then the
  bundle; --options runtime --timestamp; the app with entitlements-app.plist: audio input + camera - the
  camera because VIDEO takes need it under the hardened runtime; Info.plist already has the microphone and
  camera texts), the .pkg with Developer ID Installer (--timestamp, pkgutil --check-signature); with the notary
  key: notarytool submit --wait (log printed on failure), staple the .pkg and the three bundles (fallback:
  notarize the bundles separately if a ticket is not found), verify codesign --verify --deep --strict,
  stapler validate (all), spctl -a -vv (app), spctl -a -t install -vv (.pkg) - any problem fails the job;
  only then the zips. The installer's welcome page says "Signed and notarized by Apple (Developer ID:
  Radovan Glovna)" or the old unsigned note. "macOS build: notarized / unsigned" in the log (notice).
- Docs: RELEASE_NOTES (macOS: signed and notarized, no "Open Anyway"), README, CODE_SIGNING, BUILD_MACOS.
- Still needed: a real-Mac test (audio interface, Logic / GarageBand).

## 2026-10-24 — Session 3u: ONE undo history (Ctrl+Z also undoes takes) — Claude (Opus 5.5)

- Owner (approved): Ctrl+Z must undo any step, also a take - no categories of actions; the player's own UNDO
  button is redundant (the header arrows and the shortcut do it) -> removed.
- PlayerRecorder history is now snapshots (backing file + VOL, clips, video) with undo AND redo; steps:
  recording / punch, edge move, deleting the guitar track, BOUNCE, deleting the backing (X / REMOVE),
  LOAD BACKING. onNewStep reports each step to the processor.
- AmpsurdProcessor keeps the order of all steps ('S' sound / rig, 'P' player): undo() / redo() (Ctrl+Z,
  Ctrl+Shift+Z / Ctrl+Y, the header arrows) take back / redo whatever was done last; a new step of either
  kind ends the redo branch of both. While recording the player step is not undone (nothing happens).
- Tooltips / status texts say Ctrl+Z; the backing VOL slider follows a restored value.
- ui_snapshot ONE HISTORY: sound, take deleted, sound -> Ctrl+Z x3 in reverse order, Ctrl+Y x3 forward;
  DELETE BOXES uses Ctrl+Z and checks the player has no UNDO button. recorder_test unchanged (BOUNCE / CLEAR
  undo through the player's history).
- CI caught a crash (tone_test, both OSes): the line connecting the player to the history was placed under
  an `if` without braces, so it ran without a player too (= the plugin in a DAW) and dereferenced null. Fixed
  (braces); my local runs had all used AMPSURD_FORCE_PLAYER=1. CI now reports every test's exit code and
  last lines as annotations (crashes without [FAIL] were invisible), the tools included.

## 2026-10-24 — Session 3t: player / video fixes after the owner's test — Claude (Opus 5.5)

- Owner: the recorder's mix does not play, the video does not start recording. His Recordings (folder
  access): the MP4 mux works (two 26 MB MP4s from last night); today's video attempts stopped after 0.15 s
  (5 KB / 77 KB camera files), and a 504 MB mix export (a 10-minute take) ran just before.
- Causes found and fixed:
  1. PLAY and REC were silently ignored while a SAVE AS / BOUNCE runs (busy). Now the status says so with the
     progress ("Still saving ... %").
  2. The automatic MP4 rendered the whole song's sound on the message thread (a long song froze the window);
     now rendered in the background thread together with the mux.
  3. Replacing a video take cleared the old take in the background; REC could then start as a PUNCH-IN into
     the old take. startVideoTake now waits for the cleared take (renderNow) and refuses while saving.
  4. Camera-window PLAY stopped when the video's isPlaying() lagged (Windows): now it ends at the video's last
     frame or when the player stops.
- recorder_test: CLEAR + REC = a new take (no punch-in); UNDO twice restores the old take.
- Open (asked the owner): one undo history for everything (Ctrl+Z also undoes takes).

## 2026-10-23 — Session 3s: SAVE AS can write a pack — Claude (Opus 5.5)

- Owner: SAVE AS should also offer .ampsurdpack (first asked for a small menu, then: just extend the file
  type of the SAVE AS dialog). The dialog's file types are now "*.ampsurd;*.ampsurdpack": a name ending in
  .ampsurdpack writes the pack (preset + used NAMs / IRs + README, the same as PRESET -> Export pack, with the
  licence note afterwards), anything else the preset (.ampsurd). PRESET -> Export / Import unchanged.
  Tooltip: "Save the preset, or a pack with its NAM captures and IRs". JUCE showed both patterns as ONE entry
  in the Windows "Save as type" list - owner: they must be selectable one or the other. New SaveDialog
  (own code): Windows = the system IFileSaveDialog with two entries ("AMPSURD preset (*.ampsurd)", "AMPSURD
  pack with NAMs and IRs (*.ampsurdpack)", the extension follows the type); macOS = NSSavePanel with a
  "Format" pop-up (the extension follows it); the chosen type decides the extension. Linux test builds keep
  JUCE's chooser. Compiled for Windows / macOS by CI only.
- ui_snapshot SAVE AS: both types offered; .ampsurdpack -> pack with 2 captures + preset + README;
  .ampsurd -> a plain preset.

## 2026-10-23 — Session 3r: the video gets its sound automatically; delete boxes next to the tracks — Claude (Opus 5.5)

- Owner: video and track are recorded, but separately - the video has no sound. Checked his Recordings
  (folder access granted): the camera WMV (WMV3 1280x720, 33 s, ~30 fps) and the take WAV exist, but no MP4
  was ever written. The WMV carries no frame rate (r_frame_rate 1000/1 = the ASF time base); the Windows mux
  passed that to the H.264 encoder, which rejects it. Fix: a frame rate outside 5..120 fps -> 30 fps (frames
  keep their own time stamps). And the MP4 WITH the sound is now made automatically when a video take ends
  (when the camera file is complete); SAVE MP4 makes another one (e.g. after changing SOUND OFFSET or the
  sound choice). The take stays a separate audio track as before.
- Delete boxes: right next to each track, centred on it (owner); labels back at the left.
- Not testable here (Media Foundation is Windows-only): the owner's test decides; a failure shows the exact
  error text in the camera window / player status.

## 2026-10-23 — Session 3q: delete boxes, MUTE, the owner's process rule — Claude (Opus 5.5)

- Owner rule: answer questions and ASK before implementing a proposed solution (PROJECT_STATUS). The
  DROPOUTS change (3p) was implemented without asking; the owner agreed afterwards.
- Player: CLEAR TAKE removed; a square X (DeleteBox) before BACKING and GUITAR, tracks moved right (label
  column 80 -> 104 px). X -> "Delete the ... track?" over the lane with DELETE (red) / CANCEL; guitar = clearTake
  (UNDO brings it back), backing = removeBacking. Disabled while recording / when empty.
- Master row: MUTE right of BYPASS - the whole output (incl. the player) to exact silence with a linear 20 ms
  fade, back the same way; red when on (LookAndFeel property redWhenOn); not a parameter, so never saved
  in a preset / project. Input / output blocks 240 px, BYPASS 80 px to make room.
- ui_snapshot: MUTE (0.34 -> 0 -> 0.33, not in the state), DELETE BOXES (2 boxes, no CLEAR TAKE, CANCEL keeps,
  DELETE removes, UNDO restores; 19b_player_delete.png).
- Open questions to the owner: X on a bounced backing = delete it (now) or go back to the backing before the
  bounce? Keep the REMOVE button next to LOAD BACKING (now the same as the X)?

## 2026-10-23 — Session 3p: DROPOUTS counter without the start-up one — Claude (Opus 5.5)

- Owner: why is there always 1 dropout, what does it mean, does it need to be shown? It counts audio blocks
  that were late (AMPSURD's own load measurer + the standalone driver's missed buffers) = audible clicks; it
  is shown only when > 0. The constant 1 is almost certainly the start: the driver / the first blocks after
  the audio starts (or after an amp is loaded) are often late once. Now not counted: the first 3 s after
  prepareToPlay and 2 s after an amp finished loading. Tooltip on the footer explains it (larger buffer, ECO,
  fewer amps). Not testable here (no real driver); owner to confirm it stays hidden.

## 2026-10-23 — Session 3o: UNDO takes back a BOUNCE — Claude (Opus 5.5)

- Owner: not clear how to delete a bounced track. Before: BOUNCE replaced the backing and cleared the undo
  history; only REMOVE (the whole backing, original song included) was left. Now the bounce remembers the
  backing file + VOL, the guitar track's clips, its undo history and the video; UNDO first undoes recordings
  made after the bounce, then the bounce itself (bounce files stay in Recordings). Tooltips / status say so.
  recorder_test UNDO BOUNCE: 1st UNDO = the 2nd take, 2nd UNDO = the bounce: backing 'clicks48' and the
  1st take back (0.700 = 0.5 + 0.2).

## 2026-10-23 — Session 3n: camera window - PLAY, saving without a dialog — Claude (Opus 5.5)

- Owner: saving the video does not work, the buttons do not react, the window only closes with X. Most
  likely cause: the save dialog (and the "Replace?" dialog) opened behind the camera window, which stays on
  top, and blocked the app. No dialogs any more: SAVE MP4 writes "AMPSURD video <date time>.mp4" straight
  into Documents / AMPSURD / Recordings (status: the name, or the error text to report), SHOW FILE reveals
  it; REC with a take there shows REPLACE? on the button (REC again within 3 s).
- Owner: play the video back before saving. PLAY in the camera window: juce::VideoComponent plays the
  take's camera file muted, the player plays the song from the matching position (song time = video time -
  lead, the same sync as the saved MP4, incl. SOUND OFFSET); ends with the video, STOP, REC or SAVE.
  Windows / macOS only (JUCE has no video playback on Linux).
- Not testable here (no camera / video playback in the Linux build): needs the owner's test on Windows.

## 2026-10-22 — Session 3m: DOUBLER less flanger, camera window in front — Claude (Opus 5.5)

- Owner: the DOUBLER sounds a bit like a flanger. Cause: an exact copy with a slowly moving delay summed with
  the guitar in each speaker = a moving comb = a flanger. Wander halved (+-0.3..2 ms), drift 2x slower
  (OU 2.5 s) and nearly still in sustained notes (10 % speed), plus four decorrelation all-passes per take
  (700 Hz - 7 kHz, random, drawn with the take): no regular comb any more. doubler_test: sustained drift
  0.46 cents sd (was 2.28), while picking 2.10 (was 3.84); limits tightened (sustained max < 4 cents).
- Owner: when saving the video, the camera window is behind AMPSURD and cannot be brought to the front;
  saving does not work. Camera window always on top of AMPSURD; the MP4 save dialog is opened with the
  camera window as its parent (in front of it). Asked the owner for the status text if saving still fails.

## 2026-10-22 — Session 3l: blend tone learned while playing — Claude (Opus 5.5)

- Owner (newest build): the 50:50 blend still loses highs. Checked the whole plugin path (ui_snapshot, new
  check BLEND TONE in the plugin): with the test captures the 50:50 blend is within 0.6 dB of its amps in
  every octave - the correction works as designed. What it cannot know: the amps' own EQs, the IR EQs and
  how the guitar is really played (it is computed from the test signal).
- New BlendToneTracker (core/BlendToneEq): while playing, every audible path (as it is mixed: after IR,
  EQ, alignment, level match) is split into the 10 bands (band-pass filters) and the per-band covariance of
  the paths is averaged (plain average for the first seconds, then ~6 s moving average; blocks below
  -60 dBFS ignored). The Engine computes the blend EQ from it like from the measured covariance; the
  learned share fades in over the first 4 s of playing. Relative to its own broadband G, so the loudness law
  is unchanged. A new capture or another alignment resets that slot (CaptureSlot swap counter), sleeping /
  waking amps keep what was learned. Only with band data (the plugin always passes it).
- EQ fitting: designs once per iteration; refit only when a band moves by > 0.1 dB.
- engine_test: amp B with its own EQ (-6 dB at 5 kHz, unknown to the measurement), 50:50 after ~12 s of
  playing: within 0.92 dB in every octave, 100 % learned. Older tests unchanged (PAN hard L/R bit-exact,
  SLEEP, MIX loudness 0.07 dB).

## 2026-10-22 — Session 3k: owner's notes on the last build — Claude (Opus 5.5)

- GUITAR PAN is now RECORDED (owner: stereo layering - click centre, take left, BOUNCE, take right). The pan
  is applied to the live guitar always (centre = untouched) and before the take is written; the take plays
  back, exports and bounces as recorded (no pan applied again). GUITAR VOL unchanged (monitors while
  recording + playback level, never the file). recorder_test: file hard left, playback with PAN centre still
  left only.
- Camera window: REC / STOP, SAVE MP4..., sound choice (synced with the player's GUITAR + BACKING /
  GUITAR ONLY), running time in the REC VIDEO tag, the player's status line at the bottom. REC there with a
  take present asks "Replace it?" (dialog) instead of the 3 s double press. A video take starts at the
  song's start. Window 600 x 560.
- Timeline scroll bar 16 -> 8 px (owner: half).
- A / B / COPY TO B explained (chat). Blend tone measured at 1/6 octave (blend_spectrum ... fine): before
  the correction -4.9 dB at 4.5 kHz, with it within +-1.6 dB (mostly +-0.5). Owner still hears fewer highs:
  asked which build / captures / IRs before a finer (continuous) correction curve.

## 2026-10-22 — Session 3j: DOUBLER (experimental double tracking) — Claude (Opus 5.5)

- Owner: a tester suggested a doubler like MIMIQ and sent his REAPER script ("Performance Doubler 2.2").
  Answered: one input is enough, ~1 % CPU. Owner: use it as inspiration, write our own code. Done: own
  implementation, ideas only (no code taken) - docs/DOUBLER.md.
- core Doubler: mid of the amp mix into a delay line; 1-3 takes, each read 8-33 ms later (TIGHT) with a
  16-tap Kaiser-windowed-sinc fractional read; the delay wanders smoothly (OU process -> tanh -> two 2 Hz
  smoothers; faster while picking, a quarter in sustained notes); per-note intonation (cents, relaxes in
  0.3 s) and pick strength at every detected attack, applied when the take plays it; per-take tone (high
  shelf +-2.5 dB, pick-position comb 0.5-2 ms); new timing / tone only in silences longer than any read
  point (5 ms crossfade); LOW MONO (LR4, lows only from the dry guitar); loudness kept (1/sqrt(1 + n g^2) on
  the highs); dry not delayed (no latency); layout 1 = dry L / take R, 2 = dry C / takes L+R, 3 = 4 takes.
  Off: 30 ms fade, then untouched.
- Processor: dbl* parameters (off by default), after the gate, before the effects. CMake option
  AMPSURD_DOUBLER_MODULE (default ON) -> AMPSURD_DOUBLER.
- UI: DoublerPanel (ON, DOUBLES 1/2/3, TIGHT, LEVEL, WIDTH, LOW MONO, CHARACTER, stereo picture with each
  take's current delay). Master row: DOUBLER button; input / output blocks narrower again (26 px each),
  buttons 6 px apart, FRANKENSTEIN 128 px, so BYPASS still fits.
- Tests: tools/doubler_test (14 checks, CI Windows + macOS): pitch drift 2.3 cents sd sustained (max 7.5),
  3.8 sd while picking (max 15.5); 26 / 26 attacks; 25 redraws in 26 pauses; no clicks; loudness within
  1 dB; mono sum >= -2.9 dB; LOW MONO 50 Hz +-0.1 dB; random settings stable; CPU 3 takes 1.1 % of a core.
  ui_snapshot DOUBLER (21_doubler.png).
- Not done: listening tests (owner, tester).

## 2026-10-22 — Session 3i: blend tone EQ (a blend keeps the tone of its amps) — Claude (Opus 5.5)

- Owner approved the fix for the darker 50:50 blend (Session 3h). New `core/BlendToneEq`: the mix law is
  applied once more in 10 frequency bands (octaves up to 2.4 kHz, half octaves above; the measured
  covariance is now also split into these bands by `CaptureAnalyzer::covariance`). Band b needs G_b / G on
  top of the broadband G so the blend has, in every band, the percentage-weighted average power of its amps.
  A static, smoothed (50 ms) EQ on the fader blend applies it: low shelf 150 Hz, 8 bells one band wide, high
  shelf 9.6 kHz (Simper SVF), filter gains fitted so the cascade hits the wanted value at each band centre;
  +-6 dB per band; bands with practically no energy are left alone.
- Like G it changes only with the mix / captures / alignment, never with the playing. One amp alone, an
  unmeasured amp, NOTES mode or Frankenstein TONE (which has its own band split): no EQ, bit-identical.
  Applied after the fader sum, before the Frankenstein crossfade and the Global EQ; same EQ on L and R.
- Measured (tools/blend_spectrum, octave bands 250 Hz - 8 kHz, blend vs. the average of its two amps):
  A2 + LSTM 50:50 worst -2.5 dB -> -0.6 dB (125 Hz +0.8); A2 + WaveNet -2.2 -> -0.5; LSTM + WaveNet
  +2.5 -> -1.1; A2 + LSTM 70:30 / 30:70 worst 1.1 / 2.7 -> 0.2 / 0.7 dB.
- engine_test (CI, both OSes): BLEND TONE one amp alone bit-identical with and without band data; 50:50
  A2 + WaveNet A1 within 0.43 dB in every band (2.14 dB without); the MIX loudness test now runs with the
  tone EQ and still matches the target within 0.06 dB.
- Not done: listening test by the owner with his own captures.

## 2026-10-22 — Session 3h: metronome HI-HAT, video diagnostics, blend tone measured — Claude (Opus 5.5)

- Owner: the click is quiet even at maximum. VOL range -40..+12 dB (the player limiter keeps the sum at
  -1 dBFS); click sound HI-HAT (white noise differentiated twice = +12 dB/octave, 22 / 35 ms decay, same
  noise every click) or BEEP; HI-HAT is the default of the player window (saved). recorder_test HI-HAT:
  ~35000 zero crossings/s, EVEN clicks identical, +12 dB louder and limited. (The old METRONOME test now sets
  BEEP itself: the player window opened by an earlier test applies its saved sound.)
- Owner: the video "probably was not recorded". Camera errors now reach the status line, and 2.5 s after
  STOP the camera file is checked (missing / empty -> a clear message, otherwise its size and how to save).
- Owner: a ~50:50 blend of two amps has fewer highs than either amp alone. tools/blend_spectrum measures it
  (level match + alignment + G as in the engine, octave bands vs. the power average of both): with the
  example models the 250 Hz - 1 kHz bands add coherently (+0.6..+0.8) and get +1.2..+2.1 dB, while
  4-8 kHz add incoherently or partly cancel (-0.4..+0.1) and end up -0.7..-2.5 dB: the blend is 2-4 dB
  darker in the highs relative to the mids. Cause: one broadband loudness compensation G for bands that add
  differently (different amps' highs are less correlated; tiny time offsets comb at high frequencies).
  Proposed fix (owner to decide): frequency-dependent compensation G(f) from the cross-spectra.

## 2026-10-22 — Session 3g: VIDEO takes — Claude (Opus 5.5)

- Owner: record the PC's camera too (with / without video), two saving options; one continuous take is
  fine; sound of the video = the same GUITAR + BACKING / GUITAR ONLY choice; camera in its own window.
- VideoCapture over juce::CameraDevice (JUCE_USE_CAMERA on Windows / macOS; Windows: DirectShow WMV at
  JUCE's fixed ~0.9 Mbit/s, up to 1280 x 720; macOS: AVFoundation .mov). CameraWindow (own LookAndFeel):
  camera list (last one remembered), preview, REC VIDEO tag, SOUND OFFSET +-500 ms (saved).
- Player: VIDEO button; with VIDEO on REC from STOP = a video take (a second REC within 3 s replaces an
  existing take - UNDO restores it), REC / STOP ends it; punch-in on a video take is refused; CLEAR TAKE
  drops the video. R key goes through the same logic. Header shows VIDEO TAKE.
- Sync: the audio thread stores the wall clock (epoch ms) and song position when the pass starts; with
  the camera's first-frame time (JUCE) and half the device latency + limiter as output latency this gives
  the timeline position of video frame 0; SOUND OFFSET adds to it.
- Save: format MP4 VIDEO -> renderMix (same as audio export) -> muxVideoToMp4: Windows Media Foundation
  (SourceReader NV12 -> SinkWriter H.264 ~6 bit/pixel/s + AAC 192k, 48 kHz via Lagrange resampling,
  interleaved), macOS AVMutableComposition + AVAssetExportSession (HighestQuality, MPEG-4).
- Camera permission text (Info.plist), PRIVACY.md. Tests here: sync arithmetic and take rules
  (recorder_test, CI on both OSes), camera window render. Not tested with a real camera (none here):
  the owner tests on Windows, a Mac tester on macOS.
- Owner: in EDIT the OUTPUT row did not fit any more (centre area 40 px lower since the gate strip).
  LEVEL heading removed, INPUT / OUTPUT moved up, alignment rows 4 px tighter; the loudness note fits too.
  IR editor, ROOT and Frankenstein checked in screenshots.

## 2026-10-22 — Session 3f: GUITAR track PAN / monitor volume; NaN robustness — Claude (Opus 5.5)

- Player: PAN of the GUITAR track (slider under the track name, timeline label column 80 px; same law as
  the amps' PAN). GUITAR VOL and PAN apply to the take on playback, bounce and export, and to the live
  guitar on the monitors while recording (incl. count-in and REC pause) - after the guitar was recorded,
  so the file is unchanged; smoothed, bit-transparent otherwise. recorder_test: -6 dB + hard left ->
  monitors L 0.142 / R 0, file 0.200 / 0.200, playback L 0.142 / R 0.
- Bug found through a "LIMIT -65.1" in a screenshot: one block of NaN / inf input (the test passed an
  uncleared buffer) poisoned all filter / amp states - AMPSURD stayed silent until restarted. Fixed:
  input sanitized (non-finite -> 0, clipped to +-64), and a NaN / inf found before the limiter makes
  the message thread prepare the chain again (suspendProcessing + prepareToPlay). ui_snapshot ROBUST and
  RECOVERY tests.
- Layout (owner): NOISE GATE as a strip in the master section, above INPUT (meter with draggable
  threshold, OPEN / CLOSED, THRESHOLD and DECAY on the right; GATE button below switches it), always
  visible. TUNER moved to the left column of GLOBAL (renamed from GLOBAL EQ / FX; title in the EQ row,
  effects got the room). GLOBAL is the default centre view; the gate + tuner view (CentrePanel) is
  gone. Frankenstein on -> its map with the vertical GLOBAL button; GLOBAL then has CLOSE back to it.
  The tuner runs while GLOBAL is visible. Master section 52 -> 92 px; EQ hint text adapts to width.

## 2026-10-21 — Session 3e: Audio / MIDI settings with single inputs — Claude (Opus 5.5)

- Mac tester: JUCE's Audio/MIDI Settings window only offers "Input 1 + 2" (stereo pairs), so a single
  input cannot be chosen there (the AMPSURD settings menu choice was not found).
- Standalone: AMPSURD's own Audio / MIDI Settings window (Options menu; JUCE's Options button gets a
  transparent click catcher because its listener is private): "Guitar input" combo with the device's
  input names on top, the mute (feedback) switch, and JUCE's device selector with inputs one by one.
  Choosing device input n makes it the only active input (-> processor channel 1, guitar input 1), saved
  with the device state. The settings menu's Guitar input lists the same device inputs (standalone) or
  input 1 / 2 (plugin). "Reset to default state" reconnects the new processor (latency, x-runs, inputs).
- Builds; not testable here (no audio device / display on the Linux build machine) - CI builds both OSes,
  a person has to try it.

## 2026-10-20 — Session 3d: ROOT (experimental low-end module) — Claude (Opus 5.5)

- Tester's brief "Fundamental Extractor / Low-End Root Enhancer"; owner: build it in the app as a
  separate, removable module next to Frankenstein, research the current state first.
- Research (docs/ROOT_MODULE.md, sources there): distorted root + fifth makes a 0.5 f difference tone
  (mostly even-order); virtual-bass research: time-domain NLD for transients, PV smears attacks /
  latency, hybrids not real-time, smooth asymmetric curve, crossover 100-250 Hz; metal practice: fast
  compression of the band below 150-200 Hz, clean low layer + distorted top; dividers only reliable on
  single notes.
- core RootEnhancer: LR4 low band at FREQ, asymmetric curve (x/(1+x) | tanh(2.25x)/2.25) + LP 2.5 x FREQ +
  DC block + RMS loudness match (GROWL), SUB divider (flip-flop on zero crossings, LP, envelope),
  TIGHT HP, BASS EQ (50 shelf / 100 / 250), COMP (thr -12..-30 dBFS, ratio 1..8, auto make-up), level,
  polarity; 20 ms fades; off = bit-identical, idle. No latency, no oversampling needed.
- Processor: root* parameters (off by default), after the engine, before the gate. CMake option
  AMPSURD_ROOT_MODULE (default ON) -> AMPSURD_ROOT; the build without it compiles (checked).
- UI: RootPanel (own files): ON, PARALLEL / POST / SUB, POLARITY, ROOT / FREQ / GROWL / TIGHT / COMP,
  layer curve + meter + COMP reduction, BASS EQ. Master row: FRANKENSTEIN (no "CREATE") + ROOT;
  input / output blocks 26 px narrower each to make room.
- Tests: tools/root_test (11 checks, CI on Windows + macOS), recorder_test ROOT (CI), ui_snapshot ROOT
  (17_root.png). Finding: a distorted major third also yields a (weaker) octave-below tone plus a tone two
  octaves down - the physics claim "only fifths" holds for 2nd order only.
- Not done: listening tests with real guitars. Next (owner): Frankenstein review.

## 2026-10-20 — Session 3c: guitar input 1 / 2 — Claude (Opus 5.5)

- First Mac tester (Scarlett Solo): the guitar was only heard through a DI box into the XLR input, because
  AMPSURD read interface input 1 only and the standalone audio settings show inputs 1+2 as one pair.
- Setting "Guitar input: input 1 / input 2" (settings menu; a setting of this computer, saved in
  AMPSURD.settings; falls back to input 1 when the host / device gives one input channel). processBlock
  reads the chosen channel; raw peaks of the chosen and the other input are kept for the editor.
- Hint: when only the other input has a signal (> -40 dBFS while the chosen one stays < -60 dBFS for 1 s),
  "GUITAR ON INPUT 2?  USE INPUT 2" replaces the INPUT slider and meter (5 s hold); one click switches.
- Tests: recorder_test (runs in CI on Windows and macOS) GUITAR INPUT: guitar on input 2 silent with
  input 1, heard with input 2, other-input peak seen; ui_snapshot: hint shown, click selects input 2
  (16_guitar_input_hint.png). Docs: BUILD_WINDOWS 38, BUILD_MACOS 8, RELEASE_NOTES.
- Owner rule from now on: every feature / look change is implemented for both Windows and macOS.

## 2026-10-19 — Session 3b: macOS 10.15 Catalina — Claude (Opus 5.5)

- Owner asked whether AMPSURD runs on Catalina. Deployment target 11.0 -> 10.15 (JUCE supports 10.11+,
  std::filesystem needs 10.15; the arm64 half stays 11 as Apple requires). The only macOS-11 API was
  std::atomic::wait / notify in ParallelRunner: on Apple (AMPSURD_NO_ATOMIC_WAIT) sleeping workers poll
  every 0.2 ms instead; the audio thread's wake-up becomes a no-op (still lock-free).
- Tested here with the polling mode forced on Linux: engine_test all PASS incl. MULTI-CORE bit-identical,
  ampsurd_bench stress OK. CI checks the x86_64 slices say minos 10.15. Not run on a real Catalina Mac.
- Installer allows 10.15; README / BUILD_MACOS / RELEASE_NOTES say 10.15 Catalina or newer.

## 2026-10-19 — Session 3a: Windows code signing with Certum — Claude (Opus 5.5)

- Owner has a Certum "Open Source Code Signing in the Cloud" certificate (Open Source Developer Radovan
  Glovňa, RSA 3072, until 2027-10-19) via SimplySign Desktop; signing must run on his PC, not in CI.
- installer/sign_release.ps1 (Windows PowerShell 5.1, ASCII only): checks signtool / Inno Setup 6 / gh
  and the certificate (by subject, /sha1 thumbprint, else /a); downloads the release's unsigned VST3 and
  standalone zips plus the tag's source archive; signs AMPSURD.exe and the DLL in AMPSURD.vst3; builds the
  installer from the tag's AMPSURD.iss with SignTool=ampsurdsign + SignedUninstaller=yes injected (ISCC /S,
  sha256, Certum TSA); signtool verify /pa /all + Get-AuthenticodeSignature (Valid, Certum subject,
  timestamp) on every file; zips; gh release upload --clobber; replaces the "NOT code-signed" warning
  in the release notes with "Windows: Signed by Open Source Developer Radovan Glovňa (Certum) ..."
  plus a SmartScreen-reputation sentence. -NoUpload for a trial run.
- Tested here: PowerShell parse, the notes replacement on the real v0.9.1 body, the [Setup] injection,
  the ISCC /S string. Not tested: real signing / Inno / upload (needs the owner's PC).
- Docs: RELEASE_SIGNING.md (owner steps), CODE_SIGNING.md (Certum now, SignPath later option), README
  (signed only when the release page says so), installer/README.md.
- Repo RELEASE_NOTES.md keeps the unsigned warning: CI publishes unsigned, the script swaps it.
- First real run by the owner (2026-10-19 20:33): v0.9.1 re-signed - DONE, all checks passed; the
  release now has the signed installer + zips (uploaded 18:33 UTC) and the "Signed by ..." notes.

## 2026-10-19 — Session 2z: macOS build — Claude (Opus 5.5)

- Owner asked for the app on Apple: same code, features, layout and design. macOS 11+, universal
  (arm64 + x86_64): standalone app, VST3 and Audio Unit (aumf, MIDI in for footswitches).
- CMake: CMAKE_OSX_DEPLOYMENT_TARGET 11.0 (std::atomic::wait), AU format on Apple, microphone
  permission text. ParallelRunner: ARM FPCR.FZ denormal flush, QoS USER_INTERACTIVE on Apple.
  Multi-core off by default on macOS (worker threads are not in the audio workgroup yet; can be
  switched on). Tooltips say Cmd+Z / Cmd+Shift+Z on the Mac (shortcuts already used Cmd).
- installer/macos: build_pkg.sh (ad-hoc signed bundles, component pkgs, non-relocatable, choices,
  licence, welcome page, AU registrar refresh) -> AMPSURD-<version>-macOS.pkg + zips.
- CI: macos job (same tests as Windows + tone_test under Rosetta + auval -strict), release moved to a
  separate job that publishes Windows and macOS files together.
- First green run 39225736530: universal binaries, all tests on Apple Silicon + Rosetta, auval
  AU VALIDATION SUCCEEDED, .pkg ~30 MB. (pkgbuild does not list a .vst3 as a bundle without the
  BundleIsRelocatable key: the script now adds it.)
- Not tested by a person on a Mac. iPad / iPhone not done (ROADMAP: AUv3 app, App Store).

## 2026-10-18 — Session 2y: EQ COPY / PASTE — Claude (Opus 5.5)

- Every EQ (amp EQ 1-5 in EDIT, IR EQ 1-5, Global EQ) has a COPY button next to FLAT (EqCopyButton).
  Clipboard in the processor, session only (copyEq / pasteEq / clearEqClipboard): EQ on / off, band count
  and every band's frequency / gain / Q, as normalised values (all EQs share the parameter ranges).
  Source shows COPIED (click = cancel), all others PASTE -> SURE? (accent) -> paste within 3 s; SURE?
  expires after 3 s and a click anywhere else cancels it (global mouse listener). The EQ glides
  (ParametricEq smoothing); one undo step (snapshot history).
- Owner: after a paste the target shows COPY again (the copy stays for the other EQs; COPY there copies
  that EQ).
- ui_snapshot EQ COPY / PASTE: amp 1 -> amp 3 and -> Global EQ equal (float rounding of the range
  conversion < 0.001 %), SURE? timeout does not paste, undo restores, COPIED click clears.

## 2026-10-17 — Session 2x: public beta 0.9.1 — Claude (Opus 5.5)

- Version 0.9.1 (CMake), release notes for 0.9.1 (not-signed warning and feedback paragraph stay first),
  CODE_SIGNING: 0.9.x betas unsigned. Published with the build workflow's publish_release run.

## 2026-10-17 — Session 2w: move amps between slots by mouse — Claude (Opus 5.5)

- Drag an amp by its name / number onto another slot (JUCE drag and drop; the editor is the container,
  slots are targets, highlighted while hovering). AmpsurdProcessor::swapSlots(a, b): swaps every s<a>_* /
  s<b>_* parameter (incl. IR EQ s<n>_ir_*), the SLOT entries (capture, IR, muted share), remaps the
  Frankenstein section amps, then restores through the normal restore (the two captures reload and are
  re-measured, ~1-2 s; one undo step).
- ui_snapshot MOVE: amp 1 -> slot 3 and back (capture, pan, mix share follow). The mouse gesture itself was
  not driven by a test.

## 2026-10-17 — Session 2v: metronome in the player / recorder — Claude (Opus 5.5)

- PlayerRecorder: metronome added after the guitar is written to disk (heard, never recorded), before the
  sum limiter. Grid from the song start (bar 1 = 0:00) while playing / recording, free running while
  stopped (practice), silent while paused. Accented first beat (1.6 kHz), 6/8 secondary accent on 4,
  45 ms sine clicks. Count-in (0 / 1 / 2 bars) for REC from STOP: the song waits, nothing is recorded,
  the count-in ends on the beat grid at the start position. A jump into the middle of a beat does not click.
- PlayerPanel row: CLICK, tempo (AMPSURD's TEMPO parameter, shared with delay SYNC; type or TAP), 2/4 ... 7/8,
  VOL, COUNT-IN, beat dots (+ "COUNT-IN n"). Click settings stored per computer.
- recorder_test: METRONOME grid + accent (a click every 24000 samples at 120 BPM), count-in 1 bar then
  recording, recorded take contains no click (peak 0). All tests pass.
- EVEN (owner): every click the same sound (no accent); a count-in bar is then 4 clicks.
- MIDI banks proposed to the owner (folders as banks, bank up / down, preset 1-5 in bank, Bank Select);
  waiting for the owner's pedal details before implementing.

## 2026-10-14 — Session 2u: undo / redo as arrow icons — Claude (Opus 5.5)

- Owner: in the standalone app PLAYER / REC overlapped UNDO. UNDO / REDO are now curved-arrow icon buttons
  (32 px); header checked in a render with the player button. Ctrl+Z / Ctrl+Y tested on the editor
  (ui_snapshot "UNDO keys"); the recording is not part of this undo (it has its own UNDO).
- v0.9.0 had 0 downloads: the release was rebuilt from this commit (build workflow input replace_release
  deletes the release and its tag, then publishes again).

## 2026-10-14 — Session 2t: beta feedback channels — Claude (Opus 5.5)

- README + release notes (v0.9.0 release and docs/RELEASE_NOTES.md): Discussions / Issues links and the
  star request, below the not-signed warning (which stays first in the release notes).
- .github/workflows/maintenance.yml (Run workflow by hand): update-release-notes (gh release edit from
  docs/RELEASE_NOTES.md; used for v0.9.0) and create-feedback-discussion ("AMPSURD beta feedback",
  text docs/FEEDBACK_DISCUSSION.md, category General). Claude's environment may not change repository
  settings: the owner enables Discussions (Settings -> General -> Features) and pins the discussion.
- Checked README / release notes / docs: no claim that AMPSURD is signed (installer/README wording fixed).

## 2026-10-14 — Session 2s: public beta 0.9.0 released — Claude (Opus 5.5)

- Release notes start with the owner's beta / not-signed warning; README and CODE_SIGNING.md state that
  releases are NOT code-signed yet (no claim of signing anywhere).
- CI green on aab5913. Pushing a tag is not allowed from Claude's environment, so the workflow got a
  manual "publish_release" run (main only, refuses an existing release, creates tag v<CMake version>).
  Run 38617499224 created tag v0.9.0 on 7e7e765 and the pre-release "AMPSURD 0.9.0 (beta)" with
  AMPSURD-Setup-0.9.0.exe and the VST3 / Standalone zips. Unsigned.
- This fulfils SignPath Foundation's "already released" condition (project doc CODE_SIGNING_PLAN).

## 2026-10-14 — Session 2r: PAN by keyboard, stereo output meter — Claude (Opus 5.5)

- PAN value under each amp is an editable label: click, type L30 / R20 / C (or -30 / 20 / 0), Enter.
- OUTPUT meter split into L and R bars (per-channel peaks from processBlock; mono bus: both the same).
- Checked in ui_snapshot renders; all checks pass.

## 2026-10-14 — Session 2q: MIDI footswitches, preset packs, undo / redo, A/B — Claude (Opus 5.5)

- **MIDI** (NEEDS_MIDI_INPUT on; acceptsMidi): processBlock queues CC / Program Change in a lock-free FIFO,
  the 30 Hz housekeeping acts (plugin/RigControl.cpp). Program Change n -> n-th preset of the preset
  folder (sorted). Settings -> MIDI footswitch / controller: MIDI learn for 30 actions (next / previous
  preset, A/B, bypass, gate, Frankenstein, delays / reverb / flanger / pitch, amp 1-5 mute / solo,
  input / output / amp input as continuous controllers), momentary (act on press, 127 after < 64) or
  latching (every change; on / off follows the value), clear all. Stored per computer (midiMap,
  midiProgramChange, midiLatching). Header shows the last MIDI action / learn prompt for 3 s.
- **Preset restore keeps unchanged captures / IRs** (same file already loaded or loading): instant preset
  switches between rigs that share captures; ECO / INPUT differences are applied by the housekeeping.
  File references resolve by name: next to the preset, then Documents\AMPSURD (incl. Packs) recursively.
- **Packs** (.ampsurdpack, zip): export = preset with file names only + captures + IRs + README (licence
  reminder); duplicate names get " (2)". Import: entries with folders rejected, unpacked into
  Documents\AMPSURD\Packs\<name> (numbered if it exists), preset loaded. Preset menu: Export / Import /
  Open packs folder (the stray "Check for updates" item in the preset menu was removed).
- **Undo / redo + A/B**: snapshot history (FNV hash of all parameters + files; a change that stays put
  for 0.4 s = one step, 50 steps), restored through the same restore (no reload of unchanged captures);
  history restarts when the host loads a state. A/B = two complete rigs of the session, B starts as a
  copy, COPY TO B / A. Header: UNDO, REDO, A, B, COPY; Ctrl+Z, Ctrl+Y / Ctrl+Shift+Z.
- Tests (ui_snapshot, Linux): UNDO (two changes undone + redone, captures stay loaded), A/B, MIDI learn +
  footswitch toggling, PACK export (3 captures + preset + README, no folders) / import (loaded from the
  packs folder). All earlier checks pass.
- Jester Dyne IR packs (Emerald: Marshall 1960AX Greenback, 6 IRs; Brutal: modified BG412S, 15 IRs; WAV
  44.1 / 48 kHz): pages say "free even for commercial use"; no CC0 / redistribution wording found online.

## 2026-10-14 — Session 2p: owner's backlog (per-amp level, mute -> 0 %, gentler gate, shop button, TONE3000) — Claude (Opus 5.5)

- **Per-amp INPUT / OUTPUT** (EDIT -> LEVEL, params `s{n}_drive` -24...+24 dB, `s{n}_level` -24...+12 dB).
  INPUT multiplies the slot's input trim (with calibration); loudness is kept by a measured curve:
  `CaptureAnalyzer::driveCurve` renders the test signal at -24...+24 dB (6 dB steps, with the slot's IR)
  on a background thread ("AMPSURD level curves", low priority, own model copy), `loudnessAtDrive`
  interpolates. Compensation = curve(0) - curve(INPUT) (level match off) or curve(measured INPUT) -
  curve(INPUT) (level match on: the level gain already holds the measured level). Applied as part of the
  slot's level gain (also in the mix-law covariance); recomputed when INPUT / calibration / ECO / IR change.
  An amp's INPUT change also re-measures alignment and mix law (debounced, like the main INPUT).
  Defaults (0 dB) are bit-identical to before. AlignPanel compacted (AUTO / FREE / RESET in one row).
- **MUTE -> fader 0 %** (button and automation, handled in the 30 Hz housekeeping): the muted share is
  remembered (saved in presets as slot property `mutedShare`), the others are rescaled to 100 %;
  un-mute restores it. Muted amps are left out of linked-fader rescaling; muted fader is dimmed and
  not draggable; a capture loaded into an empty slot clears a leftover MUTE. Older presets with a muted
  amp whose fader is up keep it on un-mute.
- **Gate**: hysteresis 4 -> 8 dB, hold 15 -> 60 ms, closing = -60 dB * (t / DECAY)^2 (zero slope at the
  start) then fully closed, gentle 25 ms raised-cosine fade-in when a note swells back without a pick,
  pick attack: 0.9 ms S-curve as before.
- **Footer**: BUY AMPSURD AMP PACKS (bottom left, opens https://www.ampsurd.com/), logo group 34 px left.
- **TONE3000 comparison**: read their open-source plugin. Default A2 size = Lite. New per-computer setting
  "Load A2 captures as Lite (ECO) - like TONE3000" (default on) sets ECO when a capture is loaded by hand.
- Tests (Linux): gate_tuner_test +3 (fading wobbling note closes once; closing -1.5 dB after 20 ms, old
  -9 dB; swell-back fade-in 26 ms; all three failed with the old gate), engine_test INPUT (two captures,
  two guitar levels: within 0.18 dB, uncompensated up to 11.4 dB), ui_snapshot MUTE (0 / 50 / 50 ->
  saved / reloaded muted -> 42 / 29 / 29 restored) and INPUT compensation; tone_test compares the full
  model (Lite measured: -1.1 dB at 44 Hz, +0.3...+0.8 dB 700 Hz - 11 kHz). All other tests pass.
- Code signing research: project doc CODE_SIGNING_PLAN (SignPath Foundation first, Certum Open Source
  as fallback; no business registration needed).

## 2026-10-11 — Session 2o: Windows release package — Claude (Opus 5.5)

Owner: publisher = Radovan Glovňa (Slovak sole trader being set up).
- Version 0.9.0 (single source: project(AMPSURD VERSION) in CMakeLists.txt).
- installer/AMPSURD.iss (Inno Setup 6): VST3 -> C:\Program Files\Common Files\VST3, standalone app ->
  Program Files + Start menu (+ optional desktop shortcut), components VST3 / app, uninstaller (removes
  the VST3 too; presets / recordings in Documents\AMPSURD are never touched), icon (assets/icon/ampsurd.ico),
  licence page. CI builds AMPSURD-Setup-<version>.exe + portable zips on every push (artifact
  AMPSURD-Setup-windows-x64, ~10 MB); a pushed tag v<version> (must equal the CMake version) creates a
  GitHub pre-release with notes from docs/RELEASE_NOTES.md. Code signing step: placeholder in the workflow.
- Check for updates... (settings menu): asks api.github.com for the releases only when clicked, highest
  version incl. pre-releases, offers the release page (plugin/UpdateCheck.h; version compare tested).
- docs/CODE_SIGNING.md (SignPath Foundation policy: roles, what is signed, verification), PRIVACY.md
  (no data collection; only the update check on request), README download / policy links,
  BUILD_WINDOWS: installer first.
- Next: owner applies at signpath.org/apply; on approval add the SignPath signing action + API token secret.

## 2026-10-11 — Session 2n: the dragon in the background — Claude (Opus 5.5)

Concept: project doc DRAGON_BACKGROUND (owner's five-headed dragon, sketch v3). Implemented:
- tools/dragon/make_dragon.py: the approved sketch's geometry, placed on the 1200 x 800 layout,
  rendered as layers at 2x (plugin/assets/dragon, ~1.1 MB embedded): body (wings, tail, torso, legs,
  necks; head silhouettes cut out so heads cover the necks) + per head asleep / awake; eye positions.
  Writes preview_*.png when given UI snapshots.
- UI: DragonLayer composes body + heads once into a cached image (rebuilt only when a head changes)
  and draws it under all components at ~10 % (white lines, opacity 0.095); the lower panel, master
  row and footer get an 80 % background cover (EQ graph and sliders stay clean). Heads: empty slot =
  asleep (head 5 smokes), capture loaded = awake, SOLO or EDIT / IR editor = red eye (accent). A
  selected slot's fill is now painted by the editor under the dragon (head stays visible there).
  Settings menu: "Show dragon" (on by default, per computer).
- Note for the artwork: head 2's eye lands behind long capture names (text is drawn over it).

## 2026-10-11 — Session 2m: owner's polish list + PITCH — Claude (Opus 5.5)

Owner (tone now on par with TONE3000 after re-capturing; buffer question postponed) asked for:
- Look: thicker outlines (2 px) of the main sections (slots, centre area, master row); light blood
  red (#D23C42, theme `accent`) for AMPSURD, the slot numbers and the title of the open panel
  (EDIT / AMP n, IR / AMP n, GLOBAL EQ / FX, PLAYER / RECORDER, NOISE GATE, TUNER, FRANKENSTEIN);
  footer "BROUGHT TO YOU BY" + names in the light text colour; "DARK MATTERS".
- App icon: AMP over SURD, Inter SemiBold, accent red on the AMPSURD background
  (plugin/assets/icon, JUCE ICON_BIG / ICON_SMALL).
- Gate: a new note opens with a raised-cosine S-curve (0.9 ms, still before the amp attack arrives)
  instead of an exponential snap (largest slope change 0.0027 vs ~0.1).
- INPUT range -30 ... +15 dB.
- EQ: each EQ (amps, IR EQs, Global EQ) has its own band count 2 ... 10 (parameter `*_bands`,
  default 10, 2 = low + high cut only); hidden bells are flat; bells nobody used are spread over
  80 Hz ... 8 kHz when the count changes. AUTO LEVEL always on (core ParametricEq): output gain =
  -(average power gain of the curve over a guitar spectrum, 30 Hz-16 kHz, band-pass weighted),
  limited +12 / -18 dB, recomputed only when the bands change, smoothed; flat EQ untouched. Test:
  +9 / -9 / +12 / -12 dB bands change pink "cab" noise by +0.1 / +0.1 / +0.5 / +0.1 dB.
- ECO per slot (owner: active only where an A2 Lite exists): `s{n}_eco`; slimmable files (A2 Full +
  Lite in one file, e.g. NAM Core's A2.nam example) reload with SetSlimmableSize(0) (not real-time
  safe -> reloaded off the audio thread and crossfaded like any capture swap, re-measured); the ECO
  button is disabled for other captures; tooltip shows "ECO available" / "ECO running".
- Recorder: wide horizontal scrollbar under the guitar lane; keyboard shortcuts in the standalone
  app: Space = play / stop, R = record / punch in / punch out, W or Home = to the start (buttons and
  boxes no longer keep the keyboard focus, so Space also stays the DAW's transport in a DAW).
- PITCH (new, owner: as little delay as possible, before the amps): core PitchShifter - delay line
  read at 2^(semitones/12), jumps by one pitch period (autocorrelation on a 12 kHz copy every 256
  samples, top of the correlation peak + parabola, then the best-matching fractional splice point)
  with raised-cosine crossfades. -12...+12 semitones + cents, quick buttons Eb / D / C# / C.
  Tests (pitch_test): pitch within 2.1 cents (82 / 110 / 330 Hz, -12...+12 st); a shifted sine's
  artefacts 51.8 dB below the note; A + E chord shifted exactly; delay of a note's start <= 6.9 ms
  (82 Hz and 330 Hz), low power chord 8.6 ms; ON/OFF without a click; OFF bit-identical; 1.6 % CPU.
  Reported latency +5 ms while on. The tuner keeps showing the real strings.
- All tests PASS (core, engine incl. ECO + AUTO LEVEL, compat, tone_test, recorder_test incl. keys).
- Frankenstein (owner, 16:15): SECTIONS offers only as many sections as there are loaded, unmuted
  amps; the other buttons are darker and inactive; the stored choice returns when more amps play.

## 2026-10-09 — Session 2l: recorder timeline, punch-in corrections — Claude (Opus 5.5)

Owner's spec: one guitar track; waveform of the take with the backing above it; zoom; navigate;
record while the backing plays; a correction's start can be grabbed and moved in any direction with
seamless, pop-free joins.

- PlayerRecorder: the guitar track is a list of clips (recorded passes). First REC = the take. With a
  take, every PLAY pass is recorded in the background; REC = punch in at the playhead (the old take
  goes quiet from there), REC again / STOP = punch out; un-punched passes are deleted. Clip edges
  (in / out) can be moved anywhere inside the recorded pass (so also before the punch-in point);
  removeClip, UNDO (50 steps), CLEAR TAKE. The clips are rendered in the background into one
  composite take (32-bit float) with 10 ms equal-power crossfades at every edge (centred on the edge
  when audio exists on both sides); playback / export / bounce use the composite. PAUSE keeps the
  pass (seamless continue); moving the playhead ends the pass. Positions are rescaled if the sample
  rate changes. STOP returns to where playback started; |< = start of the song.
- UI: new Timeline (ruler, BACKING lane, GUITAR lane from juce::AudioThumbnail, live waveform of the
  recording, playhead, numbered correction boxes with draggable edges + time readout, right-click =
  remove), zoom - / + / FIT, mouse wheel zoom around the mouse, Shift + wheel scroll, click = go
  there, view follows the playhead. UNDO, CLEAR TAKE (click twice), REC shows PUNCH OUT. The three
  columns became two compact rows (backing / volumes / offset; save options).
- Tests (`recorder_test`, all PASS): all earlier recorder tests (alignment exact to the sample,
  exports, pause, bounce + layers, no clipping, 44.1 kHz backing) + new: take 220 Hz, correction
  punched 1.0-2.0 s while playing 330 Hz -> 220 / 330 / 220 Hz heard; largest sample step 0.0102
  (smooth crossfade; a hard cut would be ~0.4); start edge moved 0.3 s earlier (before the punch-in)
  -> correction heard from 0.7 s; moved later -> original until 1.3 s; UNDO twice / three times
  restores the previous edge / the original take; PLAY without REC leaves nothing behind. Screenshot
  of the panel rendered from the test (RECORDER_SNAPSHOT=dir).
- Found by Windows CI (intermittent click in the composite): JUCE's ThreadedWriter drops audio when its
  buffer is full, which happens when processing runs much faster than real time (tests, offline
  renders). Offline processing now waits for the disk; real time keeps the 2.7 s write-ahead. CI now
  turns failing test lines into annotations (readable without downloading the log). Two CI runs green.

## 2026-10-08 — Session 2k: CPU — silent amps sleep, several cores — Claude (Opus 5.5)

Owner: "the more CPU is used, the more clicking"; crackles disappear after restarting the app.
Long runs here (3 captures + Frankenstein + editor redrawing, 6 min) show no growth of the processing
time, so the build-up is probably outside the engine (power plan / CPU clock / core scheduling) -
asked the owner to watch the CPU and DROPOUTS readouts. Independently, two CPU reductions:

- Silent amps sleep (core `Engine`): a path that cannot be heard (muted, 0 % fader, not in the
  Frankenstein layout, empty slot) stops being processed 0.5 s after its fade-out. When it is needed
  again it runs 100 ms unheard (fresh internal state) and then fades in like a newly loaded capture.
  Tests: CPU freed ~1 s after MUTE; 1.5 s after unmute the output is identical to an amp that never
  slept (-300 dB); fade-in without a click (curvature below the no-sleep reference).
- Several cores (core `ParallelRunner`, new): the amp paths (capture -> IR -> IR EQ -> align -> EQ)
  of one block run on worker threads at the same time; the audio thread works too and only waits for
  jobs a worker already started; generation-tagged job claims; workers spin 0.3 ms then sleep on an
  atomic wait; MMCSS "Pro Audio" + time-critical priority on Windows, denormals flushed. Automatic
  only on computers with >= 4 logical cores (cores - 1 workers, max 4); settings menu "Use several
  CPU cores" (per computer). Tests: 3 amps on 4 workers bit-identical to one core; ThreadSanitizer
  clean (engine_test). Measured here (2 vCPU VM, 1 worker): mean block time 900 -> 590 us with three
  captures; on 2 cores the worker is sometimes paused by the system (rare 30 ms waits), hence the
  4-core minimum. Real gain on the owner's PC still to be confirmed.

## 2026-10-08 — Session 2j: tone check, input calibration, clicks, Frankenstein NOTES — Claude (Opus 5.5)

Response to the user's test report (clicks with one capture, tone "duller / less gain / less clarity"
than the TONE3000 app with the same .nam, Frankenstein not changing the sound, divider 3/4 stuck,
blinking spot, unreadable CPU meter).

- Tone, measured (`tests/tone_test.cpp`, new): the full AMPSURD processor with one capture (gate and
  level match off) vs the same capture run directly through NeuralAmpModelerCore: 48 kHz bit-identical
  (difference -300 dB, every octave band +0.00 dB); 44.1 kHz (resampled) within 0.02 dB 88 Hz-11 kHz.
  So AMPSURD's own processing does not change the tone; the difference must be the drive level, the
  loudness or processing in the other app.
- Official-plugin parity: the official NAM plugin switches NAM Core to its fast tanh approximation at
  start-up; AMPSURD used the exact tanh (difference ~-43 dB on tanh WaveNets, none on A2). AMPSURD now
  does the same as the official plugin (`CaptureModel::setFastTanh`, default on). `ampsurd_render
  --exact-tanh` keeps the bit-exact compatibility test against NAM Core's `render` (all 9 example
  models PASS, <= -124 dB).
- Input calibration (new, like the NAM plugin's "Calibrate input"): settings menu -> "Calibrate input
  to each capture" + "My interface's input level" (dBu, default +12 = NAM default). Each capture that
  stores `input_level_dbu` gets input trim = interface - capture (limited +-24 dB, smoothed 20 ms,
  exactly 1.0 when off = bit-identical). Level match / alignment are measured at the calibrated drive
  (re-measured when the setting changes). Stored per computer (AMPSURD.settings), not in presets.
  Slot tooltip shows the capture's recording input level.
- Clicks: `tests/soak_test.cpp` (new) runs the real processor for many simulated minutes (one capture,
  with IR, with all effects; UI-thread spectrum/tuner polling in parallel): mean callback time flat
  (270-350 us of 2667 us at 128 samples), no growth over time. New footer readout "DROPOUTS n" (blocks
  AMPSURD finished too late + the audio driver's missed buffers in the standalone app) so a click can
  be identified as a dropout. Gate: second smoothing stage (2 ms) so closing / re-opening on a
  sustaining note has no corner (new test PASS); a new pick attack still opens in 0.98 ms.
- Frankenstein: NOTES mode (split the guitar BEFORE the amps: each note range plays through its own
  amp - what the user expected) next to TONE (split the output spectrum, as before); TONE/NOTES
  buttons in the header; narrow band under the graph showing the played note's position (from the
  tuner) on the frequency axis + live input spectrum; divider drag limited only by visible neighbours
  (fixes 3/4 stuck); repaint only on change.
- CPU meter averaged and updated once per second.
- Tests: all core tests PASS (limiter, gate/tuner, frankenstein incl. NOTES, ir, fx, engine incl. NOTES
  loudness), compat test PASS, tone_test PASS (also with calibration), soak stable.

## 2026-10-08 — Session 2i: standalone app + player / recorder — Claude (Opus 5.5)

- Standalone Windows app (`plugin/standalone/StandaloneApp.cpp`, JUCE standalone wrapper with
  AMPSURD defaults: guitar input NOT muted on first start; device latency handed to the recorder).
  CI builds it and uploads AMPSURD-Standalone-windows-x64.
- `PlayerRecorder` (standalone only; created when wrapperType == Standalone): backing track (WAV,
  FLAC, MP3, OGG, AIFF; any rate), guitar take = AMPSURD's final output recorded to a 32-bit float
  WAV (Documents/AMPSURD/Recordings/Takes), PLAY / PAUSE (also while recording: one seamless take) /
  STOP / REC (replaces the take, click twice) / |<. Live guitar always audible. Sum limiter (stereo,
  -1 dBFS) so backing + guitar never clip (+1 ms monitoring latency in the app only). Takes are
  shifted by AMPSURD latency + device input/output latency + 1 ms + OFFSET, so they land where they
  were played. Export guitar alone (aligned to the backing's start) or mixed: WAV 16/24/32f, FLAC
  16/24, 44.1/48/96 kHz (default WAV 16-bit 44.1 kHz), TPDF dither, limited. BOUNCE: backing + take
  -> new backing (32-bit float, session rate) for layering.
- Playback chain per file: reader -> BufferingAudioSource (read-ahead thread) -> ResamplingAudioSource.
  Found in testing: JUCE's read-ahead plays silence when it is late; PLAY / seek now wait until the
  first second is buffered, and offline rendering (isNonRealtime) waits for the disk.
- core `StreamResampler` (polyphase sinc, chunk-independent, bit-identical in any chunk size).
- UI: PLAYER / REC button in the header (blinks "REC m:ss" while recording, also with the panel
  closed), player panel (backing / guitar recording / save columns, meters, typed values), dark
  styled drop-down boxes (also fixes the FX note box).
- Tested: `recorder_test` (new, in CI) through the real processor with a simulated 300-sample
  interface: backing clicks exactly where expected; a "musician" playing in time with what is heard
  -> every recorded note exactly on its click (7/7 samples); playback = click + note; all five export
  formats at 44.1/48/96 kHz readable, right length, first note at 0.5000 s, peak <= -1 dBFS; pause /
  resume -> one take; BOUNCE + second layer -> click + both takes at 0.5 s; full-scale backing +6 dB +
  loud guitar -> -1.00 dBFS; 44.1 kHz backing in a 48 kHz session exact (live and export).
  `fx_test`: resampler level exact, residual -114 dB, aliasing -103 dB, chunk-independent.
  Standalone app started on a virtual display: runs, PLAYER / REC present. VST3 regression unchanged.
- Not testable here: real audio interfaces (driver-reported latency accuracy -> OFFSET), MP3 decoding
  (no MP3 encoder in this environment to make a test file).

---

## 2026-10-08 — Session 2h: effects (2 delays, reverb, flanger) — Claude (Opus 5.5)

- Owner's decisions: two parallel delays with exact times (e.g. 500 and 756 ms), optional SYNC;
  reverb types Room, Hall, Plate, Cathedral, Ambience (no Spring); flanger; all in presets; panel =
  Global EQ panel extended. Player / recorder: standalone app only (next), live guitar audible while
  the recording plays back, one-button BOUNCE (backing + recording become the new backing track).
- core `Effects`: `Delay` (Hermite-interpolated line, exact time incl. fractions, a time change
  crossfades old -> new time over 50 ms, repeats filtered (TONE high cut + 80 Hz low cut), MONO/stereo
  or PING-PONG, spill-over: OFF stops feeding, repeats ring out, then idle). `Reverb` (8-line FDN,
  Householder matrix, 4 input allpasses per side, modulated lines, in-loop damping, early
  reflections with separate L/R times, decay gains from RT60, pre-delay changes crossfade, type change
  ducks 15 ms and fades the guitar back in). `Flanger` (stereo, LFOs 90 deg apart, feedback fades with
  the effect, line kept filled while off). S-shaped fades everywhere. Order: gate -> flanger -> delays
  (parallel) -> reverb -> OUTPUT -> limiter.
- plugin: 28 parameters (429 total) incl. TEMPO (used when the host has no tempo; TAP in the UI);
  SYNC uses the host tempo in a DAW. Values can be typed (e.g. "756", "7.5k").
- UI: GLOBAL EQ / FX panel = EQ left, effects right (selector DELAY 1 / DELAY 2 / REVERB / FLANGER, lit
  while on). Vertical button reads e.g. "EQ / FX   EQ + DLY + REV".
- Found during testing: linear fade corners and a cold flanger line produced small clicks (up to
  -77 dBFS above 4 kHz); S-shaped fades, warm line and crossfaded pre-delay brought every change down
  to the level of steady playing. A test-print bug (argument evaluation order) was fixed too.
- Tested: `fx_test` (new, in CI): all off bit-identical; delay echoes at exactly sample 24000 / 36288
  (500 / 756 ms), 756.3 ms between samples; feedback ratio 0.495; ping-pong sides; repeats ring out
  after OFF, then idle and bit-transparent; RT60 measured within 12 % of DECAY for all five types
  (1 s and 3 s); stereo correlation -0.00; cathedral 12 s stable; all changes while playing click-free
  (content above 4 kHz within 3 dB of steady playing); CPU all effects 2.4-4 % of a core. Sanitizers
  (ASan/UBSan) clean on effects and IR code. VST3 with everything at maximum feedback, OUTPUT +12 dB:
  -1.00 dBFS. Regression unchanged; presets 429/429.

---

## 2026-10-08 — Session 2g: cabinet IR per slot, IR EQ, slot redesign — Claude (Opus 5.5)

- Owner's decisions (2026-10-08): IR per slot for amp-only captures; IR EQ = the same 10-band EQ
  (low cut, 8 bells, high cut), only for that IR, saved with presets; REMOVE empties the whole slot
  (NAM + IR), click twice, also kept in EDIT; square-ish slots, bold capture name, bigger numbers,
  six buttons; IR editor as a fourth view of the lower panel; muted slots keep running.
- core: `Convolver` — zero-latency non-uniformly partitioned convolution (64-tap direct head,
  64-sample FFT partitions up to 4096, 2048-sample partitions beyond with all work - FFT passes,
  products, inverse FFT passes - spread evenly over the following block). `prepareImpulseResponse`
  (leading silence trimmed, Kaiser-sinc resampling to the session rate, max 1 s with fade-out, unit
  energy). `IrSlot` (lock-free hand-over like CaptureSlot; new / re-enabled IRs warm up silently for
  up to 2048 samples, then 20 ms crossfade; bypassed or without IR the convolver does not run).
  Engine: capture → IR → IR EQ → alignment → EQ → … (IR EQ neutralised unless IR loaded and on).
- plugin: per slot `s1_irOn`, `s1_ir_eqOn`, `s1_ir_b1..10_freq/gain/q` (401 parameters). IR loaded on
  the loader thread (WAV/AIFF/FLAC, first channel), info string; `irPath` stored per slot in presets
  (sibling lookup, missing-file state). Measurement now = capture + IR; capture renders are cached
  so an IR change / bypass re-measures that slot in a fraction of a second. Sample-rate change
  rebuilds the IRs. REMOVE (unloadCapture) also removes the IR.
- UI: slots 300 px (was 340; lower panel taller): number 20 px semibold, bold capture name, quiet
  "+ IR name" line, PAN row, buttons LOAD NAM | EDIT | ADD IR / SOLO | MUTE | REMOVE. IR button:
  ADD IR / IR (lit) / IR OFF / IR ?; filled while the IR editor is open. Audio files dropped on a
  slot load as its IR. IR editor: left = IR name, file info, LOAD/REPLACE IR, IR ON, REMOVE IR
  (drop target); right = IR EQ (EQ ON / FLAT), dimmed while there is no active IR.
- Tested: `ir_test` (new, in CI) — convolver = direct convolution for 1..48000-sample IRs with
  random blocks (error 1e-14), zero latency, 1 s IR ≈ 2 % of a core with no block typically above
  ~4 % of its time; resampled IR keeps its response within 0.04 dB; slot: no IR / bypassed =
  bit-identical and idle, IR on = exact convolution, load / replace / bypass / remove while playing
  click-free. `engine_test`: slot = capture through its IR (6e-16), IR EQ after the IR exact, IR EQ
  without IR and bypassed IR bit-identical. VST3: level match with IR -17.84 vs -17.93 dB without
  (target -18; without level match this IR would be +5.8 dB). Presets 401/401 + 5/5 IRs; older
  presets load without IR. Regression unchanged (bit-identical, -1.00 dBFS, bypass identical).

---

## 2026-10-08 — Session 2f: per-amp PAN (stereo output) — Claude (Opus 5.5)

- Engine: stereo output. PAN per amp, constant power with the centre at exactly 0 dB on both sides
  (L = √2·cos θ, R = √2·sin θ; centre forced to exactly 1/1). Separate smoothed L/R gains (25 ms).
- Mix law with PAN: G uses the loudness of both channels together (BS.1770: sum of channel powers),
  i.e. C_ij weighted by (L_i·L_j + R_i·R_j)/2; all centred = the previous formula exactly.
- Frankenstein: shared band split, per-channel phase compensation (both channels reconstruct).
- Global EQ on both channels; gate applies the same gain to both; SafetyLimiter stereo-linked
  (gain from the louder channel, applied to both, so the image never shifts while limiting).
- plugin: `s1..5_pan` (−100..+100, shown C / L35 / R20; 241 parameters); stereo out bus written
  L/R; mono out bus = (L+R)/2. UI: PAN row under each filename (double-click = centre).
- Tested: `engine_test` — pan law constant power (4e-16); centred L and R bit-identical to the mono
  output; stereo loudness on target for 5 pan settings (worst 0.06 dB); hard L/R: left = amp A only,
  right = amp B only (rest −280 dB); Frankenstein + pan OK. `limiter_test` stereo: never above
  −1 dBFS, L/R gain identical (2e-16). VST3 in host: centred → L == R and bit-identical to the NAM
  reference; one capture hard left → L exactly +3.01 dB (×1.414214), R = 0; five panned captures at
  +12 dB → −1.00 dBFS. Preset round trip 241/241.
- Next: release package (signing, installer, standalone app with update check).

---

## 2026-10-08 — Session 2e: Global EQ — Claude (Opus 5.5)

- Owner's spec (2026-10-07): a Global EQ on the complete sound, reusing the amp EQ, opened from a
  vertical GLOBAL EQ button next to the gate + tuner; status visible while closed; the Global EQ
  curve shown subdued and non-editable behind an amp's EQ in EDIT; stored in presets.
- core: Engine step 5 = Global EQ (same `ParametricEq`) after the blend / Frankenstein; then gate,
  OUTPUT, limiter. `ParametricEq::neutralised()` (OFF glides to flat, cuts included) and `isFlat()`.
- plugin: 31 parameters `geq_eqOn` (default OFF) + `geq_b1..10_freq/gain/q` (236 total), group
  "Global EQ" for automation. EQ targets 0-4 = amps, 5 = Global EQ (same ID scheme, prefix `geq`).
- UI: `GlobalEqPanel` (GLOBAL EQ heading, EQ ON / FLAT / CLOSE, same graph); `GlobalEqButton`
  (vertical, right of the gate + tuner and of Frankenstein; lit background + filled dot + "ON",
  "ON (FLAT)" when on but flat, neutral + "OFF" when off). In amp EDIT: thin grey Global EQ curve,
  drawn only when on and not flat, no points, not clickable, with a one-line legend.
- Fixed while testing:
  - Amp EQ OFF switched off the bells but left the low/high cut active (since the cut bands were
    introduced). Now OFF bypasses all ten bands, gliding (no click).
  - A high cut leaving its 20 kHz end stop (EQ ON, or dragging it) started from an empty filter
    state - a one-sample dip, i.e. a small click. It now starts from the settled state.
  - Presets saved before a parameter existed left that parameter at whatever was loaded before;
    missing parameters now load at their defaults (old presets: Global EQ off/flat, Frankenstein off).
  - Race: a capture still being measured could finish after a newer preset replaced that slot and
    overwrite it (seen as "missing file" not shown). The load now checks it is still current.
- Tested: `engine_test` — Global EQ OFF (bands set) bit-identical; ON = blend through the verified
  EQ (difference 0.0); on/off while playing click-free; amp EQ OFF incl. cuts bit-identical to flat.
  ui_snapshot: preset round trip 236/236 + 5/5 slots, older preset → Global EQ off and flat,
  missing file OK; screenshots 09-12. Regression: VST3 single capture bit-identical to NAM, 5
  captures +12 dB → -1.00 dBFS, bypass identical; limiter/gate/tuner/Frankenstein ALL PASS.

---

## 2026-10-07 — Session 2d: "Create Frankenstein" (frequency-split blending) — Claude (Opus 5.5)

- core: `Frankenstein` — layout (2–5 sections, amp per section, dividers, WIDTH 0–90 %, muted /
  unloaded amps removed and neighbours meeting in the log-frequency middle, solo = full spectrum) and
  `FrankensteinMixer`: Linkwitz-Riley 24 dB/oct crossover tree (8 crossovers / 9 bands, two crossover
  points per divider; the band between them is shared with alpha = 0.5·(1 − 2^(−4h)) so both amps are
  exactly −6 dB at the divider for every WIDTH), shared all-pass phase compensation (perfect
  reconstruction), 25 ms glides of frequencies and weights, fixed-size arrays (no audio-thread allocation).
- Engine: applied after alignment / EQ / level match, mix law replaced by the spectrum split while
  active; 30 ms crossfade when switching on/off; percentages show each amp's share of the spectrum.
- plugin: 12 new parameters (frankOn, frankSections, frankWidth, frankAmp1–5, frankDiv1–4; 205 total).
- UI: CREATE FRANKENSTEIN button in the master row; centre area becomes a frequency map with section
  buttons 2–5, WIDTH slider, EXIT; hatched hand-over zones; draggable dividers (merged ones dashed);
  click a section to choose its amp; faders inactive while Frankenstein is on. Master row re-spaced
  (BYPASS was clipped), hint moved to the header.
- Tested: `frankenstein_test` ALL PASS — same amp everywhere → flat within 0.0000 dB; sections always
  add up flat; 1 kHz split −49 dB out of band, −6.0/−6.0 dB at the divider; WIDTH 90 % keeps amp A at
  −12.3 dB one octave above (−24.8 dB at 0 %); mute → neighbours meet at 632 Hz; solo flat; 2000 blocks
  of random changes bounded. `engine_test` with real captures: on/off while playing clean, loudness
  −0.08 dB. Regression: VST3 single capture bit-identical to the NAM reference, 5 captures +12 dB →
  −1.00 dBFS, bypass sample-identical, limiter/gate/tuner ALL PASS. Screenshots 07/08.
- CI now also builds and runs `frankenstein_test`.
- Next: per-amp PAN (stereo output), then the release package.

---

## 2026-10-07 — Session 2c: noise gate + tuner — Claude (Opus 5.5)

- core: `NoiseGate` (key = DI after INPUT gain, applied after the mix; 4 ms RMS detector, 4 dB
  hysteresis, 15 ms hold, 0.2 ms opening, exponential decay to -60 dB in DECAY), `PitchDetector`
  (YIN on a lock-free ring buffer filled by the audio thread, analysed on the UI timer; decimated by
  2 with full-rate refinement for high notes).
- plugin: params gateOn / gateThreshold (-70 dB) / gateDecay (120 ms) / tunerMute (193 total);
  mute only applies while the tuner is visible; tuner fed before BYPASS.
- UI: centre area = NOISE GATE (level meter with draggable threshold marker, OPEN/CLOSING/CLOSED
  text) + TUNER (note, octave, cents scale, IN TUNE, Hz); EDIT replaces it, CLOSE button added;
  GATE button in master row.
- Found and fixed during testing: peak detector opened on -80 dB hiss at the -70 dB threshold
  (now RMS); first RMS version held the gate open 420 ms (now symmetric 4 ms); opening sped up so
  the gate is fully open before the amp signal arrives; a duplicate gate update had been inserted
  into the covariance code (message thread) - removed.
- Tested: gate_tuner_test ALL PASS; VST3: gate off → bit-identical to NAM reference; 5 captures
  +12 dB → -1 dBFS; bypass sample-identical; engine/limiter/compat ALL PASS; preset round trip 193/193.
- Roadmap order changed by owner: Frankenstein before pan, release package last.

---

## 2026-10-07 — Session 2b: first REAPER feedback — Claude (Opus 5.5)

- Windows CI build green; plugin loads in REAPER once Smart App Control is off (0xc0e90002 = unsigned).
- CI artifact now contains the `AMPSURD.vst3` folder itself.
- EQ: band 1 = low cut, band 10 = high cut (12 dB/oct SVF, resonance Q 0.5–2, off at 20 Hz / 20 kHz);
  defaults bit-transparent; graph shows cut bands on the 0 dB line, frequency-only drag.
- Mouse wheel changes the Q of the nearest point (highlighted while hovering).
- Contrast: secondary text #b9bbbe, faint text #8f9195; small labels 1 px larger (EQ scale, CPU, footer).
- Tested: engine_test ALL PASS incl. new cut-band tests; UI re-rendered.
- Note: presets saved before this change keep their band-1/band-10 frequencies; those bands are now cuts.

---

## 2026-10-07 — Session 2: AMPSURD UI/UX spec, five-slot engine, mix law, EQ, alignment, presets — Claude (Opus 5.5)

### Implemented
- Renamed to AMPSURD (plugin code `Amp5`, manufacturer `Amps`). Spec stored verbatim as
  `docs/UI_SPEC.md`. AGPLv3 `LICENSE.md` (spec: open source). `PROJECT_STATUS.md` added.
- core: `Engine` (5 fixed paths, mute/solo-aware percentages, K-weighted covariance mix law),
  `PathAligner` (fractional delay, polarity, 90° all-pass phase rotation), `ParametricEq`
  (10 Simper-SVF bells), `CaptureAnalyzer` (test signal, auto alignment, measured level match,
  covariance). Level match now measured by AMPSURD instead of .nam metadata.
- plugin: 189 parameters, loader thread measures before swap-in, debounced re-measurement on INPUT /
  sample-rate change, linked faders with gesture snapshots, complete-rig presets
  (`Documents/AMPSURD/Presets/*.ampsurd`), missing-file handling, time-aligned BYPASS
  (`getBypassParameter`), constant latency.
- UI per spec: header (AMPSURD, PRESET menu, SAVE, SAVE AS, settings), five fixed slots with
  fixed-size wrapped filenames, vertical linked faders + %, EDIT area (monochrome EQ graph +
  ALIGNMENT AUTO/FREE/TIME/PHASE/RESET), master (INPUT, OUTPUT, meters, LIMIT, BYPASS, CPU),
  footer with three equal logo areas (placeholders; assets folder ready). Embedded Inter font
  (OFL), subset without character-substituting features so filenames render exactly.
- Tests/tools: `engine_test`, `mix_experiment`, `ui_snapshot`, rewritten `plugin_host_test`.

### Tested (Linux build; not yet on Windows/REAPER)
- engine_test ALL PASS (EQ 0.000 dB error; delay 0.2°; rotation ±0.7° 30 Hz–18 kHz; planted 37.3-sample
  offset + inverted polarity found exactly; real-engine loudness within 0.06 dB of target incl. rotation;
  mute/solo).
- mix_experiment (5 captures, 331 mixes): chosen law within ±0.02 dB (`docs/REVIEW.md` §5).
- Real VST3 via host: 1 capture bit-identical to NAM reference delayed by reported 104 samples;
  5 captures OUTPUT +12 dB → peak −1.00 dBFS (48 k) / −1.28 dBFS (44.1 k); latency 104/123;
  BYPASS = dry input delayed by latency, sample-identical; 5 capture paths saved in state.
- ui_snapshot: linked faders total 100 %; preset round trip 189/189 params + 5/5 slots; missing file →
  FILE MISSING; screenshots reviewed (`docs/screenshots/`).
- Regression: compat_test ALL PASS, limiter_test ALL PASS, hot-swap stress clean.

### Known issues
- See `PROJECT_STATUS.md`.

### Build
- Windows: `docs/BUILD_WINDOWS.md`. Linux dev: as before; extra options `-DAMPSURD_BUILD_HOST_TEST=ON
  -DAMPSURD_BUILD_UI_SNAPSHOT=ON`.

### Next recommended step
- Owner: GitHub repo, REAPER checklist (BUILD_WINDOWS Part D), logo files, EQ band-type decision.

---

## 2026-10-01 — Session 1b: no-clipping guarantee — Claude (Opus 5.5)

### Implemented
- `core/SafetyLimiter` — always-on lookahead brick-wall limiter, ceiling -1 dBFS, 1 ms
  lookahead, 120 ms release. Last stage of the plugin (after Output gain).
- Plugin: latency now = capture resampling latency + limiter lookahead; "LIMIT -x dB"
  indicator in the UI; clip LED kept only as a self-check that must never light.
- `tools/limiter_test` (guarantee, transparency, distortion); `plugin_host_test` accepts
  output/input gain arguments and prints output peak.
- Docs: owner decisions recorded in `REVIEW.md` §4.

### Tested
- limiter_test: 60 s of extreme signal (spikes to +60 dBFS, random blocks) at 44.1/48/96 kHz →
  max output exactly -1.000000 dBFS. Below ceiling: bit-identical to input delayed 48 samples.
  Sine +12 dB over ceiling: 0.026 % distortion (35 % if clipped).
- Real VST3: default gains → output identical to engine (just delayed 48 samples); Input +24 dB
  and Output +12 dB with A2, LSTM and A1 captures at 48 and 44.1 kHz → peak -1.0 dBFS.
  Latency reported 48 (48 kHz) / 71 (44.1 kHz).
- Regression: compat_test ALL PASS; hot-swap stress clean.

### Known issues
- Same as Session 1. Limiter ceiling is sample-peak (not oversampled true-peak); -1 dB margin.

### Next recommended step
- Owner: create GitHub repo (see chat), confirm AGPLv3, build on Windows + REAPER checklist.
- Then Milestone 2.

---

## 2026-10-01 — Session 1: review + Milestone 1 (one capture) — Claude (Opus 5.5)

### Implemented
- Specification review: `docs/REVIEW.md` (stack verified, corrections, licensing, decisions).
- Architecture: `docs/ARCHITECTURE.md`.
- CMake project with pinned dependencies fetched automatically (JUCE 9.0.3, NeuralAmpModelerCore
  v0.6.0 @0b3d3c9, AudioDSPTools @0827c6c, Eigen @bc3b398).
- `core/` (no JUCE): `CaptureModel` (loads any NAM-Core-supported `.nam` unmodified, runs
  slimmable files at Full, resamples when host rate ≠ model rate, loudness normalisation,
  latency), `CaptureSlot` (lock-free hand-over, 20 ms crossfade, deferred deletion).
- `plugin/`: VST3 with Input / Output / Normalise parameters, LOAD/REMOVE, background loader,
  latency reporting, state save/restore by file path, missing-file message, CPU %, meters,
  clip indicator. UI intentionally plain.
- `tools/`: `ampsurd_render`, `ampsurd_bench` (CPU table + hot-swap stress test),
  `compat_test.py` (compares against NAM Core's reference renderer).
- `tests/plugin_host_test.cpp`: hosts the built `.vst3` and renders through it.
- GitHub Actions workflow building the Windows VST3.

### Tested (Linux cloud build, x86-64; Windows build not yet run)
- **Compatibility/correctness**: all 9 example models shipped with NAM Core (A2 slimmable,
  A2 feature test, A1 standard, LSTM, slimmable WaveNet/container, condition-DSP WaveNet…)
  plus standalone A2-Full-only and A2-Lite-only files extracted from `A2.nam`: AMPSURD output
  matches NAM Core's reference `render` to within float rounding (≤ −124 dB, most identical)
  at block sizes 1, 32, 64, 256.
- **Resampling**: at 44.1 and 96 kHz output matches the 48 kHz reference within −52/−58 dB once
  the resampler's true latency is accounted for; latency reported 27 / 42 samples.
- **Real VST3 binary**: loaded via JUCE's VST3 host, capture restored through the plugin state
  (as a DAW does), output bit-identical to the engine after the 20 ms fade-in; saved state
  contains the capture path; latency reported 0 @48 kHz, 27 @44.1 kHz.
- **Stress**: 175 capture swaps (A2 / A1 / LSTM / Lite / empty) during processing with random
  block sizes 1–256 at 44.1 kHz: no crash, no NaN/Inf.
- **CPU** (one 2.8 GHz Xeon core, single thread): A2 Full ≈ 8–10 % realtime per capture
  (48 kHz, 32–256 samples); five A2 Full ≈ 47–55 %; five A2 Lite ≈ 9 %.

### Known issues
- AudioDSPTools resampler under-reports latency by ~2–3 samples (44.1/96 kHz). Handle in M3.
- Latency change on capture load is reported via `setLatencySamples`; some hosts only apply new
  latency after stop/start of playback.
- Plugin uses input channel 1 only (by design: mono guitar DI).
- Not yet built/tested on Windows or in REAPER.

### Build
- Windows: `docs/BUILD_WINDOWS.md`.
- Linux (dev): `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build`
  (needs X11/ALSA dev headers for the plugin; `-DAMPSURD_BUILD_PLUGIN=OFF` builds core+tools only).
- Correctness test: build NAM Core's `render` tool, then
  `python3 tools/compat_test.py --ref <render> --ours build/tools/ampsurd_render --input <NAMCore>/example_audio/input.wav <models...>`

### Next recommended step
1. User builds on Windows and runs the Milestone 1 checklist in REAPER (BUILD_WINDOWS.md Part D).
2. Milestone 2: core `Engine` with 5-slot array (2 exposed), per-slot level, mixing-law
   measurements with real captures, inter-capture correlation diagnostics.
