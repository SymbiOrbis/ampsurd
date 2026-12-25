#include "ampsurd/ToneMatch.h"

#include "ampsurd/CaptureAnalyzer.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <map>
#include <mutex>
#include <numeric>
#include <thread>

namespace ampsurd::match
{
namespace
{
constexpr double kPi = 3.14159265358979323846;
constexpr int kFft = 8192; // long-term spectrum frames (an IR of 2048 samples is short against them)

double meanOf(const Bands& b)
{
    double s = 0.0;
    for (double v : b) s += v;
    return s / kBands;
}

Bands levelRemoved(Bands b)
{
    const double m = meanOf(b);
    for (double& v : b) v -= m;
    return b;
}

double rms(const Bands& b)
{
    double s = 0.0;
    for (double v : b) s += v * v;
    return std::sqrt(s / kBands);
}

// energy of `block`-sample blocks
std::vector<double> blockEnergy(const std::vector<double>& x, size_t from, size_t to, int block)
{
    std::vector<double> e;
    if (block <= 0) return e;
    for (size_t i = from; i + (size_t) block <= to; i += (size_t) block)
    {
        double s = 0.0;
        for (int k = 0; k < block; ++k) s += x[i + (size_t) k] * x[i + (size_t) k];
        e.push_back(s / block);
    }
    return e;
}

// note onsets: the rise of the (log) block energy
std::vector<double> onsets(const std::vector<double>& x, int block)
{
    const auto e = blockEnergy(x, 0, x.size(), block);
    std::vector<double> o(e.size(), 0.0);
    double peak = 0.0;
    for (double v : e) peak = std::max(peak, v);
    const double floor = std::max(1e-14, peak * 1e-6); // 60 dB below the loudest: noise does not count
    for (size_t i = 1; i < e.size(); ++i)
        o[i] = std::max(0.0, std::log(std::max(e[i], floor)) - std::log(std::max(e[i - 1], floor)));
    return o;
}

// best lag of b against a (b[i] ~ a[i - lag]) within +-maxLag blocks; correlation of mean-removed signals
int bestLag(const std::vector<double>& a, const std::vector<double>& b, int maxLag, int centre, int span, double& confidence)
{
    const double ma = a.empty() ? 0.0 : std::accumulate(a.begin(), a.end(), 0.0) / (double) a.size();
    const double mb = b.empty() ? 0.0 : std::accumulate(b.begin(), b.end(), 0.0) / (double) b.size();
    std::vector<double> c;
    std::vector<int> lags;
    for (int lag = centre - span; lag <= centre + span; ++lag)
    {
        if (std::abs(lag) > maxLag) continue;
        double s = 0.0;
        for (size_t i = 0; i < a.size(); ++i)
        {
            const long j = (long) i + lag;
            if (j < 0 || j >= (long) b.size()) continue;
            s += (a[i] - ma) * (b[(size_t) j] - mb);
        }
        c.push_back(s);
        lags.push_back(lag);
    }
    if (c.empty()) { confidence = 0.0; return 0; }
    const size_t best = (size_t) (std::max_element(c.begin(), c.end()) - c.begin());
    double mean = 0.0, sq = 0.0;
    for (double v : c) { mean += v; sq += v * v; }
    mean /= (double) c.size();
    const double sd = std::sqrt(std::max(0.0, sq / (double) c.size() - mean * mean));
    confidence = sd > 0.0 ? (c[best] - mean) / sd : 0.0;
    return lags[best];
}

// the playing's level per 10 ms block (dB), from sample `from`, `count` blocks
std::vector<double> envelopeDb(const std::vector<double>& x, size_t from, size_t count, int block)
{
    std::vector<double> e;
    e.reserve(count);
    for (size_t k = 0; k < count; ++k)
    {
        const size_t i = from + k * (size_t) block;
        double s = 0.0;
        if (i + (size_t) block <= x.size())
            for (int n = 0; n < block; ++n) s += x[i + (size_t) n] * x[i + (size_t) n];
        e.push_back(10.0 * std::log10(s / block + 1e-20));
    }
    return e;
}

// the output's energy per band in 20 ms blocks (2048-point frames around each block): any IR / EQ curve can then be
// applied per band without playing the capture again - a cabinet changes how loud the output follows the DI (it
// takes away the harmonics that more drive adds)
using BlockBands = std::vector<Bands>;
BlockBands blockBands(const std::vector<double>& x, size_t from, size_t count, int block, double sr)
{
    constexpr int n = 2048;
    std::vector<double> win((size_t) n);
    for (int i = 0; i < n; ++i) win[(size_t) i] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / (n - 1));
    std::vector<int> bandOf((size_t) n / 2 + 1, -1);
    const double binHz = sr / n;
    for (int k = 1; k <= n / 2; ++k)
    {
        const double pos = std::log2(k * binHz / 63.0) * 3.0;
        const int b = (int) std::lround(pos);
        if (b >= 0 && b < kBands) bandOf[(size_t) k] = b;
        else if (b < 0 && pos > -1.5) bandOf[(size_t) k] = 0;
    }
    BlockBands out(count);
    std::vector<std::complex<double>> buf((size_t) n);
    for (size_t i = 0; i < count; ++i)
    {
        const long centre = (long) (from + i * (size_t) block) + block / 2;
        for (int k = 0; k < n; ++k)
        {
            const long s = centre - n / 2 + k;
            buf[(size_t) k] = { s >= 0 && s < (long) x.size() ? x[(size_t) s] * win[(size_t) k] : 0.0, 0.0 };
        }
        CaptureAnalyzer::fft(buf, false);
        Bands e {};
        for (int k = 1; k <= n / 2; ++k)
            if (bandOf[(size_t) k] >= 0) e[(size_t) bandOf[(size_t) k]] += std::norm(buf[(size_t) k]);
        out[i] = e;
    }
    return out;
}

// the output level per block (dB) with a curve (dB per band) applied
std::vector<double> levelsWith(const BlockBands& bb, const Bands* curveDb)
{
    Bands g {};
    for (int b = 0; b < kBands; ++b) g[(size_t) b] = curveDb != nullptr ? std::pow(10.0, (*curveDb)[(size_t) b] / 10.0) : 1.0;
    std::vector<double> out;
    out.reserve(bb.size());
    for (const auto& e : bb)
    {
        double s = 0.0;
        for (int b = 0; b < kBands; ++b) s += e[(size_t) b] * g[(size_t) b];
        out.push_back(10.0 * std::log10(s + 1e-20));
    }
    return out;
}

// how the output level follows the DI level: slope of a line through (DI dB, output dB) of the blocks where the DI
// plays (within 35 dB of its loudest) - 1 = clean, small = compressed / high gain
double slope(const std::vector<double>& diDb, const std::vector<double>& outDb)
{
    double peak = -400.0;
    for (double v : diDb) peak = std::max(peak, v);
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    int n = 0;
    for (size_t i = 1; i + 1 < diDb.size() && i + 1 < outDb.size(); ++i)
    {
        // only where the DI is steady (not at a note's start or end: there the cabinet's / EQ's ringing smears the
        // output level into the next block, which says nothing about the amp's compression)
        if (diDb[i] < peak - 35.0 || std::abs(diDb[i] - diDb[i - 1]) > 3.0 || std::abs(diDb[i + 1] - diDb[i]) > 3.0) continue;
        sx += diDb[i]; sy += outDb[i]; sxx += diDb[i] * diDb[i]; sxy += diDb[i] * outDb[i];
        ++n;
    }
    if (n < 20) return 1.0;
    const double d = n * sxx - sx * sx;
    return std::abs(d) < 1e-9 ? 1.0 : (n * sxy - sx * sy) / d;
}

// the most played stretch of `seconds` (start sample), searched in 0.5 s steps within [lo, hi)
size_t busiestWindow(const std::vector<double>& x, size_t lo, size_t hi, size_t len, double sr)
{
    if (hi <= lo + len) return lo;
    const int block = std::max(1, (int) (0.02 * sr));
    const auto e = blockEnergy(x, 0, x.size(), block);
    double peak = 0.0;
    for (double v : e) peak = std::max(peak, v);
    const double thr = peak * 1e-4; // 40 dB below the loudest
    size_t best = lo;
    double bestScore = -1.0;
    for (size_t s = lo; s + len <= hi; s += (size_t) (0.5 * sr))
    {
        double score = 0.0;
        for (size_t b = s / (size_t) block; b < (s + len) / (size_t) block && b < e.size(); ++b) score += e[b] > thr ? 1.0 : 0.0;
        if (score > bestScore) { bestScore = score; best = s; }
    }
    return best;
}

struct Rendered
{
    Bands spectrum {};
    BlockBands blocks; // sameTake: per 20 ms block of the DI's envelope
    bool ok = false;
};

// the DI window through the capture as AMPSURD plays it
Rendered render(const Candidate& c, bool eco, double driveDb, const std::vector<double>& di, size_t from, size_t len,
                const std::vector<double>* diEnvDb, const Options& o, std::string& error)
{
    Rendered r;
    const int blockSize = 512;
    auto loaded = CaptureModel::load(c.file, o.sampleRate, blockSize, eco);
    if (!loaded.model) { error = loaded.error.empty() ? "cannot be loaded" : loaded.error; return r; }
    auto& m = *loaded.model;
    const double trim = o.trimDb ? o.trimDb(m.getInfo()) : 0.0;
    const double g = std::pow(10.0, (driveDb + trim) / 20.0);
    const size_t pre = std::min(from, (size_t) (0.3 * o.sampleRate)); // the model settles before the window
    const size_t start = from - pre, total = pre + len + (size_t) m.getLatencySamples();
    std::vector<Sample> in((size_t) blockSize), out((size_t) blockSize);
    std::vector<double> y;
    y.reserve(total);
    for (size_t i = 0; i < total; i += (size_t) blockSize)
    {
        const int n = (int) std::min((size_t) blockSize, total - i);
        for (int k = 0; k < n; ++k)
        {
            const size_t s = start + i + (size_t) k;
            in[(size_t) k] = s < di.size() ? di[s] * g : 0.0;
        }
        m.process(in.data(), out.data(), n, true);
        for (int k = 0; k < n; ++k) y.push_back(std::isfinite(out[(size_t) k]) ? out[(size_t) k] : 0.0);
    }
    const size_t skip = pre + (size_t) m.getLatencySamples();
    std::vector<double> win(y.begin() + (long) std::min(skip, y.size()), y.end());
    if (win.size() > len) win.resize(len);
    if (!spectrum(win, o.sampleRate, r.spectrum)) { error = "no sound came out"; return r; }
    if (diEnvDb != nullptr) r.blocks = blockBands(win, 0, diEnvDb->size(), std::max(1, (int) (0.02 * o.sampleRate)), o.sampleRate);
    r.ok = true;
    return r;
}

// the IR grid: every speaker x mic row at 0 / 25 / 50 / 75 / 100 mm
std::vector<CabPoint> irGrid()
{
    std::vector<CabPoint> g;
    for (int row = 0; row < CabIrModel::kRows; ++row)
        for (double mm : { 0.0, 25.0, 50.0, 75.0, 100.0 })
        {
            CabPoint p;
            p.row = row;
            p.mm = mm;
            g.push_back(p);
        }
    return g;
}

struct Scored
{
    double score = 1e9;
    bool withIr = false;
    CabPoint ir;
    EqFit eq;
    double spectrumDb = 0.0, dyn = 0.0;
    Bands cand {};
};

Scored scoreWith(const Bands& candDb, const Bands* irDb, const Bands& refDb, const BlockBands* blocks, const std::vector<double>* diEnv,
                 double slopeRef, double sr)
{
    const bool dynamics = blocks != nullptr && diEnv != nullptr && !blocks->empty();
    Scored s;
    Bands c = candDb;
    if (irDb != nullptr)
        for (int b = 0; b < kBands; ++b) c[(size_t) b] += (*irDb)[(size_t) b];
    c = levelRemoved(c);
    Bands d {};
    for (int b = 0; b < kBands; ++b) d[(size_t) b] = refDb[(size_t) b] - c[(size_t) b];
    d = levelRemoved(d);
    s.spectrumDb = rms(d);
    s.eq = fitEq(d, sr);
    if (dynamics)
    {
        Bands curve = s.eq.curveDb; // the cabinet and the EQ as they will be heard
        if (irDb != nullptr)
            for (int b = 0; b < kBands; ++b) curve[(size_t) b] += (*irDb)[(size_t) b];
        s.dyn = std::abs(slope(*diEnv, levelsWith(*blocks, &curve)) - slopeRef);
    }
    // what the EQ cannot fix counts fully, the EQ's own size a little (a capture that needs less correction is
    // closer), the dynamics: 0.1 of slope ~ 1 dB
    s.score = s.eq.residualDb + 0.3 * s.eq.amountDb + 10.0 * s.dyn;
    s.cand = c;
    return s;
}
} // namespace

