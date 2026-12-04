#include "VideoEdit.h"

#include <algorithm>
#include <cmath>

namespace ampsurd::video
{
namespace
{
// joins overlapping / touching cuts (all of one kind), sorted
std::vector<Cut> join(std::vector<Cut> v)
{
    std::sort(v.begin(), v.end(), [](const Cut& a, const Cut& b) { return a.from < b.from; });
    std::vector<Cut> out;
    for (const auto& c : v)
    {
        if (!out.empty() && c.from <= out.back().to + 1.0e-9) out.back().to = std::max(out.back().to, c.to);
        else out.push_back(c);
    }
    return out;
}
} // namespace

std::vector<Cut> normalise(std::vector<Cut> cuts)
{
    std::vector<Cut> snd, pic;
    for (auto c : cuts)
    {
        if (!std::isfinite(c.from) || !std::isfinite(c.to)) continue;
        if (c.to < c.from) std::swap(c.from, c.to);
        c.from = std::max(0.0, c.from);
        if (c.to - c.from < kMinCutSeconds) continue;
        (c.withSound ? snd : pic).push_back(c);
    }
    snd = join(snd);
    pic = join(pic);
    // the picture-only cuts without the parts that are cut with the sound
    std::vector<Cut> out = snd;
    for (const auto& p : pic)
    {
        double from = p.from;
        for (const auto& s : snd)
        {
            if (s.to <= from || s.from >= p.to) continue;
            if (s.from > from && s.from - from >= kMinCutSeconds) out.push_back({ from, s.from, false });
            from = std::max(from, s.to);
            if (from >= p.to) break;
        }
        if (p.to - from >= kMinCutSeconds) out.push_back({ from, p.to, false });
    }
    std::sort(out.begin(), out.end(), [](const Cut& a, const Cut& b) { return a.from < b.from; });
    return out;
}

std::vector<Cut> soundCuts(const std::vector<Cut>& cuts)
{
    std::vector<Cut> s;
    for (const auto& c : cuts)
        if (c.withSound) s.push_back(c);
    return join(s);
}

int cutAt(const std::vector<Cut>& cuts, double t)
{
    int found = -1;
    for (size_t i = 0; i < cuts.size(); ++i)
        if (t >= cuts[i].from && t < cuts[i].to)
        {
            if (cuts[i].withSound) return (int) i; // the sound cut wins
            found = (int) i;
        }
    return found;
}

Fate fateAt(const std::vector<Cut>& cuts, double t)
{
    const int i = cutAt(cuts, t);
    return i < 0 ? Fate::keep : (cuts[(size_t) i].withSound ? Fate::drop : Fate::black);
}

double outputTime(const std::vector<Cut>& cuts, double t)
{
    double removed = 0.0;
    for (const auto& c : soundCuts(cuts))
        removed += juce::jlimit(0.0, c.length(), t - c.from);
    return t - removed;
}

void cutAudio(const std::vector<Cut>& cuts, juce::AudioBuffer<float>& audio, double sampleRate, double& lead)
{
    const auto snd = soundCuts(cuts);
    const int n = audio.getNumSamples();
    if (snd.empty() || n <= 0 || sampleRate <= 0.0) return;
    // the sample ranges that stay: [a, b)
    std::vector<std::pair<int, int>> keep;
    int pos = 0;
    for (const auto& c : snd)
    {
        const int i0 = juce::jlimit(0, n, (int) std::ceil((c.from - lead) * sampleRate));
        const int i1 = juce::jlimit(0, n, (int) std::ceil((c.to - lead) * sampleRate));
        if (i1 <= i0) continue;
        if (i0 > pos) keep.push_back({ pos, i0 });
        pos = std::max(pos, i1);
    }
    if (pos < n) keep.push_back({ pos, n });
    int total = 0;
    for (const auto& k : keep) total += k.second - k.first;
    if (total == n) return; // nothing of the sound was in a cut
    const double newLead = keep.empty() ? outputTime(cuts, lead) : outputTime(cuts, lead + (double) keep.front().first / sampleRate);
    juce::AudioBuffer<float> out(audio.getNumChannels(), std::max(1, total));
    out.clear();
    const int fade = std::max(1, (int) std::lround(kSoundFadeSeconds * sampleRate));
    int w = 0;
    for (size_t k = 0; k < keep.size(); ++k)
    {
        const int a = keep[k].first, len = keep[k].second - keep[k].first;
        for (int ch = 0; ch < audio.getNumChannels(); ++ch) out.copyFrom(ch, w, audio, ch, a, len);
        // fade in after a cut, fade out before one (not at the sound's own start / end)
        const int f = std::min(fade, len / 2);
        if (f > 0)
        {
            if (a > 0) out.applyGainRamp(w, f, 0.0f, 1.0f);
            if (keep[k].second < n) out.applyGainRamp(w + len - f, f, 1.0f, 0.0f);
        }
        w += len;
    }
    if (total == 0) out.setSize(out.getNumChannels(), 0);
    audio = std::move(out);
    lead = newLead;
}
} // namespace ampsurd::video
