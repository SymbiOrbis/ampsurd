#pragma once

// A video file's sound as a juce::AudioFormatReader (VideoTools' openSoundReader): the platform part decodes pieces
// of float samples (interleaved) one after another and can jump to a time; this keeps what was decoded and hands
// out exactly the samples asked for. Reads come one after another from the player's read-ahead thread.

#include <algorithm>
#include <cmath>
#include <vector>

#include <juce_audio_formats/juce_audio_formats.h>

namespace ampsurd::video
{
class StreamedSoundReader : public juce::AudioFormatReader
{
public:
    StreamedSoundReader(double rate, int channels, double seconds) : juce::AudioFormatReader(nullptr, "Video sound")
    {
        sampleRate = rate;
        numChannels = (unsigned int) std::max(1, channels);
        bitsPerSample = 32;
        usesFloatingPointData = true;
        lengthInSamples = (juce::int64) std::floor(std::max(0.0, seconds) * rate);
    }

    bool readSamples(int* const* dest, int numDest, int destOffset, juce::int64 start, int num) override
    {
        const int ch = (int) numChannels;
        // far from what is decoded (a jump, or back): decode again from there
        if (bufStart < 0 || start < bufStart || start > bufEnd() + (juce::int64) (sampleRate * 0.5))
        {
            buf.clear();
            bufStart = -1;
            atEnd = !jumpTo((double) start / sampleRate);
        }
        // what lies before `start` is not needed any more
        if (bufStart >= 0 && start > bufStart)
        {
            const auto drop = (size_t) std::min<juce::int64>(start - bufStart, frames());
            buf.erase(buf.begin(), buf.begin() + (std::ptrdiff_t) (drop * (size_t) ch));
            bufStart += (juce::int64) drop;
        }
        while (!atEnd && (bufStart < 0 || bufEnd() < start + num))
        {
            piece.clear();
            double t = 0.0;
            if (!decodeMore(piece, t)) { atEnd = true; break; }
            if (piece.empty()) continue;
            if (bufStart < 0) bufStart = (juce::int64) std::llround(t * sampleRate); // after a jump: where it really is
            buf.insert(buf.end(), piece.begin(), piece.end());
        }
        for (int c = 0; c < numDest; ++c)
        {
            if (dest[c] == nullptr) continue;
            auto* out = reinterpret_cast<float*>(dest[c]) + destOffset;
            const int src = std::min(c, ch - 1);
            for (int i = 0; i < num; ++i)
            {
                const juce::int64 k = bufStart < 0 ? -1 : start + i - bufStart;
                out[i] = (k >= 0 && k < frames()) ? buf[(size_t) k * (size_t) ch + (size_t) src] : 0.0f;
            }
        }
        return true;
    }

protected:
    // the platform part: jump to t seconds (false = cannot); the next piece of samples (interleaved, numChannels)
    // and the time of its first sample (false = the end)
    virtual bool jumpTo(double t) = 0;
    virtual bool decodeMore(std::vector<float>& interleaved, double& t) = 0;

private:
    juce::int64 frames() const { return (juce::int64) (buf.size() / numChannels); }
    juce::int64 bufEnd() const { return bufStart + frames(); }
    std::vector<float> buf, piece;
    juce::int64 bufStart = -1;
    bool atEnd = false;
};
} // namespace ampsurd::video
