#pragma once

// SCREEN BOX for VIDEO takes (owner 2026-11-12): a recording of a computer screen shown as a box over the camera
// picture. The camera picture stays large; the box can be shown, hidden, moved and resized at any time, also while
// recording. The camera and the screen are recorded into their own files; they are combined when the MP4 is saved.
//
// This file is the platform-independent part (tested on Linux): when the box is shown and where (keys over time),
// where it lands in the camera picture, scaling and drawing it into a frame (NV12 on Windows, BGRA on macOS).

#include <cstdint>
#include <vector>

#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>

namespace ampsurd::screen
{
// The box at one moment. Times: seconds of the camera video (0 = its first frame). The rectangle is relative to the
// camera window's preview area (0..1), which shows the camera picture fitted and centred (letterbox).
struct BoxKey
{
    double t = 0.0;
    bool visible = false;   // the box is shown
    juce::Rectangle<float> rect { 0.62f, 0.62f, 0.34f, 0.34f };
    bool swapped = false;   // SWAP (owner 2026-11-12): the screen large, the camera in the box (box hidden: the screen alone)
    double aspect = 0.0;    // the preview area's shape when this state was taken (0 = the overlay's previewAspect):
                            // rect is in that area's units, so a window resized during / after the take does not bend the box
    bool operator==(const BoxKey& o) const { return juce::exactlyEqual(t, o.t) && visible == o.visible && swapped == o.swapped && rect == o.rect && juce::exactlyEqual(aspect, o.aspect); }
};

// A camera file that takes over during the take (the camera switched while recording, owner 2026-12-02)
struct CameraPart
{
    juce::File file;
    double start = 0.0; // camera video time (of the take's first camera file) of this file's first picture
    bool operator==(const CameraPart& o) const { return file == o.file && juce::exactlyEqual(start, o.start); }
};

// A take's screen recording and its box over time (and the cameras that took over during the take).
struct Overlay
{
    juce::File file;                 // the screen recording (H.264, video only)
    double offsetSeconds = 0.0;      // camera time of the screen file's first frame
    double previewAspect = 16.0 / 9.0; // width / height of the preview area the box rectangles refer to
    std::vector<BoxKey> keys;        // sorted by time
    std::vector<CameraPart> cameraParts; // the cameras after the first one, in order (empty = one camera)
    // seconds of camera video time (= the sound's clock) per second of the computer's clock, which the camera and
    // screen files are timed by (owner 2026-12-24: picture and sound drifting apart in long takes): a picture at file
    // time f belongs at camera video time f * clockRate. 1 = as recorded (short takes, older projects)
    double clockRate = 1.0;
    bool isUsed() const;             // a file, and the box shown or SWAP on at some moment
    bool anySwapped() const;         // SWAP on at some moment (the saved video is then made bigger)
    bool operator==(const Overlay& o) const
    {
        return file == o.file && juce::exactlyEqual(offsetSeconds, o.offsetSeconds) && juce::exactlyEqual(previewAspect, o.previewAspect) && keys == o.keys
               && cameraParts == o.cameraParts && juce::exactlyEqual(clockRate, o.clockRate);
    }
};

// which camera file plays at camera time t: 0 = the take's first file, n = cameraParts[n - 1]
size_t partAt(const std::vector<CameraPart>& parts, double t);

// the box at camera time t: the last key at or before t (before the first key: hidden)
BoxKey boxAt(const std::vector<BoxKey>& keys, double t);

// the box in camera picture pixels (camW x camH): the preview rectangle mapped onto the picture (fitted and centred in
// the preview), kept inside the picture, even position and size (NV12). Empty when it is too small.
juce::Rectangle<int> boxInPicture(juce::Rectangle<float> previewRect, double previewAspect, int camW, int camH);

// the screen picture inside the box, keeping its proportions (centred, the rest of the box filled black)
juce::Rectangle<int> fitInBox(juce::Rectangle<int> box, int srcW, int srcH);
// the same without the box's frame: a picture fitted into an area (even position and size)
juce::Rectangle<int> fitInArea(juce::Rectangle<int> area, int srcW, int srcH);

// area-average scaling of an interleaved 8-bit plane (channels per pixel: 1 = Y, 2 = UV, 4 = BGRA)
void scalePlane(const uint8_t* src, int srcW, int srcH, int srcPitch, uint8_t* dst, int dstW, int dstH, int dstPitch, int channels);

// BGRA (8-bit, top row first) -> NV12 (BT.601 limited range, as webcams and the H.264 encoder expect). Even sizes.
void bgraToNv12(const uint8_t* bgra, int w, int h, int pitch, uint8_t* y, int yPitch, uint8_t* uv, int uvPitch);

// Draws the screen picture as the box into a camera frame: a thin light frame, the picture fitted inside.
void drawBoxNv12(uint8_t* dstY, int dstYPitch, uint8_t* dstUV, int dstUVPitch, int dstW, int dstH,
                 const uint8_t* srcY, int srcYPitch, const uint8_t* srcUV, int srcUVPitch, int srcW, int srcH, juce::Rectangle<int> box);
void drawBoxBgra(uint8_t* dst, int dstW, int dstH, int dstPitch, const uint8_t* src, int srcW, int srcH, int srcPitch, juce::Rectangle<int> box);

// The saved video's picture size (owner 2026-11-12: with SWAP the large screen looked like the small box blown up):
// with SWAP somewhere in the take the camera's proportions at up to 1080 pixels high (the screen's own height), so
// the screen keeps its detail; otherwise the camera's own size.
juce::Point<int> outputSize(int camW, int camH, const Overlay* overlay, int screenH);
// smooth (bilinear) scaling of an 8-bit plane with 1, 2 (NV12 UV) or 4 (BGRA) values per pixel
void scaleBilinear(const uint8_t* src, int srcW, int srcH, int srcPitch, uint8_t* dst, int dstW, int dstH, int dstPitch, int channels);

// SWAP: the whole frame black, the screen picture fitted into it (centred)
void drawFullNv12(uint8_t* dstY, int dstYPitch, uint8_t* dstUV, int dstUVPitch, int dstW, int dstH,
                  const uint8_t* srcY, int srcYPitch, const uint8_t* srcUV, int srcUVPitch, int srcW, int srcH);
void drawFullBgra(uint8_t* dst, int dstW, int dstH, int dstPitch, const uint8_t* src, int srcW, int srcH, int srcPitch);

// One frame of the saved video. `frame` holds the camera picture (NV12: Y plane then UV plane, pitch w; BGRA: pitch w * 4)
// and gets the result; `screen` is the screen picture at this moment (nullptr = none yet). `scratch`: reused memory.
// Not swapped: the screen in the box (if shown). Swapped: the screen large, the camera in the box (if shown).
// Returns false when the frame stays the camera picture as it was.
bool composeNv12(const BoxKey& key, double previewAspect, uint8_t* frame, int w, int h,
                 const uint8_t* screenNv12, int screenW, int screenH, std::vector<uint8_t>& scratch);
bool composeBgra(const BoxKey& key, double previewAspect, uint8_t* frame, int w, int h, int pitch,
                 const uint8_t* screenBgra, int screenW, int screenH, int screenPitch, std::vector<uint8_t>& scratch);

// the mouse pointer drawn into a BGRA frame at (x, y) (a white arrow with a dark outline; Windows' capture has none)
void drawPointer(uint8_t* bgra, int w, int h, int pitch, int x, int y, float scale);

// the screen's size for recording: at most 1920 x 1080 (sharp also large with SWAP), even
// light (owner 2026-11-13: pops in video takes with several amps): the slow GDI way records at most 1280 x 720 and
// kLightFramesPerSecond pictures a second - it copies every picture with the processor, which the amps need
juce::Point<int> recordSize(int screenW, int screenH, bool light = false);
// where the screen picture sits in that frame (owner 2026-12-19: squashed videos): scaled by the same amount in both
// directions, centred; the frame is the picture rounded UP to multiples of 16 (thin black edges, never squashed) -
// a 1920 x 1080 screen is recorded 1:1 in 1920 x 1088
juce::Rectangle<int> recordContent(int screenW, int screenH, bool light = false);
constexpr int kFramesPerSecond = 15;
constexpr int kLightFramesPerSecond = 10;
} // namespace ampsurd::screen