const std::array<double, kBands>& bandCentres()
{
    static const std::array<double, kBands> c = [] {
        std::array<double, kBands> a {};
        for (int i = 0; i < kBands; ++i) a[(size_t) i] = 63.0 * std::pow(2.0, i / 3.0); // 63 Hz .. ~12.7 kHz
        return a;
    }();
    return c;
}

bool spectrum(const std::vector<double>& x, double sr, Bands& out)
{
    if (x.size() < (size_t) kFft || sr <= 0.0) return false;
    std::vector<double> win((size_t) kFft);
    for (int i = 0; i < kFft; ++i) win[(size_t) i] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / (kFft - 1));
    std::vector<std::vector<double>> frames;
    std::vector<double> energy;
    std::vector<std::complex<double>> buf((size_t) kFft);
    for (size_t s = 0; s + (size_t) kFft <= x.size(); s += kFft / 2)
    {
        double e = 0.0;
        for (int i = 0; i < kFft; ++i)
        {
            const double v = x[s + (size_t) i];
            e += v * v;
            buf[(size_t) i] = { v * win[(size_t) i], 0.0 };
        }
        CaptureAnalyzer::fft(buf, false);
        std::vector<double> p((size_t) kFft / 2 + 1);
        for (int k = 0; k <= kFft / 2; ++k) p[(size_t) k] = std::norm(buf[(size_t) k]);
        frames.push_back(std::move(p));
        energy.push_back(e);
    }
    const double peak = *std::max_element(energy.begin(), energy.end());
    if (!(peak > 1e-16)) return false;
    std::vector<double> sum((size_t) kFft / 2 + 1, 0.0);
    int used = 0;
    for (size_t f = 0; f < frames.size(); ++f)
        if (energy[f] > peak * 1e-4)
        {
            for (size_t k = 0; k < sum.size(); ++k) sum[k] += frames[f][k];
            ++used;
        }
    if (used == 0) return false;
    const double binHz = sr / kFft;
    for (int b = 0; b < kBands; ++b)
    {
        const double fc = bandCentres()[(size_t) b];
        const double lo = fc / std::pow(2.0, 1.0 / 6.0), hi = fc * std::pow(2.0, 1.0 / 6.0);
        double s = 0.0;
        int n = 0;
        for (int k = std::max(1, (int) std::floor(lo / binHz)); k <= (int) std::ceil(hi / binHz) && k <= kFft / 2; ++k)
        {
            const double f = k * binHz;
            if (f < lo || f > hi) continue;
            s += sum[(size_t) k];
            ++n;
        }
        if (n == 0) // a band narrower than a bin (low bands at high rates): the nearest bin
        {
            const int k = std::clamp((int) std::lround(fc / binHz), 1, kFft / 2);
            s = sum[(size_t) k];
            n = 1;
        }
        out[(size_t) b] = 10.0 * std::log10(s / n / used + 1e-30);
    }
    return true;
}

