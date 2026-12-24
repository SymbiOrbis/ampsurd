// macOS: MP4 from the camera file (picture) and AMPSURD's mix (sound) with AVFoundation.
#include "VideoMux.h"
#include "H264Mac.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include <juce_audio_formats/juce_audio_formats.h>

#import <AVFoundation/AVFoundation.h>
#import <CoreVideo/CoreVideo.h>

bool isVideoExportSupported() { return true; }

namespace
{
NSURL* urlFor(const juce::File& f) { return [NSURL fileURLWithPath: [NSString stringWithUTF8String: f.getFullPathName().toRawUTF8()]]; }
}

juce::String ampsurd::mac::writeMp4(const juce::File& picture, const juce::File& wav, const juce::File& out, const std::function<void(float)>& progress)
{
    juce::String error;
    @autoreleasepool
    {
        NSError* e = nil;
        AVURLAsset* va = [AVURLAsset URLAssetWithURL: urlFor(picture) options: nil];
        JUCE_BEGIN_IGNORE_DEPRECATION_WARNINGS
        NSArray<AVAssetTrack*>* vt = [va tracksWithMediaType: AVMediaTypeVideo];
        JUCE_END_IGNORE_DEPRECATION_WARNINGS
        if (vt.count == 0) return "The picture file has no picture.";
        AVAssetReader* vr = [AVAssetReader assetReaderWithAsset: va error: &e];
        if (vr == nil) return "The picture cannot be read.";
        AVAssetReaderTrackOutput* vo = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack: vt[0] outputSettings: nil]; // as it is
        [vr addOutput: vo];
        AVAssetReader* ar = nil;
        AVAssetReaderTrackOutput* ao = nil;
        if (wav.existsAsFile())
        {
            AVURLAsset* aa = [AVURLAsset URLAssetWithURL: urlFor(wav) options: nil];
            JUCE_BEGIN_IGNORE_DEPRECATION_WARNINGS
            NSArray<AVAssetTrack*>* at = [aa tracksWithMediaType: AVMediaTypeAudio];
            JUCE_END_IGNORE_DEPRECATION_WARNINGS
            if (at.count > 0 && (ar = [AVAssetReader assetReaderWithAsset: aa error: &e]) != nil)
            {
                ao = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack: at[0]
                                                                outputSettings: @{ AVFormatIDKey: @(kAudioFormatLinearPCM), AVLinearPCMBitDepthKey: @16,
                                                                                   AVLinearPCMIsFloatKey: @NO, AVLinearPCMIsBigEndianKey: @NO,
                                                                                   AVLinearPCMIsNonInterleaved: @NO }];
                [ar addOutput: ao];
            }
        }
        out.deleteFile();
        AVAssetWriter* w = [AVAssetWriter assetWriterWithURL: urlFor(out) fileType: AVFileTypeMPEG4 error: &e];
        if (w == nil) return "The MP4 file cannot be written.";
        w.shouldOptimizeForNetworkUse = YES;
        auto hint = (CMFormatDescriptionRef) vt[0].formatDescriptions.firstObject;
        AVAssetWriterInput* vi = [AVAssetWriterInput assetWriterInputWithMediaType: AVMediaTypeVideo outputSettings: nil sourceFormatHint: hint];
        vi.expectsMediaDataInRealTime = NO;
        vi.transform = vt[0].preferredTransform;
        [w addInput: vi];
        AVAssetWriterInput* ai = nil;
        if (ao != nil)
        {
            AudioChannelLayout layout {};
            layout.mChannelLayoutTag = kAudioChannelLayoutTag_Stereo;
            ai = [AVAssetWriterInput assetWriterInputWithMediaType: AVMediaTypeAudio
                                                    outputSettings: @{ AVFormatIDKey: @(kAudioFormatMPEG4AAC), AVSampleRateKey: @48000,
                                                                       AVNumberOfChannelsKey: @2, AVEncoderBitRateKey: @192000,
                                                                       AVChannelLayoutKey: [NSData dataWithBytes: &layout length: sizeof(layout)] }];
            ai.expectsMediaDataInRealTime = NO;
            [w addInput: ai];
        }
        if (![vr startReading] || (ar != nil && ![ar startReading])) return "The recordings cannot be read.";
        if (![w startWriting]) return "The MP4 file cannot be written: " + juce::String([[w.error localizedDescription] UTF8String]);
        [w startSessionAtSourceTime: kCMTimeZero];
        const double dur = std::max(0.1, CMTimeGetSeconds(va.duration));
        bool vDone = false, aDone = ai == nil;
        while ((!vDone || !aDone) && w.status == AVAssetWriterStatusWriting)
        {
            bool did = false;
            if (!vDone && [vi isReadyForMoreMediaData])
            {
                did = true;
                if (CMSampleBufferRef sb = [vo copyNextSampleBuffer])
                {
                    const double t = CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(sb));
                    if (![vi appendSampleBuffer: sb]) vDone = aDone = true;
                    CFRelease(sb);
                    if (progress && std::isfinite(t)) progress((float) juce::jlimit(0.0, 1.0, t / dur));
                }
                else { [vi markAsFinished]; vDone = true; }
            }
            if (!aDone && [ai isReadyForMoreMediaData])
            {
                did = true;
                if (CMSampleBufferRef sb = [ao copyNextSampleBuffer])
                {
                    if (![ai appendSampleBuffer: sb]) vDone = aDone = true;
                    CFRelease(sb);
                }
                else { [ai markAsFinished]; aDone = true; }
            }
            if (!did) juce::Thread::sleep(1);
        }
        [vr cancelReading];
        if (ar != nil) [ar cancelReading];
        if (w.status == AVAssetWriterStatusWriting)
        {
            dispatch_semaphore_t done = dispatch_semaphore_create(0);
            [w finishWritingWithCompletionHandler: ^{ dispatch_semaphore_signal(done); }];
            dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
            dispatch_release(done);
        }
        if (w.status != AVAssetWriterStatusCompleted)
            error = "Saving the video failed" + (w.error != nil ? ": " + juce::String([[w.error localizedDescription] UTF8String]) : juce::String("."));
    }
    if (error.isEmpty() && progress) progress(1.0f);
    return error;
}

