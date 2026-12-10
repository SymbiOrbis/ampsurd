// Windows: the CLIPS timeline's MP4 (H.264 + AAC) with Media Foundation's sink writer. Pictures come as ARGB
// (made into NV12 here), the sound as float (made into 16-bit PCM).
#include "ArrangeRender.h"
#include "ScreenOverlay.h"
#include "H264Win.h"

#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <vector>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")

using Microsoft::WRL::ComPtr;

namespace ampsurd::arrange
{
namespace
{
juce::String failed(const char* what, HRESULT hr)
{
    return juce::String(what) + " failed (error 0x" + juce::String::toHexString((juce::uint32) hr) + ").";
}

class Mp4Writer final : public VideoOut
{
public:
    Mp4Writer(const juce::File& f, int width, int height) : file(f), w(width & ~1), h(height & ~1)
    {
        com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        mf = MFStartup(MF_VERSION);
        if (FAILED(mf)) { err = failed("Starting Media Foundation", mf); return; }
        // High profile + a keyframe every 2 s (H264Win.h); the encoder's default profile if it does not take High
        HRESULT hr = S_OK;
        for (const UINT32 profile : { ampsurd::h264::kProfileHigh, 0u })
        {
            writer.Reset();
            file.deleteFile();
            ComPtr<IMFAttributes> wa;
            MFCreateAttributes(&wa, 1);
            wa->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
            hr = MFCreateSinkWriterFromURL(file.getFullPathName().toWideCharPointer(), nullptr, wa.Get(), &writer);
            if (FAILED(hr)) { err = failed("Creating the MP4 file", hr); return; }
            ComPtr<IMFMediaType> vOut, vIn;
            MFCreateMediaType(&vOut);
            vOut->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            vOut->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
            vOut->SetUINT32(MF_MT_AVG_BITRATE, std::max<UINT32>(2000000, (UINT32) (w * h * 6)));
            vOut->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
            MFSetAttributeSize(vOut.Get(), MF_MT_FRAME_SIZE, (UINT32) w, (UINT32) h);
            MFSetAttributeRatio(vOut.Get(), MF_MT_FRAME_RATE, (UINT32) kFps, 1);
            MFSetAttributeRatio(vOut.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
            ampsurd::h264::describe(vOut.Get(), kFps, profile);
            hr = writer->AddStream(vOut.Get(), &vStream);
            if (FAILED(hr))
            {
                if (profile != 0) continue;
                err = failed("Setting up the H.264 picture", hr);
                return;
            }
            MFCreateMediaType(&vIn);
            vIn->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            vIn->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
            vIn->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
            MFSetAttributeSize(vIn.Get(), MF_MT_FRAME_SIZE, (UINT32) w, (UINT32) h);
            MFSetAttributeRatio(vIn.Get(), MF_MT_FRAME_RATE, (UINT32) kFps, 1);
            MFSetAttributeRatio(vIn.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
            hr = writer->SetInputMediaType(vStream, vIn.Get(), nullptr);
            if (FAILED(hr))
            {
                if (profile != 0) continue;
                err = failed("Connecting the picture to H.264", hr);
                return;
            }
            ampsurd::h264::setKeyframes(writer.Get(), vStream, kFps);
            break;
        }

        ComPtr<IMFMediaType> aOut, aIn;
        MFCreateMediaType(&aOut);
        aOut->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        aOut->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
        aOut->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        aOut->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, (UINT32) kRate);
        aOut->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        aOut->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000); // 192 kbit/s
        hr = writer->AddStream(aOut.Get(), &aStream);
        if (FAILED(hr)) { err = failed("Setting up the AAC sound", hr); return; }
        MFCreateMediaType(&aIn);
        aIn->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        aIn->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        aIn->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        aIn->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, (UINT32) kRate);
        aIn->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        aIn->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        aIn->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, (UINT32) kRate * 4);
        hr = writer->SetInputMediaType(aStream, aIn.Get(), nullptr);
        if (FAILED(hr)) { err = failed("Connecting the sound to AAC", hr); return; }
        hr = writer->BeginWriting();
        if (FAILED(hr)) { err = failed("Starting the MP4 file", hr); return; }
        nv12.resize((size_t) w * h * 3 / 2);
    }
    ~Mp4Writer() override
    {
        writer.Reset();
        if (SUCCEEDED(mf)) MFShutdown();
        if (SUCCEEDED(com)) CoUninitialize();
    }

