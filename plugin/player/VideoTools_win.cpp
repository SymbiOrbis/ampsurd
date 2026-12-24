// Windows: VideoTools with Media Foundation (part of Windows). HEVC (newer phones) needs Microsoft's free
// "HEVC Video Extensions"; without them such a file cannot be read and the error says so.
#include "VideoTools.h"
#include "VideoSound.h"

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
#include <cmath>
#include <cstring>

#include <juce_audio_basics/juce_audio_basics.h>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "propsys.lib")

using Microsoft::WRL::ComPtr;

namespace ampsurd::video
{
namespace
{
struct MfUser
{
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HRESULT mf = MFStartup(MF_VERSION);
    ~MfUser()
    {
        if (SUCCEEDED(mf)) MFShutdown();
        if (SUCCEEDED(com)) CoUninitialize();
    }
};
constexpr DWORD kVideo = (DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM;
constexpr DWORD kAudio = (DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM;

juce::String hrText(const char* what, HRESULT hr)
{
    juce::String s = juce::String(what) + " (error 0x" + juce::String::toHexString((juce::uint32) hr) + ")";
    if (hr == MF_E_TOPO_CODEC_NOT_FOUND || hr == MF_E_INVALIDMEDIATYPE || hr == (HRESULT) 0xC00D5212)
        s << " - Windows has no decoder for this video; for HEVC (newer phones) install Microsoft's \"HEVC Video Extensions\" or save it as H.264";
    return s;
}

ComPtr<IMFSourceReader> openReader(const juce::File& f, bool videoProcessing, HRESULT& hr)
{
    ComPtr<IMFAttributes> ra;
    MFCreateAttributes(&ra, 1);
    if (videoProcessing) ra->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    ComPtr<IMFSourceReader> r;
    hr = MFCreateSourceReaderFromURL(f.getFullPathName().toWideCharPointer(), ra.Get(), &r);
    return SUCCEEDED(hr) ? r : nullptr;
}

// a decoded RGB32 picture as a juce image (full size, opaque)
juce::Image pictureOf(IMFSample* sample, int w, int h)
{
    ComPtr<IMFMediaBuffer> b;
    if (sample == nullptr || FAILED(sample->ConvertToContiguousBuffer(&b))) return {};
    BYTE* base = nullptr;
    LONG pitch = 0;
    ComPtr<IMF2DBuffer> b2;
    bool locked2d = false;
    DWORD len = 0;
    if (SUCCEEDED(b.As(&b2)) && SUCCEEDED(b2->Lock2D(&base, &pitch))) locked2d = true;
    else
    {
        if (FAILED(b->Lock(&base, nullptr, &len))) return {};
        pitch = w * 4;
        if (len < (DWORD) (w * 4 * h)) { b->Unlock(); return {}; }
    }
    juce::Image full(juce::Image::ARGB, w, h, false, juce::SoftwareImageType());
    {
        juce::Image::BitmapData bd(full, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < h; ++y)
        {
            const BYTE* src = base + (ptrdiff_t) y * pitch;
            auto* dst = bd.getLinePointer(y);
            std::memcpy(dst, src, (size_t) w * 4);
            for (int x = 0; x < w; ++x) dst[x * 4 + 3] = 255;
        }
    }
    if (locked2d) b2->Unlock2D(); else b->Unlock();
    return full;
}
} // namespace

bool toolsSupported() { return true; }

Info probe(const juce::File& f)
{
    Info info;
    MfUser mf;
    HRESULT hr = S_OK;
    auto r = openReader(f, false, hr);
    if (r == nullptr) { info.error = hrText("The video cannot be opened", hr); return info; }
    PROPVARIANT v;
    PropVariantInit(&v);
    if (SUCCEEDED(r->GetPresentationAttribute((DWORD) MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &v)))
        info.duration = (double) v.uhVal.QuadPart / 1.0e7;
    PropVariantClear(&v);
    ComPtr<IMFMediaType> nt;
    if (SUCCEEDED(r->GetNativeMediaType(kVideo, 0, &nt)))
    {
        UINT32 w = 0, h = 0;
        MFGetAttributeSize(nt.Get(), MF_MT_FRAME_SIZE, &w, &h);
        info.width = (int) w;
        info.height = (int) h;
        info.rotation = (int) MFGetAttributeUINT32(nt.Get(), MF_MT_VIDEO_ROTATION, 0);
    }
    ComPtr<IMFMediaType> at;
    info.hasSound = SUCCEEDED(r->GetNativeMediaType(kAudio, 0, &at));
    info.ok = info.width > 0 && info.height > 0;
    if (!info.ok) info.error = "The file has no picture.";
    return info;
}

juce::String readSound(const juce::File& f, double rate, std::vector<float>& mono, double maxSeconds)
{
    mono.clear();
    MfUser mf;
    HRESULT hr = S_OK;
    auto r = openReader(f, false, hr);
    if (r == nullptr) return hrText("The video cannot be opened", hr);
    r->SetStreamSelection((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
    if (FAILED(r->SetStreamSelection(kAudio, TRUE))) return "The video has no sound to line it up with.";
    ComPtr<IMFMediaType> t;
    MFCreateMediaType(&t);
    t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    t->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    hr = r->SetCurrentMediaType(kAudio, nullptr, t.Get());
    if (FAILED(hr)) return hrText("The video's sound cannot be decoded", hr);
    ComPtr<IMFMediaType> cur;
    if (FAILED(r->GetCurrentMediaType(kAudio, &cur))) return "The video's sound cannot be decoded.";
    const UINT32 ch = std::max<UINT32>(1, MFGetAttributeUINT32(cur.Get(), MF_MT_AUDIO_NUM_CHANNELS, 2));
    const double srcRate = (double) MFGetAttributeUINT32(cur.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
    std::vector<float> src; // mono at the file's own rate
    const size_t maxFrames = (size_t) (maxSeconds * srcRate);
    for (;;)
    {
        DWORD flags = 0;
        LONGLONG ts = 0;
        ComPtr<IMFSample> s;
        hr = r->ReadSample(kAudio, 0, nullptr, &flags, &ts, &s);
        if (FAILED(hr)) return hrText("Reading the video's sound", hr);
        if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0) break;
        if (s == nullptr) continue;
        ComPtr<IMFMediaBuffer> b;
        if (FAILED(s->ConvertToContiguousBuffer(&b))) continue;
        BYTE* data = nullptr;
        DWORD len = 0;
        if (FAILED(b->Lock(&data, nullptr, &len))) continue;
        const auto* x = reinterpret_cast<const float*>(data);
        const size_t frames = len / (sizeof(float) * ch);
        for (size_t i = 0; i < frames; ++i)
        {
            float m = 0.0f;
            for (UINT32 c = 0; c < ch; ++c) m += x[i * ch + c];
            src.push_back(m / (float) ch);
        }
        b->Unlock();
        if (src.size() >= maxFrames) break;
    }
    if (src.empty()) return "The video has no sound to line it up with.";
    const double ratio = srcRate / rate;
    const int outN = (int) std::floor((double) src.size() / ratio);
    mono.resize((size_t) std::max(0, outN));
    juce::LagrangeInterpolator li;
    if (outN > 0) li.process(ratio, src.data(), mono.data(), outN);
    return {};
}

struct FrameGrabber::Impl
{
    MfUser mf;
    ComPtr<IMFSourceReader> reader;
    int w = 0, h = 0, rotation = 0;
    LONGLONG first = -1;
    bool ok = false;
};

FrameGrabber::FrameGrabber(const juce::File& f) : file(f), impl(std::make_unique<Impl>())
{
    HRESULT hr = S_OK;
    impl->reader = openReader(f, true, hr);
    if (impl->reader == nullptr) return;
    auto& r = *impl->reader.Get();
    r.SetStreamSelection((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
    r.SetStreamSelection(kVideo, TRUE);
    ComPtr<IMFMediaType> nt;
    if (FAILED(r.GetNativeMediaType(kVideo, 0, &nt))) return;
    UINT32 w = 0, h = 0;
    MFGetAttributeSize(nt.Get(), MF_MT_FRAME_SIZE, &w, &h);
    impl->rotation = (int) MFGetAttributeUINT32(nt.Get(), MF_MT_VIDEO_ROTATION, 0);
    ComPtr<IMFMediaType> t;
    MFCreateMediaType(&t);
    t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    t->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    MFSetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, w, h);
    if (FAILED(r.SetCurrentMediaType(kVideo, nullptr, t.Get()))) return;
    impl->w = (int) w;
    impl->h = (int) h;
    // the first picture's time (the files' times do not always start at 0)
    DWORD flags = 0;
    LONGLONG ts = 0;
    ComPtr<IMFSample> s;
    for (int i = 0; i < 10 && SUCCEEDED(r.ReadSample(kVideo, 0, nullptr, &flags, &ts, &s)) && (flags & MF_SOURCE_READERF_ENDOFSTREAM) == 0; ++i)
        if (s != nullptr) { impl->first = ts; break; }
    impl->ok = impl->first >= 0 && w > 0 && h > 0;
}

FrameGrabber::~FrameGrabber() = default;

juce::Image FrameGrabber::grab(double t, int maxW, int maxH)
{
    if (!impl->ok) return {};
    auto& r = *impl->reader.Get();
    const LONGLONG target = impl->first + (LONGLONG) (std::max(0.0, t) * 1.0e7);
    PROPVARIANT pos;
    InitPropVariantFromInt64(target, &pos);
    const HRESULT hr = r.SetCurrentPosition(GUID_NULL, pos);
    PropVariantClear(&pos);
    if (FAILED(hr)) return {};
    // from the key picture before it, forward to the picture at t
    ComPtr<IMFSample> best;
    for (int i = 0; i < 240; ++i)
    {
        DWORD flags = 0;
        LONGLONG ts = 0;
        ComPtr<IMFSample> s;
        if (FAILED(r.ReadSample(kVideo, 0, nullptr, &flags, &ts, &s)) || (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0) break;
        if (s == nullptr) continue;
        best = s;
        if (ts >= target - 200000) break; // within 20 ms
    }
    if (best == nullptr) return {};
    juce::Image full = pictureOf(best.Get(), impl->w, impl->h);
    if (!full.isValid()) return {};
    // upright and small
    const int rot = ((impl->rotation % 360) + 360) % 360;
    const bool turn = rot == 90 || rot == 270;
    const int uw = turn ? impl->h : impl->w, uh = turn ? impl->w : impl->h;
    const float scale = std::min(1.0f, std::min((float) maxW / (float) uw, (float) maxH / (float) uh));
    const int ow = std::max(1, juce::roundToInt((float) uw * scale)), oh = std::max(1, juce::roundToInt((float) uh * scale));
    juce::Image out(juce::Image::ARGB, ow, oh, true);
    juce::Graphics g(out);
    g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
    auto tr = juce::AffineTransform::scale(scale);
    if (rot == 90) tr = juce::AffineTransform::rotation(juce::MathConstants<float>::halfPi).translated((float) impl->h, 0.0f).scaled(scale);
    else if (rot == 180) tr = juce::AffineTransform::rotation(juce::MathConstants<float>::pi).translated((float) impl->w, (float) impl->h).scaled(scale);
    else if (rot == 270) tr = juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi).translated(0.0f, (float) impl->w).scaled(scale);
    g.drawImageTransformed(full, tr, false);
    return out;
}

// ---------------------------------------------------------------------------------------------------------------
struct FrameReader::Impl
{
    MfUser mf;
    ComPtr<IMFSourceReader> reader;
    int w = 0, h = 0, rotation = 0;
    LONGLONG first = -1;
    bool ok = false;
};

FrameReader::FrameReader(const juce::File& f) : file(f), impl(std::make_unique<Impl>())
{
    HRESULT hr = S_OK;
    impl->reader = openReader(f, true, hr);
    if (impl->reader == nullptr) return;
    auto& r = *impl->reader.Get();
    r.SetStreamSelection((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
    r.SetStreamSelection(kVideo, TRUE);
    ComPtr<IMFMediaType> nt;
    if (FAILED(r.GetNativeMediaType(kVideo, 0, &nt))) return;
    UINT32 w = 0, h = 0;
    MFGetAttributeSize(nt.Get(), MF_MT_FRAME_SIZE, &w, &h);
    impl->rotation = (int) MFGetAttributeUINT32(nt.Get(), MF_MT_VIDEO_ROTATION, 0);
    ComPtr<IMFMediaType> t;
    MFCreateMediaType(&t);
    t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    t->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    MFSetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, w, h);
    if (FAILED(r.SetCurrentMediaType(kVideo, nullptr, t.Get()))) return;
    impl->w = (int) w;
    impl->h = (int) h;
    // the first picture's time (as FrameGrabber: the files' times do not always start at 0)
    DWORD flags = 0;
    LONGLONG ts = 0;
    ComPtr<IMFSample> s;
    for (int i = 0; i < 10 && SUCCEEDED(r.ReadSample(kVideo, 0, nullptr, &flags, &ts, &s)) && (flags & MF_SOURCE_READERF_ENDOFSTREAM) == 0; ++i)
        if (s != nullptr) { impl->first = ts; break; }
    impl->ok = impl->first >= 0 && w > 0 && h > 0;
    if (impl->ok) seek(0.0);
}

FrameReader::~FrameReader() = default;
bool FrameReader::isOk() const { return impl->ok; }
int FrameReader::getRotation() const { return impl->rotation; }

bool FrameReader::seek(double t)
{
    if (!impl->ok) return false;
    PROPVARIANT pos;
    InitPropVariantFromInt64(impl->first + (LONGLONG) (std::max(0.0, t) * 1.0e7), &pos);
    const HRESULT hr = impl->reader->SetCurrentPosition(GUID_NULL, pos);
    PropVariantClear(&pos);
    return SUCCEEDED(hr);
}

juce::Image FrameReader::nextFrom(double from, double& t, double budgetMs)
{
    if (!impl->ok) return {};
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    const LONGLONG want = impl->first + (LONGLONG) ((from - 0.01) * 1.0e7); // (half a frame early is "at")
    ComPtr<IMFSample> keep;
    LONGLONG keepTs = 0;
    for (int gaps = 0; gaps < 8;)
    {
        DWORD flags = 0;
        LONGLONG ts = 0;
        ComPtr<IMFSample> s;
        if (FAILED(impl->reader->ReadSample(kVideo, 0, nullptr, &flags, &ts, &s)) || (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0) break;
        if (s == nullptr) { ++gaps; continue; }
        keep = s;
        keepTs = ts;
        if (ts >= want || juce::Time::getMillisecondCounterHiRes() - t0 > budgetMs) break;
    }
    if (keep == nullptr) return {};
    t = (double) (keepTs - impl->first) / 1.0e7;
    return pictureOf(keep.Get(), impl->w, impl->h);
}

juce::Image FrameReader::next(double& t)
{
    if (!impl->ok) return {};
    for (int i = 0; i < 8; ++i)
    {
        DWORD flags = 0;
        LONGLONG ts = 0;
        ComPtr<IMFSample> s;
        if (FAILED(impl->reader->ReadSample(kVideo, 0, nullptr, &flags, &ts, &s)) || (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0) return {};
        if (s == nullptr) continue; // (a gap in the stream)
        t = (double) (ts - impl->first) / 1.0e7;
        return pictureOf(s.Get(), impl->w, impl->h);
    }
    return {};
}

// ---------------------------------------------------------------------------------------------------------------
namespace
{
class MfSoundReader final : public StreamedSoundReader
{
public:
    MfSoundReader(const juce::File& f, double rate, int ch, double seconds) : StreamedSoundReader(rate, ch, seconds), file(f) {}

protected:
    bool jumpTo(double t) override
    {
        if (!open()) return false;
        PROPVARIANT pos;
        InitPropVariantFromInt64((LONGLONG) (std::max(0.0, t) * 1.0e7), &pos);
        const HRESULT hr = reader->SetCurrentPosition(GUID_NULL, pos);
        PropVariantClear(&pos);
        return SUCCEEDED(hr);
    }
    bool decodeMore(std::vector<float>& out, double& t) override
    {
        if (!open()) return false;
        for (int i = 0; i < 16; ++i)
        {
            DWORD flags = 0;
            LONGLONG ts = 0;
            ComPtr<IMFSample> s;
            if (FAILED(reader->ReadSample(kAudio, 0, nullptr, &flags, &ts, &s)) || (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0) return false;
            if (s == nullptr) continue;
            ComPtr<IMFMediaBuffer> b;
            if (FAILED(s->ConvertToContiguousBuffer(&b))) continue;
            BYTE* data = nullptr;
            DWORD len = 0;
            if (FAILED(b->Lock(&data, nullptr, &len))) continue;
            const auto* x = reinterpret_cast<const float*>(data);
            out.assign(x, x + len / sizeof(float));
            b->Unlock();
            t = (double) ts / 1.0e7;
            return true;
        }
        return false;
    }

private:
    // made on the reading thread (the player's read-ahead thread), which gets COM there
    bool open()
    {
        if (reader != nullptr) return true;
        if (failed) return false;
        static thread_local HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        juce::ignoreUnused(com);
        HRESULT hr = S_OK;
        reader = openReader(file, false, hr);
        if (reader != nullptr)
        {
            reader->SetStreamSelection((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
            ComPtr<IMFMediaType> mt;
            MFCreateMediaType(&mt);
            mt->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            mt->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
            if (FAILED(reader->SetStreamSelection(kAudio, TRUE)) || FAILED(reader->SetCurrentMediaType(kAudio, nullptr, mt.Get())))
                reader = nullptr;
        }
        failed = reader == nullptr;
        return !failed;
    }
    MfUser mf;
    juce::File file;
    ComPtr<IMFSourceReader> reader;
    bool failed = false;
};
} // namespace

std::unique_ptr<juce::AudioFormatReader> openSoundReader(const juce::File& f, juce::String& error)
{
    // what the sound is (rate, channels, length), read once here
    MfUser mf;
    HRESULT hr = S_OK;
    auto r = openReader(f, false, hr);
    if (r == nullptr) { error = hrText("The video cannot be opened", hr); return nullptr; }
    r->SetStreamSelection((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
    if (FAILED(r->SetStreamSelection(kAudio, TRUE))) { error = "The video has no sound."; return nullptr; }
    ComPtr<IMFMediaType> t;
    MFCreateMediaType(&t);
    t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    t->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    hr = r->SetCurrentMediaType(kAudio, nullptr, t.Get());
    if (FAILED(hr)) { error = hrText("The video's sound cannot be decoded", hr); return nullptr; }
    ComPtr<IMFMediaType> cur;
    if (FAILED(r->GetCurrentMediaType(kAudio, &cur))) { error = "The video's sound cannot be decoded."; return nullptr; }
    const int ch = (int) std::max<UINT32>(1, MFGetAttributeUINT32(cur.Get(), MF_MT_AUDIO_NUM_CHANNELS, 2));
    const double rate = (double) MFGetAttributeUINT32(cur.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
    double seconds = 0.0;
    PROPVARIANT v;
    PropVariantInit(&v);
    if (SUCCEEDED(r->GetPresentationAttribute((DWORD) MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &v))) seconds = (double) v.uhVal.QuadPart / 1.0e7;
    PropVariantClear(&v);
    if (seconds <= 0.0 || rate <= 0.0) { error = "The video has no sound."; return nullptr; }
    return std::make_unique<MfSoundReader>(f, rate, ch, seconds);
}
} // namespace ampsurd::video
