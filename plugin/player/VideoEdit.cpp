#include "VideoEdit.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>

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

// ---- angles ----
std::vector<Use> addUse(std::vector<Use> uses, Use u)
{
    if (!std::isfinite(u.from) || !std::isfinite(u.to)) return uses;
    if (u.to < u.from) std::swap(u.from, u.to);
    u.from = std::max(0.0, u.from);
    std::vector<Use> out;
    for (const auto& x : uses)
    {
        if (x.to <= u.from || x.from >= u.to) { out.push_back(x); continue; }
        if (x.from < u.from) out.push_back({ x.from, u.from, x.angle });
        if (x.to > u.to) out.push_back({ u.to, x.to, x.angle });
    }
    if (u.angle >= 0) out.push_back(u);
    std::sort(out.begin(), out.end(), [](const Use& a, const Use& b) { return a.from < b.from; });
    std::vector<Use> joined;
    for (const auto& x : out)
    {
        if (x.to - x.from < kMinCutSeconds) continue;
        if (!joined.empty() && joined.back().angle == x.angle && x.from <= joined.back().to + 1.0e-9) joined.back().to = std::max(joined.back().to, x.to);
        else joined.push_back(x);
    }
    return joined;
}

int angleAt(const std::vector<Use>& uses, double t)
{
    for (const auto& u : uses)
        if (t >= u.from && t < u.to) return u.angle;
    return -1;
}

void removeAngle(std::vector<Angle>& angles, std::vector<Use>& uses, int index)
{
    if (index < 0 || index >= (int) angles.size()) return;
    angles.erase(angles.begin() + index);
    std::vector<Use> kept;
    for (auto u : uses)
    {
        if (u.angle == index) continue;
        if (u.angle > index) --u.angle;
        kept.push_back(u);
    }
    uses = std::move(kept);
}

// ---- lining up by the sound ----
namespace
{
void fft(std::vector<std::complex<double>>& a, bool inverse)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; (j & bit) != 0; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = 2.0 * juce::MathConstants<double>::pi / (double) len * (inverse ? 1.0 : -1.0);
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w(1.0, 0.0);
            for (size_t k = 0; k < len / 2; ++k)
            {
                const auto x = a[i + k], y = a[i + k + len / 2] * w;
                a[i + k] = x + y;
                a[i + k + len / 2] = x - y;
                w *= wl;
            }
        }
    }
    if (inverse)
        for (auto& x : a) x /= (double) n;
}

// note onsets: the rise of the loudness (log energy) per step of `hop` samples, zero mean, unit spread
std::vector<double> onsets(const std::vector<float>& x, int hop)
{
    const size_t n = hop > 0 ? x.size() / (size_t) hop : 0;
    std::vector<double> le(n), on(n, 0.0);
    for (size_t k = 0; k < n; ++k)
    {
        double e = 0.0;
        for (int i = 0; i < hop; ++i) { const double v = x[k * (size_t) hop + (size_t) i]; e += v * v; }
        le[k] = std::log10(e / hop + 1.0e-10);
    }
    for (size_t k = 1; k < n; ++k) on[k] = std::max(0.0, le[k] - le[k - 1]);
    double mean = 0.0, sq = 0.0;
    for (auto v : on) mean += v;
    mean /= std::max<size_t>(1, n);
    for (auto& v : on) { v -= mean; sq += v * v; }
    const double sd = std::sqrt(sq / std::max<size_t>(1, n));
    if (sd > 0.0)
        for (auto& v : on) v /= sd;
    return on;
}
} // namespace

