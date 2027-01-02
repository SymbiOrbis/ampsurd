# AMPSURD — Roadmap (agreed with the owner, 2026-10-07)

Order (owner, 2026-10-07/08): 1 gate + tuner → 2 Frankenstein → 2b Global EQ → 3 per-amp pan → 3b cabinet IRs → 3c effects → 3d standalone app + player/recorder → 4 release package.
Each step is tested in REAPER before the next starts.

## 1. Noise gate + chromatic tuner (centre area) — IMPLEMENTED 2026-10-07, awaiting REAPER test
- Shown in the large centre area while no amp is in EDIT; EDIT replaces both; closing EDIT brings
  them back. A small GATE indicator stays visible while editing.
- Gate, NS-2 style: detects on the clean DI input, gates AFTER the five amps are blended (removes
  high-gain capture hiss too). Controls: THRESHOLD, DECAY, on/off. On by default, threshold
  -70 dB RMS, decay 120 ms (only acts between notes). Threshold can be dragged on the level meter.
- Tuner: reads the clean DI input, keeps working when AMPSURD's BYPASS is on, optional
  "mute while tuning". On by default. (Not available when the DAW itself bypasses the plugin.)

## 2. "Create Frankenstein" — frequency-split blending — IMPLEMENTED 2026-10-07, awaiting REAPER test
Button in the lower corner. The centre area becomes a frequency map (low → high, same scale as the
EQ/tuner). The user chooses the number of sections (2–5) and assigns a loaded NAM to each section.
- Vertical dividers can be dragged to set where one amp hands over to the next.
- WIDTH 0–90 %: how gradual the hand-over is (abrupt ↔ smooth overlap).
- Muting an amp removes its section; the neighbouring sections meet in the middle of the gap
  (log-frequency). Solo = that amp over the whole spectrum.
- DSP: each amp runs on the full signal (amps are non-linear, so the split happens AFTER the amps),
  then complementary crossover filters (weights sum to 1 at every frequency) are applied to the
  aligned, level-matched outputs. Low-latency IIR crossovers (Linkwitz-Riley family) are preferred
  over linear-phase FIR, which would add 10–40 ms of latency. CPU impact negligible.
- Decided: Frankenstein mode replaces the fader blend while active (faders inactive, % = share of
  the spectrum). Linkwitz-Riley 24 dB/oct tree with shared all-pass compensation, no added latency.

## 2b. Global EQ — IMPLEMENTED 2026-10-08, awaiting REAPER test
Owner's spec 2026-10-07. Input → gate detector → 5 paths (EQ / alignment) → blend or Frankenstein →
GLOBAL EQ → gate → OUTPUT → limiter. Same ten bands and graph as the amp EQ (low cut, 8 bells,
high cut), no alignment; EQ ON / FLAT / CLOSE. Vertical GLOBAL EQ button next to the gate + tuner,
lit and reading "ON" while active. Subdued, non-editable Global EQ curve behind an amp's EQ in EDIT
(only when on and not flat). Complete state stored in presets.

## 3. Stereo width: per-amp PAN — IMPLEMENTED 2026-10-08, awaiting REAPER test
- One PAN control per slot (centre by default), constant-power pan law, stereo output.
- Amps stay mono (no extra CPU). No stereo input processing.
- Centre = exactly as before; loudness compensation counts both channels; limiter stereo-linked.

## 3b. Cabinet IR per slot + IR EQ + slot redesign — IMPLEMENTED 2026-10-08, awaiting REAPER test
For amp-only captures. Capture → IR → IR EQ (same 10 bands, only while the IR is on) → amp EQ →
alignment → blend. Level match / alignment measured including the IR. IR editor = fourth view of
the lower panel. Slots shorter, six buttons (REMOVE = whole slot, click twice). IR path in presets.

## 3c. Effects (Global EQ / FX panel) — IMPLEMENTED 2026-10-08, awaiting REAPER test
Two parallel delays (exact ms or SYNC, feedback, level, tone, ping-pong), reverb (Room, Hall, Plate,
Cathedral, Ambience: decay, pre-delay, tone, level), flanger (rate, depth, feedback, mix). After the
gate, so tails ring out. All in presets.

