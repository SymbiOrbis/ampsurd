// macOS: VideoTools with AVFoundation.
#include "VideoTools.h"
#include "VideoSound.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreVideo/CoreVideo.h>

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

// ---------------------------------------------------------------------------------------------------------------
struct FrameReader::Impl
{
    AVURLAsset* asset = nil;
    AVAssetTrack* track = nil;
    AVAssetReader* reader = nil;
    AVAssetReaderTrackOutput* output = nil;
    CMSampleBufferRef held = nullptr; // read by nextFrom, handed over by next()
    double heldT = 0.0;
    int rotation = 0;
    bool ok = false;
    void close()
    {
        if (held != nullptr) { CFRelease(held); held = nullptr; }
        if (reader != nil) { [reader cancelReading]; [reader release]; reader = nil; }
        if (output != nil) { [output release]; output = nil; }
    }
};

FrameReader::FrameReader(const juce::File& f) : file(f), impl(std::make_unique<Impl>())
{
    @autoreleasepool
    {
        impl->asset = [[AVURLAsset alloc] initWithURL: urlFor(f) options: nil];
        JUCE_BEGIN_IGNORE_DEPRECATION_WARNINGS
        NSArray<AVAssetTrack*>* vt = [impl->asset tracksWithMediaType: AVMediaTypeVideo];
        JUCE_END_IGNORE_DEPRECATION_WARNINGS
        if (vt.count == 0) return;
        impl->track = [vt[0] retain];
        impl->rotation = rotationOf(impl->track.preferredTransform);
        impl->ok = true;
    }
    impl->ok = seek(0.0);
}

FrameReader::~FrameReader()
{
    impl->close();
    if (impl->track != nil) [impl->track release];
    if (impl->asset != nil) [impl->asset release];
}

bool FrameReader::isOk() const { return impl->ok; }
int FrameReader::getRotation() const { return impl->rotation; }

bool FrameReader::seek(double t)
{
    if (impl->track == nil) return false;
    impl->close();
    @autoreleasepool
    {
        NSError* e = nil;
        impl->reader = [[AVAssetReader alloc] initWithAsset: impl->asset error: &e];
        if (impl->reader == nil) return false;
        impl->reader.timeRange = CMTimeRangeMake(CMTimeMakeWithSeconds(std::max(0.0, t), 600), kCMTimePositiveInfinity);
        NSDictionary* settings = @{ (id) kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA) };
        impl->output = [[AVAssetReaderTrackOutput alloc] initWithTrack: impl->track outputSettings: settings];
        impl->output.alwaysCopiesSampleData = NO;
        if (![impl->reader canAddOutput: impl->output]) { impl->close(); return false; }
        [impl->reader addOutput: impl->output];
        if (![impl->reader startReading]) { impl->close(); return false; }
    }
    return true;
}

juce::Image FrameReader::nextFrom(double from, double& t, double budgetMs)
{
    if (impl->output == nil) return {};
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    // the earlier pictures are dropped without being copied (AVAssetReader may start at the keyframe before)
    for (int i = 0; i < 100000; ++i)
    {
        bool done = false;
        @autoreleasepool
        {
            CMSampleBufferRef s = [impl->output copyNextSampleBuffer];
            if (s == nullptr) return {};
            const double ts = CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(s));
            const bool late = juce::Time::getMillisecondCounterHiRes() - t0 > budgetMs;
            if (CMSampleBufferGetImageBuffer(s) != nullptr && (ts >= from - 0.01 || late)) done = true;
            if (done)
            {
                if (impl->held != nullptr) CFRelease(impl->held);
                impl->held = s; // next() hands this one over first
                impl->heldT = ts;
            }
            else
                CFRelease(s);
        }
        if (done) return next(t);
    }
    return {};
}

