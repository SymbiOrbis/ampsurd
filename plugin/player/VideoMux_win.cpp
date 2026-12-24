// Windows: MP4 from the camera file (picture, re-encoded to H.264) and AMPSURD's mix (sound, AAC) with
// Media Foundation (part of Windows: no extra libraries, no codec licences of our own).
#include "VideoMux.h"
#include "H264Win.h"

#ifndef NOMINMAX
  #define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>
#include <wrl/client.h>

#include <algorithm>
#include <climits>
#include <memory>
#include <vector>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "propsys.lib")

using Microsoft::WRL::ComPtr;

bool isVideoExportSupported() { return true; }

namespace
{
struct ComScope
{
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~ComScope() { if (SUCCEEDED(hr)) CoUninitialize(); }
};
struct MfScope
{
    HRESULT hr = MFStartup(MF_VERSION);
    ~MfScope() { if (SUCCEEDED(hr)) MFShutdown(); }
};
juce::String failed(const char* what, HRESULT hr)
{
    return juce::String(what) + " failed (error 0x" + juce::String::toHexString((juce::uint32) hr) + ").";
}
constexpr DWORD kVideo = (DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM;
constexpr UINT32 kAudioRate = 48000;
} // namespace

// an NV12 sample -> `out` (stride w, the UV plane right after the Y plane). planeH = the height the decoder's buffer
// really has (it can be padded, e.g. 1088 for 1080).
static bool copyNv12(IMFSample* sample, int w, int h, int planeH, std::vector<uint8_t>& out)
{
    ComPtr<IMFMediaBuffer> buf;
    if (FAILED(sample->ConvertToContiguousBuffer(&buf))) return false;
    out.resize((size_t) w * (size_t) h * 3 / 2);
    BYTE* base = nullptr;
    LONG pitch = 0;
    ComPtr<IMF2DBuffer> b2;
    ComPtr<IMF2DBuffer2> b22;
    bool locked2d = false;
    DWORD len = 0;
    BYTE* start = nullptr;
    // the buffer's real size tells its real plane height: decoders pad 1080 to 1088 without saying so in the
    // media type (0.9.20: the UV plane read 8 rows too early - a green band on top, the colours shifted down)
    if (SUCCEEDED(buf.As(&b22)) && SUCCEEDED(b22->Lock2DSize(MF2DBuffer_LockFlags_Read, &base, &pitch, &start, &len)) && pitch > 0)
    {
        locked2d = true;
        b2 = b22;
        if (len >= (DWORD) pitch * (DWORD) h * 3 / 2)
        {
            const int ph = (int) ((juce::uint64) len * 2 / 3 / (juce::uint64) pitch) & ~1;
            if (ph >= h && ph <= h + 32) planeH = std::max(planeH, ph);
        }
    }
    else if (SUCCEEDED(buf.As(&b2)) && SUCCEEDED(b2->Lock2D(&base, &pitch)) && pitch > 0)
        locked2d = true;
    else
    {
        if (FAILED(buf->Lock(&base, nullptr, &len))) return false;
        pitch = w;
        if (len >= (DWORD) (w * h * 3 / 2)) planeH = std::max(h, (int) (len * 2 / 3 / (DWORD) w));
    }
    planeH = std::max(planeH, h);
    for (int y = 0; y < h; ++y) memcpy(out.data() + (size_t) y * (size_t) w, base + (size_t) y * (size_t) pitch, (size_t) w);
    const BYTE* uv = base + (size_t) pitch * (size_t) planeH;
    for (int y = 0; y < h / 2; ++y)
        memcpy(out.data() + (size_t) w * (size_t) h + (size_t) y * (size_t) w, uv + (size_t) y * (size_t) pitch, (size_t) w);
    if (locked2d) b2->Unlock2D(); else buf->Unlock();
    return true;
}

// the screen recording, read along with the camera picture: the newest screen frame at a given camera time
// (also used for the camera files that took over when the camera was switched during the take)
namespace
{
struct ScreenReader
{
    ComPtr<IMFSourceReader> reader;
    int w = 0, h = 0, planeH = 0;
    std::vector<uint8_t> frame;   // the current screen picture (NV12, stride w)
    bool have = false, ended = false;
    LONGLONG first = -1;
    ComPtr<IMFSample> next;       // read ahead
    LONGLONG nextTime = 0;
    LONGLONG duration = 0;        // 100 ns (0 = not known)
    double start = 0.0;           // a camera file that took over: camera time of its first picture
    int rotation = 0;             // clockwise degrees to show it upright (phones), from the file
    LONGLONG haveTime = -1;       // the time of the picture in `frame`
    double rate = 1.0;            // file time -> camera video time (Overlay::clockRate; a phone video: 1)