## 3d. Standalone app + player / recorder (standalone only) — IMPLEMENTED 2026-10-08, awaiting test
Backing track (WAV/FLAC/MP3/OGG) + guitar recording of AMPSURD's output, live guitar audible during
playback, latency compensation + offset, export guitar alone or mixed (WAV 16/24/32f, FLAC; 44.1/48/96
kHz; default 16-bit/44.1), BOUNCE: backing + recording become the new backing track (layers).

## 3e. Tone parity + clicks + Frankenstein NOTES — IMPLEMENTED 2026-10-08, awaiting test
Fast tanh like the official NAM plugin, input calibration (interface dBu), dropout counter, smoother
gate re-open, Frankenstein NOTES mode (split before the amps) + note band.

## 3e+. CPU: silent amps sleep, several cores — IMPLEMENTED 2026-10-08, awaiting test

## 3f. Recorder timeline — IMPLEMENTED 2026-10-09, awaiting test
Waveform of the take with the backing track's waveform above it, zoom, click to navigate, punch-in
recording while the backing plays, draggable start edge of a correction (automatic crossfades, no
pops), undo. One guitar track (no multitrack).

## 3f+. Polish list 2026-10-11 + PITCH — IMPLEMENTED 2026-10-11, awaiting test
Red accent, thicker outlines, icon, smoother gate opening, INPUT -30...+15, EQ band count per EQ +
AUTO LEVEL, ECO per slot, timeline scrollbar, shortcuts (Space / R / W, Home), PITCH (tuning).

## 3h. Background dragon — IMPLEMENTED 2026-10-11 (sketch v3), final artwork can replace the layers

## 3g. Shareable presets — IMPLEMENTED 2026-10-14 (session 2q), awaiting test
`.ampsurdpack` (zip: preset + the .nam / IR files it uses + README with a licence reminder; the preset
refers to files by name only). Import unpacks into Documents\AMPSURD\Packs\<name> and loads it. Any
preset whose files moved is found again by file name (next to the preset, then in the AMPSURD folders).

## 3i. Live use: MIDI, undo, A/B — IMPLEMENTED 2026-10-14 (session 2q), awaiting test
- MIDI footswitch / controller (plugin + standalone): Program Change n = n-th preset; MIDI learn for
  next / previous preset, A/B, bypass, gate, Frankenstein, effects on/off, amp mute / solo, input /
  output / amp input as controllers; momentary or latching footswitches; settings per computer.
- Presets switch without reloading captures / IRs that stay the same (fast between rigs that share captures).
- Undo / redo of all settings (50 steps, Ctrl+Z / Ctrl+Y, header buttons), A/B compare with copy.

## 3k. Metronome in the recorder — IMPLEMENTED 2026-10-17, awaiting test

## 3k15. Tempo / meter changes + IMPORT MIDI (owner 2026-12-15) — IMPLEMENTED 2026-12-15, released 0.9.44
Changes from a bar on (BPM + meter) on the CLICK lane (TEMPO button / click a bar); click, drums, lanes, saved files follow;
IMPORT MIDI takes a MIDI file's tempo and time signatures. Later: MIDI drum notes into drum patterns, gradual tempo
(ritardando) inside a bar, a tempo change shown / edited in the drum editor.

## 3k15b. Bar length by dragging a song box's right edge (owner 2026-12-15) — IMPLEMENTED 2026-12-15, released 0.9.44
One bar 2-8 beats (a tempo change at it + one back after it). Later maybe: extra beats repeat the groove's start.

## 3k19. MATCH TONE + MY GUITARS (owner 2026-12-25) — IMPLEMENTED 2026-12-25, released in 0.9.49
The closest capture / INPUT / AMPSURD IR / IR EQ to a reference from the own captures (same-take DI, own playing, or
only the reference + a guitar profile); guitar profiles fit a match to the player's guitar (docs/MATCH_TONE.md).
Possible later: file IRs and pedals in the search, a whole-mix reference (guitar separated first), a learned sound
embedding for searching without rendering, the match over a whole song section by section.

