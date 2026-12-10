#pragma once

// macOS H.264 settings shared by every writer (owner 2026-12-10): saved videos had ONE keyframe for the whole video, so
// editors (Resolve, Clipchamp) froze on longer takes. Now a keyframe at least every 2 s (frames and seconds), High
// profile when the encoder accepts it (else the default, as before), no frame reordering (B-frames) - the frame timing
// stays as it was. Only for Objective-C++ files (.mm).

#include <algorithm>
#include <cmath>
#include <functional>

#include <juce_core/juce_core.h>

#import <AVFoundation/AVFoundation.h>

namespace ampsurd::mac
{
// AVAssetWriterInput output settings for H.264 (checked with the writer; without High profile when it refuses it)
inline NSDictionary* h264Settings(AVAssetWriter* writer, int w, int h, int bitrate, double fps)
{
    if (!(fps > 1.0) || fps > 240.0) fps = 30.0;
    const int gop = std::max(2, (int) std::lround(fps * 2.0));
    for (int withProfile = 1; withProfile >= 0; --withProfile)
    {
        NSMutableDictionary* comp = [NSMutableDictionary dictionaryWithDictionary: @{
            AVVideoAverageBitRateKey: @(bitrate),
            AVVideoMaxKeyFrameIntervalKey: @(gop),
            AVVideoMaxKeyFrameIntervalDurationKey: @(2.0),
            AVVideoAllowFrameReorderingKey: @NO,
        }];
        if (withProfile == 1) comp[AVVideoProfileLevelKey] = AVVideoProfileLevelH264HighAutoLevel;
        NSDictionary* s = @{ AVVideoCodecKey: AVVideoCodecTypeH264, AVVideoWidthKey: @(w), AVVideoHeightKey: @(h), AVVideoCompressionPropertiesKey: comp };
        if (writer == nil || withProfile == 0 || [writer canApplyOutputSettings: s forMediaType: AVMediaTypeVideo]) return s;
    }
    return nil;
}

// THE SAVED MP4: the picture file's H.264 as it is (no second encoding - its keyframes stay) + the WAV's sound as AAC
// (48 kHz stereo, 192 kbit/s). Both start at 0; the WAV must already be placed and cut to the picture's length.
// Blocking; empty = ok, otherwise the error.
juce::String writeMp4(const juce::File& picture, const juce::File& wav, const juce::File& out, const std::function<void(float)>& progress);
} // namespace ampsurd::mac
