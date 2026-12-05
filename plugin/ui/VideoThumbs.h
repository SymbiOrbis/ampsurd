#pragma once

// Pictures of the video take for the VIDEO lane (phase 3, owner 2026-12-04): small pictures of a video file at given
// times, made on a background thread (VideoTools' FrameGrabber), kept for later. get() returns a picture when it is
// ready (and asks for it when not); onNew is called (message thread) when new pictures arrive.

#include <deque>
#include <functional>
#include <map>
#include <memory>

#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>

#include "../player/VideoTools.h"

namespace ampsurd::ui
{
class VideoThumbs final : private juce::Thread, private juce::AsyncUpdater
{
public:
    VideoThumbs();
    ~VideoThumbs() override;
    std::function<void()> onNew;
    // the picture of `file` at `t` seconds (its own time); invalid = not ready yet (asked for)
    juce::Image get(const juce::File& file, double t);
    static constexpr int kW = 96, kH = 54;

private:
    void run() override;
    void handleAsyncUpdate() override { if (onNew) onNew(); }
    static juce::String key(const juce::File& f, double t) { return f.getFullPathName() + "|" + juce::String(juce::roundToInt(t * 100.0)); }
    juce::CriticalSection lock;
    std::map<juce::String, juce::Image> done;
    std::deque<std::pair<juce::File, double>> wanted;
    std::map<juce::String, bool> asked;
    std::map<juce::String, std::unique_ptr<ampsurd::video::FrameGrabber>> grabbers; // (background thread only)
};

// One large picture of a video at a time (the video editor's picture while it stands still, owner 2026-12-05): the
// newest wish wins, older ones that were not made yet are dropped. onReady (message thread) gets the picture, the
// file and the time it was asked for (invalid picture = none there).
class StillFrames final : private juce::Thread, private juce::AsyncUpdater
{
public:
    StillFrames();
    ~StillFrames() override;
    void request(const juce::File& file, double t, int maxW, int maxH);
    std::function<void(const juce::Image&, const juce::File&, double t)> onReady;

private:
    void run() override;
    void handleAsyncUpdate() override;
    juce::CriticalSection lock;
    bool pending = false;
    juce::File wantFile, doneFile;
    double wantT = 0.0, doneT = 0.0;
    int wantW = 0, wantH = 0;
    juce::Image doneImage;
    std::map<juce::String, std::unique_ptr<ampsurd::video::FrameGrabber>> grabbers; // (background thread only)
};
} // namespace ampsurd::ui