## 3k22. DI with every take, REAMP, PRINT, RECORDER window (owner 2026-12-30) — IMPLEMENTED 2026-12-30, released in 0.9.50
Possible later: REAMP / PRINT for a selected part only (now the whole track; since 0.9.51 REC always records the live guitar),
MATCH TONE using a take's own DI directly, DI for INPUT 2 when it is a guitar (now only TWO PLAYERS).

## 3k23. REC SESSION (owner 2027-01-01) — IMPLEMENTED 2027-01-01, released in 0.9.52
A screen / camera recording of a whole session with everything AMPSURD plays (live, PLAY, jumps, REAMP, tone changes)
until STOP SESSION; tracks untouched. Possible later: the session also as a project clip (CLIPS), a microphone for a
spoken explanation mixed in, pause / resume.

## 3k21. HiMMP study: low end (owner 2026-12-25) — IMPLEMENTED 2026-12-25, released in 0.9.49
TIGHT LOW (dynamic low band for palm mutes), LOW MONO (output lows in mono), MONO check, reverb LOW CUT + 1.5 s
default decay, Global EQ preset "Metal Mix (low cut 70 Hz)". Later (owner, not now):
- RECORD DOUBLE in the recorder: record a riff, record it again, the takes panned L / R automatically (4 takes =
  quad tracking) - DOUBLER.md names this as the next step.
- DOUBLER "L/R DIFFERENCE": slightly opposite EQ tilt on the left and right takes - width without phase problems
  (Scheps / Exeter approach).
- Plugin sidechain: the guitar's low band ducked when a kick on the sidechain input hits (Buster Odeholm sidechains
  guitars and bass to the kick).
- A bass preset with Frankenstein: a clean amp for the lows, a distorted amp for the highs (split-band bass
  distortion).

## 3k20. Player less dense + SAVE TONE icon (owner 2026-12-25) — IMPLEMENTED 2026-12-25, released in 0.9.49
One row under the tracks (metronome settings + OFFSET in a sheet, FILE menu with SAVE AS options, BOUNCE, PROJECTS,
the REC hint behind "?"); a disk icon on loaded slots saves the tone.

## 3k18. Video robustness review (owner 2026-12-24: "no bugs and no potential breaking points") — IMPLEMENTED 2026-12-24, released in 0.9.48
Fixed from the review: jumps in the player (nextFrom), clock drift between the camera / screen (computer clock) and
the sound (interface clock) measured per take and corrected in playback and saving, the Mac saving no longer waits
forever on a failed writer, VIDEO STOPPED / SCREEN RECORDING STOPPED messages when frames cannot be written, a free
disk space check before VIDEO, lost sound on a slow disk filled with silence + a message, area-weighted screen
scaling. Automatic tests: CLOCKS, VIDEO JUMPS (Win / Mac CI), area average. Not tried in a real long take yet.
Possible later: correcting the drift also inside a take (now one rate for the whole take).

## 3k17. EQ VOLUME (owner 2026-12-16) — IMPLEMENTED 2026-12-16, released in 0.9.45
A fader at the right of every EQ (amp, IR, Global): the whole curve up / down, -12 ... +12 dB after AUTO LEVEL.

## 3k14c. Drum velocity samples (owner 2026-12-16) — PROPOSED, waiting
SOFT / NORMAL / ACCENT today = one sample at 45 / 75 / 100 %. Proposed: the pack's soft / medium / hard samples for
them (the owner can get them).

## 3k16. IR ATTACK knob + EXPORT IR (owner 2026-12-15) — IMPLEMENTED 2026-12-15, released 0.9.44
Phase-only softening of the pick attack (0-5 ms, EQ kept) per amp in the IR editor; EXPORT IR writes the IR as heard.
Later maybe: ATTACK on the whole-set export, a shape control (which frequencies are delayed).

## 3k14b. Drum SONG panel (owner 2026-12-15) — IMPLEMENTED 2026-12-15, released 0.9.44
SONG framed as its own section, bigger text / boxes. Proposed, waiting: adding bars by clicking the empty space, a SONG
LENGTH number, INSERT / DUPLICATE.