static juce::String muxPlain(const juce::File& video, const juce::AudioBuffer<float>& audio, double sampleRate, double audioLeadSeconds,
                             const juce::File& out, const std::function<void(float)>& progress)
{
    // the mix as a temporary 24-bit WAV at 48 kHz, already placed: audioLeadSeconds after frame 0 (negative: its
    // beginning cut) and as long as the picture; then the picture as it is + the sound as AAC (writeMp4)
    double vDur = 0.0;
    @autoreleasepool
    {
        AVURLAsset* va = [AVURLAsset URLAssetWithURL: urlFor(video) options: nil];
        vDur = CMTimeGetSeconds(va.duration);
    }
    if (!std::isfinite(vDur) || vDur <= 0.0) return "The camera file has no picture.";
    constexpr double rate = 48000.0;
    const double ratio = sampleRate / rate;
    const int resampledLen = (int) std::floor((double) audio.getNumSamples() / ratio);
    juce::AudioBuffer<float> rs(2, std::max(1, resampledLen));
    rs.clear();
    for (int c = 0; c < 2; ++c)
    {
        juce::LagrangeInterpolator li;
        li.process(ratio, audio.getReadPointer(juce::jmin(c, audio.getNumChannels() - 1)), rs.getWritePointer(c), resampledLen);
    }
    const int total = (int) std::ceil(vDur * rate);
    const int lead = (int) std::llround(audioLeadSeconds * rate);
    juce::AudioBuffer<float> placed(2, std::max(1, total));
    placed.clear();
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < total; ++i)
        {
            const int src = i - lead;
            if (src >= 0 && src < resampledLen) placed.setSample(c, i, rs.getSample(c, src));
        }
    const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AMPSURD video sound", ".wav");
    {
        std::unique_ptr<juce::OutputStream> os = tmp.createOutputStream();
        if (os == nullptr) return "Cannot write a temporary file.";
        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions {}.withSampleRate(rate).withNumChannels(2).withBitsPerSample(24));
        if (w == nullptr) return "Cannot write a temporary file.";
        w->writeFromAudioSampleBuffer(placed, 0, total);
    }
    const auto error = ampsurd::mac::writeMp4(video, tmp, out, progress);
    tmp.deleteFile();
    return error;
}

