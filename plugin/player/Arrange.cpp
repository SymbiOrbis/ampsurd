#include "Arrange.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace ampsurd::arrange
{
double Arrangement::length() const
{
    double e = 0.0;
    for (const auto& c : clips) e = std::max(e, c.end());
    return e;
}

static int newLink(const Arrangement& a)
{
    int m = -1;
    for (const auto& c : a.clips) m = std::max(m, c.link);
    return m + 1;
}

static void clampFades(Clip& c)
{
    c.fadeIn = juce::jlimit(0.0, std::max(0.0, c.length()), c.fadeIn);
    c.fadeOut = juce::jlimit(0.0, std::max(0.0, c.length()), c.fadeOut);
}

int addVideo(Arrangement& a, const Source& s, double at)
{
    int src = -1;
    for (size_t i = 0; i < a.sources.size(); ++i)
        if (a.sources[i].file == s.file) { src = (int) i; a.sources[i] = s; break; }
    if (src < 0) { a.sources.push_back(s); src = (int) a.sources.size() - 1; }
    const int first = (int) a.clips.size();
    const int link = s.hasPicture && s.hasSound ? newLink(a) : -1;
    Clip c;
    c.source = src;
    c.in = 0.0;
    c.out = std::max(kMinClip, s.duration);
    c.at = std::max(0.0, at);
    c.link = link;
    if (s.hasPicture) { c.lane = picture; a.clips.push_back(c); }
    if (s.hasSound) { c.lane = sound; a.clips.push_back(c); }
    return first < (int) a.clips.size() ? first : -1;
}

std::vector<int> group(const Arrangement& a, int i)
{
    std::vector<int> g;
    if (i < 0 || i >= (int) a.clips.size()) return g;
    const int l = a.clips[(size_t) i].link;
    if (l < 0) return { i };
    for (int k = 0; k < (int) a.clips.size(); ++k)
        if (a.clips[(size_t) k].link == l) g.push_back(k);
    return g;
}

bool isLinked(const Arrangement& a, int i) { return group(a, i).size() > 1; }

int split(Arrangement& a, double t, int only)
{
    std::set<int> targets;
    if (only >= 0)
        for (int k : group(a, only)) targets.insert(k);
    else
        for (int k = 0; k < (int) a.clips.size(); ++k) targets.insert(k);
    int next = newLink(a);
    std::map<int, int> rightLink; // old link -> the right parts' link
    std::vector<Clip> out;
    int count = 0;
    for (int k = 0; k < (int) a.clips.size(); ++k)
    {
        const Clip c = a.clips[(size_t) k];
        if (targets.count(k) == 0 || t - c.at < kMinClip || c.end() - t < kMinClip)
        {
            out.push_back(c);
            continue;
        }
        Clip left = c, right = c;
        left.out = c.sourceTime(t);
        left.fadeOut = 0.0;
        right.in = left.out;
        right.at = t;
        right.fadeIn = 0.0;
        if (c.link >= 0)
        {
            auto it = rightLink.find(c.link);
            if (it == rightLink.end()) it = rightLink.emplace(c.link, next++).first;
            right.link = it->second;
        }
        clampFades(left);
        clampFades(right);
        out.push_back(left);
        out.push_back(right);
        ++count;
    }
    a.clips = std::move(out);
    return count;
}

int bringToTop(Arrangement& a, int i, bool withGroup)
{
    if (i < 0 || i >= (int) a.clips.size()) return i;
    const auto g = withGroup ? group(a, i) : std::vector<int> { i };
    const std::set<int> gs(g.begin(), g.end());
    std::vector<Clip> rest, top;
    int newIndex = -1;
    for (int k = 0; k < (int) a.clips.size(); ++k)
        (gs.count(k) != 0 ? top : rest).push_back(a.clips[(size_t) k]);
    for (int k = 0, n = 0; k < (int) a.clips.size(); ++k)
        if (gs.count(k) != 0) { if (k == i) newIndex = (int) rest.size() + n; ++n; }
    rest.insert(rest.end(), top.begin(), top.end());
    a.clips = std::move(rest);
    return newIndex;
}

double move(Arrangement& a, int i, double delta, bool withGroup)
{
    const auto g = withGroup ? group(a, i) : std::vector<int> { i };
    if (g.empty()) return 0.0;
    double minAt = 1.0e18;
    for (int k : g) minAt = std::min(minAt, a.clips[(size_t) k].at);
    if (minAt + delta < 0.0) delta = -minAt;
    for (int k : g) a.clips[(size_t) k].at += delta;
    return delta;
}

void trimStart(Arrangement& a, int i, double t, bool withGroup)
{
    const auto g = withGroup ? group(a, i) : std::vector<int> { i };
    if (g.empty()) return;
    double change = t - a.clips[(size_t) i].at, lo = -1.0e18, hi = 1.0e18;
    for (int k : g)
    {
        const auto& c = a.clips[(size_t) k];
        lo = std::max({ lo, -c.in, -c.at });
        hi = std::min(hi, c.length() - kMinClip);
    }
    if (lo > hi) return;
    change = juce::jlimit(lo, hi, change);
    for (int k : g)
    {
        auto& c = a.clips[(size_t) k];
        c.in += change;
        c.at += change;
        clampFades(c);
    }
}

void trimEnd(Arrangement& a, int i, double t, bool withGroup)
{
    const auto g = withGroup ? group(a, i) : std::vector<int> { i };
    if (g.empty()) return;
    double change = t - a.clips[(size_t) i].end(), lo = -1.0e18, hi = 1.0e18;
    for (int k : g)
    {
        const auto& c = a.clips[(size_t) k];
        lo = std::max(lo, kMinClip - c.length());
        const double dur = c.source >= 0 && c.source < (int) a.sources.size() ? a.sources[(size_t) c.source].duration : 0.0;
        if (dur > 0.0) hi = std::min(hi, dur - c.out);
    }
    if (lo > hi) return;
    change = juce::jlimit(lo, hi, change);
    for (int k : g)
    {
        auto& c = a.clips[(size_t) k];
        c.out += change;
        clampFades(c);
    }
}

void remove(Arrangement& a, int i, bool withGroup)
{
    auto g = withGroup ? group(a, i) : std::vector<int> { i };
    std::sort(g.rbegin(), g.rend());
    for (int k : g)
        if (k >= 0 && k < (int) a.clips.size()) a.clips.erase(a.clips.begin() + k);
    if (!withGroup)
    {
        // a partner left alone is not linked any more
        std::map<int, int> count;
        for (const auto& c : a.clips) if (c.link >= 0) ++count[c.link];
        for (auto& c : a.clips) if (c.link >= 0 && count[c.link] < 2) c.link = -1;
    }
}

void unlink(Arrangement& a, int i)
{
    for (int k : group(a, i)) a.clips[(size_t) k].link = -1;
}

bool linkWithOther(Arrangement& a, int i)
{
    if (i < 0 || i >= (int) a.clips.size()) return false;
    const auto& c = a.clips[(size_t) i];
    int best = -1;
    double bestOverlap = 0.0;
    for (int k = 0; k < (int) a.clips.size(); ++k)
    {
        const auto& o = a.clips[(size_t) k];
        if (o.lane == c.lane) continue;
        const double ov = std::min(c.end(), o.end()) - std::max(c.at, o.at);
        if (ov > bestOverlap + 1.0e-9) { bestOverlap = ov; best = k; }
    }
    if (best < 0) return false;
    unlink(a, i);
    auto& o = a.clips[(size_t) best];
    if (o.link < 0) o.link = newLink(a);
    a.clips[(size_t) i].link = o.link;
    return true;
}

void setFade(Arrangement& a, int i, bool fadeIn, double seconds, bool withGroup)
{
    const double s = std::max(0.0, std::round(seconds / kFadeStep) * kFadeStep);
    for (int k : withGroup ? group(a, i) : std::vector<int> { i })
    {
        if (k < 0 || k >= (int) a.clips.size()) continue;
        auto& c = a.clips[(size_t) k];
        (fadeIn ? c.fadeIn : c.fadeOut) = s;
        clampFades(c);
    }
}

double level(const Clip& c, double t)
{
    double l = 1.0;
    if (c.fadeIn > 0.0) l = std::min(l, (t - c.at) / c.fadeIn);
    if (c.fadeOut > 0.0) l = std::min(l, (c.end() - t) / c.fadeOut);
    return juce::jlimit(0.0, 1.0, l);
}

std::vector<int> picturesAt(const Arrangement& a, double t)
{
    std::vector<int> v;
    for (int k = 0; k < (int) a.clips.size(); ++k)
        if (a.clips[(size_t) k].lane == picture && a.clips[(size_t) k].covers(t)) v.push_back(k);
    return v;
}

int topPictureAt(const Arrangement& a, double t)
{
    const auto v = picturesAt(a, t);
    return v.empty() ? -1 : v.back();
}

std::vector<Piece> pictureTimeline(const Arrangement& a)
{
    std::vector<double> at { 0.0, a.length() };
    for (const auto& c : a.clips)
        if (c.lane == picture) { at.push_back(c.at); at.push_back(c.end()); }
    std::sort(at.begin(), at.end());
    at.erase(std::unique(at.begin(), at.end(), [](double x, double y) { return std::abs(x - y) < 1.0e-9; }), at.end());
    std::vector<Piece> out;
    for (size_t i = 0; i + 1 < at.size(); ++i)
    {
        const int top = topPictureAt(a, 0.5 * (at[i] + at[i + 1]));
        if (!out.empty() && out.back().clip == top && std::abs(out.back().to - at[i]) < 1.0e-9) out.back().to = at[i + 1];
        else out.push_back({ at[i], at[i + 1], top });
    }
    return out;
}

static std::vector<double> snapPoints(const Arrangement& a, const std::set<int>& ignore, double playhead)
{
    std::vector<double> p { 0.0 };
    if (playhead >= 0.0) p.push_back(playhead);
    for (int k = 0; k < (int) a.clips.size(); ++k)
        if (ignore.count(k) == 0) { p.push_back(a.clips[(size_t) k].at); p.push_back(a.clips[(size_t) k].end()); }
    return p;
}

double snap(const Arrangement& a, double t, double tolerance, int ignore, double playhead)
{
    double best = t, bestD = tolerance;
    const auto g = group(a, ignore);
    for (double p : snapPoints(a, std::set<int>(g.begin(), g.end()), playhead))
        if (std::abs(p - t) < bestD) { bestD = std::abs(p - t); best = p; }
    return best;
}

double snapMove(const Arrangement& a, int i, double delta, double tolerance, double playhead, bool withGroup)
{
    const auto g = withGroup ? group(a, i) : std::vector<int> { i };
    const std::set<int> gs(g.begin(), g.end());
    const auto points = snapPoints(a, gs, playhead);
    double bestAdj = 0.0, bestD = tolerance;
    for (int k : g)
    {
        const auto& c = a.clips[(size_t) k];
        for (double edge : { c.at + delta, c.end() + delta })
            for (double p : points)
                if (std::abs(p - edge) < bestD) { bestD = std::abs(p - edge); bestAdj = p - edge; }
    }
    return delta + bestAdj;
}

juce::ValueTree toTree(const Arrangement& a)
{
    juce::ValueTree t("CLIPS");
    for (const auto& s : a.sources)
    {
        juce::ValueTree v("SOURCE");
        v.setProperty("file", s.file.getFullPathName(), nullptr);
        v.setProperty("duration", s.duration, nullptr);
        v.setProperty("picture", s.hasPicture, nullptr);
        v.setProperty("sound", s.hasSound, nullptr);
        t.appendChild(v, nullptr);
    }
    for (const auto& c : a.clips)
    {
        juce::ValueTree v("CLIP");
        v.setProperty("lane", c.lane, nullptr);
        v.setProperty("source", c.source, nullptr);
        v.setProperty("in", c.in, nullptr);
        v.setProperty("out", c.out, nullptr);
        v.setProperty("at", c.at, nullptr);
        v.setProperty("link", c.link, nullptr);
        v.setProperty("fadeIn", c.fadeIn, nullptr);
        v.setProperty("fadeOut", c.fadeOut, nullptr);
        t.appendChild(v, nullptr);
    }
    return t;
}

Arrangement fromTree(const juce::ValueTree& t, juce::StringArray* missing)
{
    Arrangement a;
    if (!t.isValid()) return a;
    std::vector<int> map; // tree's source index -> a.sources index (-1 = missing)
    for (const auto& v : t)
    {
        if (!v.hasType("SOURCE")) continue;
        Source s;
        s.file = juce::File(v.getProperty("file").toString());
        s.duration = (double) v.getProperty("duration", 0.0);
        s.hasPicture = (bool) v.getProperty("picture", true);
        s.hasSound = (bool) v.getProperty("sound", true);
        if (!s.file.existsAsFile())
        {
            if (missing != nullptr) missing->addIfNotAlreadyThere(s.file.getFileName());
            map.push_back(-1);
            continue;
        }
        a.sources.push_back(s);
        map.push_back((int) a.sources.size() - 1);
    }
    for (const auto& v : t)
    {
        if (!v.hasType("CLIP")) continue;
        Clip c;
        c.lane = (int) v.getProperty("lane", 0) == sound ? sound : picture;
        const int src = (int) v.getProperty("source", -1);
        if (src < 0 || src >= (int) map.size() || map[(size_t) src] < 0) continue;
        c.source = map[(size_t) src];
        c.in = (double) v.getProperty("in", 0.0);
        c.out = (double) v.getProperty("out", 0.0);
        c.at = (double) v.getProperty("at", 0.0);
        c.link = (int) v.getProperty("link", -1);
        c.fadeIn = (double) v.getProperty("fadeIn", 0.0);
        c.fadeOut = (double) v.getProperty("fadeOut", 0.0);
        if (c.length() < kMinClip * 0.5) continue;
        clampFades(c);
        a.clips.push_back(c);
    }
    return a;
}

// ---- the timeline's sound ----
SoundReader::SoundReader(Arrangement a, Opener o) : juce::AudioFormatReader(nullptr, "AMPSURD clips"), arr(std::move(a)), open(std::move(o))
{
    sampleRate = kRate;
    numChannels = 2;
    bitsPerSample = 32;
    usesFloatingPointData = true;
    lengthInSamples = (juce::int64) std::ceil(arr.length() * kRate);
    readers.resize(arr.clips.size());
    tried.assign(arr.clips.size(), false);
}

bool SoundReader::readSamples(int* const* dest, int numDest, int destOffset, juce::int64 start, int num)
{
    for (int ch = 0; ch < numDest; ++ch)
        if (dest[ch] != nullptr) juce::FloatVectorOperations::clear(reinterpret_cast<float*>(dest[ch]) + destOffset, num);
    for (size_t k = 0; k < arr.clips.size(); ++k)
    {
        const auto& c = arr.clips[k];
        if (c.lane != sound || c.source < 0 || c.source >= (int) arr.sources.size()) continue;
        const auto s0 = (juce::int64) std::llround(c.at * kRate), s1 = (juce::int64) std::llround(c.end() * kRate);
        const auto a = std::max(start, s0), b = std::min(start + (juce::int64) num, s1);
        if (a >= b) continue;
        if (!tried[k])
        {
            tried[k] = true;
            if (open) readers[k] = open(arr.sources[(size_t) c.source].file);
        }
        auto* r = readers[k].get();
        if (r == nullptr || r->sampleRate <= 0.0) continue;
        const int n = (int) (b - a);
        const double t0 = c.in + (double) (a - s0) / kRate; // its own time of the first sample
        const double ratio = r->sampleRate / kRate;
        const bool same = std::abs(ratio - 1.0) < 1.0e-6;
        const juce::int64 srcPos = same ? (juce::int64) std::llround(t0 * r->sampleRate) : (juce::int64) std::floor(t0 * r->sampleRate);
        const int m = same ? n : (int) std::ceil(n * ratio) + 3;
        tmp.setSize(2, m, false, false, true);
        tmp.clear();
        r->read(&tmp, 0, m, srcPos, true, true);
        if (r->numChannels == 1) tmp.copyFrom(1, 0, tmp, 0, 0, m);
        const double frac0 = same ? 0.0 : t0 * r->sampleRate - (double) srcPos;
        for (int ch = 0; ch < numDest && ch < 2; ++ch)
        {
            if (dest[ch] == nullptr) continue;
            auto* d = reinterpret_cast<float*>(dest[ch]) + destOffset + (a - start);
            const float* src = tmp.getReadPointer(ch);
            for (int i = 0; i < n; ++i)
            {
                const double g = level(c, (double) (a + i) / kRate);
                float v;
                if (same) v = src[i];
                else
                {
                    const double x = frac0 + i * ratio;
                    const int idx = (int) x;
                    const float f = (float) (x - idx);
                    v = idx + 1 < m ? src[idx] * (1.0f - f) + src[idx + 1] * f : 0.0f;
                }
                d[i] += (float) g * v;
            }
        }
    }
    return true;
}
} // namespace ampsurd::arrange