double activeRmsDb(const std::vector<double>& x, double sr)
{
    const auto e = blockEnergy(x, 0, x.size(), std::max(1, (int) (0.02 * sr)));
    if (e.empty()) return -200.0;
    const double peak = *std::max_element(e.begin(), e.end());
    if (!(peak > 1e-20)) return -200.0;
    double s = 0.0;
    int n = 0;
    for (double v : e)
        if (v > peak * 1e-4) { s += v; ++n; }
    return 10.0 * std::log10(s / n);
}

Alignment align(const std::vector<double>& di, const std::vector<double>& ref, double sr, double maxLagSeconds)
{
    Alignment a;
    if (di.size() < (size_t) (sr * 0.5) || ref.size() < (size_t) (sr * 0.5)) return a;
    // 5 ms onsets over the whole range, then 1 ms around the best
    const int coarse = std::max(1, (int) (0.005 * sr)), fine = std::max(1, (int) (0.001 * sr));
    double conf = 0.0;
    const int maxC = (int) (maxLagSeconds / 0.005);
    const int lagC = bestLag(onsets(di, coarse), onsets(ref, coarse), maxC, 0, maxC, conf);
    double conf2 = 0.0;
    const int lagF = bestLag(onsets(di, fine), onsets(ref, fine), (int) (maxLagSeconds / 0.001), lagC * coarse / fine, 2 * coarse / fine + 2, conf2);
    a.lag = lagF * fine;
    a.confidence = conf;
    a.ok = conf >= 8.0; // (other playing reaches ~4 by chance over thousands of lags; the same take 30+)
    return a;
}