namespace
{
// ANGLES (VIDEO TRACK phases 2 + 3): another picture of the take (second camera, re-filmed part, phone video), read
// where it is shown. A reader cannot jump back or far ahead, so for that a new one starts at the place.
struct AngleReader
{
    AVURLAsset* asset = nil;
    AVAssetTrack* track = nil;
    AVAssetReader* reader = nil;
    AVAssetReaderTrackOutput* out = nil;
    double first = 0.0;     // the track's own start (seconds)
    double rate = 1.0;      // file time -> camera video time (Overlay::clockRate; a phone video: 1)
    int rotation = 0;       // clockwise degrees to show it upright
    CMSampleBufferRef cur = nullptr, next = nullptr;
    double curT = -1.0, nextT = 0.0;
    bool ended = true;
    std::vector<uint8_t> upright;
    int uw = 0, uh = 0;

    ~AngleReader() { drop(); if (reader != nil) [reader cancelReading]; }
    void drop()
    {
        if (cur != nullptr) CFRelease(cur);
        if (next != nullptr) CFRelease(next);
        cur = next = nullptr;
        curT = -1.0;
    }
    bool open(const juce::File& f)
    {
        asset = [AVURLAsset URLAssetWithURL: urlFor(f) options: nil];
        JUCE_BEGIN_IGNORE_DEPRECATION_WARNINGS
        NSArray<AVAssetTrack*>* vt = [asset tracksWithMediaType: AVMediaTypeVideo];
        JUCE_END_IGNORE_DEPRECATION_WARNINGS
        if (vt.count == 0) return false;
        track = vt[0];
        first = CMTimeGetSeconds(track.timeRange.start);
        if (!std::isfinite(first)) first = 0.0;
        const CGAffineTransform t = track.preferredTransform;
        rotation = ((int) std::lround(std::atan2((double) t.b, (double) t.a) * 180.0 / M_PI / 90.0) * 90 + 360) % 360;
        return true;
    }
    void restart(double local)
    {
        if (reader != nil) [reader cancelReading];
        drop();
        NSError* e = nil;
        reader = [AVAssetReader assetReaderWithAsset: asset error: &e];
        ended = true;
        if (reader == nil) return;
        reader.timeRange = CMTimeRangeMake(CMTimeMakeWithSeconds(first + std::max(0.0, local - 1.0) / rate, 600), kCMTimePositiveInfinity);
        out = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack: track
                                                         outputSettings: @{ (id) kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA) }];
        [reader addOutput: out];
        if (![reader startReading]) return;
        readNext();
    }
    void readNext()
    {
        next = [out copyNextSampleBuffer];
        ended = next == nullptr;
        if (next != nullptr) nextT = (CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(next)) - first) * rate;
    }
    // the picture at the angle's own time `local` (upright, BGRA, stride uw * 4); false = none there
    bool pictureAt(double local)
    {
        if (local < 0.0) return false;
        if (reader == nil || local < curT - 0.05 || (!ended && local - nextT > 3.0) || (cur == nullptr && ended)) restart(local);
        while (next != nullptr && nextT <= local)
        {
            if (cur != nullptr) CFRelease(cur);
            cur = next;
            curT = nextT;
            readNext();
        }
        if (cur == nullptr || local - curT > 0.5) return false; // its end passed: the camera again
        CVImageBufferRef pb = CMSampleBufferGetImageBuffer(cur);
        if (pb == nullptr) return false;
        CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
        const auto* src = (const uint8_t*) CVPixelBufferGetBaseAddress(pb);
        const int w = (int) CVPixelBufferGetWidth(pb), h = (int) CVPixelBufferGetHeight(pb), pitch = (int) CVPixelBufferGetBytesPerRow(pb);
        if (rotation == 0)
        {
            uw = w;
            uh = h;
            upright.resize((size_t) w * h * 4);
            for (int y = 0; y < h; ++y) memcpy(upright.data() + (size_t) y * w * 4, src + (size_t) y * pitch, (size_t) w * 4);
        }
        else
            ampsurd::video::rotatePlane(src, w, h, pitch, 4, rotation, upright, uw, uh);
        CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
        return uw > 0 && uh > 0;
    }
};

