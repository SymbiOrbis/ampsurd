# MATCH TONE and MY GUITARS

Owner request (2026-12-25): find the closest sound to a recorded guitar tone using the captures on this computer, and let
players record their own guitar once so a match can be fitted to it. Implemented in 0.9.49 (Windows and macOS, the
plugin and the app). Window: **MATCH TONE** in the top bar.

## What it does

1. **REFERENCE**: the finished guitar sound you want (WAV, AIFF, FLAC, MP3, OGG). Use only the guitar: an isolated
   track or a stem. Reverb and delay make the match worse.
2. **DI**, one of three cases:
   - **DI OF THE SAME TAKE**: the dry guitar of exactly that recording, for example a collaborator's DI plus their
     final sound, or a multitrack that has a DI track. This is the most exact case. AMPSURD lines the two up by the
     note onsets (they may start at different times) and compares how the level follows the playing (gain and
     compression) as well as the sound.
   - **MY OWN PLAYING**: you play the same part yourself, from a file or with RECORD MY DI. Only the sound is
     compared, not the timing.
   - **NO DI: MY GUITAR**: only the reference. Your guitar profile (MY GUITARS) is played through the captures. This
     is the least exact case.
3. **MY GUITAR** (optional for the same take): the result is fitted to your guitar instead of the DI's guitar. The
   INPUT follows how loud your guitar reaches AMPSURD, and the IR EQ is fitted again.
4. **CAPTURES**: the folders to search (default Documents/AMPSURD, sub-folders included): .nam files, and AMPSURD
   amps (each GAIN capture of an amp is tried). **TRY AMPSURD IRS**: the AMPSURD IR set (speaker x mic x position)
   is tried too, for captures of an amp without a cabinet. "No IR" is always tried.
5. **FIND MATCH**: the closest captures, each with its INPUT, IR and a closeness in %. The graph shows the
   reference's spectrum against the chosen result's. **LISTEN: REFERENCE / RESULT** plays 12 s of each at the same
   loudness. Switching keeps the position, so the same notes are compared. AMPSURD's own sound is muted meanwhile.
   **APPLY** loads the chosen result into a slot as a tone: the capture (or AMPSURD amp at that GAIN), INPUT, the
   AMPSURD IR and the IR EQ, with the amp's EQ off and no pedals. It is one undo step. **SAVE AS TONE** writes it as
   a .ampsurdtone.

## How it works (core/ToneMatch)

- The DI is played through every capture exactly as AMPSURD plays it: the capture's loudness normalisation and the
  input calibration. It is played at several drive settings.
- **Comparing**: the long-term spectrum (1/3 octave, 63 Hz to 12.5 kHz) of the playing, with pauses left out. A
  cabinet IR only shapes the spectrum, so all AMPSURD IRs are tried on the spectrum without playing again. Whatever
  an EQ could still fix is fitted as IR EQ bands: 8 bells from 100 Hz to 10 kHz at up to 12 dB, plus the two cuts
  where the reference falls away steeply. What an EQ cannot fix is the main part of the score, and a large EQ
  correction counts a little too.
- **The same take**: the output level against the DI level per 20 ms block, in steady parts only, with the cabinet
  and the EQ applied per band. A cabinet changes this, because it removes harmonics that more drive adds.
- **Two passes**: every capture briefly (6 s, 3 drives, its Lite model if it has one), then the 6 best longer (16 s,
  7 drives from -12 to +12 dB, the best IR row in 5 mm steps).
- **INPUT in the result**: the drive found, minus the master INPUT. If the guitar reaches AMPSURD as loud as the DI,
  the amp gets the same level. With a guitar profile, the difference in level is added.

## Tested

- **match_test** (Windows and Mac CI; NAM Core's example models): the reference is A2 at +4 dB through an AMPSURD IR.
  The test finds A2, at +4 dB, with the same speaker x mic within 15 mm (93 % close). With an added EQ, IR and IR
  EQ together are within 0.6 dB of the cabinet plus EQ used. The DI is lined up with a reference that is 0.37 s
  late. It also checks other playing (A2 still on top), a DI of other playing for SAME TAKE (refused with a reason)
  and cancelling.
- **ui_snapshot** (Linux): the window finds the capture a reference was made with, and APPLY loads it with its INPUT
  and IR EQ. It also checks the input tap for recordings and the listening.
- **Not tried yet by a person** with real recordings, real guitars or a large capture library.

## Limits

- It finds the closest sound among your captures, not a copy. Effects (reverb, delay, modulation), the room and very
  different guitars or pickups are matched only as far as an EQ can.
- File IRs (your own .wav cabinets) are not tried, only the AMPSURD IRs.
- Pedals are not searched. The result has no pedals.
- A reference with the whole band mixed in will not match well. Use the guitar track only.
- Time: a few seconds per capture on the first pass. A few hundred captures take about a minute on a modern
  computer.

## MY GUITARS (guitar profiles)

A guided recording of about 1 1/2 minutes: open strings, soft chords, hard chords, palm mutes, single notes, then
free playing, 12 s each. Use one pickup setting and the volume you play with. A guitar with two pickups can be
recorded twice. It is kept as Documents/AMPSURD/Guitars/<name>.wav plus <name>.ampsurdguitar (the level as it
reached AMPSURD).
