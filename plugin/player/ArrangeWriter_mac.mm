// macOS: the CLIPS timeline's MP4 with AVFoundation. The pictures go into a temporary H.264 file (AVAssetWriter), the
// sound into a temporary WAV; at the end both are put together and saved as the MP4 (AAC sound), as for a take.
#include "ArrangeRender.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <juce_audio_formats/juce_audio_formats.h>

#import <AVFoundation/AVFoundation.h>
#import <CoreVideo/CoreVideo.h>

namespace ampsurd::arrange
{
namespace
{
NSURL* urlFor(const juce::File& f) { return [NSURL fileURLWithPath: [NSString stringWithUTF8String: f.getFullPathName().toRawUTF8()]]; }
juce::String text(NSError* e) { return e != nil ? juce::String([[e localizedDescription] UTF8String]) : juce::String(); }

class Mp4Writer final : public VideoOut
{
public:
    Mp4Writer(const juce::File& f, int width, int height) : file(f), w(width & ~1), h(height & ~1)
    {
        const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory);
        picFile = tmp.getNonexistentChildFile("AMPSURD clips picture", ".mp4");
        wavFile = tmp.getNonexistentChildFile("AMPSURD clips sound", ".wav");
        @autoreleasepool
        {
            NSError* e = nil;
            writer = [[AVAssetWriter alloc] initWithURL: urlFor(picFile) fileType: AVFileTypeMPEG4 error: &e];
            if (writer == nil) { err = "Cannot write a temporary file. " + text(e); return; }
            NSDictionary* settings = @{ AVVideoCodecKey: AVVideoCodecTypeH264, AVVideoWidthKey: @(w), AVVideoHeightKey: @(h),
                                        AVVideoCompressionPropertiesKey: @{ AVVideoAverageBitRateKey: @(std::max(2000000, w * h * 6)) } };
            input = [[AVAssetWriterInput alloc] initWithMediaType: AVMediaTypeVideo outputSettings: settings];
            input.expectsMediaDataInRealTime = NO;
            adaptor = [[AVAssetWriterInputPixelBufferAdaptor alloc]
                    initWithAssetWriterInput: input
                 sourcePixelBufferAttributes: @{ (id) kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
                                                 (id) kCVPixelBufferWidthKey: @(w), (id) kCVPixelBufferHeightKey: @(h) }];
            [writer addInput: input];
            if (![writer startWriting]) { err = "Cannot write a temporary file. " + text(writer.error); return; }
            [writer startSessionAtSourceTime: kCMTimeZero];
        }
        std::unique_ptr<juce::OutputStream> os = wavFile.createOutputStream();
        if (os == nullptr) { err = "Cannot write a temporary file."; return; }
        juce::WavAudioFormat wav;
        wavWriter = wav.createWriterFor(os, juce::AudioFormatWriterOptions {}.withSampleRate(kRate).withNumChannels(2).withBitsPerSample(24));
        if (wavWriter == nullptr) err = "Cannot write a temporary file.";
    }
    ~Mp4Writer() override
    {
        if (writer != nil && writer.status == AVAssetWriterStatusWriting) [writer cancelWriting];
        [adaptor release];
        [input release];
        [writer release];
        wavWriter.reset();
        picFile.deleteFile();
        wavFile.deleteFile();
    }

    bool picture(const juce::Image& frame, double t) override
    {
        if (err.isNotEmpty()) return false;
        bool ok = false;
        @autoreleasepool
        {
            CVPixelBufferRef pb = nullptr;
            if (adaptor.pixelBufferPool != nil && CVPixelBufferPoolCreatePixelBuffer(nullptr, adaptor.pixelBufferPool, &pb) == kCVReturnSuccess && pb != nullptr)
            {
                CVPixelBufferLockBaseAddress(pb, 0);
                auto* dst = (uint8_t*) CVPixelBufferGetBaseAddress(pb);
                const size_t dp = CVPixelBufferGetBytesPerRow(pb);
                {
                    const juce::Image::BitmapData bd(frame, juce::Image::BitmapData::readOnly);
                    const int rows = std::min(h, frame.getHeight()), cols = std::min(w, frame.getWidth());
                    for (int y = 0; y < rows; ++y)
                    {
                        auto* d = dst + (size_t) y * dp;
                        memcpy(d, bd.getLinePointer(y), (size_t) cols * 4);
                        for (int x = 0; x < cols; ++x) d[x * 4 + 3] = 255;
                    }
                }
                CVPixelBufferUnlockBaseAddress(pb, 0);
                while (![input isReadyForMoreMediaData]) juce::Thread::sleep(2);
                ok = [adaptor appendPixelBuffer: pb withPresentationTime: CMTimeMake((int64_t) std::llround(t * kFps), (int32_t) kFps)];
                CVPixelBufferRelease(pb);
            }
            if (!ok) err = "Writing a picture failed. " + text(writer.error);
        }
        return ok;
    }