// SCREEN BOX: the camera picture with the screen recording drawn in as a box -> a video-only file (H.264). The camera
// file is decoded to BGRA, the newest screen frame (at camera time - offset) is drawn where the box was, re-encoded.
// The camera switched during the take (o.cameraParts): the later camera files follow, each from its first picture on,
// fitted into the first camera's picture size. Without a screen box only that is done.
// CUTS (VIDEO TRACK): frames cut with the sound are left out (the rest moves up), picture-only cuts are black.
juce::String composeScreenBox(const juce::File& video, const ampsurd::screen::Overlay& o, const juce::File& result,
                              const std::function<void(float)>& progress, const ampsurd::video::Edit& edit, double minVideoSeconds = 0.0)
{
    const auto& cuts = edit.cuts;
    juce::String error;
    @autoreleasepool
    {
        // the other pictures that are shown somewhere (an unreadable one: the camera is shown there)
        std::vector<std::unique_ptr<AngleReader>> angles;
        for (size_t i = 0; i < edit.angles.size(); ++i)
        {
            bool used = false;
            for (const auto& u : edit.uses) used = used || u.angle == (int) i;
            std::unique_ptr<AngleReader> ar;
            if (used && edit.angles[i].file.existsAsFile())
            {
                ar = std::make_unique<AngleReader>();
                // (a second camera and re-filmed parts run on the computer's clock too; a phone video lined up by its sound not)
                ar->rate = edit.angles[i].kind == ampsurd::video::Angle::imported ? 1.0 : o.clockRate;
                if (!ar->open(edit.angles[i].file)) ar.reset();
            }
            angles.push_back(std::move(ar));
        }
        // the screen file is read also when its box was never shown: after the camera stopped early it is shown full size
        bool readScreen = o.file.existsAsFile();
        AVURLAsset* cam = [AVURLAsset URLAssetWithURL: urlFor(video) options: nil];
        AVURLAsset* scr = readScreen ? [AVURLAsset URLAssetWithURL: urlFor(o.file) options: nil] : nil;
        JUCE_BEGIN_IGNORE_DEPRECATION_WARNINGS
        NSArray<AVAssetTrack*>* ct = [cam tracksWithMediaType: AVMediaTypeVideo];
        NSArray<AVAssetTrack*>* st = readScreen ? [scr tracksWithMediaType: AVMediaTypeVideo] : nil;
        JUCE_END_IGNORE_DEPRECATION_WARNINGS
        if (ct.count == 0) return "The camera file has no picture.";
        if (o.isUsed() && readScreen && st.count == 0) return "The screen recording has no picture.";
        readScreen = readScreen && st.count > 0;
        const bool withScreen = o.isUsed() && readScreen;
        NSError* e = nil;
        NSDictionary* bgra = @{ (id) kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA) };
        AVAssetReader* cr = [AVAssetReader assetReaderWithAsset: cam error: &e];
        AVAssetReader* sr = readScreen ? [AVAssetReader assetReaderWithAsset: scr error: &e] : nil;
        if (cr == nil || (readScreen && sr == nil)) return "The recordings cannot be read.";
        AVAssetReaderTrackOutput* co = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack: ct[0] outputSettings: bgra];
        AVAssetReaderTrackOutput* so = readScreen ? [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack: st[0] outputSettings: bgra] : nil;
        [cr addOutput: co];
        if (readScreen) [sr addOutput: so];
        if (![cr startReading] || (readScreen && ![sr startReading])) return "The recordings cannot be read.";
        // the later camera files (an unreadable one is left out: the previous camera goes on)
        struct Later { AVAssetReader* reader; AVAssetReaderTrackOutput* out; double start; double first; };
        std::vector<Later> later;
        // the camera and screen files run on the computer's clock: in camera video time (the sound's clock) they are
        // clockRate longer (owner 2026-12-24: long takes drifting)
        const double rate = o.clockRate;
        double total = CMTimeGetSeconds(cam.duration) * rate;
        for (const auto& cp : o.cameraParts)
        {
            if (!cp.file.existsAsFile()) continue;
            AVURLAsset* pa = [AVURLAsset URLAssetWithURL: urlFor(cp.file) options: nil];
            JUCE_BEGIN_IGNORE_DEPRECATION_WARNINGS
            NSArray<AVAssetTrack*>* pt = [pa tracksWithMediaType: AVMediaTypeVideo];
            JUCE_END_IGNORE_DEPRECATION_WARNINGS
            if (pt.count == 0) continue;
            AVAssetReader* pr = [AVAssetReader assetReaderWithAsset: pa error: &e];
            if (pr == nil) continue;
            AVAssetReaderTrackOutput* po = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack: pt[0] outputSettings: bgra];
            [pr addOutput: po];
            if (![pr startReading]) continue;
            later.push_back({ pr, po, cp.start, -1.0 });
            total = std::max(total, cp.start + CMTimeGetSeconds(pa.duration) * rate);
        }
        const CGSize size = ct[0].naturalSize;
        const int cw0 = ((int) size.width) & ~1, ch0 = ((int) size.height) & ~1;
        if (cw0 < 16 || ch0 < 16) return "The camera file has no picture.";
        // SWAP somewhere: the saved picture bigger than the camera's (the screen keeps its detail), the camera scaled up
        const auto os = ampsurd::screen::outputSize(cw0, ch0, withScreen ? &o : nullptr, withScreen ? (int) st[0].naturalSize.height : 0);
        const int w = os.x, h = os.y;
        result.deleteFile();
        AVAssetWriter* writer = [AVAssetWriter assetWriterWithURL: urlFor(result) fileType: AVFileTypeMPEG4 error: &e];
        if (writer == nil) return "Cannot write a temporary file.";
        double camFps = ct[0].nominalFrameRate;
        NSDictionary* settings = ampsurd::mac::h264Settings(writer, w, h, std::max(2000000, w * h * 6), camFps > 1.0f ? camFps : 30.0);
        AVAssetWriterInput* in = [AVAssetWriterInput assetWriterInputWithMediaType: AVMediaTypeVideo outputSettings: settings];
        in.expectsMediaDataInRealTime = NO;
        in.transform = ct[0].preferredTransform;
        AVAssetWriterInputPixelBufferAdaptor* ad = [AVAssetWriterInputPixelBufferAdaptor
            assetWriterInputPixelBufferAdaptorWithAssetWriterInput: in
                                       sourcePixelBufferAttributes: @{ (id) kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
                                                                       (id) kCVPixelBufferWidthKey: @(w), (id) kCVPixelBufferHeightKey: @(h) }];
        [writer addInput: in];
        if (![writer startWriting]) return "Cannot write a temporary file.";
        [writer startSessionAtSourceTime: kCMTimeZero];
        // the writer ready for the next picture - never waited for for ever: a failed writer (disk full ...) is never
        // ready again, and quitting waits for a save (2026-12-24)
        bool writeFailed = false;
        auto waitReady = [&]() -> bool {
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            while (![in isReadyForMoreMediaData])
            {
                if (writer.status != AVAssetWriterStatusWriting || juce::Time::getMillisecondCounterHiRes() - t0 > 30000.0)
                {
                    writeFailed = true;
                    return false;
                }
                juce::Thread::sleep(2);
            }
            return true;
        };

        // the recorded sound may go on after the camera stopped (owner 2026-12-10): the video lasts as long as the sound
        const double cameraTotal = total;
        total = std::max(total, minVideoSeconds);
        const double dur = std::max(0.1, total);
        CMSampleBufferRef scrNext = readScreen ? [so copyNextSampleBuffer] : nullptr, scrCur = nullptr;
        double scrFirst = scrNext != nullptr ? CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(scrNext)) : 0.0;
        double camFirst = -1.0, lastTc = -1.0;
        size_t part = 0; // 0 = the first camera file, n = later[n - 1]
        std::vector<uint8_t> scratch;
        // pictures where no camera has one (after the camera stopped early, between two camera files): the screen full
        // size, or black
        auto fillUntil = [&](double from, double to) {
            for (double tf = from; tf < to; tf += 1.0 / 30.0)
            {
                const auto fate = ampsurd::video::fateAt(cuts, tf);
                if (fate == ampsurd::video::Fate::drop) continue;
                const double ts = tf - o.offsetSeconds;
                while (scrNext != nullptr && (CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(scrNext)) - scrFirst) * rate <= ts)
                {
                    if (scrCur != nullptr) CFRelease(scrCur);
                    scrCur = scrNext;
                    scrNext = [so copyNextSampleBuffer];
                }
                CVPixelBufferRef outPb = nullptr;
                if (CVPixelBufferPoolCreatePixelBuffer(nullptr, ad.pixelBufferPool, &outPb) != kCVReturnSuccess || outPb == nullptr) continue;
                CVPixelBufferLockBaseAddress(outPb, 0);
                auto* dst = (uint8_t*) CVPixelBufferGetBaseAddress(outPb);
                const size_t dp = CVPixelBufferGetBytesPerRow(outPb);
                for (int y = 0; y < h; ++y)
                {
                    auto* row = dst + (size_t) y * dp;
                    for (int x = 0; x < w; ++x) { row[x * 4] = 0; row[x * 4 + 1] = 0; row[x * 4 + 2] = 0; row[x * 4 + 3] = 255; }
                }
                CVImageBufferRef spb = scrCur != nullptr ? CMSampleBufferGetImageBuffer(scrCur) : nullptr;
                if (fate == ampsurd::video::Fate::keep && spb != nullptr && ts >= 0.0)
                {
                    CVPixelBufferLockBaseAddress(spb, kCVPixelBufferLock_ReadOnly);
                    ampsurd::screen::drawFullBgra(dst, w, h, (int) dp, (const uint8_t*) CVPixelBufferGetBaseAddress(spb), (int) CVPixelBufferGetWidth(spb),
                                                  (int) CVPixelBufferGetHeight(spb), (int) CVPixelBufferGetBytesPerRow(spb));
                    CVPixelBufferUnlockBaseAddress(spb, kCVPixelBufferLock_ReadOnly);
                }
                CVPixelBufferUnlockBaseAddress(outPb, 0);
                if (!waitReady()) { CVPixelBufferRelease(outPb); return; }
                if (![ad appendPixelBuffer: outPb withPresentationTime: CMTimeMakeWithSeconds(ampsurd::video::outputTime(cuts, tf), 600)]) writeFailed = true;
                CVPixelBufferRelease(outPb);
                if (writeFailed) return;
                if (progress) progress((float) juce::jlimit(0.0, 1.0, tf / dur));
            }
        };
        for (;;)
        {
            CMSampleBufferRef cs = part == 0 ? [co copyNextSampleBuffer] : [later[part - 1].out copyNextSampleBuffer];
            if (cs == nullptr)
            {
                if (part < later.size()) { ++part; continue; }
                break;
            }
            CVImageBufferRef cpb = CMSampleBufferGetImageBuffer(cs);
            const double pts = CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(cs));
            double tc = 0.0;
            if (part == 0)
            {
                if (camFirst < 0.0) camFirst = pts;
                tc = (pts - camFirst) * rate;
            }
            else
            {
                auto& lp = later[part - 1];
                if (lp.first < 0.0) lp.first = pts;
                tc = lp.start + (pts - lp.first) * rate;
            }
            // the next camera has taken over
            if (part < later.size() && tc >= later[part].start) { CFRelease(cs); ++part; continue; }
            if (tc <= lastTc) { CFRelease(cs); continue; }
            if (lastTc >= 0.0 && tc - lastTc > 0.5) fillUntil(lastTc + 1.0 / 30.0, tc); // the camera was lost and came back
            lastTc = tc;
            const auto fate = ampsurd::video::fateAt(cuts, tc);
            if (fate == ampsurd::video::Fate::drop)
            {
                CFRelease(cs);
                if (progress) progress((float) juce::jlimit(0.0, 1.0, tc / dur));
                continue;
            }
            // the newest screen frame at this moment
            const double ts = tc - o.offsetSeconds;
            while (scrNext != nullptr && (CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(scrNext)) - scrFirst) * rate <= ts)
            {
                if (scrCur != nullptr) CFRelease(scrCur);
                scrCur = scrNext;
                scrNext = [so copyNextSampleBuffer];
            }
            CVPixelBufferRef outPb = nullptr;
            if (cpb != nullptr && CVPixelBufferPoolCreatePixelBuffer(nullptr, ad.pixelBufferPool, &outPb) == kCVReturnSuccess && outPb != nullptr)
            {
                CVPixelBufferLockBaseAddress(cpb, kCVPixelBufferLock_ReadOnly);
                CVPixelBufferLockBaseAddress(outPb, 0);
                auto* dst = (uint8_t*) CVPixelBufferGetBaseAddress(outPb);
                const size_t dp = CVPixelBufferGetBytesPerRow(outPb), sp = CVPixelBufferGetBytesPerRow(cpb);
                const auto* src = (const uint8_t*) CVPixelBufferGetBaseAddress(cpb);
                const int sw = (int) CVPixelBufferGetWidth(cpb), sh = (int) CVPixelBufferGetHeight(cpb);
                const int ai = fate == ampsurd::video::Fate::keep ? ampsurd::video::angleAt(edit.uses, tc) : -1;
                AngleReader* ar = ai >= 0 && ai < (int) angles.size() ? angles[(size_t) ai].get() : nullptr;
                if (ar != nullptr && !ar->pictureAt(tc - edit.angles[(size_t) ai].start)) ar = nullptr;
                if (ar != nullptr)
                {
                    // another picture here: fitted into the saved picture (centred, black around)
                    for (int y = 0; y < h; ++y)
                    {
                        auto* row = dst + (size_t) y * dp;
                        for (int x = 0; x < w; ++x) { row[x * 4] = 0; row[x * 4 + 1] = 0; row[x * 4 + 2] = 0; row[x * 4 + 3] = 255; }
                    }
                    const auto r = ampsurd::screen::fitInArea({ 0, 0, w, h }, ar->uw, ar->uh);
                    if (r.getWidth() >= 2 && r.getHeight() >= 2)
                        ampsurd::screen::scaleBilinear(ar->upright.data(), ar->uw, ar->uh, ar->uw * 4, dst + (size_t) r.getY() * dp + (size_t) r.getX() * 4,
                                                       r.getWidth(), r.getHeight(), (int) dp, 4);
                }
                else if (fate == ampsurd::video::Fate::black)
                {
                    for (int y = 0; y < h; ++y)
                    {
                        auto* row = dst + (size_t) y * dp;
                        for (int x = 0; x < w; ++x) { row[x * 4] = 0; row[x * 4 + 1] = 0; row[x * 4 + 2] = 0; row[x * 4 + 3] = 255; }
                    }
                }
                else if (part > 0)
                {
                    // a later camera: fitted into the picture (centred, black around)
                    for (int y = 0; y < h; ++y)
                    {
                        auto* row = dst + (size_t) y * dp;
                        for (int x = 0; x < w; ++x) { row[x * 4] = 0; row[x * 4 + 1] = 0; row[x * 4 + 2] = 0; row[x * 4 + 3] = 255; }
                    }
                    const auto r = ampsurd::screen::fitInArea({ 0, 0, w, h }, sw, sh);
                    if (r.getWidth() >= 2 && r.getHeight() >= 2)
                        ampsurd::screen::scaleBilinear(src, sw, sh, (int) sp, dst + (size_t) r.getY() * dp + (size_t) r.getX() * 4, r.getWidth(), r.getHeight(),
                                                       (int) dp, 4);
                }
                else if (w != cw0 || h != ch0)
                    ampsurd::screen::scaleBilinear(src, sw, sh, (int) sp, dst, w, h, (int) dp, 4);
                else
                {
                    const int ch = std::min(h, sh), cw = std::min(w, sw);
                    for (int y = 0; y < ch; ++y) memcpy(dst + (size_t) y * dp, src + (size_t) y * sp, (size_t) cw * 4);
                }
                CVPixelBufferUnlockBaseAddress(cpb, kCVPixelBufferLock_ReadOnly);
                const auto key = ampsurd::screen::boxAt(o.keys, tc);
                CVImageBufferRef spb = scrCur != nullptr ? CMSampleBufferGetImageBuffer(scrCur) : nullptr;
                if (fate == ampsurd::video::Fate::keep && withScreen && (key.visible || key.swapped) && spb != nullptr && ts >= 0.0)
                {
                    // the screen box, or SWAP: the screen large and the camera in the box
                    CVPixelBufferLockBaseAddress(spb, kCVPixelBufferLock_ReadOnly);
                    ampsurd::screen::composeBgra(key, o.previewAspect, dst, w, h, (int) dp, (const uint8_t*) CVPixelBufferGetBaseAddress(spb),
                                                 (int) CVPixelBufferGetWidth(spb), (int) CVPixelBufferGetHeight(spb),
                                                 (int) CVPixelBufferGetBytesPerRow(spb), scratch);
                    CVPixelBufferUnlockBaseAddress(spb, kCVPixelBufferLock_ReadOnly);
                }
                CVPixelBufferUnlockBaseAddress(outPb, 0);
                if (waitReady()
                    && ![ad appendPixelBuffer: outPb withPresentationTime: CMTimeMakeWithSeconds(ampsurd::video::outputTime(cuts, tc), 600)])
                    writeFailed = true;
                CVPixelBufferRelease(outPb);
            }
            CFRelease(cs);
            if (writeFailed) break;
            if (progress) progress((float) juce::jlimit(0.0, 1.0, tc / dur));
        }
        if (total > cameraTotal) fillUntil(lastTc >= 0.0 ? lastTc + 1.0 / 30.0 : 0.0, total); // the camera stopped before the sound
        for (auto& lp : later) [lp.reader cancelReading];
        if (scrCur != nullptr) CFRelease(scrCur);
        if (scrNext != nullptr) CFRelease(scrNext);
        if (writeFailed || writer.status != AVAssetWriterStatusWriting)
        {
            // (the raw camera and screen files stay in Recordings/Takes)
            const juce::String why = writer.error != nil ? juce::String([[writer.error localizedDescription] UTF8String]) : juce::String("the disk may be full");
            [writer cancelWriting];
            return "Saving the video stopped: " + why + ". The recorded files are kept - free some disk space and save again.";
        }
        [in markAsFinished];
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        [writer finishWritingWithCompletionHandler: ^{ dispatch_semaphore_signal(done); }];
        dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
        dispatch_release(done);
        if (writer.status != AVAssetWriterStatusCompleted)
            error = "Combining the camera(s) and the screen failed" + (writer.error != nil ? ": " + juce::String([[writer.error localizedDescription] UTF8String]) : juce::String("."));
    }
    return error;
}
} // namespace

