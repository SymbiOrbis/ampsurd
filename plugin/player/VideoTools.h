#pragma once

// VIDEO editing tools (phases 2 + 3, owner 2026-12-04): reading a video file's sound (lining up a phone video by its
// sound) and single pictures (the thumbnails on the VIDEO lane), plus what a file is (length, size, turn).
//   Windows: Media Foundation (VideoTools_win.cpp).   macOS: AVFoundation (VideoTools_mac.mm).
//   Other platforms (Linux test builds): nothing (VideoTools_none.cpp) - isSupported() is false.
// All calls block; they are meant for a background thread.

#include <memory>
#include <vector>

#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>

namespace ampsurd::video
{
bool toolsSupported();

struct Info
{
    bool ok = false;
    double duration = 0.0; // seconds
    int width = 0, height = 0; // as stored (before the turn)
    int rotation = 0;          // clockwise degrees to show it upright (phones: 90)
    bool hasSound = false;
    juce::String error;
};
Info probe(const juce::File& f);

// the file's sound as mono at `rate` (at most maxSeconds of it). Empty = ok, otherwise the error.
juce::String readSound(const juce::File& f, double rate, std::vector<float>& mono, double maxSeconds = 1800.0);

// single pictures of one file (keeps the file open between calls)
class FrameGrabber
{
public:
    explicit FrameGrabber(const juce::File& f);
    ~FrameGrabber();
    // the picture at t (seconds from the file's first picture), upright, at most maxW x maxH; invalid when none
    juce::Image grab(double t, int maxW, int maxH);
    const juce::File& getFile() const { return file; }

    struct Impl;

private:
    juce::File file;
    std::unique_ptr<Impl> impl;
};
} // namespace ampsurd::video