    bool open(const juce::File& f)
    {
        ComPtr<IMFAttributes> ra;
        MFCreateAttributes(&ra, 1);
        ra->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
        if (FAILED(MFCreateSourceReaderFromURL(f.getFullPathName().toWideCharPointer(), ra.Get(), &reader))) return false;
        reader->SetStreamSelection((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
        reader->SetStreamSelection(kVideo, TRUE);
        ComPtr<IMFMediaType> native;
        if (FAILED(reader->GetNativeMediaType(kVideo, 0, &native))) return false;
        UINT32 nw = 0, nh = 0;
        MFGetAttributeSize(native.Get(), MF_MT_FRAME_SIZE, &nw, &nh);
        rotation = (int) MFGetAttributeUINT32(native.Get(), MF_MT_VIDEO_ROTATION, 0);
        w = (int) (nw & ~1u);
        h = (int) (nh & ~1u);
        if (w < 16 || h < 16) return false;
        ComPtr<IMFMediaType> t;
        MFCreateMediaType(&t);
        t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        t->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
        MFSetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, (UINT32) w, (UINT32) h);
        if (FAILED(reader->SetCurrentMediaType(kVideo, nullptr, t.Get()))) return false;
        planeH = h;
        ComPtr<IMFMediaType> cur;
        if (SUCCEEDED(reader->GetCurrentMediaType(kVideo, &cur)))
        {
            UINT32 cw = 0, ch = 0;
            MFGetAttributeSize(cur.Get(), MF_MT_FRAME_SIZE, &cw, &ch);
            if ((int) ch >= h) planeH = (int) ch;
        }
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(reader->GetPresentationAttribute((DWORD) MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &v)))
            duration = (LONGLONG) v.uhVal.QuadPart;
        PropVariantClear(&v);
        readNext();
        return true;
    }
    void readNext()
    {
        next.Reset();
        for (;;)
        {
            DWORD flags = 0;
            LONGLONG ts = 0;
            ComPtr<IMFSample> s;
            if (FAILED(reader->ReadSample(kVideo, 0, nullptr, &flags, &ts, &s)) || (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0) { ended = true; return; }
            if (s == nullptr) continue;
            if (first < 0) first = ts;
            next = s;
            nextTime = (LONGLONG) ((double) (ts - first) * rate);
            return;
        }
    }
    // the screen picture at screen time t (100 ns from its first frame); false = none yet
    bool at(LONGLONG t)
    {
        while (!ended && next != nullptr && nextTime <= t)
        {
            if (copyNv12(next.Get(), w, h, planeH, frame)) { have = true; haveTime = nextTime; }
            readNext();
        }
        return have;
    }
};

// ANGLES (VIDEO TRACK phases 2 + 3): another picture of the take, read where it is shown. Far ahead: it seeks.
struct AngleReader
{
    ScreenReader r;
    std::vector<uint8_t> upright; // the picture turned upright (NV12, stride uw)
    int uw = 0, uh = 0;
    std::vector<uint8_t> rotY, rotUV;

