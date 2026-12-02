# ENHANCE

Owner's request (2026-12-02): a quick help for a dull tone, for players who do not want to work with EQs and IRs. One
button switches everything on; each part can be switched off on its own. Button in the master row next to
FRANKENSTEIN / ROOT / DOUBLER; the panel opens in the centre area. Own code: core/Enhancer, plugin/ui/EnhancePanel.

## The three parts

| Part | What it does | How |
|---|---|---|
| SPARKLE | new high harmonics + a little air | the band above 2 kHz (24 dB/oct) divided by its own level, through tanh(1.6 u) / 1.6 - u + 0.35 u^2 (only the curve's distortion, no copy of the band), multiplied back by the level, high-passed at 3 kHz (24 dB/oct) and added; plus a high shelf at 4.5 kHz (up to +3 dB). The harmonics are the same share of the sound at any playing strength. |
| PICK | a clearer pick attack | fast (1 ms / 20 ms) vs. slow (50 ms / 300 ms) power of the sound above 1 kHz; from 1.5 dB above, the presence band (band-pass 2.5 kHz, Q 0.8) is raised, fully (up to +9 dB) at 6 dB; rises in 0.5 ms, falls in 40 ms. Steady sound: nothing. |
| MUD | less boom | the share of the band around 300 Hz (band-pass Q 1) in the sound above 80 Hz, 60 ms. A steady cut (up to 4 dB) when the tone's usual share (3 s average while playing) is above -7 dB; a further cut (up to 6 dB) while the share is more than 1 dB above the tone's usual share (chords on the low strings). |

A part's strength = its slider x AMOUNT (both 70 % by default = about half of the maximum). All gains are the same on
L and R. After the noise gate, before DOUBLER / delays / reverb; TWO PLAYERS: player 2 has its own (same settings).
No latency. Off: bit-identical and nothing runs (20 ms fades for ON, every part and every slider).

Parameters: enhOn (off), enhAmount, enhSparkleOn / enhSparkle, enhPickOn / enhPick, enhMudOn / enhMud (on, 70 %). In
presets like every parameter; older presets load with ENHANCE off.

## Measured (tools/enhance_test, CI on Windows + macOS)

- dull test tone: 5 - 12 kHz +10.7 dB, overall level +0.0 dB, 300 Hz - 1.5 kHz unchanged; the same lift 20 dB quieter;
- plucked notes: presence +4.1 dB in a note's first 20 ms, +0.0 dB later; a steady sound +0.0 dB;
- low-mids building up: -2.1 dB; the sound before: -0.4 dB; a steady bright sound: -0.2 dB;
- no clicks when anything is switched while a note rings; stable with random settings; ~1 % of a core (stereo).

The three NAM Core example captures through a dark AMPSURD IR (SWAMP 121 at 100 mm), synthetic guitar chords and
single notes, everything at the defaults: 4 kHz octave +1.2 .. +2.5 dB, 8 kHz +4.7 .. +9.1 dB, 2 kHz +0.5 .. +1.7 dB,
250 Hz -0.3 .. -1.2 dB, overall level -0.3 .. +1.1 dB.

Not yet: a listening test with real guitars and captures.
