#pragma once

// DRUMS (owner 2026-12-14: "a new UI with a midi drum roll where the user can build a basic drum rhythm"): a drum
// track in the player, above BACKING. Up to 8 PATTERNS (A-H) of 1-4 bars, each a step grid: 8 instruments x 16 steps
// a bar (4/4; 6/8 and 7/8: 16ths of the eighth-note click), every hit SOFT / NORMAL / ACCENT, SWING on 16ths or 8ths.
// The SONG is a list of bars: each bar plays a pattern (or nothing); consecutive bars of the same pattern play its
// bars one after another (a 2-bar pattern over 4 song bars = 1 2 1 2). Tempo and beats per bar = the metronome row,
// then the song's tempo / meter changes (TempoMap).
// The sounds (owner 2026-12-16): the "Big Rusty" drum samples (CC0 public domain, plugin/assets/drums, stereo, 48 kHz),
// resampled once per sample rate; if they cannot be read, AMPSURD's own synthesised kit (no licences) instead.
// Platform-independent (tested on Linux).

#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

namespace ampsurd::drums
{
enum Instrument { kick = 0, snare, hatClosed, hatOpen, tomHigh, tomLow, crash, ride, kNumInstruments };
juce::String instrumentName(int instrument); // "KICK" ...

constexpr int kMaxPatterns = 8;
constexpr int kMaxBars = 4;         // bars of one pattern
constexpr int kMaxStepsPerBar = 32; // 4/4 = 16 steps; 7/8 = 14; more beats are cut to 32 steps
constexpr int kMaxSongBars = 999;
constexpr float kLevelMinDb = -30.0f, kLevelMaxDb = 6.0f; // one drum's level knob

constexpr int kMaxTempoChanges = 256;

// a tempo / meter change of the song (owner 2026-12-15): from song bar `bar` (0 = the first bar) on, the click and the
// drums go at `bpm` clicks a minute with `beats` clicks a bar (1 = EVEN: 4 clicks a bar, all alike; compound = 6/8,
// clicks on the eighths). Before the first change: the metronome row of the player. A change at bar 0 replaces the
// metronome row for the song (only a MIDI import writes one, for a meter / tempo the row cannot show).
struct TempoChange
{
    int bar = 1;
    double bpm = 120.0;
    int beats = 4;
    bool compound = false;
    int unit = 4;   // the click's note value, only for showing the meter (7/8 = 7 clicks of unit 8)
    bool operator==(const TempoChange& o) const
    {
        return bar == o.bar && juce::exactlyEqual(bpm, o.bpm) && beats == o.beats && compound == o.compound && unit == o.unit;
    }
};
juce::String meterText(int beats, bool compound, int unit); // "4/4", "6/8", "EVEN" ...
// sorted by bar, one per bar, bars 0..kMaxSongBars, values in range, at most kMaxTempoChanges
std::vector<TempoChange> normalisedTempo(std::vector<TempoChange>);

enum Velocity : juce::uint8 { off = 0, soft = 1, normal = 2, accent = 3 };
float velocityGain(int v);

struct Pattern
{
    int bars = 1;
    float swing = 0.0f;   // 0 = straight, 1 = triplet feel (the off-beat at 2/3)
    bool swing8 = false;  // swing the 8th off-beats (shuffle) instead of the 16ths
    std::array<std::array<juce::uint8, kMaxBars * kMaxStepsPerBar>, kNumInstruments> hits {};
    bool isEmpty() const;
    bool operator==(const Pattern& o) const { return bars == o.bars && juce::exactlyEqual(swing, o.swing) && swing8 == o.swing8 && hits == o.hits; }
};

struct Song
{
    std::array<Pattern, kMaxPatterns> patterns;
    std::vector<int> bars;  // song bar -> pattern (0..7), -1 = silent
    float gainDb = -8.0f;   // drums VOL (room for the guitar)
    std::array<float, kNumInstruments> levelDb {}; // each drum's level (owner 2026-12-16), 0 dB = as sampled
    float levelGain(int instrument) const;          // that level as a gain
    std::vector<TempoChange> tempo; // the song's tempo / meter changes (also for the click without drums)
    bool isEmpty() const;   // no bar plays a pattern with hits
    int lastSoundingBar() const; // -1 = none
    // which bar of its pattern song bar `bar` plays (runs of the same pattern step through the pattern's bars)
    int patternBarAt(int bar) const;
    bool operator==(const Song& o) const { return patterns == o.patterns && bars == o.bars && juce::exactlyEqual(gainDb, o.gainDb) && levelDb == o.levelDb && tempo == o.tempo; }
    bool operator!=(const Song& o) const { return !(*this == o); }
};

// MIDI IMPORT: the tempo and time-signature changes of a MIDI file (a click track, or a whole song from a DAW) as
// tempo changes, bar 0 included (the notes are ignored). Bar = the time signature's length; the click = its
// denominator (6/8: compound). Tempo events inside a bar are moved to the nearest bar start. report: what was found.
std::vector<TempoChange> tempoFromMidi(const juce::MidiFile&, juce::String& report);

juce::ValueTree toTree(const Song&);
Song fromTree(const juce::ValueTree&);

// the musical grid: from the metronome's tempo and beats per bar
struct Grid
{
    double sampleRate = 48000.0, bpm = 120.0;
    int beats = 4;          // the metronome's beats per bar (1 = EVEN: a drum bar is then 4 beats)
    bool compound = false;  // 6/8
    bool eighths() const { return compound || beats == 7; } // the click is on the eighths: 2 steps a click
    int stepsPerClick() const { return eighths() ? 2 : 4; }
    int clicksPerBar() const { return beats <= 1 ? 4 : beats; }
    int stepsPerBar() const { return juce::jmin(kMaxStepsPerBar, clicksPerBar() * stepsPerClick()); }
    double samplesPerStep() const { return sampleRate * 60.0 / juce::jlimit(20.0, 400.0, bpm) / stepsPerClick(); }
    double samplesPerBar() const { return samplesPerStep() * stepsPerBar(); }
};

// THE TEMPO MAP: where every bar of the song starts and which grid it has (the metronome row + the song's changes).
// Segment = a run of bars with one tempo / meter. Samples are timeline samples (0 = the song's start); before 0 and
// after the last change the first / last segment goes on. build() does not allocate (audio thread).
class TempoMap
{
public:
    struct Segment
    {
        int bar = 0;                // its first bar
        double start = 0.0;         // the sample where that bar starts
        juce::int64 firstClick = 0; // clicks before it (the click count of the whole song)
        Grid grid;
        double samplesPerClick() const { return grid.samplesPerStep() * grid.stepsPerClick(); }
        int clicksPerBar() const { return grid.clicksPerBar(); }
        double samplesPerBar() const { return samplesPerClick() * clicksPerBar(); }
    };
    TempoMap() = default;
    TempoMap(const Grid& base, const std::vector<TempoChange>& changes) noexcept { build(base, changes); }
    void build(const Grid& base, const std::vector<TempoChange>& changes) noexcept;
    // one tempo for ever, its click 0 / bar 0 at `anchor` (the count-in, the free-running click)
    static TempoMap single(const Grid& g, double anchor) noexcept;