juce::String muxVideoToMp4(const juce::File& video, const juce::AudioBuffer<float>& audio, double sampleRate, double audioLeadSeconds,
                           const juce::File& out, const std::function<void(float)>& progress, const ampsurd::screen::Overlay* overlay,
                           const ampsurd::video::Edit* edit, double minVideoSeconds)
{
    const bool withScreen = overlay != nullptr && overlay->isUsed() && overlay->file.existsAsFile();
    const bool withCameras = overlay != nullptr && !overlay->cameraParts.empty();
    const bool withCuts = edit != nullptr && !edit->cuts.empty();
    const bool withAngles = edit != nullptr && !edit->uses.empty();
    juce::ignoreUnused(withScreen, withCameras, withAngles);
    // 1. camera(s) + screen box + cuts -> a temporary picture file (always: our H.264 with a keyframe every 2 s - the
    // camera's own file may have few; owner 2026-12-10), 2. that picture as it is + AMPSURD's sound -> the MP4
    const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AMPSURD video picture", ".mp4");
    const ampsurd::screen::Overlay none;
    auto err = composeScreenBox(video, overlay != nullptr ? *overlay : none, tmp, [&](float p) { if (progress) progress(p * 0.6f); },
                                edit != nullptr ? *edit : ampsurd::video::Edit {}, minVideoSeconds);
    if (err.isEmpty())
        err = muxPlain(tmp, audio, sampleRate, audioLeadSeconds, out, [&](float p) { if (progress) progress(0.6f + p * 0.4f); });
    else if (!withCuts) // (with cuts the sound is cut already: the uncut picture would not fit it)
        err = muxPlain(video, audio, sampleRate, audioLeadSeconds, out, progress).isEmpty()
                  ? juce::String() // saved without the box rather than not at all
                  : err;
    tmp.deleteFile();
    return err;
}
