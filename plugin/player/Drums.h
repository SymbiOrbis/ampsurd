#pragma once

// DRUMS (owner 2026-12-14: "a new UI with a midi drum roll where the user can build a basic drum rhythm"): a drum
// track in the player, above BACKING. Up to 8 PATTERNS (A-H) of 1-4 bars, each a step grid: 8 instruments x 16 steps
// a bar (4/4; 6/8 and 7/8: 16ths of the eighth-note click), every hit SOFT / NORMAL / ACCENT, SWING on 16ths or 8ths.
// The SONG is a list of bars: each bar plays a pattern (or nothing); consecutive bars of the same pattern play its
// bars one after another (a 2-bar pattern over 4 song bars = 1 2 1 2). Tempo and beats per bar = the metronome's.
// The sounds are made by AMPSURD itself (Kit: synthesised once per sample rate, no samples, no licences).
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
    bool isEmpty() const;   // no bar plays a pattern with hits
    int lastSoundingBar() const; // -1 = none
    // which bar of its pattern song bar `bar` plays (runs of the same pattern step through the pattern's bars)
    int patternBarAt(int bar) const;
    bool operator==(const Song& o) const { return patterns == o.patterns && bars == o.bars && juce::exactlyEqual(gainDb, o.gainDb); }
    bool operator!=(const Song& o) const { return !(*this == o); }
};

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

// FACTORY GROOVES: name + a 1-bar pattern (4/4; 6/8 BALLAD in 12 steps)
struct Groove { juce::String name; Pattern pattern; };
const std::vector<Groove>& factoryGrooves();

// the drum sounds, made once per sample rate (mono, normalised); immutable after make()
class Kit
{
public:
    static std::shared_ptr<const Kit> make(double sampleRate);
    const std::vector<float>& sound(int instrument) const { return sounds[(size_t) instrument]; }
    double getSampleRate() const { return rate; }
    // placement in the stereo picture (drummer's view, gentle): left / right gains
    static std::pair<float, float> panGains(int instrument);
private:
    double rate = 48000.0;
    std::array<std::vector<float>, kNumInstruments> sounds;
};

// plays a Song on a timeline: hits are started at their step's exact sample, voices ring out (a closed hi-hat chokes
// the open one; the same drum hit again fades the old hit out in 3 ms). Real-time safe (fixed voice pool).
class Sequencer
{
public:
    // adds the drums of timeline samples [s0, s0 + n) to L / R (before the player's limiter); a jump (s0 is not where
    // the last call ended) silences the voices first
    void render(const Song&, const Kit&, const Grid&, double* L, double* R, int n, juce::int64 s0) noexcept;
    void tailsOnly(const Kit&, double gain, double* L, double* R, int n) noexcept; // stopped: let the hits ring out
    void hit(const Kit&, int instrument, int velocity, int offset) noexcept;          // start one hit (also: audition)
    void reset() noexcept;
private:
    struct Voice { int instrument = -1; juce::int64 pos = 0; float gain = 0.0f; int startIn = 0; float fade = 1.0f; float fadeStep = 0.0f; int fadeFrom = 0; };
    std::array<Voice, 24> voices {};
    juce::int64 expected = -1;
    void play(const Kit&, double gain, double* L, double* R, int n) noexcept;
};
} // namespace ampsurd::drums