Bands irBands(const CabPoint& p, double sr)
{
    const auto ir = CabIrModel::make(p, sr);
    // the IR's power response per band (zero-padded FFT, bins averaged per band)
    std::vector<std::complex<double>> buf((size_t) kFft * 2, { 0.0, 0.0 });
    for (size_t i = 0; i < ir.size() && i < buf.size(); ++i) buf[i] = { ir[i], 0.0 };
    CaptureAnalyzer::fft(buf, false);
    const int n = (int) buf.size();
    const double binHz = sr / n;
    Bands out {};
    for (int b = 0; b < kBands; ++b)
    {
        const double fc = bandCentres()[(size_t) b];
        const double lo = fc / std::pow(2.0, 1.0 / 6.0), hi = fc * std::pow(2.0, 1.0 / 6.0);
        double s = 0.0;
        int k0 = std::max(1, (int) std::ceil(lo / binHz)), k1 = std::min(n / 2, (int) std::floor(hi / binHz));
        if (k1 < k0) k0 = k1 = std::clamp((int) std::lround(fc / binHz), 1, n / 2);
        for (int k = k0; k <= k1; ++k) s += std::norm(buf[(size_t) k]);
        out[(size_t) b] = 10.0 * std::log10(s / (k1 - k0 + 1) + 1e-30);
    }
    return levelRemoved(out);
}