    bool sound(const juce::AudioBuffer<float>& stereo, int n) override
    {
        if (err.isNotEmpty() || wavWriter == nullptr) return false;
        if (!wavWriter->writeFromAudioSampleBuffer(stereo, 0, n)) { err = "Writing the sound failed."; return false; }
        return true;
    }

    juce::String finish(const std::function<void(float)>& progress) override
    {
        if (err.isNotEmpty()) return err;
        wavWriter.reset(); // (the WAV is complete)
        @autoreleasepool
        {
            [input markAsFinished];
            dispatch_semaphore_t done = dispatch_semaphore_create(0);
            [writer finishWritingWithCompletionHandler: ^{ dispatch_semaphore_signal(done); }];
            dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
            dispatch_release(done);
            if (writer.status != AVAssetWriterStatusCompleted) return err = "Making the picture failed. " + text(writer.error);

            AVURLAsset* vAsset = [AVURLAsset URLAssetWithURL: urlFor(picFile) options: nil];
            AVURLAsset* aAsset = [AVURLAsset URLAssetWithURL: urlFor(wavFile) options: nil];
            JUCE_BEGIN_IGNORE_DEPRECATION_WARNINGS
            NSArray<AVAssetTrack*>* vTracks = [vAsset tracksWithMediaType: AVMediaTypeVideo];
            NSArray<AVAssetTrack*>* aTracks = [aAsset tracksWithMediaType: AVMediaTypeAudio];
            JUCE_END_IGNORE_DEPRECATION_WARNINGS
            if (vTracks.count == 0) return err = "The picture was not made.";
            AVMutableComposition* comp = [AVMutableComposition composition];
            AVMutableCompositionTrack* cv = [comp addMutableTrackWithMediaType: AVMediaTypeVideo preferredTrackID: kCMPersistentTrackID_Invalid];
            NSError* e = nil;
            const CMTime vDur = vAsset.duration;
            [cv insertTimeRange: CMTimeRangeMake(kCMTimeZero, vDur) ofTrack: vTracks[0] atTime: kCMTimeZero error: &e];
            if (e != nil) return err = "The picture cannot be used: " + text(e);
            if (aTracks.count > 0)
            {
                const double len = std::min(CMTimeGetSeconds(aAsset.duration), CMTimeGetSeconds(vDur));
                if (len > 0.0)
                {
                    AVMutableCompositionTrack* ca = [comp addMutableTrackWithMediaType: AVMediaTypeAudio preferredTrackID: kCMPersistentTrackID_Invalid];
                    [ca insertTimeRange: CMTimeRangeMake(kCMTimeZero, CMTimeMakeWithSeconds(len, 48000)) ofTrack: aTracks[0] atTime: kCMTimeZero error: &e];
                    if (e != nil) return err = "The sound cannot be used: " + text(e);
                }
            }
            file.deleteFile();
            AVAssetExportSession* ex = [[AVAssetExportSession alloc] initWithAsset: comp presetName: AVAssetExportPresetHighestQuality];
            ex.outputURL = urlFor(file);
            ex.outputFileType = AVFileTypeMPEG4;
            ex.shouldOptimizeForNetworkUse = YES;
            dispatch_semaphore_t exported = dispatch_semaphore_create(0);
            [ex exportAsynchronouslyWithCompletionHandler: ^{ dispatch_semaphore_signal(exported); }];
            while (dispatch_semaphore_wait(exported, dispatch_time(DISPATCH_TIME_NOW, 100 * (int64_t) NSEC_PER_MSEC)) != 0)
                if (progress) progress(ex.progress);
            dispatch_release(exported);
            if (ex.status != AVAssetExportSessionStatusCompleted) err = "Saving the video failed. " + text(ex.error);
            [ex release];
        }
        if (err.isEmpty() && progress) progress(1.0f);
        return err;
    }
    juce::String error() const override { return err; }

private:
    juce::File file, picFile, wavFile;
    int w = 0, h = 0;
    AVAssetWriter* writer = nil;
    AVAssetWriterInput* input = nil;
    AVAssetWriterInputPixelBufferAdaptor* adaptor = nil;
    std::unique_ptr<juce::AudioFormatWriter> wavWriter;
    juce::String err;
};
} // namespace

std::unique_ptr<VideoOut> openMp4Writer(const juce::File& out, int w, int h) { return std::make_unique<Mp4Writer>(out, w, h); }
} // namespace ampsurd::arrange