## 3k14. DRUMS track (owner 2026-12-14) — IMPLEMENTED 2026-12-14, released in 0.9.43
A drum track with a step grid (kick, snare, hi-hats, toms, crash, ride; 16 steps a bar, soft / accent), patterns of
1-4 bars placed bar by bar, tempo / beats shared with the metronome, sounds synthesised by AMPSURD (since 2026-12-16:
the owner's CC0 "Big Rusty" samples + a level knob per drum, released in 0.9.45), IN SAVED FILES like the click, saved with the project, 12 factory grooves. Later: own WAV samples per drum, MIDI
export / e-drum input, triplet grids.

## 3k13. CLICK track (owner 2026-12-14) — IMPLEMENTED, released in 0.9.42
A thin lane above BACKING with the metronome's bars / beats; IN SAVED FILES / NOT IN FILES (SAVE AS audio + video;
never BOUNCE).

## 3k12. SCREEN BOX on the camera picture (owner 2026-12-13) — IMPLEMENTED 2026-12-13, released in 0.9.42
The box was too big in a saved video: its size was a share of the window's preview area (black bars included), so a
resized window or a 4:3 camera in a wide window changed it against the picture, and a box on the bars was moved into
the picture when saving. Now: the box in parts of the camera picture (its shape from the camera: Windows the size in
use, macOS the first picture), kept on the picture, BOX: S / M / L (25 / 35 / 50 %), SWAP's large screen fitted into the
camera's shape (as saved), the box drawn in the EDIT picture. Possible later: the box also while EDIT plays.

## 3k11. Long paths when saving (owner 2026-12-12) — IMPLEMENTED 2026-12-12, released in 0.9.42
Export pack failed at a 249-character path (JUCE's TemporaryFile name next to it went over 259). All saves (pack,
preset, tone, EQ preset, amp builder) go through SafeFile: a short temporary file next to the target, opened and
moved with the Windows "\\?\" long form; failures explained. Possible later: a longPathAware manifest for the
standalone app (only helps when Windows' LongPathsEnabled is on; plugins depend on the DAW's manifest) and long-path
reading of captures / IRs (JUCE's FileInputStream uses the plain path).

## 3k10. CLIPS - a Clipchamp-like video timeline (owner 2026-12-10) — IMPLEMENTED 2026-12-10, released in 0.9.41, awaiting test
Saved videos as clips in PICTURE / SOUND lanes: S split, move linked or alone, trim, delete, fades in 0.5 s steps
(blend over the clip below), PLAY, UNDO, SAVE MP4, part of the project. Possible later: sound waveforms, a real
cross-fade in the player, clip volume, titles / text, transitions, speed, close gaps automatically (ripple delete).

## 3k9. Recorder PROJECTS (owner 2026-12-09) — IMPLEMENTED 2026-12-09, released in 0.9.40, awaiting test
Every recording is saved as a project by itself (Recordings/Projects); PROJECTS reopens any of them (also after a
restart) or starts a NEW PROJECT. Possible later: names for projects, delete from the list, open at start.

## 3k8. Docking-station screen dark (owner 2026-12-08/09) — FIXED in 0.9.40 (own video player), awaiting test
0.9.39 moved the system video player from STOP to PLAY; the screen then went dark at PLAY, so the system player was the
trigger. 0.9.40: AMPSURD's own player (Media Foundation / AVFoundation pictures drawn by AMPSURD); also plays the whole
take after a camera switch and saved videos with their sound.

## 3k7. Cameras in general (owner 2026-12-07) — IMPLEMENTED 2026-12-07, released in 0.9.38, awaiting test
"Every new source of video creates a problem" (Canon R50, OBS Virtual Camera, DroidCam): AMPSURD chose the camera's
format itself; virtual / phone cameras often work only at their own setting. Now (Windows): the SIZE chosen by the
user, then the camera's own setting, then AMPSURD's ranking; flat pictures (green / black) skipped; SIZE menu per
camera; clearer messages. Mac: flat-picture check + SIZE AUTO / SMALLER (the system picks the format). Owner test list:
built-in webcam, USB webcam, DroidCam, OBS Virtual Camera, Continuity Camera (Mac), a capture card.

## 3k6. VIDEO editing in the player (owner 2026-12-04) — PHASES 1-3 IMPLEMENTED 2026-12-04, released in 0.9.35, awaiting test on Windows / Mac
Phase 1: a VIDEO lane with cuts (picture + sound or picture only), undo, PLAY skips them, MP4 export with them; IN
SCREEN REC switch for the camera window. Phase 2: RE-FILM (video punch-in: picture only or picture + sound). Phase 3:
pictures on the lane, CAMERA 2 (two cameras at once, the picture chosen afterwards), a phone video lined up by its
sound. Possible later: moving a camera-switch point, transitions (fades) between pictures, cuts in audio exports.
2026-12-05: the camera window's EDIT tab = a video editor with buttons for everything (owner: buttons instead of
keys / right-click menus); EDIT VIDEO in the player; released in 0.9.36. Proposed to the owner (waiting for his
choice): split at the playhead, fades at cuts, automatic camera switching, cuts on the beat, find silences /
corrections, title / end card, picture adjustments, amp name on screen, social formats (9:16 / square), a clip of
the marked part, edits kept with the take across sessions, the waveform under the timeline, full-screen preview.

