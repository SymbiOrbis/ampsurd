# AMPSURD — Project Status

_Last updated: 2026-10-23 (Claude, session 3q)_

**Product name:** AMPSURD (formerly MONSTROSITY / QUINQUEPLEX).
**What it is:** free, open-source (GNU AGPLv3) guitar plugin: one DI signal → up to five Neural
Amp Modeler captures in parallel → blended into one sound. Windows VST3 first.
**Platforms:** Windows (VST3 + standalone) and macOS 10.15+ (VST3 + AU + standalone). **Owner rule
(2026-10-20): every feature and look change is implemented for both Windows and macOS** (same code,
both CI jobs green, docs for both).
**Owner rule (2026-10-23): when the owner asks a QUESTION, answer it and ASK whether to implement the
proposed solution - never implement a solution he has not approved.** (Requests he states as tasks are
implemented directly.)
**Owner rule (2026-12-19): always ASK before creating any visuals (images, banners, logos, screenshots made as designs) - never make them without his yes.**
**Current UI/UX specification:** `docs/UI_SPEC.md` (verbatim, 2026-10-07).

> Everything below marked **tested** was run on a Linux build of the same code (unit tests,
> the real VST3 binary loaded by a test host, rendered UI screenshots). **Windows:** since
> 2026-10-07 GitHub Actions builds the Windows x64 VST3 with MSVC on every push and runs
> `limiter_test`, `engine_test`, `gate_tuner_test`, `frankenstein_test` and a capture load/hot-swap stress test there — first run passed.
> **Not yet tried in REAPER by a person.**

## First REAPER test by the owner (2026-10-07, Windows 11, 48 kHz)

Loads and runs after switching off Windows Smart App Control (unsigned plugin; code signing via
SignPath Foundation planned for public release). Fader linking, mixing, capture switching, SOLO/MUTE
(mute overrides solo — intended), FREE alignment, limiter, presets, project recall and missing-file
handling all OK. CPU ≈ 20 % with five captures. Changes requested and made: brighter small text,
EQ bands 1/10 as low/high cut, mouse wheel adjusts the nearest EQ point.

## Owner test of the standalone app (2026-10-08 evening, ASIO 48 kHz / 128)