EqFit fitEq(const Bands& diffIn, double sr)
{
    EqFit fit;
    const auto& fcs = bandCentres();
    auto bands = ParametricEq::defaultBands();
    const Bands d = levelRemoved(diffIn);
    // the cuts: where the wanted sound falls away by more than 9 dB at an end (against the bands next in), the cut is
    // put where it is 3 dB down
    bands[0].freqHz = 20.0f;
    bands[0].q = 0.7f;
    bands[ParametricEq::kNumBands - 1].freqHz = 20000.0f;
    bands[ParametricEq::kNumBands - 1].q = 0.7f;
    {
        const double mid = (d[3] + d[4] + d[5]) / 3.0; // ~125 .. 200 Hz
        if (d[0] < mid - 9.0)
            for (int b = 0; b < 6; ++b)
                if (d[(size_t) b] >= mid - 3.0) { bands[0].freqHz = (float) std::clamp(fcs[(size_t) b] * 0.8, 30.0, 300.0); break; }
        const double top = (d[17] + d[18] + d[19]) / 3.0; // ~3 .. 5 kHz
        if (d[kBands - 1] < top - 9.0)
            for (int b = kBands - 1; b > 17; --b)
                if (d[(size_t) b] >= top - 3.0) { bands[ParametricEq::kNumBands - 1].freqHz = (float) std::clamp(fcs[(size_t) b] * 1.25, 2500.0, 18000.0); break; }
    }
    const double bellHz[8] { 100.0, 200.0, 400.0, 800.0, 1600.0, 3150.0, 6300.0, 10000.0 };
    for (int k = 0; k < 8; ++k)
    {
        bands[(size_t) k + 1].freqHz = (float) bellHz[k];
        bands[(size_t) k + 1].q = 1.0f;
        bands[(size_t) k + 1].gainDb = 0.0f;
    }
    auto curve = [&](const std::array<EqBand, ParametricEq::kNumBands>& b) {
        Bands c {};
        for (int i = 0; i < kBands; ++i) c[(size_t) i] = ParametricEq::magnitudeDb(b, fcs[(size_t) i], sr);
        return c;
    };
    // the wanted curve at a frequency (between band centres: in between, on a log scale)
    auto wantAt = [&](const Bands& w, double f) {
        const double pos = std::log2(f / 63.0) * 3.0;
        const int i = std::clamp((int) std::floor(pos), 0, kBands - 2);
        const double t = std::clamp(pos - i, 0.0, 1.0);
        return w[(size_t) i] * (1.0 - t) + w[(size_t) i + 1] * t;
    };
    for (int it = 0; it < 12; ++it)
    {
        auto c = curve(bands);
        // levels compared without their average (the EQ's AUTO LEVEL / the loudness match take care of the level)
        const double off = meanOf(c);
        Bands err {};
        for (int i = 0; i < kBands; ++i) err[(size_t) i] = d[(size_t) i] - (c[(size_t) i] - off);
        for (int k = 0; k < 8; ++k)
        {
            auto& b = bands[(size_t) k + 1];
            b.gainDb = (float) std::clamp(b.gainDb + 0.7 * wantAt(err, bellHz[k]), -12.0, 12.0);
            if (std::abs(b.gainDb) < 0.05f) b.gainDb = 0.0f;
        }
    }
    for (auto& b : bands) b.gainDb = std::round(b.gainDb * 10.0f) / 10.0f; // as the knobs show it
    fit.bands = bands;
    fit.curveDb = levelRemoved(curve(bands));
    Bands left {};
    for (int i = 0; i < kBands; ++i) left[(size_t) i] = d[(size_t) i] - fit.curveDb[(size_t) i];
    fit.residualDb = rms(levelRemoved(left));
    fit.amountDb = rms(fit.curveDb);
    return fit;
}

