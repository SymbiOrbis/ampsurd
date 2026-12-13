#pragma once

// Camera for VIDEO takes in the standalone player. Records the picture only; the sound of the saved video is
// AMPSURD's own mix (VideoMux).
//   Windows (VideoCapture_win.cpp): Media Foundation - the camera is opened by its device path (stable id), its
//     advertised formats are read and one is chosen automatically (NV12 / YUY2 / MJPEG ... converted for the
//     preview), the first live picture is waited for, the take is written as WMV. Cameras that only exist for
//     DirectShow (virtual cameras such as OBS Virtual Camera) and cameras Media Foundation cannot start go through
//     JUCE's DirectShow camera instead, with the size range widened until one of the camera's sizes fits.
//     Order (owner 2026-12-07, every new camera had its own problem): the SIZE the user chose, then the camera's own
//     current setting (what most apps use - virtual / phone cameras often work only there), then AMPSURD's ranking.
//     A size that sends only one flat colour (no video in it) is skipped (PictureCheck.h).
//   macOS (VideoCapture.cpp): AVFoundation via JUCE (the system chooses the format; SIZE: AUTO or SMALLER); the first
//     pictures are checked and a flat one is reported.
// The public calls are message-thread only. onError / onInfo may be called from any thread.
// Switching the camera during a take (owner 2026-12-02): the new camera is opened and starts recording while the old
// one goes on; once the new one records, the old one stops (a second later). A take is then several camera files
// (getRecordedParts); the saved video cuts from one to the next at the new camera's first picture.
// On other platforms (Linux test builds) isSupported() is false.

#include <functional>
#include <memory>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>
#if JUCE_WINDOWS || JUCE_MAC
  #include <juce_video/juce_video.h> // (the camera window's video playback uses it too)
#endif

class VideoCapture : private juce::Timer
{
public:
    VideoCapture();
    ~VideoCapture();

    static bool isSupported();
    // the cameras, as shown in the picker; open(index) refers to the list of the last call
    static juce::StringArray cameras();

    // empty = ok (a live picture arrived, or the camera is still starting), otherwise the message to show.
    // A failed open leaves nothing open, so the same camera can be tried again.
    juce::String open(int index);
    void close();
    bool isOpen() const;
    int getOpenIndex() const { return openIndex; }
    std::unique_ptr<juce::Component> createPreview(); // nullptr when no camera is open

    juce::String startRecording(const juce::File& folder); // empty = ok
    // stops; returns the first frame's wall clock (epoch ms) and the file (empty when nothing was recorded)
    juce::int64 stopRecording(juce::File& recordedFile);
    bool isRecording() const { return recording; }

    // while recording: camera `index` takes over (the old one records until the new one does). Empty = ok; on a
    // failure the take goes on with the old camera.
    juce::String switchWhileRecording(int index, const juce::File& folder);
    // after stopRecording: every camera file of the take in order (the first = the file stopRecording returned)
    struct Part { juce::File file; juce::int64 firstFrameMs = 0; };
    const std::vector<Part>& getRecordedParts() const { return parts; }

    // SIZE (owner 2026-12-07: a way out for cameras AMPSURD cannot foresee). Set before open / a switch: "" = AUTO,
    // else one of getSizeChoices() ("1280x720 30 fps" on Windows, "SMALLER" on macOS). A size that gives no picture
    // falls back to AUTO.
    void setPreferredSize(const juce::String& s) { preferredSize = s; }
    // the sizes the open camera offers (largest first; empty = only AUTO), and the one in use ("" = not known)
    juce::StringArray getSizeChoices() const;
    juce::String getSizeInUse() const;
    // the camera picture's shape (width / height) once known, else 0 (owner 2026-12-13: the SCREEN BOX is placed on
    // the camera picture itself, not on the window around it)
    double getPictureAspect() const;

    std::function<void(const juce::String&)> onError; // shown to the user (any thread)
    std::function<void(const juce::String&)> onInfo;  // for the log: devices, formats, what was chosen, codes (any thread)

    struct Impl;

private:
    // per platform (VideoCapture.cpp / VideoCapture_win.cpp); the shared part is VideoCapture_common.inl
    juce::String openInto(Impl&, int index); // a failure leaves `Impl` closed
    void closeImpl(Impl&);
    static bool implOpen(const Impl&);
    juce::String startInto(Impl&, const juce::File& folder);
    juce::int64 stopImpl(Impl&, juce::File& recordedFile);
    void retireNow(); // the camera that was switched away from: stopped, its file kept as a part
    void timerCallback() override { retireNow(); }

    std::unique_ptr<Impl> impl, retiring;
    std::vector<Part> parts;
    juce::String preferredSize;
    int openIndex = -1;
    bool recording = false;
};