juce::Image FrameReader::next(double& t)
{
    if (impl->output == nil) return {};
    juce::Image out;
    @autoreleasepool
    {
        for (int i = 0; i < 8 && !out.isValid(); ++i)
        {
            CMSampleBufferRef s = impl->held != nullptr ? impl->held : [impl->output copyNextSampleBuffer];
            impl->held = nullptr;
            if (s == nullptr) return {};
            CVImageBufferRef px = CMSampleBufferGetImageBuffer(s);
            if (px != nullptr)
            {
                t = CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(s));
                CVPixelBufferLockBaseAddress(px, kCVPixelBufferLock_ReadOnly);
                const int w = (int) CVPixelBufferGetWidth(px), h = (int) CVPixelBufferGetHeight(px);
                const size_t stride = CVPixelBufferGetBytesPerRow(px);
                const auto* base = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(px));
                if (base != nullptr && w > 0 && h > 0)
                {
                    out = juce::Image(juce::Image::ARGB, w, h, false, juce::SoftwareImageType());
                    juce::Image::BitmapData bd(out, juce::Image::BitmapData::writeOnly);
                    for (int y = 0; y < h; ++y)
                    {
                        auto* dst = bd.getLinePointer(y);
                        std::memcpy(dst, base + (size_t) y * stride, (size_t) w * 4);
                        for (int x = 0; x < w; ++x) dst[x * 4 + 3] = 255;
                    }
                }
                CVPixelBufferUnlockBaseAddress(px, kCVPixelBufferLock_ReadOnly);
            }
            CFRelease(s);
        }
    }
    return out;
}

// ---------------------------------------------------------------------------------------------------------------
namespace
{
constexpr double kSoundRate = 48000.0;

class AvSoundReader final : public StreamedSoundReader
{
public:
    AvSoundReader(const juce::File& f, double seconds) : StreamedSoundReader(kSoundRate, 2, seconds)
    {
        asset = [[AVURLAsset alloc] initWithURL: urlFor(f) options: nil];
    }
    ~AvSoundReader() override
    {
        close();
        [asset release];
    }

protected:
    bool jumpTo(double t) override
    {
        close();
        @autoreleasepool
        {
            JUCE_BEGIN_IGNORE_DEPRECATION_WARNINGS
            NSArray<AVAssetTrack*>* at = [asset tracksWithMediaType: AVMediaTypeAudio];
            JUCE_END_IGNORE_DEPRECATION_WARNINGS
            if (at.count == 0) return false;
            NSError* e = nil;
            reader = [[AVAssetReader alloc] initWithAsset: asset error: &e];
            if (reader == nil) return false;
            reader.timeRange = CMTimeRangeMake(CMTimeMakeWithSeconds(std::max(0.0, t), 48000), kCMTimePositiveInfinity);
            NSDictionary* settings = @{ AVFormatIDKey: @(kAudioFormatLinearPCM), AVSampleRateKey: @(kSoundRate), AVNumberOfChannelsKey: @2,
                                        AVLinearPCMBitDepthKey: @32, AVLinearPCMIsFloatKey: @YES, AVLinearPCMIsNonInterleaved: @NO,
                                        AVLinearPCMIsBigEndianKey: @NO };
            output = [[AVAssetReaderAudioMixOutput alloc] initWithAudioTracks: @[ at[0] ] audioSettings: settings];
            if (![reader canAddOutput: output]) { close(); return false; }
            [reader addOutput: output];
            if (![reader startReading]) { close(); return false; }
        }
        return true;
    }
    bool decodeMore(std::vector<float>& out, double& t) override
    {
        if (output == nil) return false;
        bool got = false;
        @autoreleasepool
        {
            CMSampleBufferRef s = [output copyNextSampleBuffer];
            if (s != nullptr)
            {
                t = CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(s));
                if (CMBlockBufferRef bb = CMSampleBufferGetDataBuffer(s))
                {
                    const size_t len = CMBlockBufferGetDataLength(bb) / sizeof(float);
                    out.resize(len);
                    CMBlockBufferCopyDataBytes(bb, 0, len * sizeof(float), out.data());
                }
                CFRelease(s);
                got = true;
            }
        }
        return got;
    }

private:
    void close()
    {
        if (reader != nil) { [reader cancelReading]; [reader release]; reader = nil; }
        if (output != nil) { [output release]; output = nil; }
    }
    AVURLAsset* asset = nil;
    AVAssetReader* reader = nil;
    AVAssetReaderAudioMixOutput* output = nil;
};
} // namespace

std::unique_ptr<juce::AudioFormatReader> openSoundReader(const juce::File& f, juce::String& error)
{
    double seconds = 0.0;
    bool has = false;
    @autoreleasepool
    {
        AVURLAsset* a = [AVURLAsset URLAssetWithURL: urlFor(f) options: nil];
        JUCE_BEGIN_IGNORE_DEPRECATION_WARNINGS
        has = [a tracksWithMediaType: AVMediaTypeAudio].count > 0;
        JUCE_END_IGNORE_DEPRECATION_WARNINGS
        seconds = CMTimeGetSeconds(a.duration);
    }
    if (!has || !(seconds > 0.0)) { error = "The video has no sound."; return nullptr; }
    return std::make_unique<AvSoundReader>(f, seconds);
}
} // namespace ampsurd::video