    // the picture at the angle's own time `local` (seconds from its first picture); false = none there
    bool pictureAt(double local)
    {
        if (local < 0.0) return false;
        const auto t = (LONGLONG) (local * 1.0e7);
        if (!r.ended && r.next != nullptr && t - r.nextTime > 30000000LL)
        {
            // more than 3 s ahead: jump (to a second before it; the decoder starts at the key picture before)
            PROPVARIANT pos;
            InitPropVariantFromInt64(r.first + (LONGLONG) ((double) std::max<LONGLONG>(0, t - 10000000LL) / r.rate), &pos); // (file time)
            if (SUCCEEDED(r.reader->SetCurrentPosition(GUID_NULL, pos))) r.readNext();
            PropVariantClear(&pos);
        }
        if (!r.at(t) || t - r.haveTime > 5000000LL) return false; // its end passed (half a second): the camera again
        const int rot = ((r.rotation % 360) + 360) % 360;
        if (rot == 0)
        {
            uw = r.w;
            uh = r.h;
            upright = r.frame;
            return true;
        }
        int yw = 0, yh = 0, cw = 0, chh = 0;
        ampsurd::video::rotatePlane(r.frame.data(), r.w, r.h, r.w, 1, rot, rotY, yw, yh);
        ampsurd::video::rotatePlane(r.frame.data() + (size_t) r.w * (size_t) r.h, r.w / 2, r.h / 2, r.w, 2, rot, rotUV, cw, chh);
        uw = yw;
        uh = yh;
        upright.resize((size_t) uw * uh * 3 / 2);
        memcpy(upright.data(), rotY.data(), (size_t) uw * uh);
        // (the UV plane: cw x chh pairs, stride cw * 2 = uw)
        memcpy(upright.data() + (size_t) uw * uh, rotUV.data(), std::min(rotUV.size(), upright.size() - (size_t) uw * uh));
        return true;
    }
};

// an NV12 picture fitted (centred, black around) into an NV12 canvas of cw x ch
void fitNv12(const uint8_t* src, int sw, int sh, std::vector<uint8_t>& canvas, int cw, int ch)
{
    canvas.assign((size_t) cw * ch, 16);
    canvas.resize((size_t) cw * ch * 3 / 2, 128);
    const auto r = ampsurd::screen::fitInArea({ 0, 0, cw, ch }, sw, sh);
    if (r.getWidth() < 2 || r.getHeight() < 2) return;
    ampsurd::screen::scaleBilinear(src, sw, sh, sw, canvas.data() + (size_t) r.getY() * cw + (size_t) r.getX(), r.getWidth(), r.getHeight(), cw, 1);
    ampsurd::screen::scaleBilinear(src + (size_t) sw * sh, sw / 2, sh / 2, sw, canvas.data() + (size_t) cw * ch + (size_t) (r.getY() / 2) * cw + (size_t) r.getX(),
                                   r.getWidth() / 2, r.getHeight() / 2, cw, 2);
}
} // namespace

juce::String muxVideoToMp4(const juce::File& video, const juce::AudioBuffer<float>& audio, double sampleRate, double audioLeadSeconds,
                           const juce::File& out, const std::function<void(float)>& progress, const ampsurd::screen::Overlay* overlay,
                           const ampsurd::video::Edit* edit, double minVideoSeconds)
{
    // CUTS (VIDEO TRACK): frames cut with the sound are left out (the rest moves up), picture-only cuts are black
    const std::vector<ampsurd::video::Cut> cuts = edit != nullptr ? edit->cuts : std::vector<ampsurd::video::Cut> {};
    const std::vector<ampsurd::video::Use> uses = edit != nullptr ? edit->uses : std::vector<ampsurd::video::Use> {};
    ComScope com;
    MfScope mf;
    if (FAILED(mf.hr)) return failed("Starting Media Foundation", mf.hr);

    // 1. the camera file, decoded to NV12 (what the H.264 encoder takes)
    ComPtr<IMFAttributes> ra;
    MFCreateAttributes(&ra, 1);
    ra->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    ComPtr<IMFSourceReader> reader;
    HRESULT hr = MFCreateSourceReaderFromURL(video.getFullPathName().toWideCharPointer(), ra.Get(), &reader);
    if (FAILED(hr)) return failed("Reading the camera file", hr);
    reader->SetStreamSelection((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
    reader->SetStreamSelection(kVideo, TRUE);
    ComPtr<IMFMediaType> native;
    hr = reader->GetNativeMediaType(kVideo, 0, &native);
    if (FAILED(hr)) return failed("Reading the picture format", hr);
    UINT32 w = 0, h = 0, fn = 30, fd = 1;
    MFGetAttributeSize(native.Get(), MF_MT_FRAME_SIZE, &w, &h);
    if (FAILED(MFGetAttributeRatio(native.Get(), MF_MT_FRAME_RATE, &fn, &fd)) || fn == 0 || fd == 0) { fn = 30; fd = 1; }
    // camera WMV files often carry no real frame rate (the ASF time base, 1000 fps, was seen on the owner's
    // camera; the frames come at ~30 fps). The H.264 encoder rejects such rates: use 30 fps for anything
    // outside 5..120 (the frames keep their own time stamps, so the timing stays right).
    if ((double) fn / (double) fd < 5.0 || (double) fn / (double) fd > 120.0) { fn = 30; fd = 1; }
    w &= ~1u; // H.264: even sizes
    h &= ~1u;
    if (w == 0 || h == 0) return "The camera file has no picture.";
    ComPtr<IMFMediaType> nv12;
    MFCreateMediaType(&nv12);
    nv12->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    nv12->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    nv12->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    MFSetAttributeSize(nv12.Get(), MF_MT_FRAME_SIZE, w, h);
    MFSetAttributeRatio(nv12.Get(), MF_MT_FRAME_RATE, fn, fd);
    MFSetAttributeRatio(nv12.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    hr = reader->SetCurrentMediaType(kVideo, nullptr, nv12.Get());
    if (FAILED(hr)) return failed("Decoding the camera file", hr);
    int camPlaneH = (int) h;
    {
        ComPtr<IMFMediaType> cur;
        if (SUCCEEDED(reader->GetCurrentMediaType(kVideo, &cur)))
        {
            UINT32 cw = 0, ch = 0;
            MFGetAttributeSize(cur.Get(), MF_MT_FRAME_SIZE, &cw, &ch);
            if (ch >= h) camPlaneH = (int) ch;
        }
    }
    // SCREEN BOX: the screen recording drawn into the camera picture (only when the box is shown at some moment)
    std::unique_ptr<ScreenReader> screen;
    // (also when the box was never shown: after the camera stopped early, the screen is shown full size)
    if (overlay != nullptr && overlay->file.existsAsFile())
    {
        screen = std::make_unique<ScreenReader>();
        screen->rate = overlay->clockRate;
        if (!screen->open(overlay->file)) screen.reset(); // without the box rather than no video
    }
    std::vector<uint8_t> composed, scratch, big;
    // SWAP somewhere: the saved picture bigger than the camera's (the screen keeps its detail), the camera scaled up
    const auto os = ampsurd::screen::outputSize((int) w, (int) h, screen != nullptr && overlay->isUsed() ? overlay : nullptr, screen != nullptr ? screen->h : 0);
    const UINT32 ow = (UINT32) os.x, oh = (UINT32) os.y;
    const bool upscale = screen != nullptr && (ow != w || oh != h);
    if (upscale) big.assign((size_t) ow * oh * 3 / 2, 0);
    LONGLONG duration = 0; // 100 ns units
    {
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(reader->GetPresentationAttribute((DWORD) MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &v)))
            duration = (LONGLONG) v.uhVal.QuadPart;
        PropVariantClear(&v);
    }
    // the camera's file runs on the computer's clock: in camera video time (the sound's clock) it is clockRate longer
    const double clockRate = overlay != nullptr ? overlay->clockRate : 1.0;
    duration = (LONGLONG) ((double) duration * clockRate);
    // the camera switched during the take: the later camera files, each from its own first picture on, fitted into
    // the first camera's picture size (an unreadable one is left out: the previous camera goes on)
    std::vector<std::unique_ptr<ScreenReader>> later;
    if (overlay != nullptr)
        for (const auto& cp : overlay->cameraParts)
        {
            auto pr = std::make_unique<ScreenReader>();
            pr->rate = clockRate;
            if (!cp.file.existsAsFile() || !pr->open(cp.file) || pr->next == nullptr) continue;
            pr->start = cp.start;
            if (pr->duration > 0) duration = std::max(duration, (LONGLONG) (cp.start * 1.0e7) + (LONGLONG) ((double) pr->duration * clockRate));
            later.push_back(std::move(pr));
        }
    // the recorded sound may go on after the camera stopped (owner 2026-12-10): the video lasts as long as the sound
    const LONGLONG cameraDuration = duration;
    if (minVideoSeconds > 0.0) duration = std::max(duration, (LONGLONG) (minVideoSeconds * 1.0e7));
    std::vector<uint8_t> partPic, canvas, blackPic, anglePic, fillPic;
    // the other pictures (second camera, re-filmed parts, phone videos) that are shown somewhere
    std::vector<std::unique_ptr<AngleReader>> angles;
    if (edit != nullptr)
        for (size_t i = 0; i < edit->angles.size(); ++i)
        {
            bool used = false;
            for (const auto& u : uses) used = used || u.angle == (int) i;
            std::unique_ptr<AngleReader> ar;
            if (used && edit->angles[i].file.existsAsFile())
            {
                ar = std::make_unique<AngleReader>();
                // (a second camera and re-filmed parts run on the computer's clock too; a phone video lined up by its sound not)
                ar->r.rate = edit->angles[i].kind == ampsurd::video::Angle::imported ? 1.0 : clockRate;
                if (!ar->r.open(edit->angles[i].file)) ar.reset(); // unreadable: the camera is shown there
            }
            angles.push_back(std::move(ar));
        }

    // 2. the MP4 writer: H.264 + AAC. High profile and a keyframe every 2 s (owner 2026-12-10: one keyframe for the
    // whole video made editors freeze); the encoder's default profile if it does not take High
    ComPtr<IMFSinkWriter> writer;
    DWORD vStream = 0;
    const double outFps = (double) fn / (double) fd;
    for (const UINT32 profile : { ampsurd::h264::kProfileHigh, 0u })
    {
        writer.Reset();
        out.deleteFile();
        ComPtr<IMFAttributes> wa;
        MFCreateAttributes(&wa, 1);
        wa->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
        hr = MFCreateSinkWriterFromURL(out.getFullPathName().toWideCharPointer(), nullptr, wa.Get(), &writer);
        if (FAILED(hr)) return failed("Creating the MP4 file", hr);
        ComPtr<IMFMediaType> vOut;
        MFCreateMediaType(&vOut);
        vOut->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        vOut->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        vOut->SetUINT32(MF_MT_AVG_BITRATE, std::max<UINT32>(2000000, ow * oh * 6)); // ~5.5 Mbit/s at 720p, ~12 at 1080p
        vOut->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(vOut.Get(), MF_MT_FRAME_SIZE, ow, oh);
        MFSetAttributeRatio(vOut.Get(), MF_MT_FRAME_RATE, fn, fd);
        MFSetAttributeRatio(vOut.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        ampsurd::h264::describe(vOut.Get(), outFps, profile);
        hr = writer->AddStream(vOut.Get(), &vStream);
        if (FAILED(hr))
        {
            if (profile != 0) continue;
            return failed("Setting up the H.264 picture", hr);
        }
        ComPtr<IMFMediaType> nv12In; // what the writer gets: the camera's size, or the bigger one
        MFCreateMediaType(&nv12In);
        nv12->CopyAllItems(nv12In.Get());
        MFSetAttributeSize(nv12In.Get(), MF_MT_FRAME_SIZE, ow, oh);
        hr = writer->SetInputMediaType(vStream, nv12In.Get(), nullptr);
        if (FAILED(hr))
        {
            if (profile != 0) continue;
            return failed("Connecting the picture to H.264", hr);
        }
        ampsurd::h264::setKeyframes(writer.Get(), vStream, outFps);
        break;
    }

    ComPtr<IMFMediaType> aOut, aIn;
    MFCreateMediaType(&aOut);
    aOut->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    aOut->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
    aOut->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    aOut->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kAudioRate);
    aOut->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
    aOut->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000); // 192 kbit/s
    MFCreateMediaType(&aIn);
    aIn->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    aIn->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    aIn->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    aIn->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kAudioRate);
    aIn->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
    aIn->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
    aIn->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, kAudioRate * 4);
    DWORD aStream = 0;
    hr = writer->AddStream(aOut.Get(), &aStream);
    if (FAILED(hr)) return failed("Setting up the AAC sound", hr);
    hr = writer->SetInputMediaType(aStream, aIn.Get(), nullptr);
    if (FAILED(hr)) return failed("Connecting the sound to AAC", hr);
    hr = writer->BeginWriting();
    if (FAILED(hr)) return failed("Starting the MP4 file", hr);