int closeness(double score)
{
    return (int) std::lround(std::clamp(100.0 * (1.0 - score / 12.0), 0.0, 100.0));
}

Report run(const std::vector<double>& di, const std::vector<double>& ref, const std::vector<Candidate>& cands, const Options& o)
{
    Report rep;
    const double sr = o.sampleRate;
    if (di.size() < (size_t) (sr * 2.0)) { rep.error = "The DI is shorter than 2 seconds."; return rep; }
    if (ref.size() < (size_t) (sr * 2.0)) { rep.error = "The reference is shorter than 2 seconds."; return rep; }
    if (cands.empty()) { rep.error = "No captures to try."; return rep; }
    rep.diRmsDb = activeRmsDb(di, sr);
    if (rep.diRmsDb < -90.0) { rep.error = "The DI is silent."; return rep; }

    const bool same = o.mode == Mode::sameTake;
    size_t lo = 0, hi = di.size();
    if (same)
    {
        rep.alignment = align(di, ref, sr);
        if (!rep.alignment.ok)
        {
            rep.error = "The DI and the reference do not seem to be the same playing (the notes could not be lined up). "
                        "Use \"other playing\" for a DI of other playing.";
            return rep;
        }
        // the DI samples that have a reference sample
        const long lag = rep.alignment.lag;
        lo = (size_t) std::max(0L, -lag);
        hi = (size_t) std::clamp((long) ref.size() - lag, 0L, (long) di.size());
        if (hi <= lo + (size_t) (sr * 2.0)) { rep.error = "The DI and the reference overlap by less than 2 seconds."; return rep; }
    }
    const int envBlock = std::max(1, (int) (0.02 * sr));
    // a window of the playing; the reference's spectrum / dynamics over the same notes (sameTake) or all of it
    struct Window
    {
        size_t from = 0, len = 0;
        std::vector<double> diEnv;
        Bands refDb {};
        double refSlope = 1.0;
    };
    auto makeWindow = [&](double seconds, Window& w) -> bool {
        w.len = std::min((size_t) (seconds * sr), hi - lo);
        w.from = busiestWindow(di, lo, hi, w.len, sr);
        if (same)
        {
            const size_t rFrom = (size_t) ((long) w.from + rep.alignment.lag);
            std::vector<double> r(ref.begin() + (long) rFrom, ref.begin() + (long) std::min(ref.size(), rFrom + w.len));
            if (!spectrum(r, sr, w.refDb)) return false;
            w.diEnv = envelopeDb(di, w.from, w.len / (size_t) envBlock, envBlock);
            w.refSlope = slope(w.diEnv, envelopeDb(r, 0, w.diEnv.size(), envBlock));
        }
        else if (!spectrum(ref, sr, w.refDb))
            return false;
        w.refDb = levelRemoved(w.refDb);
        return true;
    };
    Window coarse, fine;
    if (!makeWindow(o.coarseSeconds, coarse) || !makeWindow(o.fineSeconds, fine)) { rep.error = "The reference is silent."; return rep; }

    std::vector<CabPoint> grid;
    std::vector<Bands> gridDb;
    if (o.tryIrs)
        for (const auto& p : irGrid()) { grid.push_back(p); gridDb.push_back(irBands(p, sr)); }

    auto best = [&](const Rendered& r, const Window& w, const std::vector<CabPoint>& pts, const std::vector<Bands>& ptsDb) {
        const BlockBands* bb = same ? &r.blocks : nullptr;
        const std::vector<double>* env = same ? &w.diEnv : nullptr;
        Scored s = scoreWith(r.spectrum, nullptr, w.refDb, bb, env, w.refSlope, sr);
        for (size_t i = 0; i < pts.size(); ++i)
        {
            Scored t = scoreWith(r.spectrum, &ptsDb[i], w.refDb, bb, env, w.refSlope, sr);
            if (t.score < s.score) { t.withIr = true; t.ir = pts[i]; s = t; }
        }
        return s;
    };

    const int threads = o.threads > 0 ? o.threads : std::max(1, (int) std::thread::hardware_concurrency() - 1);
    std::atomic<bool> stop { false };
    std::mutex lock;
    std::atomic<int> done { 0 };
    const int total = (int) cands.size() * (int) o.coarseDrives.size() + o.keep * ((int) o.fineSteps.size() + 2);
    auto tick = [&](const std::string& what) {
        const int d = ++done;
        if (o.progress && !o.progress(std::min(1.0, (double) d / std::max(1, total)), what)) stop = true;
    };
    auto parallel = [&](int count, const std::function<void(int)>& job) {
        std::atomic<int> next { 0 };
        std::vector<std::thread> pool;
        for (int t = 0; t < std::min(threads, count); ++t)
            pool.emplace_back([&] {
                for (int i; !stop && (i = next++) < count;) job(i);
            });
        for (auto& th : pool) th.join();
    };

    // pass 1: every capture briefly
    struct Best { Scored s; double drive = 0.0; bool have = false; };
    std::vector<Best> first(cands.size());
    parallel((int) cands.size(), [&](int i) {
        const auto& c = cands[(size_t) i];
        for (double drive : o.coarseDrives)
        {
            if (stop) return;
            std::string err;
            const auto r = render(c, true, drive, di, coarse.from, coarse.len, same ? &coarse.diEnv : nullptr, o, err);
            tick(c.name);
            if (!r.ok)
            {
                std::lock_guard<std::mutex> l(lock);
                rep.failed.push_back(c.name + ": " + err);
                return;
            }
            auto s = best(r, coarse, grid, gridDb);
            if (!first[(size_t) i].have || s.score < first[(size_t) i].s.score) first[(size_t) i] = { s, drive, true };
        }
    });
    if (stop) { rep.cancelled = true; return rep; }
    std::vector<int> order;
    for (size_t i = 0; i < cands.size(); ++i)
        if (first[i].have) order.push_back((int) i);
    rep.tried = (int) order.size();
    if (order.empty()) { rep.error = "None of the captures could be played."; return rep; }
    std::sort(order.begin(), order.end(), [&](int a, int b) { return first[(size_t) a].s.score < first[(size_t) b].s.score; });
    if ((int) order.size() > o.keep) order.resize((size_t) o.keep);

    // pass 2: the best ones longer, full model, finer drives; the best IR row in 5 mm steps
    std::vector<Result> out(order.size());
    std::vector<bool> have(order.size(), false);
    parallel((int) order.size(), [&](int k) {
        const auto& c = cands[(size_t) order[(size_t) k]];
        Best b;
        std::vector<double> drives;
        const double base = first[(size_t) order[(size_t) k]].drive;
        for (double st : o.fineSteps) drives.push_back(std::clamp(base + st, -30.0, 30.0));
        std::sort(drives.begin(), drives.end());
        drives.erase(std::unique(drives.begin(), drives.end()), drives.end());
        const size_t firstRound = drives.size();
        for (size_t di_ = 0; di_ < drives.size(); ++di_)
        {
            const double drive = drives[di_];
            if (stop) return;
            std::string err;
            const auto r = render(c, false, drive, di, fine.from, fine.len, same ? &fine.diEnv : nullptr, o, err);
            tick(c.name);
            if (!r.ok) return;
            auto s = best(r, fine, grid, gridDb);
            if (s.withIr) // the same speaker x mic, every 5 mm
            {
                std::vector<CabPoint> row;
                std::vector<Bands> rowDb;
                for (double mm = 0.0; mm <= 100.0; mm += 5.0)
                {
                    CabPoint p;
                    p.row = s.ir.row;
                    p.mm = mm;
                    row.push_back(p);
                    rowDb.push_back(irBands(p, sr));
                }
                const auto t = best(r, fine, row, rowDb);
                if (t.score < s.score) s = t;
            }
            if (!b.have || s.score < b.s.score) b = { s, drive, true };
            if (!b.have) continue;
            Result res;
            res.candidate = c;
            res.driveDb = b.drive;
            res.withIr = b.s.withIr;
            res.ir = b.s.ir;
            res.eq = b.s.eq;
            res.score = b.s.score;
            res.spectrumDb = b.s.spectrumDb;
            res.dynamicsDiff = b.s.dyn;
            res.candidateDb = b.s.cand;
            res.referenceDb = fine.refDb;
            out[(size_t) k] = res;
            have[(size_t) k] = true;
            if (di_ + 1 == firstRound) // then 1 dB either side of the best
            {
                drives.push_back(b.drive - 1.0);
                drives.push_back(b.drive + 1.0);
            }
        }
    });
    if (stop) { rep.cancelled = true; return rep; }
    for (size_t k = 0; k < out.size(); ++k)
        if (have[k]) rep.results.push_back(out[k]);
    std::sort(rep.results.begin(), rep.results.end(), [](const Result& a, const Result& b) { return a.score < b.score; });
    if (rep.results.empty()) rep.error = "None of the captures could be played.";
    return rep;
}