SyncResult findSoundOffset(const std::vector<float>& ref, const std::vector<float>& other, double rate)
{
    SyncResult res;
    const int hop = std::max(1, (int) std::lround(rate * 0.005));
    const auto a = onsets(ref, hop), b = onsets(other, hop);
    if (a.size() < 200 || b.size() < 200) return res; // under a second: nothing to line up
    size_t n = 1;
    while (n < a.size() + b.size()) n <<= 1;
    std::vector<std::complex<double>> fa(n), fb(n);
    for (size_t i = 0; i < a.size(); ++i) fa[i] = a[i];
    for (size_t i = 0; i < b.size(); ++i) fb[i] = b[i];
    fft(fa, false);
    fft(fb, false);
    for (size_t i = 0; i < n; ++i) fa[i] *= std::conj(fb[i]);
    fft(fa, true);
    // c[lag] = sum ref[k + lag] * other[k]: lag >= 0 at lag, lag < 0 at n + lag. Needs some overlap (2 s).
    const long minOverlap = std::min<long>(400, (long) std::min(a.size(), b.size()) / 2);
    auto lagOf = [&](size_t i) { return i < n / 2 ? (long) i : (long) i - (long) n; };
    auto overlap = [&](long lag) { return std::min<long>((long) a.size(), lag + (long) b.size()) - std::max<long>(0, lag); };
    long best = 0;
    double bestV = -1.0e300;
    for (size_t i = 0; i < n; ++i)
    {
        const long lag = lagOf(i);
        if (overlap(lag) < minOverlap) continue;
        if (fa[i].real() > bestV) { bestV = fa[i].real(); best = lag; }
    }
    if (bestV <= 0.0) return res;
    double second = 0.0;
    for (size_t i = 0; i < n; ++i)
    {
        const long lag = lagOf(i);
        if (std::abs(lag - best) <= 10 || overlap(lag) < minOverlap) continue;
        second = std::max(second, fa[i].real());
    }
    res.found = true;
    res.confidence = (float) juce::jlimit(0.0, 1.0, (bestV - second) / bestV);
    // finer: 1 ms steps, +-8 ms around the match, over the common part (at most 60 s of it, from its middle)
    const int fineHop = std::max(1, (int) std::lround(rate * 0.001));
    const long coarse = best * hop; // samples
    const long s0 = std::max<long>(0, coarse), s1 = std::min<long>((long) ref.size(), coarse + (long) other.size());
    const long len = std::min<long>(s1 - s0, (long) (60.0 * rate));
    double offsetSamples = (double) coarse;
    if (len > (long) rate)
    {
        const long mid = (s0 + s1) / 2, r0 = std::max(s0, mid - len / 2);
        std::vector<float> ra((size_t) len), ob;
        std::memcpy(ra.data(), ref.data() + r0, (size_t) len * sizeof(float));
        const auto fa2 = onsets(ra, fineHop);
        long bestFine = 0;
        double bestFineV = -1.0e300;
        const long span = 8 * fineHop;
        for (long d = -span; d <= span; d += std::max(1, fineHop / 4))
        {
            const long o0 = r0 - coarse - d; // other's sample at ref sample r0 (lag coarse + d)
            ob.assign((size_t) len, 0.0f);
            for (long i = 0; i < len; ++i)
            {
                const long oi = o0 + i;
                if (oi >= 0 && oi < (long) other.size()) ob[(size_t) i] = other[(size_t) oi];
            }
            const auto fb2 = onsets(ob, fineHop);
            double v = 0.0;
            for (size_t i = 0; i < std::min(fa2.size(), fb2.size()); ++i) v += fa2[i] * fb2[i];
            if (v > bestFineV) { bestFineV = v; bestFine = d; }
        }
        offsetSamples = (double) (coarse + bestFine);
    }
    res.offset = offsetSamples / rate;
    return res;
}

void rotatePlane(const uint8_t* src, int w, int h, int pitch, int channels, int degrees, std::vector<uint8_t>& dst, int& dw, int& dh)
{
    degrees = ((degrees % 360) + 360) % 360;
    const bool turn = degrees == 90 || degrees == 270;
    dw = turn ? h : w;
    dh = turn ? w : h;
    dst.resize((size_t) dw * (size_t) dh * (size_t) channels);
    for (int y = 0; y < h; ++y)
    {
        const uint8_t* row = src + (size_t) y * (size_t) pitch;
        for (int x = 0; x < w; ++x)
        {
            int nx = x, ny = y;
            if (degrees == 90) { nx = h - 1 - y; ny = x; }
            else if (degrees == 180) { nx = w - 1 - x; ny = h - 1 - y; }
            else if (degrees == 270) { nx = y; ny = w - 1 - x; }
            std::memcpy(dst.data() + ((size_t) ny * (size_t) dw + (size_t) nx) * (size_t) channels, row + (size_t) x * (size_t) channels, (size_t) channels);
        }
    }
}
} // namespace ampsurd::video
