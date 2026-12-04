#pragma once

// VIDEO TRACK editing (owner 2026-12-04): cuts in a video take. Platform-independent (tested on Linux); the
// muxers (VideoMux_win / VideoMux_mac) ask it what happens to each picture frame, the sound is cut here.
//
// A CUT is a part of the video take, in camera video time (seconds; 0 = the take's first camera picture):
//   withSound = true:  the part is taken out of the saved video - picture AND sound; the video gets shorter.
//   withSound = false: only the picture is taken out - it is black there, the sound goes on (same length).
// Where cuts of both kinds overlap, the part with the sound wins (it is gone from the video anyway).

#include <cstdint>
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

// ---- OTHER PICTURES (phase 2 + 3, owner 2026-12-04) ----
// An ANGLE is another picture of the same take, with its own file:
//   camera2:  a second camera recorded at the same time as the first one (CAMERA 2 in the camera window)
//   refilm:   a part filmed again later while the take played (RE-FILM = video punch-in)
//   imported: a video from elsewhere (a phone), lined up by its sound
// A USE shows an angle instead of the take's own camera for a part of the video (camera video time). Where the angle
// has no picture (before its start / after its end) the take's own camera is shown.
struct Angle
{
    enum Kind { camera2 = 0, refilm = 1, imported = 2 };
    juce::File file;
    double start = 0.0; // camera video time of the angle's first picture (can be < 0: it started earlier)
    int kind = camera2;
    juce::String name;  // shown on the lane ("CAM 2", "RE-FILM 1", "PHONE")
    bool operator==(const Angle& o) const { return file == o.file && juce::exactlyEqual(start, o.start) && kind == o.kind && name == o.name; }
};
struct Use
{
    double from = 0.0, to = 0.0; // camera video time
    int angle = 0;               // index into the angles
    bool operator==(const Use& o) const { return juce::exactlyEqual(from, o.from) && juce::exactlyEqual(to, o.to) && angle == o.angle; }
};
// `u` replaces whatever it covers (u.angle < 0: the take's own camera there again = the uses are only cut back).
// Sorted, too short parts dropped, touching parts of the same angle joined.
std::vector<Use> addUse(std::vector<Use> uses, Use u);
// the angle shown at camera time t (-1 = the take's own camera)
int angleAt(const std::vector<Use>& uses, double t);
// the angle removed: its uses go, the later angles' indices move down
void removeAngle(std::vector<Angle>& angles, std::vector<Use>& uses, int index);

// Everything done to a take's picture, handed to the muxer as one
struct Edit
{
    std::vector<Cut> cuts;
    std::vector<Angle> angles;
    std::vector<Use> uses;
    bool empty() const { return cuts.empty() && uses.empty(); }
};

// ---- lining up a video by its sound (an imported phone video) ----
// ref = the take's sound (song time 0 = ref[0]), other = the video's sound, both mono at `rate`. Finds `offset`
// (seconds): other's time u is ref's time u + offset. confidence 0..1 (below ~0.25: not sure). The search uses the
// note onsets (5 ms steps, the whole length), then the samples around the best match (to ~1 ms).
struct SyncResult { bool found = false; double offset = 0.0; float confidence = 0.0f; };
SyncResult findSoundOffset(const std::vector<float>& ref, const std::vector<float>& other, double rate);

// a picture turned by `degrees` (90 / 180 / 270, clockwise; phones film turned) - an 8-bit plane with `channels`
// values per pixel (1 = Y, 2 = NV12 UV, 4 = BGRA); dst gets dw x dh (swapped for 90 / 270), pitch dw * channels
void rotatePlane(const uint8_t* src, int w, int h, int pitch, int channels, int degrees, std::vector<uint8_t>& dst, int& dw, int& dh);
} // namespace ampsurd::video
