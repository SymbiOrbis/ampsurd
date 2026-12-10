#pragma once

// Saves a VIDEO take as MP4 (H.264 video + AAC audio): the camera file's picture with AMPSURD's mix as
// the sound. audioLeadSeconds: where the audio's first sample falls in the video (+ = after frame 0,
// - = before it; the part before frame 0 is cut). The result is as long as the video.
//   Windows: Media Foundation (the camera file is re-encoded to H.264).
//   macOS:   AVFoundation (AVMutableComposition + AVAssetExportSession).
// SCREEN BOX: with an overlay that is used, the screen recording is drawn as a box into the camera picture
// (ScreenOverlay: when / where; the camera picture stays large).
// EDIT (VIDEO TRACK, owner 2026-12-04; camera video time): CUTS with the sound = those frames are left out and the rest
// moves up; picture only = those frames are black. The sound must already be cut (ampsurd::video::cutAudio, which
// also gives the new audioLeadSeconds). USES: another picture (a second camera, a re-filmed part, a phone video) is
// shown instead of the camera there, fitted into the picture (turned upright).
// minVideoSeconds (camera video time, owner 2026-12-10): the saved video lasts at least this long (the end of the
// recorded sound) - when the camera stopped early (a camera that switched itself off after ~10 minutes), the rest
// shows the screen recording full size (or black), and a gap between camera files the same; never cut to the camera.
// Runs on a background thread (blocking). Returns an empty string on success, otherwise the error.

#include <functional>

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include "ScreenOverlay.h"
#include "VideoEdit.h"

juce::String muxVideoToMp4(const juce::File& video, const juce::AudioBuffer<float>& audio, double sampleRate, double audioLeadSeconds,
                           const juce::File& out, const std::function<void(float)>& progress,
                           const ampsurd::screen::Overlay* overlay = nullptr, const ampsurd::video::Edit* edit = nullptr,
                           double minVideoSeconds = 0.0);
bool isVideoExportSupported();
