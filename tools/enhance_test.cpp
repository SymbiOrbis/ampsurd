// enhance_test: objective tests of ENHANCE (Enhancer).  Exit 0 = all pass.
//
// Test sounds are made here: a "dull" tone (harmonics falling off steeply above 1.5 kHz), plucked notes (sharp
// attack, slow decay), a low-mid heavy chord and a bright one.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

#include "ampsurd/Enhancer.h"

using namespace ampsurd;
static int failures = 0;
static const double kPi = 3.14159265358979323846;
static const double sr = 48000.0;

static void check(bool ok, const char* fmt, double a = 0, double b = 0, double c = 0, double d = 0)
{
    std::printf("[%s] ", ok ? "PASS" : "FAIL");
    std::printf(fmt, a, b, c, d);
    std::printf("\n");
    failures += ok ? 0 : 1;
}
static double db(double p) { return 10.0 * std::log10(std::max(p, 1e-30)); } // from power

// a tone with harmonics of f0, amplitude per harmonic k: 1/k^slope, and above `rolloff` Hz falling 24 dB/oct
static std::vector<double> tone(double f0, double rolloff, double seconds, double level, unsigned seed = 3, double slope = 1.0)
{
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> ph(0.0, 2.0 * kPi);
    std::vector<double> x((size_t) (seconds * sr), 0.0);
    for (int k = 1; k * f0 < 20000.0; ++k)
    {
        const double f = k * f0;
        double a = 1.0 / std::pow((double) k, slope);
        if (f > rolloff) a *= std::pow(rolloff / f, 4.0);
        const double p = ph(rng);
        for (size_t i = 0; i < x.size(); ++i) x[i] += a * std::sin(2.0 * kPi * f * (double) i / sr + p);
    }
    double pk = 0.0;
    for (double v : x) pk = std::max(pk, std::abs(v));
    for (double& v : x) v *= level / pk;
    return x;
}

// power in a band [lo, hi] Hz of x[from, to) (DFT bins summed; slow but exact enough for tests)
static double bandPower(const std::vector<double>& x, double lo, double hi, size_t from = 0, size_t to = 0)
{
    if (to == 0 || to > x.size()) to = x.size();
    const size_t N = to - from;
    double sum = 0.0;
    const double df = sr / (double) N;
    for (double f = std::ceil(lo / df) * df; f <= hi; f += df)
    {
        double re = 0.0, im = 0.0;
        const double w = 2.0 * kPi * f / sr;
        for (size_t i = 0; i < N; ++i)
        {
            const double win = 0.5 - 0.5 * std::cos(2.0 * kPi * (double) i / (double) (N - 1));
            re += x[from + i] * win * std::cos(w * (double) i);
            im -= x[from + i] * win * std::sin(w * (double) i);
        }
        sum += re * re + im * im;
    }
    return sum / ((double) N * (double) N);
}
static double rms2(const std::vector<double>& x, size_t from = 0, size_t to = 0)
{
    if (to == 0 || to > x.size()) to = x.size();
    double s = 0.0;
    for (size_t i = from; i < to; ++i) s += x[i] * x[i];
    return s / (double) (to - from);
}

// runs the module on a mono signal (L = R) in random-size blocks; returns L
static std::vector<double> run(const std::vector<double>& in, const EnhancerSettings& s, std::vector<double>* right = nullptr, unsigned seed = 1)
{
    Enhancer e;
    e.prepare(sr, 512);
    std::vector<double> L = in, R = in;
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> blk(1, 512);
    for (size_t p = 0; p < in.size();)
    {
        const int n = std::min<int>(blk(rng), (int) (in.size() - p));
        e.process(L.data() + p, R.data() + p, n, s);
        p += (size_t) n;
    }
    if (right) *right = R;
    return L;
}

static EnhancerSettings onAll()
{
    EnhancerSettings s;
    s.on = true;
    return s; // the defaults: AMOUNT 70 %, all parts on at 70 %
}

