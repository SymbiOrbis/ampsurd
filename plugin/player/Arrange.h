#pragma once

// CLIPS (owner 2026-12-10: "editing options like in Clipchamp"): videos laid out on a timeline as clips, in two lanes -
// PICTURE and SOUND. A video added to the timeline gives one picture clip and one sound clip, LINKED: they move,
// split, trim and go away together. UNLINK lets the sound (or the picture) move on its own.
//   S (SPLIT):  the clips under the playhead are cut in two there (the selected one and its partner, or all).
//   Move:       a clip (with its partner) is dragged along the timeline; nothing goes before 0.
//   Trim:       a clip's start / end is dragged (within its video).
//   FADE IN / FADE OUT: in 0.5 s steps. A picture fades from / to black; a picture that fades in over another one
//               blends into it (a cross-fade). The sound fades from / to silence (two sounds that overlap are mixed).
// Where picture clips overlap, the later one in the list is on top (a clip that is moved comes on top).
// Gaps are black and silent. Platform-independent (tested on Linux); the saved MP4 is made by ArrangeRender.

#include <functional>
#include <memory>
#include <vector>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

namespace ampsurd::arrange
{
constexpr double kFadeStep = 0.5;  // FADE IN / OUT change by this
constexpr double kMinClip = 0.1;   // shorter clips are not made (a split right at an edge does nothing)
constexpr double kRate = 48000.0;  // the sound of the timeline

enum Lane { picture = 0, sound = 1 };

struct Source
{
    juce::File file;
    double duration = 0.0;
    bool hasPicture = true, hasSound = true;
    bool operator==(const Source& o) const { return file == o.file && juce::exactlyEqual(duration, o.duration) && hasPicture == o.hasPicture && hasSound == o.hasSound; }
};

struct Clip
{
    int lane = picture;
    int source = 0;
    double in = 0.0, out = 0.0; // the part of the video (its own time, seconds)
    double at = 0.0;            // where `in` is on the timeline
    int link = -1;              // clips with the same link (>= 0) belong together
    double fadeIn = 0.0, fadeOut = 0.0;
    double length() const { return out - in; }
    double end() const { return at + length(); }
    bool covers(double t) const { return t >= at && t < end(); }
    double sourceTime(double t) const { return in + (t - at); }
    bool operator==(const Clip& o) const
    {
        return lane == o.lane && source == o.source && juce::exactlyEqual(in, o.in) && juce::exactlyEqual(out, o.out) && juce::exactlyEqual(at, o.at)
               && link == o.link && juce::exactlyEqual(fadeIn, o.fadeIn) && juce::exactlyEqual(fadeOut, o.fadeOut);
    }
};

struct Arrangement
{
    std::vector<Source> sources;
    std::vector<Clip> clips;
    bool empty() const { return clips.empty(); }
    double length() const;
    bool operator==(const Arrangement& o) const { return sources == o.sources && clips == o.clips; }
    bool operator!=(const Arrangement& o) const { return !(*this == o); }
};

// a video put on the timeline at `at`: a picture clip and a sound clip (linked; only what the video has).
// Returns the index of its first clip.
int addVideo(Arrangement&, const Source&, double at);
// clip i and the clips linked to it
std::vector<int> group(const Arrangement&, int i);
// S: the clips under t are cut in two there - `only` (with its partners), or all of them (only = -1). The right parts
// keep the fade out, the left parts the fade in; split partners stay linked to each other. Returns how many were cut.
int split(Arrangement&, double t, int only = -1);
// the clip (with its partners when withGroup) comes on top; returns its new index
int bringToTop(Arrangement&, int i, bool withGroup = true);
// moved by delta seconds (nothing before 0); returns how far it moved
double move(Arrangement&, int i, double delta, bool withGroup = true);
// its start / end to timeline time t (within its video, at least kMinClip long); partners the same way
void trimStart(Arrangement&, int i, double t, bool withGroup = true);
void trimEnd(Arrangement&, int i, double t, bool withGroup = true);
void remove(Arrangement&, int i, bool withGroup = true);
void unlink(Arrangement&, int i);
// links clip i with the clip in the other lane that overlaps it most; false = none there
bool linkWithOther(Arrangement&, int i);
bool isLinked(const Arrangement&, int i);
// FADE IN / OUT: rounded to 0.5 s, at most the clip's length; partners the same
void setFade(Arrangement&, int i, bool fadeIn, double seconds, bool withGroup = true);
// 0..1 at timeline time t (the fades)
double level(const Clip&, double t);
// the picture clips at t, bottom to top
std::vector<int> picturesAt(const Arrangement&, double t);
// the top picture clip (-1 = black)
int topPictureAt(const Arrangement&, double t);
// [from, to) pieces of the timeline, each with its top picture clip (-1 = black) - for the player
struct Piece { double from = 0.0, to = 0.0; int clip = -1; };
std::vector<Piece> pictureTimeline(const Arrangement&);
// t moved to a clip edge / 0 / the playhead when one is closer than `tolerance` (the clips of `ignore`'s group are
// left out: the ones being dragged)
double snap(const Arrangement&, double t, double tolerance, int ignore, double playhead);
// the edges of clip i's group that are nearest to snapping when the group moves by delta: the snapped delta
double snapMove(const Arrangement&, int i, double delta, double tolerance, double playhead, bool withGroup = true);

// for projects (PlayerRecorder): missing files are named in `missing` and their clips left out
juce::ValueTree toTree(const Arrangement&);
Arrangement fromTree(const juce::ValueTree&, juce::StringArray* missing = nullptr);

// THE TIMELINE'S SOUND (kRate, stereo): the sound clips mixed, with their fades. One reader per clip (opened when
// first needed with `open`), so each reads straight on. For the player (read-ahead thread) and the saved MP4.
class SoundReader final : public juce::AudioFormatReader
{
public:
    using Opener = std::function<std::unique_ptr<juce::AudioFormatReader>(const juce::File&)>;
    SoundReader(Arrangement, Opener);
    bool readSamples(int* const* dest, int numDest, int destOffset, juce::int64 start, int num) override;

private:
    Arrangement arr;
    Opener open;
    std::vector<std::unique_ptr<juce::AudioFormatReader>> readers; // per clip
    std::vector<bool> tried;
    juce::AudioBuffer<float> tmp;
};
} // namespace ampsurd::arrange