## 3k5. ENHANCE (owner 2026-12-02) — IMPLEMENTED 2026-12-02, awaiting a listening test
Quick help for a dull tone, a button next to DOUBLER: SPARKLE (exciter + air), PICK (attack), MUD (dynamic low-mid cut),
all on with one button, each can be switched off; AMOUNT. docs/ENHANCE.md.

## 3k4. TWO PLAYERS (owner idea 2026-11-12) — IMPLEMENTED 2026-11-12 (P1 / P2 per amp, shared effects), awaiting a test with two guitars
Two guitarists, two interface inputs, each with their own amps (each amp card: PLAYER 1 / PLAYER 2), each player's
sound recorded on its own track (GUITAR / INPUT 2), one audio or video recording. Open questions: how amps are
split, effects shared or separate, a third track for a mic. Today already possible in a DAW: two tracks, one AMPSURD
plugin each.

## 3k3. SCREEN BOX for video takes + a noise gate per amp + full screen — IMPLEMENTED 2026-11-12, awaiting test on Windows / Mac
Screen recording (DXGI / ScreenCaptureKit) shown as a movable box over the camera picture, combined when saving;
each amp's own gate (GATE on the card). 2026-11-12 (5j): SWAP (screen large, camera in the box), a seek bar under
the video, maximise for the video window, INPUT 2 LISTEN / MUTED, full screen button, screen-recording fallbacks
(GDI, software encoder) + errors shown and logged. Possible later: a single window instead of a whole screen.

## 3k2. Recorder INPUT 2 track + REC / STOP keys — IMPLEMENTED 2026-11-12, awaiting test with a real interface
A second recording track for another input of the interface (mic, keyboard...), ARM per track (GUITAR armed by
default), recorded together with the guitar or one after the other; R / Ctrl+R = REC, Space = STOP (also video).

## 3l. Preset banks for MIDI pedals — PROPOSED 2026-10-17 (waiting for the owner's pedal details)
Bank = sub-folder of the preset folder; footswitch actions Bank up / down and Preset 1..N of the bank;
standard Bank Select (CC 0 / 32) + Program Change; banks as groups in the preset menu; header shows
"Bank 2 - Preset 3".

## 3m. Full A2 by default (ECO off) - IMPLEMENTED 2026-10-28
Reverse the 2026-10-16 default: new captures load as Full A2; ECO (Lite) stays one click per amp and the
setting "Load A2 captures as Lite (ECO)" becomes off by default (existing users keep what they chose;
presets keep their own ECO state).