int main()
{
    // ---------------------------------------------------------------- OFF
    {
        const auto x = tone(110.0, 1500.0, 1.0, 0.5);
        EnhancerSettings off;
        const auto y = run(x, off);
        check(y == x, "OFF: output bit-identical to the input");

        // on for 0.5 s, then off: after the fade (20 ms -> < 0.3 s) bit-identical again and idle
        Enhancer e;
        e.prepare(sr, 256);
        auto L = x, R = x;
        const auto on = onAll();
        size_t p = 0;
        for (; p < (size_t) (0.5 * sr); p += 256) e.process(L.data() + p, R.data() + p, 256, on);
        for (; p + 256 <= L.size(); p += 256) e.process(L.data() + p, R.data() + p, 256, off);
        bool same = true;
        for (size_t i = (size_t) (0.8 * sr); i < (size_t) (p); ++i) same = same && L[i] == x[i];
        check(same && !e.isActive(), "OFF after ON: bit-identical and idle after the fade");
    }

    // ---------------------------------------------------------------- SPARKLE
    const auto dull = tone(110.0, 1500.0, 2.0, 0.5);
    {
        auto s = onAll();
        s.pickOn = false;
        s.mudOn = false;
        const auto y = run(dull, s);
        const size_t a = (size_t) (0.5 * sr), b = (size_t) (1.0 * sr);
        const double hfIn = bandPower(dull, 5000.0, 12000.0, a, b), hfOut = bandPower(y, 5000.0, 12000.0, a, b);
        const double louder = db(rms2(y, a, b)) - db(rms2(dull, a, b));
        check(db(hfOut) - db(hfIn) > 6.0, "SPARKLE: 5 - 12 kHz %+.1f dB on a dull tone (> +6)", db(hfOut) - db(hfIn));
        check(std::abs(louder) < 1.0, "SPARKLE: overall level %+.2f dB (within 1 dB)", louder);
        const double mid = db(bandPower(y, 300.0, 1500.0, a, b)) - db(bandPower(dull, 300.0, 1500.0, a, b));
        check(std::abs(mid) < 0.5, "SPARKLE: 300 Hz - 1.5 kHz unchanged (%+.2f dB)", mid);

        // the added share does not depend on how hard the guitar is played
        std::vector<double> quiet = dull;
        for (double& v : quiet) v *= 0.1;
        const auto yq = run(quiet, s);
        const double rel = db(bandPower(y, 5000.0, 12000.0, a, b) / bandPower(dull, 5000.0, 12000.0, a, b));
        const double relQ = db(bandPower(yq, 5000.0, 12000.0, a, b) / bandPower(quiet, 5000.0, 12000.0, a, b));
        check(std::abs(rel - relQ) < 1.0, "SPARKLE: -20 dB quieter playing gets the same lift (%+.1f vs %+.1f dB)", relQ, rel);

        auto off = s;
        off.sparkleOn = false;
        const auto y0 = run(dull, off);
        check(std::abs(db(bandPower(y0, 5000.0, 12000.0, a, b)) - db(hfIn)) < 0.2, "SPARKLE off: no change in the highs");
    }

    // ---------------------------------------------------------------- PICK
    {
        // plucked notes: a 196 Hz tone with a 3 ms attack and a 0.4 s decay, a note every 0.75 s, silence between
        const auto base = tone(196.0, 4000.0, 0.75, 1.0, 7);
        std::vector<double> x;
        for (int k = 0; k < 4; ++k)
            for (size_t i = 0; i < base.size(); ++i)
            {
                const double t = (double) i / sr;
                const double env = std::min(1.0, t / 0.003) * std::exp(-t / 0.4) * (t < 0.6 ? 1.0 : std::max(0.0, 1.0 - (t - 0.6) / 0.1));
                x.push_back(0.4 * base[i] * env);
            }
        auto s = onAll();
        s.sparkleOn = false;
        s.mudOn = false;
        const auto y = run(x, s);
        const size_t n3 = (size_t) (2.25 * sr); // the 4th note
        const double attackLift = db(bandPower(y, 1800.0, 3500.0, n3, n3 + 960)) - db(bandPower(x, 1800.0, 3500.0, n3, n3 + 960));
        const double sustainLift = db(bandPower(y, 1800.0, 3500.0, n3 + 12000, n3 + 24000)) - db(bandPower(x, 1800.0, 3500.0, n3 + 12000, n3 + 24000));
        check(attackLift > 3.0, "PICK: presence in the first 20 ms of a note %+.1f dB (> +3)", attackLift);
        check(std::abs(sustainLift) < 0.7, "PICK: presence 0.25 - 0.5 s into the note %+.2f dB (within 0.7)", sustainLift);
        const double steady = db(bandPower(run(dull, s), 1800.0, 3500.0, 48000, 72000)) - db(bandPower(dull, 1800.0, 3500.0, 48000, 72000));
        check(std::abs(steady) < 0.5, "PICK: a steady sound is left alone (%+.2f dB)", steady);
    }

    // ---------------------------------------------------------------- MUD
    {
        auto s = onAll();
        s.sparkleOn = false;
        s.pickOn = false;
        // the tone's usual sound for 3 s, then 1 s of boomy chords (low-mid build-up: +12 dB around 250 - 380 Hz)
        const auto normal = tone(110.0, 2500.0, 4.0, 0.5, 11, 0.6);
        auto boomy = normal;
        for (size_t i = (size_t) (3.0 * sr); i < boomy.size(); ++i)
            boomy[i] += 0.3 * (std::sin(2.0 * kPi * 247.0 * (double) i / sr) + std::sin(2.0 * kPi * 330.0 * (double) i / sr)
                               + std::sin(2.0 * kPi * 370.0 * (double) i / sr));
        const auto yb = run(boomy, s);
        const size_t a = (size_t) (3.2 * sr), b = (size_t) (4.0 * sr);
        const double cut = db(bandPower(yb, 250.0, 380.0, a, b)) - db(bandPower(boomy, 250.0, 380.0, a, b));
        check(cut < -1.5, "MUD: low-mids building up, 250 - 380 Hz %+.1f dB (< -1.5)", cut);
        const double before = db(bandPower(yb, 250.0, 380.0, (size_t) (2.0 * sr), (size_t) (3.0 * sr)))
                            - db(bandPower(boomy, 250.0, 380.0, (size_t) (2.0 * sr), (size_t) (3.0 * sr)));
        check(before > cut + 1.0, "MUD: the usual sound before it cut less (%+.1f dB)", before);
        const double highs = db(bandPower(yb, 1500.0, 5000.0, a, b)) - db(bandPower(boomy, 1500.0, 5000.0, a, b));
        check(std::abs(highs) < 0.5, "MUD: 1.5 - 5 kHz unchanged (%+.2f dB)", highs);
        // bright: little low-mid (an A3 with bright harmonics)
        auto bright = tone(220.0, 6000.0, 2.0, 0.5, 13, 0.5);
        const auto yr = run(bright, s);
        const size_t a2 = (size_t) (0.5 * sr), b2 = (size_t) (1.5 * sr);
        const double cutR = db(bandPower(yr, 200.0, 500.0, a2, b2)) - db(bandPower(bright, 200.0, 500.0, a2, b2));
        check(cutR > -0.5, "MUD: a steady bright sound left alone (%+.2f dB at 200 - 500 Hz)", cutR);
    }

    // ---------------------------------------------------------------- AMOUNT
    {
        const size_t a = (size_t) (0.5 * sr), b = (size_t) (1.0 * sr);
        auto s = onAll();
        s.amount = 0.0;
        const auto y = run(dull, s);
        double d = 0.0;
        for (size_t i = (size_t) (0.2 * sr); i < y.size(); ++i) d = std::max(d, std::abs(y[i] - dull[i]));
        check(d < 1e-9, "AMOUNT 0 %%: the sound unchanged (largest difference %.1e)", d);
        s.amount = 1.0;
        const double full = db(bandPower(run(dull, s), 5000.0, 12000.0, a, b));
        s.amount = 0.35;
        const double half = db(bandPower(run(dull, s), 5000.0, 12000.0, a, b));
        check(full > half + 2.0, "AMOUNT: 100 %% brighter than 35 %% (%+.1f dB)", full - half);
    }

    // ---------------------------------------------------------------- stereo, no clicks
    {
        // the same sound on L and R stays exactly the same on both (the image never moves)
        auto s = onAll();
        const auto x = tone(110.0, 1500.0, 1.0, 0.5);
        std::vector<double> R;
        const auto L = run(x, s, &R);
        check(L == R, "STEREO: the same sound on both sides stays identical on both");

        // switching ON / OFF and every part while a note sustains: no step - the largest change between two samples
        // stays at the level of steady playing
        const auto sus = tone(220.0, 2500.0, 3.0, 0.5, 17);
        auto stepMax = [](const std::vector<double>& y, size_t from, size_t to) {
            double m = 0.0;
            for (size_t i = from + 2; i < to; ++i) m = std::max(m, std::abs(y[i] - 2.0 * y[i - 1] + y[i - 2]));
            return m;
        };
        Enhancer e2;
        e2.prepare(sr, 128);
        auto L2 = sus, R2 = sus;
        auto st = onAll();
        for (size_t p = 0, k = 0; p + 128 <= sus.size(); p += 128, ++k)
        {
            if (k % 40 == 0) // every ~0.1 s something changes
            {
                switch ((k / 40) % 5)
                {
                    case 0: st.on = !st.on; break;
                    case 1: st.sparkleOn = !st.sparkleOn; break;
                    case 2: st.pickOn = !st.pickOn; break;
                    case 3: st.mudOn = !st.mudOn; break;
                    default: st.amount = st.amount > 0.5 ? 0.2 : 1.0; break;
                }
            }
            e2.process(L2.data() + p, R2.data() + p, 128, st);
        }
        const auto steady = run(sus, onAll());
        const double ref = std::max(stepMax(steady, 4800, sus.size() - 200), stepMax(sus, 0, sus.size()));
        const double sw = stepMax(L2, 200, sus.size() - 200);
        check(sw < 1.3 * ref, "NO CLICKS: switching while a note rings - largest step %.4f (steady %.4f)", sw, ref);
    }

    // ---------------------------------------------------------------- stability, CPU
    {
        std::mt19937 rng(5);
        std::uniform_real_distribution<double> u(0.0, 1.0);
        std::normal_distribution<double> nd(0.0, 0.3);
        Enhancer e;
        e.prepare(44100.0, 1024);
        std::vector<double> L(1024), R(1024);
        bool finite = true;
        double peakIn = 0.0, peakOut = 0.0;
        for (int b = 0; b < 3000; ++b)
        {
            EnhancerSettings s;
            s.on = u(rng) > 0.1;
            s.amount = u(rng);
            s.sparkle = u(rng);
            s.pick = u(rng);
            s.mud = u(rng);
            s.sparkleOn = u(rng) > 0.3;
            s.pickOn = u(rng) > 0.3;
            s.mudOn = u(rng) > 0.3;
            const int n = 1 + (int) (u(rng) * 1023);
            const double gain = u(rng) < 0.2 ? 0.0 : (u(rng) < 0.5 ? 1e-4 : 1.0);
            for (int i = 0; i < n; ++i)
            {
                L[(size_t) i] = gain * nd(rng);
                R[(size_t) i] = gain * nd(rng);
                peakIn = std::max(peakIn, std::abs(L[(size_t) i]));
            }
            e.process(L.data(), R.data(), n, s);
            for (int i = 0; i < n; ++i)
            {
                finite = finite && std::isfinite(L[(size_t) i]) && std::isfinite(R[(size_t) i]);
                peakOut = std::max(peakOut, std::abs(L[(size_t) i]));
            }
        }
        check(finite && peakOut < 4.0 * peakIn, "STABLE: 3000 random blocks and settings - finite, peak %.2f (input %.2f)", peakOut, peakIn);

        Enhancer c;
        c.prepare(48000.0, 128);
        auto x = tone(110.0, 3000.0, 10.0, 0.5);
        auto xr = x;
        const auto on = onAll();
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t p = 0; p + 128 <= x.size(); p += 128) c.process(x.data() + p, xr.data() + p, 128, on);
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        check(secs / 10.0 < 0.05, "CPU: %.2f %% of one core (stereo, all parts on)", 100.0 * secs / 10.0);
    }

    std::printf(failures == 0 ? "ALL PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
