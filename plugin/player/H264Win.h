#pragma once

// H.264 settings shared by every Windows writer (owner 2026-12-10): saved videos had ONE keyframe (frame 0) for the
// whole video, so editors (Resolve, Clipchamp) decoded from the start at every seek and froze on longer takes. Now:
//   - a keyframe (IDR) at least every 2 s: MF_MT_MAX_KEYFRAME_SPACING on the output type + ICodecAPI
//     AVEncMPVGOPSize on the encoder (hardware encoders and Windows' own software encoder both read one of them);
//   - High profile when the encoder accepts it (smaller files at the same quality), otherwise the encoder's default.
// The GUIDs are written here (codecapi.h / mfapi.h values), so no GUID library or newer SDK guard is needed.

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <strmif.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>

namespace ampsurd::h264
{
// CODECAPI_AVEncMPVGOPSize {95F31B26-95A4-41AA-9303-246A7FC6EEF1}
inline const GUID kGopSize = { 0x95f31b26, 0x95a4, 0x41aa, { 0x93, 0x03, 0x24, 0x6a, 0x7f, 0xc6, 0xee, 0xf1 } };
// MF_MT_MAX_KEYFRAME_SPACING {C16EB52B-73A1-476F-8D62-839D6A020652}
inline const GUID kMaxKeyframeSpacing = { 0xc16eb52b, 0x73a1, 0x476f, { 0x8d, 0x62, 0x83, 0x9d, 0x6a, 0x02, 0x06, 0x52 } };
constexpr UINT32 kProfileHigh = 100; // eAVEncH264VProfile_High
constexpr double kKeyframeSeconds = 2.0;

inline UINT32 gopFrames(double fps)
{
    if (!(fps > 1.0) || fps > 240.0) fps = 30.0;
    return (UINT32) std::max(2L, std::lround(fps * kKeyframeSeconds));
}

// on the H.264 output type, before AddStream. profile 0 = the encoder's default (what was used before)
inline void describe(IMFMediaType* out, double fps, UINT32 profile)
{
    out->SetUINT32(kMaxKeyframeSpacing, gopFrames(fps));
    if (profile != 0) out->SetUINT32(MF_MT_MPEG2_PROFILE, profile);
}

// on the encoder itself, after SetInputMediaType (before BeginWriting). false = the encoder has no such setting
inline bool setKeyframes(IMFSinkWriter* writer, DWORD stream, double fps)
{
    Microsoft::WRL::ComPtr<ICodecAPI> codec;
    if (FAILED(writer->GetServiceForStream(stream, GUID_NULL, IID_PPV_ARGS(&codec))) || codec == nullptr) return false;
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_UI4;
    v.ulVal = gopFrames(fps);
    return SUCCEEDED(codec->SetValue(&kGopSize, &v));
}
} // namespace ampsurd::h264
