# DRUMS: the drum samples

The eight one-shots of AMPSURD's DRUMS track (owner 2026-12-16):

| File | Drum in AMPSURD | Original file |
|---|---|---|
| drum_kick.flac | KICK | Big Rusty - Kick_medium.wav |
| drum_snare_edge.flac | SNARE | Big Rusty - Snare Edge_medium.wav |
| drum_closed_hat.flac | HI-HAT (closed) | Big Rusty - Closed Hat_medium.wav |
| drum_open_hat.flac | OPEN HAT | Big Rusty - Open Hat_medium.wav |
| drum_tom_15.flac | TOM HIGH | Big Rusty - Tom 15_medium.wav |
| drum_floor_tom_22.flac | TOM LOW | Big Rusty - Floor Tom 22_medium.wav |
| drum_crash.flac | CRASH | Big Rusty - Crash_medium.wav |
| drum_ride_bell.flac | RIDE | Big Rusty - Ride Bell_medium.wav |

Licence: **CC0 1.0 (public domain dedication)**, as stated by the owner, who provided the files
(https://creativecommons.org/publicdomain/zero/1.0/). No attribution is required; this note keeps the origin.

The FLAC files are a lossless copy of the original WAVs (48 kHz, 24-bit, stereo; checked bit-identical), without
metadata. AMPSURD embeds them (BinaryData), resamples them once to the session's rate (plugin/player/Drums.cpp) and
plays them at one gain for the whole kit (the kick's peak at 0.95). If they cannot be read, AMPSURD falls back to its
own synthesised kit.