    // 3. the sound at 48 kHz on the video's timeline (audioLeadSeconds after frame 0)
    const double ratio = sampleRate / (double) kAudioRate;
    const int resampledLen = (int) std::floor((double) audio.getNumSamples() / ratio);
    juce::AudioBuffer<float> rs(2, std::max(1, resampledLen));
    rs.clear();
    for (int c = 0; c < 2; ++c)
    {
        juce::LagrangeInterpolator li;
        li.process(ratio, audio.getReadPointer(juce::jmin(c, audio.getNumChannels() - 1)), rs.getWritePointer(c), resampledLen);
    }
    const LONGLONG outDuration = duration > 0 ? (LONGLONG) (ampsurd::video::outputTime(cuts, (double) duration / 1.0e7) * 1.0e7) : 0;
    const LONGLONG totalFrames = outDuration > 0 ? outDuration * (LONGLONG) kAudioRate / 10000000LL
                                              : (LONGLONG) resampledLen + (LONGLONG) (audioLeadSeconds * kAudioRate);
    const LONGLONG leadFrames = (LONGLONG) std::llround(audioLeadSeconds * kAudioRate);
    LONGLONG audioDone = 0;
    auto writeAudioUntil = [&](LONGLONG until100ns) -> HRESULT {
        constexpr LONGLONG chunk = 1024;
        while (audioDone < totalFrames && audioDone * 10000000LL / kAudioRate < until100ns)
        {
            const LONGLONG n = std::min(chunk, totalFrames - audioDone);
            ComPtr<IMFMediaBuffer> buf;
            HRESULT r = MFCreateMemoryBuffer((DWORD) (n * 4), &buf);
            if (FAILED(r)) return r;
            BYTE* data = nullptr;
            buf->Lock(&data, nullptr, nullptr);
            auto* pcm = reinterpret_cast<int16_t*>(data);
            for (LONGLONG i = 0; i < n; ++i)
            {
                const LONGLONG src = audioDone + i - leadFrames;
                for (int c = 0; c < 2; ++c)
                {
                    const float v = (src >= 0 && src < resampledLen) ? rs.getSample(c, (int) src) : 0.0f;
                    pcm[i * 2 + c] = (int16_t) juce::jlimit(-32768, 32767, (int) std::lround(v * 32767.0f));
                }
            }
            buf->Unlock();
            buf->SetCurrentLength((DWORD) (n * 4));
            ComPtr<IMFSample> s;
            MFCreateSample(&s);
            s->AddBuffer(buf.Get());
            s->SetSampleTime(audioDone * 10000000LL / kAudioRate);
            s->SetSampleDuration(n * 10000000LL / kAudioRate);
            r = writer->WriteSample(aStream, s.Get());
            if (FAILED(r)) return r;
            audioDone += n;
        }
        return S_OK;
    };