    bool picture(const juce::Image& frame, double t) override
    {
        if (err.isNotEmpty() || writer == nullptr) return false;
        {
            const juce::Image::BitmapData bd(frame, juce::Image::BitmapData::readOnly);
            ampsurd::screen::bgraToNv12(bd.data, std::min(w, frame.getWidth()), std::min(h, frame.getHeight()), bd.lineStride, nv12.data(), w,
                                        nv12.data() + (size_t) w * h, w);
        }
        ComPtr<IMFMediaBuffer> buf;
        HRESULT hr = MFCreateMemoryBuffer((DWORD) nv12.size(), &buf);
        if (FAILED(hr)) { err = failed("Making a picture", hr); return false; }
        BYTE* d = nullptr;
        buf->Lock(&d, nullptr, nullptr);
        memcpy(d, nv12.data(), nv12.size());
        buf->Unlock();
        buf->SetCurrentLength((DWORD) nv12.size());
        ComPtr<IMFSample> s;
        MFCreateSample(&s);
        s->AddBuffer(buf.Get());
        s->SetSampleTime((LONGLONG) std::llround(t * 1.0e7));
        s->SetSampleDuration((LONGLONG) std::llround(1.0e7 / kFps));
        hr = writer->WriteSample(vStream, s.Get());
        if (FAILED(hr)) { err = failed("Writing a picture frame", hr); return false; }
        return true;
    }

    bool sound(const juce::AudioBuffer<float>& stereo, int n) override
    {
        if (err.isNotEmpty() || writer == nullptr || n <= 0) return err.isEmpty();
        ComPtr<IMFMediaBuffer> buf;
        HRESULT hr = MFCreateMemoryBuffer((DWORD) (n * 4), &buf);
        if (FAILED(hr)) { err = failed("Making the sound", hr); return false; }
        BYTE* d = nullptr;
        buf->Lock(&d, nullptr, nullptr);
        auto* pcm = reinterpret_cast<int16_t*>(d);
        const int chans = stereo.getNumChannels();
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c)
            {
                const float v = chans > 0 ? stereo.getSample(std::min(c, chans - 1), i) : 0.0f;
                pcm[i * 2 + c] = (int16_t) juce::jlimit(-32768, 32767, (int) std::lround(v * 32767.0f));
            }
        buf->Unlock();
        buf->SetCurrentLength((DWORD) (n * 4));
        ComPtr<IMFSample> s;
        MFCreateSample(&s);
        s->AddBuffer(buf.Get());
        s->SetSampleTime(soundFrames * 10000000LL / (LONGLONG) kRate);
        s->SetSampleDuration((LONGLONG) n * 10000000LL / (LONGLONG) kRate);
        hr = writer->WriteSample(aStream, s.Get());
        if (FAILED(hr)) { err = failed("Writing the sound", hr); return false; }
        soundFrames += n;
        return true;
    }

    juce::String finish(const std::function<void(float)>& progress) override
    {
        if (writer == nullptr) return err.isNotEmpty() ? err : juce::String("The MP4 file was not made.");
        const HRESULT hr = writer->Finalize();
        writer.Reset();
        if (err.isEmpty() && FAILED(hr)) err = failed("Finishing the MP4 file", hr);
        if (progress) progress(1.0f);
        return err;
    }
    juce::String error() const override { return err; }

private:
    juce::File file;
    int w = 0, h = 0;
    HRESULT com = E_FAIL, mf = E_FAIL;
    ComPtr<IMFSinkWriter> writer;
    DWORD vStream = 0, aStream = 0;
    LONGLONG soundFrames = 0;
    std::vector<uint8_t> nv12;
    juce::String err;
};
} // namespace

std::unique_ptr<VideoOut> openMp4Writer(const juce::File& out, int w, int h) { return std::make_unique<Mp4Writer>(out, w, h); }
} // namespace ampsurd::arrange
