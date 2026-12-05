// macOS: VideoTools with AVFoundation.
#include "VideoTools.h"

#include <algorithm>
#include <cmath>

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreGraphics/CoreGraphics.h>

namespace ampsurd::video
{
namespace
{
NSURL* urlFor(const juce::File& f) { return [NSURL fileURLWithPath: [NSString stringWithUTF8String: f.getFullPathName().toRawUTF8()]]; }

int rotationOf(CGAffineTransform t)
{
    const double deg = std::atan2((double) t.b, (double) t.a) * 180.0 / M_PI;
    const int r = ((int) std::lround(deg / 90.0) * 90 + 360) % 360;
    return r;
}
} // namespace

bool toolsSupported() { return true; }

Info probe(const juce::File& f)
{
    Info info;
    @autoreleasepool
    {
        AVURLAsset* a = [AVURLAsset URLAssetWithURL: urlFor(f) options: nil];
        JUCE_BEGIN_IGNORE_DEPRECATION_WARNINGS
        NSArray<AVAssetTrack*>* vt = [a tracksWithMediaType: AVMediaTypeVideo];
        NSArray<AVAssetTrack*>* at = [a tracksWithMediaType: AVMediaTypeAudio];
        JUCE_END_IGNORE_DEPRECATION_WARNINGS
        info.duration = CMTimeGetSeconds(a.duration);
        info.hasSound = at.count > 0;
        if (vt.count > 0)
        {
            info.width = (int) vt[0].naturalSize.width;
            info.height = (int) vt[0].naturalSize.height;
            info.rotation = rotationOf(vt[0].preferredTransform);
        }
        info.ok = info.width > 0 && info.height > 0;
        if (!info.ok) info.error = vt.count == 0 ? "The file has no picture (or macOS cannot read it)." : "The video cannot be read.";
    }
    return info;
}

juce::String readSound(const juce::File& f, double rate, std::vector<float>& mono, double maxSeconds)
{
    mono.clear();
    juce::String error;
    @autoreleasepool
    {
        AVURLAsset* a = [AVURLAsset URLAssetWithURL: urlFor(f) options: nil];
        JUCE_BEGIN_IGNORE_DEPRECATION_WARNINGS
        NSArray<AVAssetTrack*>* at = [a tracksWithMediaType: AVMediaTypeAudio];
        JUCE_END_IGNORE_DEPRECATION_WARNINGS
        if (at.count == 0) return "The video has no sound to line it up with.";
        NSError* e = nil;
        AVAssetReader* r = [AVAssetReader assetReaderWithAsset: a error: &e];
        if (r == nil) return "The video's sound cannot be read.";
        NSDictionary* settings = @{ AVFormatIDKey: @(kAudioFormatLinearPCM), AVSampleRateKey: @(rate), AVNumberOfChannelsKey: @1,
                                    AVLinearPCMBitDepthKey: @32, AVLinearPCMIsFloatKey: @YES, AVLinearPCMIsNonInterleaved: @NO,
                                    AVLinearPCMIsBigEndianKey: @NO };
        AVAssetReaderAudioMixOutput* out = [AVAssetReaderAudioMixOutput assetReaderAudioMixOutputWithAudioTracks: @[ at[0] ] audioSettings: settings];
        [r addOutput: out];
        if (![r startReading]) return "The video's sound cannot be read.";
        const size_t maxFrames = (size_t) (maxSeconds * rate);
        for (;;)
        {
            CMSampleBufferRef s = [out copyNextSampleBuffer];
            if (s == nullptr) break;
            CMBlockBufferRef bb = CMSampleBufferGetDataBuffer(s);
            if (bb != nullptr)
            {
                const size_t len = CMBlockBufferGetDataLength(bb);
                const size_t old = mono.size();
                mono.resize(old + len / sizeof(float));
                CMBlockBufferCopyDataBytes(bb, 0, (len / sizeof(float)) * sizeof(float), mono.data() + old);
            }
            CFRelease(s);
            if (mono.size() >= maxFrames) break;
        }
        [r cancelReading];
        if (mono.empty()) error = "The video has no sound to line it up with.";
    }
    return error;
}

struct FrameGrabber::Impl
{
    AVAssetImageGenerator* gen = nil;
};

FrameGrabber::FrameGrabber(const juce::File& f) : file(f), impl(std::make_unique<Impl>())
{
    @autoreleasepool
    {
        AVURLAsset* a = [AVURLAsset URLAssetWithURL: urlFor(f) options: nil];
        impl->gen = [[AVAssetImageGenerator alloc] initWithAsset: a];
        impl->gen.appliesPreferredTrackTransform = YES;
        impl->gen.requestedTimeToleranceBefore = CMTimeMakeWithSeconds(0.1, 600);
        impl->gen.requestedTimeToleranceAfter = CMTimeMakeWithSeconds(0.1, 600);
    }
}

FrameGrabber::~FrameGrabber()
{
    if (impl->gen != nil) [impl->gen release];
}

juce::Image FrameGrabber::grab(double t, int maxW, int maxH)
{
    if (impl->gen == nil) return {};
    juce::Image out;
    @autoreleasepool
    {
        impl->gen.maximumSize = CGSizeMake(maxW, maxH);
        // the editor's large picture (frame steps) needs the exact picture; the small lane pictures may be near it
        const CMTime tol = maxW > 200 ? kCMTimeZero : CMTimeMakeWithSeconds(0.1, 600);
        impl->gen.requestedTimeToleranceBefore = tol;
        impl->gen.requestedTimeToleranceAfter = tol;
        JUCE_BEGIN_IGNORE_DEPRECATION_WARNINGS
        CGImageRef img = [impl->gen copyCGImageAtTime: CMTimeMakeWithSeconds(std::max(0.0, t), 600) actualTime: nil error: nil];
        JUCE_END_IGNORE_DEPRECATION_WARNINGS
        if (img == nullptr) return {};
        const int w = (int) CGImageGetWidth(img), h = (int) CGImageGetHeight(img);
        if (w > 0 && h > 0)
        {
            out = juce::Image(juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
            juce::Image::BitmapData bd(out, juce::Image::BitmapData::readWrite);
            CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
            CGContextRef ctx = CGBitmapContextCreate(bd.data, (size_t) w, (size_t) h, 8, (size_t) bd.lineStride, cs,
                                                     (uint32_t) kCGImageAlphaPremultipliedFirst | (uint32_t) kCGBitmapByteOrder32Little);
            if (ctx != nullptr)
            {
                CGContextDrawImage(ctx, CGRectMake(0, 0, w, h), img);
                CGContextRelease(ctx);
            }
            CGColorSpaceRelease(cs);
        }
        CGImageRelease(img);
    }
    return out;
}
} // namespace ampsurd::video