    // pictures where no camera has one (after the camera stopped early, between two camera files): the screen full size,
    // or black - one every picture time, with the sound alongside
    const LONGLONG frameDur = std::max<LONGLONG>(1, (LONGLONG) (10000000.0 * (double) fd / (double) fn));
    auto fillUntil = [&](LONGLONG from, LONGLONG to) -> HRESULT {
        for (LONGLONG ft = from; ft < to; ft += frameDur)
        {
            const double tc = (double) ft / 1.0e7;
            const auto fate = ampsurd::video::fateAt(cuts, tc);
            if (fate == ampsurd::video::Fate::drop) continue;
            fillPic.assign((size_t) ow * oh, 16);
            fillPic.resize((size_t) ow * oh * 3 / 2, 128);
            if (fate == ampsurd::video::Fate::keep && screen != nullptr)
            {
                const LONGLONG st = (LONGLONG) ((tc - overlay->offsetSeconds) * 1.0e7);
                if (st >= 0 && screen->at(st))
                    ampsurd::screen::drawFullNv12(fillPic.data(), (int) ow, fillPic.data() + (size_t) ow * oh, (int) ow, (int) ow, (int) oh, screen->frame.data(),
                                                  screen->w, screen->frame.data() + (size_t) screen->w * screen->h, screen->w, screen->w, screen->h);
            }
            ComPtr<IMFMediaBuffer> nb;
            HRESULT r = MFCreateMemoryBuffer((DWORD) fillPic.size(), &nb);
            if (FAILED(r)) return r;
            BYTE* d = nullptr;
            nb->Lock(&d, nullptr, nullptr);
            memcpy(d, fillPic.data(), fillPic.size());
            nb->Unlock();
            nb->SetCurrentLength((DWORD) fillPic.size());
            ComPtr<IMFSample> ns;
            MFCreateSample(&ns);
            ns->AddBuffer(nb.Get());
            const LONGLONG outT = cuts.empty() ? ft : (LONGLONG) (ampsurd::video::outputTime(cuts, tc) * 1.0e7);
            ns->SetSampleTime(outT);
            ns->SetSampleDuration(frameDur);
            r = writeAudioUntil(outT + 5000000LL);
            if (FAILED(r)) return r;
            r = writer->WriteSample(vStream, ns.Get());
            if (FAILED(r)) return r;
            if (progress && duration > 0) progress((float) juce::jlimit(0.0, 1.0, (double) ft / (double) duration));
        }
        return S_OK;
    };

