#pragma once

// SAVE MP4 of the CLIPS timeline (owner 2026-12-10): every picture of the timeline (30 a second) is put together from
// the picture clips there (bottom to top, each with its fade: from black, or blended over the one below), the sound
// is the timeline's sound (Arrange's SoundReader). Platform-independent: the pictures come from VideoTools'
// FrameReader, the MP4 is written by VideoTools' Mp4Writer (Windows: Media Foundation, macOS: AVFoundation) - the
// tests give their own of both.

#include <atomic>
#include <functional>
#include <memory>

#include <juce_graphics/juce_graphics.h>

#include "Arrange.h"

namespace ampsurd::arrange
{
constexpr double kFps = 30.0;

// pictures of one video one after another (FrameReader, or the tests' own)
struct Pictures
{
    virtual ~Pictures() = default;
    virtual bool seek(double t) = 0;
    virtual juce::Image next(double& t) = 0;
    virtual int rotation() const = 0;
};
// where the saved video goes (Mp4Writer, or the tests' own)
struct VideoOut
{
    virtual ~VideoOut() = default;
    virtual bool picture(const juce::Image& frame, double t) = 0;          // ARGB, the size it was made with
    virtual bool sound(const juce::AudioBuffer<float>& stereo, int n) = 0; // kRate, one after another
    virtual juce::String finish(const std::function<void(float)>& progress) = 0;
    virtual juce::String error() const = 0;
};

struct RenderIO
{
    std::function<std::unique_ptr<Pictures>(const juce::File&)> openPictures;
    SoundReader::Opener openSound;
    // (width, height) -> the writer
    std::function<std::unique_ptr<VideoOut>(int, int)> openOut;
    // the picture size of a video as shown (turned upright); {0, 0} = unknown
    std::function<juce::Point<int>(const juce::File&)> pictureSize;
};

// the platform's own (VideoTools); out = the MP4 file
RenderIO platformIO(const juce::File& out);

// the saved video's picture size: the first picture clip's (upright, even, at most 1920 wide), 1280 x 720 without one
juce::Point<int> outputSize(const Arrangement&, const RenderIO&);

// an upright picture fitted (centred) into `area`, with `opacity` (also for the player's picture)
void drawPicture(juce::Graphics&, const juce::Image&, int rotation, juce::Rectangle<float> area, float opacity = 1.0f);

// makes the video; empty = ok, otherwise the error. cancel (may be null): stops early (the file is deleted)
juce::String render(const Arrangement&, RenderIO&, const std::function<void(float)>& progress, const std::atomic<bool>* cancel = nullptr);
} // namespace ampsurd::arrange
