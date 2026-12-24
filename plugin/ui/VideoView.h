#pragma once

// AMPSURD's own video player picture (owner 2026-12-09). The system's video player (juce::VideoComponent: DirectShow's
// video window on Windows) made a screen on a docking station go dark until it was unplugged, and it played one file:
// after a camera switch the take stopped after the first camera's seconds. This shows pictures decoded on a
// background thread (VideoTools' FrameReader) at the time a clock gives - the song's position for a take (its sound
// is AMPSURD's), the saved video's sound position for a saved video. It is an ordinary component (no window of its
// own): it draws like the rest of AMPSURD.
//
// SEGMENTS say which file is shown when: video time [from, to) shows `file` at its own time (v - start); a segment
// without a file is black (a picture-only cut). A camera switch, another picture (USE) and a cut are segments.

#include <atomic>
#include <map>
#include <memory>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "../player/VideoTools.h"

namespace ampsurd::ui
{
class VideoView final : public juce::Component, private juce::Thread, private juce::Timer
{
public:
    struct Segment
    {
        double from = 0.0, to = 0.0;
        juce::File file;    // none = black there
        double start = 0.0; // video time of the file's first picture
        double rate = 1.0;  // video time per second of the file's own time (Overlay::clockRate; saved videos: 1)
        // CLIPS: the clip's own place and fades - the picture is darker where it fades (from / to black)
        double clipFrom = -1.0e18, clipTo = 1.0e18, fadeIn = 0.0, fadeOut = 0.0;
        float levelAt(double v) const
        {
            double l = 1.0;
            if (fadeIn > 0.0) l = juce::jmin(l, (v - clipFrom) / fadeIn);
            if (fadeOut > 0.0) l = juce::jmin(l, (clipTo - v) / fadeOut);
            return (float) juce::jlimit(0.0, 1.0, l);
        }
    };
    VideoView();
    ~VideoView() override;

    void setSegments(std::vector<Segment> segments); // message thread
    std::function<double()> clock;                   // the video time to show now (message thread, ~60 times a second)
    void setPlaying(bool on);                        // while playing the time runs on between the clock's readings
    void paint(juce::Graphics&) override;
    // the segment at v (or nullptr) - pure, for tests
    static const Segment* segmentAt(const std::vector<Segment>& list, double v);

private:
    void run() override;
    void timerCallback() override;
    double targetNow() const;

    juce::CriticalSection lock;
    std::vector<Segment> segs;
    int segsVersion = 0;
    juce::Image shown;          // lock
    int shownRotation = 0;      // lock
    std::atomic<bool> fresh { false }, playing { false };
    std::atomic<double> target { 0.0 }, targetStampMs { 0.0 };
    // (decoding thread only)
    std::map<juce::String, std::unique_ptr<ampsurd::video::FrameReader>> readers;
};
} // namespace ampsurd::ui
