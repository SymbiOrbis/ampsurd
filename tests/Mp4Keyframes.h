#pragma once

// Reads an MP4's video track tables (owner 2026-12-10: saved videos had ONE keyframe): how many pictures, how many of
// them are keyframes (stss; without stss every picture is one), the track's length and the H.264 profile (avcC).
// Plain box walking, no video framework - runs everywhere.

#include <cstdint>
#include <vector>

#include <juce_core/juce_core.h>

struct Mp4VideoInfo
{
    bool found = false;
    uint32_t samples = 0;
    std::vector<uint32_t> keyframes; // 1-based sample numbers
    bool allKey = false;             // no stss box: every picture is a keyframe
    double seconds = 0.0;
    int profile = 0;                 // 66 Baseline, 77 Main, 100 High
    uint32_t keyframeCount() const { return allKey ? samples : (uint32_t) keyframes.size(); }
    // the longest distance between two keyframes (and from the last one to the end), in pictures
    uint32_t longestGap() const
    {
        if (allKey || samples == 0) return samples > 0 ? 1 : 0;
        uint32_t gap = 0, prev = 1;
        for (auto k : keyframes) { gap = std::max(gap, k - prev); prev = k; }
        return std::max(gap, samples + 1 - prev);
    }
};

namespace mp4detail
{
inline uint32_t be32(const uint8_t* p) { return ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) | ((uint32_t) p[2] << 8) | p[3]; }
inline uint64_t be64(const uint8_t* p) { return ((uint64_t) be32(p) << 32) | be32(p + 4); }

struct Track
{
    bool video = false;
    Mp4VideoInfo info;
    uint32_t timescale = 0;
    uint64_t duration = 0;
};

inline void walk(const uint8_t* p, size_t n, Track* trak, std::vector<Track>& tracks)
{
    size_t i = 0;
    while (i + 8 <= n)
    {
        uint64_t size = be32(p + i);
        const juce::String type = juce::String::fromUTF8((const char*) p + i + 4, 4);
        size_t head = 8;
        if (size == 1 && i + 16 <= n) { size = be64(p + i + 8); head = 16; }
        else if (size == 0) size = n - i;
        if (size < head || i + size > n) return;
        const uint8_t* b = p + i + head;
        const size_t bn = (size_t) size - head;
        if (type == "moov" || type == "mdia" || type == "minf" || type == "stbl" || type == "edts")
            walk(b, bn, trak, tracks);
        else if (type == "trak")
        {
            tracks.emplace_back();
            walk(b, bn, &tracks.back(), tracks);
        }
        else if (trak != nullptr && type == "hdlr" && bn >= 12)
            trak->video = juce::String::fromUTF8((const char*) b + 8, 4) == "vide";
        else if (trak != nullptr && type == "mdhd" && bn >= 4)
        {
            if (b[0] == 1 && bn >= 32) { trak->timescale = be32(b + 20); trak->duration = be64(b + 24); }
            else if (bn >= 20) { trak->timescale = be32(b + 12); trak->duration = be32(b + 16); }
        }
        else if (trak != nullptr && type == "stsz" && bn >= 12)
            trak->info.samples = be32(b + 8);
        else if (trak != nullptr && type == "stss" && bn >= 8)
        {
            const uint32_t count = be32(b + 4);
            for (uint32_t k = 0; k < count && 8 + 4 * (size_t) k + 4 <= bn; ++k) trak->info.keyframes.push_back(be32(b + 8 + 4 * k));
            trak->info.found = true;
        }
        else if (trak != nullptr && type == "stsd" && bn >= 8)
        {
            // the first entry (avc1 ...): its avcC box carries the profile
            for (size_t k = 8; k + 12 <= bn; ++k)
                if (b[k] == 'a' && b[k + 1] == 'v' && b[k + 2] == 'c' && b[k + 3] == 'C') { trak->info.profile = b[k + 5]; break; }
        }
        i += (size_t) size;
    }
}
} // namespace mp4detail

inline Mp4VideoInfo readMp4Video(const juce::File& f)
{
    juce::MemoryBlock mb;
    Mp4VideoInfo none;
    if (!f.loadFileAsData(mb)) return none;
    std::vector<mp4detail::Track> tracks;
    mp4detail::walk((const uint8_t*) mb.getData(), mb.getSize(), nullptr, tracks);
    for (auto& t : tracks)
        if (t.video)
        {
            auto info = t.info;
            info.allKey = !info.found && info.samples > 0;
            info.found = info.samples > 0;
            info.seconds = t.timescale > 0 ? (double) t.duration / (double) t.timescale : 0.0;
            return info;
        }
    return none;
}