    // 4. picture frames (re-timed from 0) with the sound written alongside
    LONGLONG first = -1, lastT = -1;
    size_t part = 0; // 0 = the first camera file, n = later[n - 1]
    auto partStart = [&](size_t n) { return n == 0 ? (LONGLONG) 0 : (LONGLONG) (later[n - 1]->start * 1.0e7); };
    for (;;)
    {
        ComPtr<IMFSample> s;
        LONGLONG t = 0;
        if (part == 0)
        {
            DWORD flags = 0;
            LONGLONG ts = 0;
            hr = reader->ReadSample(kVideo, 0, nullptr, &flags, &ts, &s);
            if (FAILED(hr)) return failed("Reading a picture frame", hr);
            if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
            {
                if (later.empty()) break;
                part = 1;
                continue;
            }
            if (s == nullptr) continue;
            if (first < 0) first = ts;
            t = (LONGLONG) ((double) (ts - first) * clockRate);
        }
        else
        {
            auto& pr = *later[part - 1];
            if (pr.ended || pr.next == nullptr)
            {
                if (part < later.size()) { ++part; continue; }
                break;
            }
            ComPtr<IMFSample> src = pr.next;
            t = partStart(part) + pr.nextTime;
            pr.readNext();
            if (part < later.size() && t >= partStart(part + 1)) { ++part; continue; }
            if (t <= lastT) continue;
            // this camera's picture, fitted (centred, black around) into the first camera's size
            if (!copyNv12(src.Get(), pr.w, pr.h, pr.planeH, partPic)) continue;
            canvas.assign((size_t) w * h, 16);
            canvas.resize((size_t) w * h * 3 / 2, 128);
            const auto r = ampsurd::screen::fitInArea({ 0, 0, (int) w, (int) h }, pr.w, pr.h);
            if (r.getWidth() >= 2 && r.getHeight() >= 2)
            {
                ampsurd::screen::scaleBilinear(partPic.data(), pr.w, pr.h, pr.w, canvas.data() + (size_t) r.getY() * w + (size_t) r.getX(), r.getWidth(),
                                               r.getHeight(), (int) w, 1);
                ampsurd::screen::scaleBilinear(partPic.data() + (size_t) pr.w * pr.h, pr.w / 2, pr.h / 2, pr.w,
                                               canvas.data() + (size_t) w * h + (size_t) (r.getY() / 2) * w + (size_t) r.getX(), r.getWidth() / 2,
                                               r.getHeight() / 2, (int) w, 2);
            }
            ComPtr<IMFMediaBuffer> nb;
            if (FAILED(MFCreateMemoryBuffer((DWORD) canvas.size(), &nb))) continue;
            BYTE* d = nullptr;
            nb->Lock(&d, nullptr, nullptr);
            memcpy(d, canvas.data(), canvas.size());
            nb->Unlock();
            nb->SetCurrentLength((DWORD) canvas.size());
            MFCreateSample(&s);
            s->AddBuffer(nb.Get());
            LONGLONG dur = 0;
            if (SUCCEEDED(src->GetSampleDuration(&dur))) s->SetSampleDuration(dur);
        }
        // the next camera has taken over
        if (part < later.size() && t >= partStart(part + 1)) { part = part + 1; continue; }
        if (t <= lastT) continue;
        // no camera picture for more than half a second (the camera was lost and came back): filled
        if (lastT >= 0 && t - lastT > 5000000LL)
        {
            hr = fillUntil(lastT + frameDur, t);
            if (FAILED(hr)) return failed("Writing a picture frame", hr);
        }
        lastT = t;
        const auto fate = ampsurd::video::fateAt(cuts, (double) t / 1.0e7);
        if (fate == ampsurd::video::Fate::drop)
        {
            if (progress && duration > 0) progress((float) juce::jlimit(0.0, 1.0, (double) t / (double) duration));
            continue;
        }
        if (fate == ampsurd::video::Fate::black)
        {
            // a black picture at the saved video's size (NV12: Y 16, UV 128)
            if (blackPic.empty())
            {
                blackPic.assign((size_t) ow * oh, 16);
                blackPic.resize((size_t) ow * oh * 3 / 2, 128);
            }
            ComPtr<IMFMediaBuffer> nb;
            if (FAILED(MFCreateMemoryBuffer((DWORD) blackPic.size(), &nb))) continue;
            BYTE* d = nullptr;
            nb->Lock(&d, nullptr, nullptr);
            memcpy(d, blackPic.data(), blackPic.size());
            nb->Unlock();
            nb->SetCurrentLength((DWORD) blackPic.size());
            ComPtr<IMFSample> ns;
            MFCreateSample(&ns);
            ns->AddBuffer(nb.Get());
            LONGLONG dur = 0;
            if (SUCCEEDED(s->GetSampleDuration(&dur))) ns->SetSampleDuration(dur);
            s = ns;
        }
        else if (const int ai = ampsurd::video::angleAt(uses, (double) t / 1.0e7);
                 ai >= 0 && ai < (int) angles.size() && angles[(size_t) ai] != nullptr
                 && angles[(size_t) ai]->pictureAt((double) t / 1.0e7 - edit->angles[(size_t) ai].start))
        {
            // another picture here: fitted into the saved video's picture, the screen box over it as over the camera
            auto& ar = *angles[(size_t) ai];
            fitNv12(ar.upright.data(), ar.uw, ar.uh, anglePic, (int) ow, (int) oh);
            if (screen != nullptr)
            {
                const double tc = (double) t / 1.0e7;
                const auto key = ampsurd::screen::boxAt(overlay->keys, tc);
                const LONGLONG st = (LONGLONG) ((tc - overlay->offsetSeconds) * 1.0e7);
                if (st >= 0 && screen->at(st) && (key.visible || key.swapped))
                    ampsurd::screen::composeNv12(key, overlay->previewAspect, anglePic.data(), (int) ow, (int) oh, screen->frame.data(), screen->w, screen->h, scratch);
            }
            ComPtr<IMFMediaBuffer> nb;
            if (FAILED(MFCreateMemoryBuffer((DWORD) anglePic.size(), &nb))) continue;
            BYTE* d = nullptr;
            nb->Lock(&d, nullptr, nullptr);
            memcpy(d, anglePic.data(), anglePic.size());
            nb->Unlock();
            nb->SetCurrentLength((DWORD) anglePic.size());
            ComPtr<IMFSample> ns;
            MFCreateSample(&ns);
            ns->AddBuffer(nb.Get());
            LONGLONG dur = 0;
            if (SUCCEEDED(s->GetSampleDuration(&dur))) ns->SetSampleDuration(dur);
            s = ns;
        }
        else if (screen != nullptr)
        {
            const double tc = (double) t / 1.0e7;
            const auto key = ampsurd::screen::boxAt(overlay->keys, tc);
            const LONGLONG st = (LONGLONG) ((tc - overlay->offsetSeconds) * 1.0e7);
            // (screen->at() reads the screen file up to this moment; always, so it keeps up)
            const bool haveScreen = st >= 0 && screen->at(st);
            auto replaceWith = [&](const std::vector<uint8_t>& pic) {
                ComPtr<IMFMediaBuffer> nb;
                if (FAILED(MFCreateMemoryBuffer((DWORD) pic.size(), &nb))) return;
                BYTE* d = nullptr;
                nb->Lock(&d, nullptr, nullptr);
                memcpy(d, pic.data(), pic.size());
                nb->Unlock();
                nb->SetCurrentLength((DWORD) pic.size());
                ComPtr<IMFSample> ns;
                MFCreateSample(&ns);
                ns->AddBuffer(nb.Get());
                LONGLONG dur = 0;
                if (SUCCEEDED(s->GetSampleDuration(&dur))) ns->SetSampleDuration(dur);
                s = ns;
            };
            if (upscale)
            {
                // every frame at the bigger size: the camera scaled up smoothly, then the screen / box at full detail
                if (copyNv12(s.Get(), (int) w, (int) h, camPlaneH, composed))
                {
                    const size_t cy = (size_t) w * h, by = (size_t) ow * oh;
                    ampsurd::screen::scaleBilinear(composed.data(), (int) w, (int) h, (int) w, big.data(), (int) ow, (int) oh, (int) ow, 1);
                    ampsurd::screen::scaleBilinear(composed.data() + cy, (int) w / 2, (int) h / 2, (int) w, big.data() + by, (int) ow / 2, (int) oh / 2,
                                                   (int) ow, 2);
                    if ((key.visible || key.swapped) && haveScreen)
                        ampsurd::screen::composeNv12(key, overlay->previewAspect, big.data(), (int) ow, (int) oh, screen->frame.data(), screen->w,
                                                     screen->h, scratch);
                }
                replaceWith(big); // (a frame that could not be read: the previous picture again)
            }
            else if ((key.visible || key.swapped) && haveScreen && copyNv12(s.Get(), (int) w, (int) h, camPlaneH, composed)
                     && ampsurd::screen::composeNv12(key, overlay->previewAspect, composed.data(), (int) w, (int) h, screen->frame.data(), screen->w,
                                                     screen->h, scratch))
                replaceWith(composed);
        }
        const LONGLONG outT = cuts.empty() ? t : (LONGLONG) (ampsurd::video::outputTime(cuts, (double) t / 1.0e7) * 1.0e7);
        s->SetSampleTime(outT);
        hr = writeAudioUntil(outT + 5000000LL);
        if (FAILED(hr)) return failed("Writing the sound", hr);
        hr = writer->WriteSample(vStream, s.Get());
        if (FAILED(hr)) return failed("Writing a picture frame", hr);
        if (progress && duration > 0) progress((float) juce::jlimit(0.0, 1.0, (double) t / (double) duration));
    }
    // the camera stopped before the sound did: the rest of the video
    if (duration > cameraDuration)
    {
        hr = fillUntil(lastT >= 0 ? lastT + frameDur : 0, duration);
        if (FAILED(hr)) return failed("Writing a picture frame", hr);
    }
    hr = writeAudioUntil(LLONG_MAX);
    if (FAILED(hr)) return failed("Writing the sound", hr);
    hr = writer->Finalize();
    if (FAILED(hr)) return failed("Finishing the MP4 file", hr);
    if (progress) progress(1.0f);
    return {};
}