## 3n. AMPSURD IR matrix - IMPLEMENTED 2026-10-28 with the owner's synthetic set (docs/ampsurd_irs), awaiting test
Own cabinet IR set (e.g. 3 speakers x 3 mics x up to 16 positions = 144 IRs) chosen from a pop-up grid
(speaker / mic / position on the axes); audition by click or hover while playing (crossfade, no clicks);
ideally one continuous area: the IR between grid points is interpolated (neighbouring IRs time-aligned,
blended; minimum-phase magnitude morph as an alternative), with "save this IR" as WAV. UI, crossfade,
interpolation and saving: feasible. The blocker is the IRs themselves: they must be MEASURED on real
cabinets and mics (the demo IR in the website screenshots is shaped noise, not a speaker - not usable as a
product). Options: the owner records a set (sine sweep, deconvolution tool can be added), or a licensed set
with written redistribution consent (see 3j).
2026-10-28 evening: the owner sent his synthetic set (AMPSURD_IRs v6, 3 speakers x 3 mics x 16 positions, with
its generator). Ported exactly to C++ (core/CabIrModel), so every point - also between the grid - is calculated
live; map overlay with click / drag / hover / snap, SAVE IR, EXPORT ALL 144. Next: listening tests; maybe a
response curve of the chosen point on the map.

## 3o. Serial chain per amp slot - STEP 1 IMPLEMENTED 2026-10-28 (2 pedal captures before each amp), awaiting test
Behind (or before) each of the five parallel slots a chain of up to 5 blocks: NAM captures (pedal -> amp),
EQ, IR, effects; opened from EDIT. Feasible; the alignment / level match must measure the whole chain
(already measured per slot). Costs: CPU (one A2 ~8-10 % of a core; 25 A2s would not run in real time),
gain staging between captures, presets / packs / undo / UI. Suggested first step: one or two capture
blocks BEFORE the amp in each slot (boost / overdrive pedal captures), with a CPU meter warning.
Step 1 done: EDIT -> BEFORE THE AMP: PEDAL 1 -> PEDAL 2 -> AMP, each ON + LEVEL; measured with the amp.
Later: effects / EQ blocks in the chain, more blocks, captures AFTER the amp (e.g. a power amp / cab).

## 3p. EQ COPY easier to get rid of - IMPLEMENTED 2026-10-28 (all four)
Owner: after an accidental COPY the EQ buttons keep showing COPIED / PASTE, even after a paste - "sticky".
Today: clicking COPIED on the copied EQ cancels (only said in the tooltip); the copy stays after a paste.
Proposed: the copy ends after one paste; Ctrl+Z / the undo arrow and Esc cancel a copy; an unused copy
ends by itself after ~20 s; the button reads "COPIED - CANCEL" so cancelling is visible.

## 3q. EQ presets - IMPLEMENTED 2026-10-28 (mechanism; factory curves: the owner chooses them -> plugin/assets/eq)
A list of factory EQ curves chosen by the owner (e.g. "tighten lows", "less fizz") plus user EQ presets saved
under any name; usable on every EQ (amp, IR, Global). Small files in Documents/AMPSURD/EQ (shareable);
loading = one undo step; factory set shipped with the app. Feasible, small to medium job; ties in with 3p
(the EQ buttons row: COPY / PASTE / a preset menu).

## 3r. AMPSURD tones (.ampsurdtone) - IMPLEMENTED 2026-10-30, awaiting test
One amp's sound as a file (capture, pedals, IR, EQs, levels; no rig settings). Later: a tone pack that carries the
files (like .ampsurdpack), tones in the preset menu, MIDI selection of tones.

## 3s. AMPSURD amp profile (gain captures + tone stack) - IMPLEMENTED 2026-10-30 (.ampsurdamp, docs/AMPSURD_AMP.md), awaiting the owner's recordings
Gain captures every hour from 9 to 3 o'clock (tone at noon) + clean tone-control sweeps (bass / mid / treble);
AMPSURD morphs between gain captures and applies the measured tone stack as an EQ; .ampsurdamp container with the
standard .nam files inside. Recording sheet + AMPSURD_tone_sweep_48k.wav sent to the owner 2026-10-30. Later: a
gain-conditioned model trained from the same recordings.

## 3j. Bundled cabinet IRs — ON HOLD (owner decision 2026-10-14)
No IRs ship with AMPSURD until an author gives explicit written consent to redistribution (Jester
Dyne's packs: pages say "free even for commercial use", no redistribution wording; the site was
unreachable for the owner on 2026-10-14). Users load their own IRs (ADD IR) as before.

