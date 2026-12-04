#pragma once

// VIDEO TRACK editing (owner 2026-12-04): cuts in a video take. Platform-independent (tested on Linux); the
// muxers (VideoMux_win / VideoMux_mac) ask it what happens to each picture frame, the sound is cut here.
//
// A CUT is a part of the video take, in camera video time (seconds; 0 = the take's first camera picture):
//   withSound = true:  the part is taken out of the saved video - picture AND sound; the video gets shorter.
//   withSound = false: only the picture is taken out - it is black there, the sound goes on (same length).
// Where cuts of both kinds overlap, the part with the sound wins (it is gone from the video anyway).

#include <vector>

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

namespace ampsurd::video
{
struct Cut
{
    double from = 0.0, to = 0.0; // camera video time, from < to
    bool withSound = true;
    double length() const { return to - from; }
    bool operator==(const Cut& o) const { return juce::exactlyEqual(from, o.from) && juce::exactlyEqual(to, o.to) && withSound == o.withSound; }
};

constexpr double kMinCutSeconds = 0.05;
constexpr double kSoundFadeSeconds = 0.005; // the sound fades out / in at a cut (no click)

// sorted by `from`; cuts of the same kind that touch or overlap are joined; too short ones dropped; nothing below 0
std::vector<Cut> normalise(std::vector<Cut> cuts);

// what happens to a picture frame at camera time t
enum class Fate { keep, black, drop };
Fate fateAt(const std::vector<Cut>& cuts, double t);

// where camera time t lands in the saved video: t minus the parts cut WITH the sound before it
// (inside such a cut: where the cut is, i.e. the time of its start)
double outputTime(const std::vector<Cut>& cuts, double t);
// the parts cut with the sound (normalised, the video-only cuts within them left out)
std::vector<Cut> soundCuts(const std::vector<Cut>& cuts);

// the sound of the saved video: `audio` starts at camera time `lead` (seconds; + = after frame 0). The parts cut
// with the sound are taken out (a short fade at each join); `lead` becomes the new start in the saved video.
void cutAudio(const std::vector<Cut>& cuts, juce::AudioBuffer<float>& audio, double sampleRate, double& lead);

// the cut at camera time t (index into `cuts`, -1 = none)
int cutAt(const std::vector<Cut>& cuts, double t);
} // namespace ampsurd::video