Reported: clicks with one capture that got worse over time and stopped after restarting the app;
tone duller / less gain / less mid fullness and high-end clarity than the TONE3000 app with the same
.nam (partly a lower input level); Frankenstein not changing the sound across a scale; divider 3/4
stuck; blinking spot; CPU meter unreadable. Session 2j response: measured AMPSURD = NAM Core
bit-identical (tone_test), fast tanh like the official plugin, input calibration, dropout counter,
smoother gate, Frankenstein NOTES mode + note band, divider fix, averaged CPU meter. Session 2k:
silent amps no longer use CPU; amp paths run on several cores (>= 4-core computers). Awaiting
re-test (BUILD_WINDOWS.md checklist 18-20). Frankenstein "FOLLOW" (route the whole note by detected
pitch) proposed, postponed by the owner. Session 2l (2026-10-09): recorder timeline with waveforms,
zoom, navigation, punch-in corrections with movable edges and crossfaded joins, undo.
Owner 2026-10-11: AMPSURD no longer sounds worse than TONE3000 (after re-capturing). Session 2m:
visual polish (red accent, 2 px outlines, icon), smoother gate opening, INPUT -30...+15, EQ band
count per EQ + AUTO LEVEL, ECO per slot, timeline scrollbar, keyboard shortcuts, PITCH (tuning before
the amps, ~5 ms). Session 2p (2026-10-14): owner's backlog - per-amp INPUT (loudness kept) / OUTPUT in
EDIT, MUTE -> fader 0 % and back, gentler gate, BUY AMPSURD AMP PACKS, A2 captures as Lite by default
(TONE3000's default, found in its source). Code signing: SignPath Foundation application next (project
doc CODE_SIGNING_PLAN). Awaiting test: BUILD_WINDOWS.md checklist 25-29. Session 2q (2026-10-14): MIDI
footswitches (program change, MIDI learn), preset packs, undo / redo, A/B, fast preset switching
(checklist 30-33). Bundled IRs on hold (no IRs without the author's explicit consent).
**Public beta v0.9.0 released 2026-10-14** (GitHub pre-release, unsigned):
https://github.com/SymbiOrbis/ampsurd/releases/tag/v0.9.0
**Public beta v0.9.17 released 2026-11-12:** full screen mode (F11); per-amp noise gate (GATE on the card, settings in EDIT); SCREEN BOX for video takes (screen recording in a box over the camera picture, show / hide any time).

**Public beta v0.9.18 released 2026-11-12:** full screen button in the title bar + EXIT FULL SCREEN; video window: seek bar, SWAP (screen large / camera in the box), maximise; INPUT 2 LISTEN / MUTED (mic feedback); SCREEN BOX errors shown + logged, fallbacks (wait for the first picture, software H.264 encoder, GDI capture) - the owner's 0.9.17 test wrote no screen file at all. All awaiting a test on Windows / Mac.

**Public beta v0.9.19 released 2026-11-12:** TWO PLAYERS (settings menu): two guitarists on two inputs, P1 / P2 per amp, shared effects, each player on their own track (PLAYER 1 / PLAYER 2), one song or video; the tuner follows the player who plays. Not tested with real hardware yet.

**Public beta v0.9.20 released 2026-11-12:** track strips (VOL / PAN knobs, meter, input, LOAD / LISTEN, ARM on the right); ARM while recording (one track punches in / out); sharper SWAP videos (screen up to 1080p, video saved up to 1080p); the box keeps its shape when the camera window is maximised; a 2 PLAYERS button above the tracks. Not tested with real hardware yet.

**Public beta v0.9.21 released 2026-11-13:** fix for SWAP videos on Windows (green band on top, colours shifted down - the decoder's padded rows); the screen recorded at multiples of 16 (1920x1072).

**Public beta v0.9.22 released 2026-11-13:** SAVE AS starts at WAV 24-bit; sharper live screen picture (SWAP); the screen box in the saved video keeps its on-screen shape (each box state stores its preview's shape).

**Public beta v0.9.25 released 2026-11-17:** Mac: Bluetooth usage text added - macOS 27 closed AMPSURD right after start without it (crash report 2026-11-16); macOS now asks once instead (untested on macOS 27). Windows files to be signed by the owner.

**Public beta v0.9.29 released 2026-11-29:** a video take stopped with the player panel closed is finished and saved at once; quitting waits for a video that is still recording / being saved (QUIT NOW to force); camera window: blinking RECORDING sign, ARM / INPUT 2 LISTEN buttons; TWO PLAYERS always starts off. Not tested with a camera yet.

**Public beta v0.9.31 released 2026-12-01:** AMPSURD IRs from 0 mm (21 boxes per row, 0 - 100 mm; old presets keep their sound). Windows files to be signed by the owner.

**Public beta v0.9.41 released 2026-12-10:** video window CLIPS tab (Clipchamp-like timeline: S split, move picture + sound together or alone, trim, fades in 0.5 s steps, SAVE MP4 as a new file); saved videos (also of older takes) open there. Windows files to be signed by the owner.

**Public beta v0.9.50 released 2026-12-30:** every take keeps its DI (SAVE AS -> DI ONLY); REAMP and PRINT per player track; the recorder in its own RECORDER window (DOCK puts it back); waveforms of both sides; faster video saving in long songs; the log names "the computer paused AMPSURD". Not tried by a person yet. Windows files to be signed by the owner.

**Public beta v0.9.52 released 2027-01-02:** REC SESSION (next to EDIT VIDEO): the chosen screen and / or camera recorded with everything AMPSURD plays - live, PLAY, jumps, REAMP, tone changes - until STOP SESSION; tracks untouched; "AMPSURD session <date>.mp4". Not tried with a real screen / camera yet. Windows files to be signed by the owner.

**Public beta v0.9.51 released 2027-01-01:** REC over a part while REAMP is on records the live playing (REAMP goes off for that track; before, the reamped DI - the old part - was recorded again). Windows files to be signed by the owner.

**Public beta v0.9.49 released 2026-12-25:** MATCH TONE (closest capture + INPUT + AMPSURD IR + IR EQ to a recorded guitar sound, from the captures on this computer; A / B listening, APPLY, SAVE AS TONE) and MY GUITARS (guitar profiles); player with one row under the tracks (metronome + OFFSET in a sheet, FILE menu, ? hint); SAVE TONE disk icon on slots; from the HiMMP study: TIGHT LOW, LOW MONO (GLOBAL -> LOW END), MONO check, reverb LOW CUT (default decay 1.5 s), Global EQ preset "Metal Mix (low cut 70 Hz)". Not tried by a person yet. Windows files to be signed by the owner.

**Public beta v0.9.48 released 2026-12-24:** video robustness from the review: player jumps go straight to the picture; camera / screen vs sound clock drift measured and corrected; free-space check before VIDEO; messages when the camera / screen picture cannot be written or the disk is too slow (sound gaps filled with silence); Mac saving stops with a message on a full disk; area-weighted screen scaling. Not tried in a real long take yet. Windows files to be signed by the owner.

**Public beta v0.9.47 released 2026-12-19:** screen in videos no longer squashed (recorded in its own shape, 1080p 1:1; SWAP 1:1). Not tried with a real screen recording yet. Windows files to be signed by the owner.

**Public beta v0.9.46 released 2026-12-18:** the open EDIT / IR button of a slot is red (like CLOSE). Windows files to be signed by the owner.

**Public beta v0.9.45 released 2026-12-16:** DRUMS play the owner's CC0 "Big Rusty" samples (stereo, resampled per rate; the synthesised kit as fallback) with a level knob per drum; a VOLUME fader on every EQ; the IR ATTACK knob reversed (right = full attack). Not tried by a person yet. Windows files to be signed by the owner.

**Public beta v0.9.44 released 2026-12-15:** tempo / meter changes within a song (TEMPO on the CLICK lane), IMPORT MIDI (tempo + time signatures of a MIDI file); drum editor SONG as its own panel; one bar longer / shorter by dragging its song box's right edge; IR ATTACK knob + EXPORT IR (with the ATTACK and the IR EQ when on); player tracks taller (title row merged); X deletes the drum track (asks first). Not tried by a person yet. Windows files to be signed by the owner.

**Public beta v0.9.43 released 2026-12-14:** DRUMS track + drum editor (8 patterns of 1-4 bars, step grid with 8 synthesised drums, 12 factory grooves, swing, song bars; in saved files or not; undo; projects); Windows camera: AMPSURD's best size (up to 1280x720) before a smaller own setting of the camera (the owner's LifeCam recorded 640x480). Not tested with a camera / heard on Windows / Mac yet. Windows files to be signed by the owner.

**Public beta v0.9.42 released 2026-12-14:** CLICK track above BACKING (the click in saved files or not); SCREEN BOX on the camera picture (same size whatever the window, not on the black bars, BOX: S / M / L, shown in EDIT); long paths when saving (Windows). Not tested with a real camera / screen. Windows files to be signed by the owner.


**Public beta v0.9.40 released 2026-12-09:** AMPSURD's own video player (no system video player: the docked screen went dark at PLAY), PLAY works anywhere after a camera switch, saved videos play with sound, PROJECTS (reopen any recording, also after a restart). Windows files to be signed by the owner.

**Public beta v0.9.39 released 2026-12-08:** camera window: the video player opens at PLAY, not at STOP (a docking-station screen went dark at STOP - likely cause, not confirmed). Windows files to be signed by the owner.

**Public beta v0.9.38 released 2026-12-07:** cameras in general (owner: "every new source of video creates a problem"): Windows tries the camera's own setting first, flat green / black pictures are detected (Windows and Mac), SIZE menu per camera, clearer messages. Not tested with real cameras yet.

**Public beta v0.9.37 released 2026-12-07:** Windows: phone cameras (DroidCam) that sent only a green picture - AMPSURD now skips sizes with empty pictures and tries the next one. Not tested with DroidCam yet.

**Public beta v0.9.36 released 2026-12-05:** video editor - the camera window's EDIT tab (buttons for everything: frame steps, MARK START / END, CUT, BLACK, RE-FILM, SHOW, selected cut / picture edges, PREVIEW, UNDO / REDO, SAVE MP4, a guide line); EDIT VIDEO in the player; an X to remove corrections. Not tested with real cameras yet. Windows files to be signed by the owner.

**Public beta v0.9.35 released 2026-12-04:** video editing in the player - VIDEO lane with pictures, cuts (picture + sound or picture only), RE-FILM (video punch-in), CAMERA 2, a phone video lined up by its sound; IN SCREEN REC switch in the camera window (off by default). Not tested with real cameras / phone videos yet. Earlier versions: GitHub Releases; the code before the video work: branch keep/before-video-editing. Windows files to be signed by the owner.
**Public beta v0.9.34 released 2026-12-03:** seven factory EQ presets in every EQ's EQ PRESETS menu. Windows files to be signed by the owner.
**Public beta v0.9.33 released 2026-12-02:** corrections (punch-in, also silence) on video takes; the video is saved again as a new MP4 after STOP. INPUT / OUTPUT sliders fixed. Not tested with a camera. Windows files to be signed by the owner.

**Public beta v0.9.32 released 2026-12-02:** the camera can be changed during a video take (the old camera records until the new one takes over; the saved video cuts at the new camera's first picture). Not tested with real cameras yet. ENHANCE (master row): quick help for a dull tone - SPARKLE, PICK, MUD, each can be switched off (docs/ENHANCE.md); objective tests pass, no listening test yet. Windows files to be signed by the owner.

**Public beta v0.9.30 released 2026-11-30:** STOP ends a video take at once (camera window, player, Space; closing the camera window stops and saves it); video save progress shown; the log records REC / STOP presses, every video save and window stalls. Not tested with a camera yet.

**Public beta v0.9.28 released 2026-11-28:** AMPSURD IRs map - white frame on a held row, the chosen point moves with its slid row, other rows jump when one is moved; the pedal file dialog opens the last pedal folder (or Documents). Windows files to be signed by the owner.

**Public beta v0.9.27 released 2026-11-26:** Windows camera via Media Foundation (automatic format choice, DirectShow fallback, logged error codes) - untested with real cameras; pedal menu button with a drop-down arrow, the amp GATE on its own row in EDIT. Windows files to be signed by the owner.

**Public beta v0.9.26 released 2026-11-25:** Create Frankenstein is mono (amps' PAN ignored while it plays and greyed out; engine_test).

**Public beta v0.9.24 released 2026-11-15:** the amp builder uses the quiet tone sweep when the loud one clips (only a clip in the quiet sweep stops the build); a new video take can start while the last one's MP4 is still being made (untested on Windows / Mac).

**Public beta v0.9.23 released 2026-11-14:** video takes lighter on the CPU (video below the audio, fewer encoder threads, GDI way 1280x720 at 10 fps, dropouts during video takes named in the log); full screen = the window filling the screen's usable area (no kiosk mode: no longer ended by clicking elsewhere, title bar kept).

**Public beta v0.9.16 released 2026-11-09:** Copy / Paste tone (slot menu), Save tone - SAVE AS..., log: sudden spikes named correctly. https://github.com/SymbiOrbis/ampsurd/releases/tag/v0.9.16 - Windows files to be signed by the owner.

**Public beta v0.9.15 released 2026-11-07:** own names on the IR map (BRIT 30 / HEAVY 77 / BAYOU x DYN / DYN WIDE / RIBBON), no brand names in the app or on the website. https://github.com/SymbiOrbis/ampsurd/releases/tag/v0.9.15 - Windows files to be signed by the owner.

**Public beta v0.9.14 released 2026-11-07:** the new AMPSURD logo (top bar, app icon, installer icon, website). https://github.com/SymbiOrbis/ampsurd/releases/tag/v0.9.14 - Windows files to be signed by the owner.

**Public beta v0.9.13 released 2026-11-07:** an AMPSURD amp between two GAIN positions plays its two captures on two cores when one is free. https://github.com/SymbiOrbis/ampsurd/releases/tag/v0.9.13 - Windows files to be signed by the owner.

**Public beta v0.9.12 released 2026-11-07:** the dropout log tells how long AMPSURD really ran (paused by the computer vs. too slow). https://github.com/SymbiOrbis/ampsurd/releases/tag/v0.9.12 - Windows files to be signed by the owner.

**Public beta v0.9.11 released 2026-11-06:** PEDAL on/off buttons on the slot, EQ OFF text overlap fixed. https://github.com/SymbiOrbis/ampsurd/releases/tag/v0.9.11 - Windows files to be signed by the owner.

**Public beta v0.9.10 released 2026-11-06:** full amp names on the slot (smaller text instead of "..."), AMPSURD amps from silence (7:00), builder capture check. https://github.com/SymbiOrbis/ampsurd/releases/tag/v0.9.10 - Windows files to be signed by the owner.

**Public beta v0.9.9 released 2026-11-01:** LOG (dropouts with what was going on and the likely cause, problems), GAIN as clock, greyscale IR map, rows dragged on the boxes. https://github.com/SymbiOrbis/ampsurd/releases/tag/v0.9.9 - Windows files to be signed by the owner.

**Public beta v0.9.8 released 2026-11-01:** IR map rows slide / move (mm in every box), AMPSURD amp GAIN only over the recorded range, full amp name on hover. https://github.com/SymbiOrbis/ampsurd/releases/tag/v0.9.8 - Windows files to be signed by the owner.

**Public beta v0.9.7 released 2026-11-01:** AMPSURD amps - GAIN keeps the volume between recorded positions (sub-sample alignment, compensated blend); builder accepts CH1_ names. https://github.com/SymbiOrbis/ampsurd/releases/tag/v0.9.7 - Windows files to be signed by the owner.

**Public beta v0.9.6 released 2026-11-01:** AMPSURD amps - the amp's INPUT keeps the loudness at any GAIN. https://github.com/SymbiOrbis/ampsurd/releases/tag/v0.9.6 - Windows files to be signed by the owner.

**Public beta v0.9.5 released 2026-10-31:** fix - the standalone app no longer takes the keyboard from file dialogs (macOS Save as / Import pack could not be typed into or browsed). https://github.com/SymbiOrbis/ampsurd/releases/tag/v0.9.5 - Windows files to be signed by the owner.

**Public beta v0.9.4 released 2026-10-30:** AMPSURD amps (.ampsurdamp: GAIN morph + measured tone controls, builder), tones (.ampsurdtone), pedals shown as stacked frames. https://github.com/SymbiOrbis/ampsurd/releases/tag/v0.9.4 - Windows files signed (Certum) by the owner on 2026-10-30.

**Public beta v0.9.3 released 2026-10-29:** AMPSURD IRs (owner's synthetic 4x12 set, calculated, map with
hover-to-listen; mics SM57 / R121 / MD421), up to 2 pedal captures before each amp, EQ presets, easier EQ COPY
cancel, Full A2 by default, metronome mixed after the limiter, tester fixes (FRANKENSTEIN button, macOS file
dialogs, video playback on Windows). https://github.com/SymbiOrbis/ampsurd/releases/tag/v0.9.3 - Windows files to be
signed by the owner. Awaiting tests (BUILD_WINDOWS 45-49).

**Public beta v0.9.2 released 2026-10-24** (first with macOS, signed + notarized; fixed download names; normal, not pre-release): https://github.com/SymbiOrbis/ampsurd/releases/tag/v0.9.2 - Windows files to be signed with installer/sign_release.ps1 (owner). Known: VIDEO takes still have recording problems (owner, details pending).

Public beta v0.9.1 released 2026-10-17 (metronome, move amps by drag and drop, PAN typing, L/R meter):
https://github.com/SymbiOrbis/ampsurd/releases/tag/v0.9.1

## Implemented and tested

| Area | Status | How it was tested |
|---|---|---|
| NAM loading (A2 Full, A2 Lite, slimmable A2, A1, LSTM, ConvNet…, unmodified .nam) | done | `compat_test.py`: all 9 NAM Core example models match the official renderer (≤ −124 dB, most bit-identical) |
| Single capture through the real VST3 | done | output **bit-identical** to the official NAM reference, delayed by exactly the reported latency |
| Five fixed slots, load / remove / swap with 20 ms crossfade | done | VST3 host test with 5 captures; 93 hot-swaps under random block sizes, no glitches/NaN |
| Linked, normalised mix faders + percentages | done | moving fader 1 to 42 % → others 14.5 % each, total 100 %; engine normalises automation too |
| Mix law (constant perceived loudness) | done, measured | `mix_experiment`: within ±0.02 dB of target over 331 mixes (vs. −4.6 dB for plain percentages) — `docs/REVIEW.md` §5 |
| Blend tone EQ (a blend keeps its amps' tone; learned while playing since 2026-10-22) | done, measured; listening test pending | per-band mix law, static EQ; 50:50 within ±0.6 dB of its amps per octave (was −2.5 dB in the highs) — `core/BlendToneEq.h`, `tools/blend_spectrum` |
| Level match (measured by AMPSURD, K-weighted) | done | 5 captures 14 dB apart via file metadata → all at −18.0 dB |
| SOLO / MUTE (stored mix kept) | done | `engine_test` |
| EDIT selection, 10-band EQ per path: band 1 low cut, bands 2–9 bells, band 10 high cut (12 dB/oct); wheel changes the nearest point; EQ OFF bypasses all bands | done | measured response = drawn curve (0.000 dB error); default EQ bit-transparent; low cut never boosts |
| AUTO alignment (offset + polarity) | done | finds a planted 37.3-sample offset + inverted polarity exactly |
| FREE: TIME (fractional delay ±1 ms), PHASE (rotation ±180°), RESET | done | delay accurate to 0.2°, rotation flat ±0.7° from 30 Hz–18 kHz; mix law holds with rotation |
| Master: INPUT, OUTPUT, meters, BYPASS (time-aligned dry) | done | bypass output = dry input delayed by latency, sample-identical |
| No digital clipping (−1 dBFS safety limiter) | done | 5 captures, OUTPUT +12 dB, 44.1/48 kHz → peak −1.00 / −1.28 dBFS |
| Complete-rig presets: PRESET menu, SAVE, SAVE AS, DAW project state | done | round trip 429/429 parameters + IR files (older presets: new parameters at defaults) + 5/5 slots; missing capture → FILE MISSING, no crash |
| Fixed five-slot layout, fixed-size filename typography with wrapping | done | screenshots in `docs/screenshots/` (filenames shown character-exact, e.g. "4x12") |
| Branding footer with three equal logo areas | placeholders | real logos: drop files into `plugin/assets/logos/` (see README there) |
| Resizable window (scales whole UI, fixed aspect) | done | rendered at 1200x800 and 1800x1200 |
| Noise gate, NS-2 style (detects on DI, gates after the amps), on by default at -70 dB RMS / 120 ms; GATE button in master row | done, awaiting REAPER test | `gate_tuner_test`: bit-transparent while playing, closed on -80 dB hiss, fully open 0.98 ms after a note starts (before the amp signal, 1.17 ms); off = bit-identical |
| Chromatic tuner on the clean DI (works when BYPASS is on), MUTE OUTPUT while shown | done, awaiting REAPER test | correct note F#1..E6 (46 Hz-1.3 kHz), worst error 0.14 cents; no false notes on hiss |
| Centre area: GLOBAL (tuner, Global EQ, effects) by default since 2026-10-22; EDIT / IR / PLAYER / ROOT / DOUBLER / Frankenstein replace it; NOISE GATE strip always visible in the master section | done | screenshots |
| Create Frankenstein: 2–5 frequency sections, amp per section, draggable dividers, WIDTH 0–90 %, muted amp's section closes (neighbours meet in the middle), solo = full spectrum | done, awaiting REAPER test | `frankenstein_test`: same amp in all sections → flat 0.0000 dB; split −6.0/−6.0 dB at the divider, −49 dB out of band; random dragging bounded; real captures on/off clean, loudness −0.08 dB; no added latency |
| Global EQ on the complete sound (same 10 bands as the amps), GLOBAL EQ button with ON/OFF state, grey Global EQ curve behind an amp's EQ | done, awaiting REAPER test | `engine_test`: OFF bit-identical, ON = verified EQ curve exactly, on/off click-free; presets 236/236; older presets load with it off |
| Per-amp PAN, stereo output (constant power, centre unchanged), stereo-linked limiter | done, awaiting REAPER test | centred: L = R bit-identical to before; hard left = +3.01 dB left, silence right; loudness on target for any panning (≤ 0.06 dB); 5 panned captures +12 dB → −1.00 dBFS |
| Cabinet IR per slot (zero latency, WAV/AIFF/FLAC, any rate), IR EQ (10 bands), IR editor, IR in presets; slot redesign with six buttons | done, awaiting REAPER test | `ir_test`: exact convolution, zero latency, ~2 % CPU for a 1 s IR, click-free load/replace/bypass/remove; level match includes the IR (−17.84 vs −17.93 dB); presets 401/401 + IRs |
| Effects after the gate: 2 parallel delays (exact ms / SYNC, ping-pong), reverb (Room, Hall, Plate, Cathedral, Ambience), flanger; GLOBAL EQ / FX panel | done, awaiting REAPER test | `fx_test`: echoes exact to the sample, RT60 within 12 %, all changes click-free, all off bit-identical; worst case -1.00 dBFS; presets 429/429 |
| Standalone Windows app (input live by default) with PLAYER / REC: backing track (WAV/FLAC/MP3/OGG), guitar recording, pause, export WAV/FLAC 16/24/32f at 44.1/48/96 kHz, BOUNCE for layers | done, awaiting test on a real interface | `recorder_test`: recorded notes land exactly on the backing's clicks (simulated interface latency), all formats correct, never above -1 dBFS; app starts (virtual display) |

Latency: 104 samples (2.17 ms) at 48 kHz, 123 at 44.1 kHz (constant; includes 1 ms limiter
look-ahead and 1 ms alignment reserve). CPU: five A2 Full captures ≈ 40–48 % of one 2.8 GHz cloud
core at 64–128 samples; the full plugin with 5 mixed captures ran at 30 % of real time.

## Still mock-up / planned / open

- **Windows build + REAPER listening test** — next step, needs the owner (see below).
- Real footer logos (official artwork only).
- Mix-law and alignment validation with real amp captures (only NAM test models so far).
- Product decision pending: default window size on small screens.
- macOS (since 2026-10-19): universal app + VST3 + AU and a .pkg installer are built and tested by CI on
  Apple Silicon (same tests as Windows, Rosetta run, Apple auval). **Not yet tried by a person on a Mac**
  (interface, Logic / GarageBand); not signed / notarized by Apple. See docs/BUILD_MACOS.md.
- Windows code signing (2026-10-19): Certum certificate, signed on the owner's PC with
  installer/sign_release.ps1 (docs/RELEASE_SIGNING.md). v0.9.1 re-signed this way on 2026-10-19
  (first real run, all signature checks passed). SignPath Foundation stays a later option.
- ROOT (2026-10-20, EXPERIMENTAL, off by default): low-end module next to FRANKENSTEIN
  (docs/ROOT_MODULE.md). Objective tests pass; **no listening test with real guitars yet**. Removable
  (CMake option AMPSURD_ROOT_MODULE). Next: Frankenstein review (owner).
- DOUBLER (2026-10-22, EXPERIMENTAL, off by default): double tracking from one guitar, 1-3 takes
  (docs/DOUBLER.md). Own code, idea from a tester's script. Objective tests pass (doubler_test, ~1 % CPU);
  **no listening test yet**. Removable (CMake option AMPSURD_DOUBLER_MODULE).
- Later: About/Easter egg.

## Files changed in session 2

Renamed everything to AMPSURD. New: `core/{Engine,PathAligner,ParametricEq,CaptureAnalyzer}`,
`plugin/ui/{Theme,Components}`, `plugin/assets/`, `tools/{engine_test,mix_experiment}.cpp`,
`tests/ui_snapshot.cpp`, `docs/UI_SPEC.md`, `docs/screenshots/`, `LICENSE.md` (AGPLv3),
`PROJECT_STATUS.md`. Rewritten: `plugin/PluginProcessor.*`, `plugin/PluginEditor.*`,
`tests/plugin_host_test.cpp`, docs.

## Known issues

- Loading a capture takes ~0.3 s longer than before (it is measured before it is heard).
- After changing INPUT, captures are re-measured in the background (~1–2 s for five); level match
  and alignment then glide to the new values.
- PHASE rotation is accurate to ±2° from 20 Hz at 44.1/48 kHz; at 96 kHz accuracy drops below ~40 Hz.
- AudioDSPTools resampler under-reports latency by ~2–3 samples at 44.1/96 kHz; AUTO alignment
  absorbs it between captures, the DAW-reported latency is off by those samples.
- Default window 1200x800 does not fit 768-pixel-high laptop screens (it can be resized smaller).
- Windows build and tests pass in CI, but the UI (fonts, file dialogs, high-DPI scaling) has not been seen on a Windows screen yet.

## Build & test

- Windows: `docs/BUILD_WINDOWS.md` (or download the CI build once GitHub is set up).
- Tests (any platform): `tone_test <a.nam> [rate] [block] [interfaceDbu]` (AMPSURD vs NAM Core),
  `soak_test <a.nam> [minutes]` (CPU over time), `limiter_test`, `gate_tuner_test`, `frankenstein_test`, `ir_test`, `fx_test`, `recorder_test`, `engine_test <a.nam> <b.nam>`, `mix_experiment <2-5 .nam>`,
  `compat_test.py`, `plugin_host_test`, `ui_snapshot` — see `docs/DEVLOG.md`.

## Roadmap

See `docs/ROADMAP.md`: gate + tuner (done) → Create Frankenstein (done) → Global EQ (done) → per-amp pan (done) → cabinet IRs (done) → effects (done) → standalone + player/recorder (done) → release package.

## Next concrete step

1. Done: repository https://github.com/SymbiOrbis/ampsurd, Windows CI build green.
2. Owner: download the VST3 from GitHub Actions (BUILD_WINDOWS.md, top), then the REAPER checklist in `docs/BUILD_WINDOWS.md` Part D with real captures; send notes.
3. Owner: provide the three logo files; decide on EQ band types.
4. Claude: fix whatever the re-test finds; then shareable presets (ROADMAP 3g), release package (4).