## 4. Public release package — installer, releases, update check DONE 2026-10-11; signing pending
(SignPath Foundation application by the owner; fallback: own OV certificate in the owner's name)
- Code signing (SignPath Foundation, free for OSI-licensed open source) so Windows Smart App Control
  accepts the plugin.
- Installer with uninstaller (VST3 + standalone app).
- Standalone Windows app: File (open/save preset), Audio settings, Help (Check for updates — asks
  GitHub Releases for the latest version only when chosen; disclosed in the privacy note; About).

## Backlog from the owner (recorded 2026-10-13) — IMPLEMENTED 2026-10-14 (session 2p), awaiting test
1. **Input and output level per amp** in EDIT (LEVEL: INPUT -24...+24 dB, OUTPUT -24...+12 dB). INPUT keeps
   the amp's loudness automatically: each capture's INPUT -> loudness curve is measured in the background
   (9 points, with its IR), interpolated; tested within 0.2 dB from -15 to +21 dB.
2. **MUTE moves the fader to 0 %**, the others show their real shares; un-muting restores the previous share
   (also after saving / loading a preset). A muted fader cannot be dragged.
3. **Gate: gentler action**: 8 dB hysteresis, 60 ms hold, S-shaped closing (starts at zero slope), 25 ms
   fade-in when a note swells back without a new pick; a new pick still opens in 0.9 ms.
4. **Footer:** "BUY AMPSURD AMP PACKS" bottom left (opens https://www.ampsurd.com/), logos moved left.
5. **Tone vs. the TONE3000 app**: TONE3000's source (MIT, github.com/tone-3000/tone3000-plugin) checked.
   Its default A2 size is **Lite** (namSlimSizeDefault 0.0); otherwise the same NAM Core, a 5 Hz DC blocker
   (inaudible), flat tone stack at 5, loudness normalisation from metadata (+-12 dB), cab IRs normalised to
   unit energy with a -18 dB pad (level only). Measured with the example A2: Lite vs Full differs by
   -1.1 dB at 44 Hz and +0.3...+0.8 dB from 700 Hz to 11 kHz (more mids / presence). New setting
   "Load A2 captures as Lite (ECO) - like TONE3000", on by default; presets keep their own ECO state.
   Owner: compare again (same capture, both Lite, gate off, level matched).

## ROOT (experimental low-end module) — IMPLEMENTED 2026-10-20, needs listening tests
docs/ROOT_MODULE.md: research, design, tests, how to remove it. Next: testers with low-tuned guitars;
keep / change / remove. Then: review of Frankenstein (owner, 2026-10-20).

## DOUBLER (experimental double tracking) — IMPLEMENTED 2026-10-22, needs listening tests
docs/DOUBLER.md: design, tests, how to remove it. Idea from a tester (MIMIQ-style, his REAPER script as
inspiration; own code). Next: listening tests; maybe later a real second take in the player / recorder
(the most authentic double).

## Later / not planned
- Frankenstein FOLLOW (whole note routed by detected pitch) - postponed by the owner.
- Octave / harmony effects (PITCH only re-tunes).
- Stereo input processing (not planned: guitar DI is mono, doubles CPU).
- Two interface inputs at once (two guitars, or guitar + mic): asked 2026-10-20, owner: one input for now
  (input 1 or 2 is selectable since 2026-10-20).
- macOS signing / notarisation: needs an Apple Developer account (99 USD / year). The macOS build itself
  (VST3 + AU + standalone, universal, .pkg) exists since 2026-10-19 (docs/BUILD_MACOS.md); it still needs
  a person with a Mac to test it with an interface and in Logic / GarageBand.
- iPad / iPhone (AUv3 app): not planned - a separate touch layout, App Store only (Apple Developer
  account, review), and the iOS audio-input / sandbox limits.

## Collected small suggestions (owner 2026-11-07) - COLLECTED, not implemented yet

- IR panel: the "REPLACE IR" button should say "ADD / REPLACE IR" (it also adds an IR when the slot has none).