    int numSegments() const { return count; }
    const Segment& segment(int i) const { return segs[(size_t) juce::jlimit(0, count - 1, i)]; }
    int segmentAtSample(double s) const noexcept;
    int segmentAtBar(int bar) const noexcept;
    double barStart(int bar) const noexcept;        // sample (bar may be < 0 or past the end)
    double barAt(double sample) const noexcept;     // fractional bar
    const Grid& gridAtBar(int bar) const noexcept { return segment(segmentAtBar(bar)).grid; }
    bool hasChanges() const { return count > 1; }
private:
    std::array<Segment, kMaxTempoChanges + 1> segs {};
    int count = 1;
};

// ONE BAR LONGER / SHORTER (owner 2026-12-15: drag a song box's right edge): song bar `bar` gets `beats` clicks, the
// bars after it keep what they had (a change at bar + 1 brings it back). Changes that change nothing are dropped.
// base = the metronome row. Returns normalised changes.
std::vector<TempoChange> withBarBeats(const Grid& base, std::vector<TempoChange> changes, int bar, int beats);
int barBeatsRange(const Grid& barGrid, int& minBeats); // max clicks a bar can have in that grid (steps <= 32); min too

// FACTORY GROOVES: name + a 1-bar pattern (4/4; 6/8 BALLAD in 12 steps)
struct Groove { juce::String name; Pattern pattern; };
const std::vector<Groove>& factoryGrooves();

// the drum sounds, made once per sample rate (stereo); immutable after make()
class Kit
{
public:
    // the CC0 samples at this rate; the synthesised kit when they cannot be read (or synthesised = true)
    static std::shared_ptr<const Kit> make(double sampleRate, bool synthesised = false);
    const std::vector<float>& sound(int instrument) const { return sounds[(size_t) instrument]; }   // left
    const std::vector<float>& soundR(int instrument) const { return soundsR[(size_t) instrument]; } // right (same length)
    double getSampleRate() const { return rate; }
    bool isSampled() const { return sampled; }
    // placement in the stereo picture (drummer's view, gentle): left / right gains
    static std::pair<float, float> panGains(int instrument);
private:
    double rate = 48000.0;
    bool sampled = false;
    std::array<std::vector<float>, kNumInstruments> sounds, soundsR;
    static std::shared_ptr<Kit> makeSynth(double sampleRate);
    static std::shared_ptr<Kit> makeSampled(double sampleRate);
};

// plays a Song on a timeline: hits are started at their step's exact sample, voices ring out (a closed hi-hat chokes
// the open one; the same drum hit again fades the old hit out in 3 ms). Real-time safe (fixed voice pool).
class Sequencer
{
public:
    // adds the drums of timeline samples [s0, s0 + n) to L / R (before the player's limiter); a jump (s0 is not where
    // the last call ended) silences the voices first
    void render(const Song&, const Kit&, const TempoMap&, double* L, double* R, int n, juce::int64 s0) noexcept;
    void tailsOnly(const Kit&, double gain, double* L, double* R, int n) noexcept; // stopped: let the hits ring out
    void hit(const Kit&, int instrument, int velocity, int offset, float level = 1.0f) noexcept; // start one hit (also: audition); level = that drum's knob
    void reset() noexcept;
private:
    struct Voice { int instrument = -1; juce::int64 pos = 0; float gain = 0.0f; int startIn = 0; float fade = 1.0f; float fadeStep = 0.0f; int fadeFrom = 0; };
    std::array<Voice, 24> voices {};
    juce::int64 expected = -1;
    void play(const Kit&, double gain, double* L, double* R, int n) noexcept;
};
} // namespace ampsurd::drums