bool refit(Result& r, const std::vector<double>& otherDi, double driveOffsetDb, const std::vector<double>& ref, const Options& o, std::string& error)
{
    const double sr = o.sampleRate;
    if (otherDi.size() < (size_t) (sr * 2.0)) { error = "The guitar recording is shorter than 2 seconds."; return false; }
    const size_t len = std::min(otherDi.size(), (size_t) (o.fineSeconds * sr));
    const size_t from = busiestWindow(otherDi, 0, otherDi.size(), len, sr);
    const auto rend = render(r.candidate, false, r.driveDb + driveOffsetDb, otherDi, from, len, nullptr, o, error);
    if (!rend.ok) return false;
    Bands refDb {};
    if (!spectrum(ref, sr, refDb)) { error = "The reference is silent."; return false; }
    Bands ir {};
    const Bands* irp = nullptr;
    if (r.withIr) { ir = irBands(r.ir, sr); irp = &ir; }
    const auto s = scoreWith(rend.spectrum, irp, levelRemoved(refDb), nullptr, nullptr, 1.0, sr);
    r.eq = s.eq;
    r.candidateDb = s.cand;
    r.referenceDb = levelRemoved(refDb);
    r.spectrumDb = s.spectrumDb;
    r.score = s.score + 10.0 * r.dynamicsDiff;
    r.driveDb += driveOffsetDb;
    return true;
}
} // namespace ampsurd::match
