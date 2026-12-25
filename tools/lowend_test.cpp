// lowend_test: TIGHT LOW and LOW MONO (core/TightLow, HiMMP study, owner 2026-12-25).
// Checks: off = bit-exact; on with AMOUNT 0 = flat (the LR4 bands add up flat); a palm-mute-like signal is turned down
// by AMOUNT in the low band (within 0.5 dB), an open chord by at most 0.5 dB; the highs untouched; no clicks when it
// acts or is switched; CPU. LOW MONO: below FREQ L = R, above unchanged, flat sum, off = bit-exact.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "ampsurd/Effects.h"
#include "ampsurd/TightLow.h"

using namespace ampsurd;
static int failures = 0;
static void check(bool ok, const std::string& what)
{
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++failures;
}
constexpr double kPi = 3.14159265358979323846, sr = 48000.0;

// level (dB) of the f Hz part of x[from, to) (correlation with a sine and a cosine)
static double toneDb(const std::vector<double>& x, double f, size_t from, size_t to)
{
    double c = 0.0, s = 0.0;
    for (size_t i = from; i < to; ++i) { c += x[i] * std::cos(2.0 * kPi * f * i / sr); s += x[i] * std::sin(2.0 * kPi * f * i / sr); }
    const double a = 2.0 * std::sqrt(c * c + s * s) / (double) (to - from);
    return 20.0 * std::log10(a + 1e-30);
}

static void run(TightLow& t, std::vector<double>& L, std::vector<double>& R, const TightLowSettings& s)
{
    for (size_t i = 0; i < L.size(); i += 256)
    {
        const int n = (int) std::min<size_t>(256, L.size() - i);
        t.process(L.data() + i, R.data() + i, n, s);
    }
}

int main()
{
    // 1. off: bit-exact
    {
        std::mt19937 rng(1);
        std::normal_distribution<double> g(0.0, 0.2);
        std::vector<double> L(48000), R(48000);
        for (size_t i = 0; i < L.size(); ++i) { L[i] = g(rng); R[i] = g(rng); }
        auto L2 = L, R2 = R;
        TightLow t;
        t.prepare(sr);
        run(t, L2, R2, TightLowSettings {});
        LowMono m;
        m.prepare(sr);
        for (size_t i = 0; i < L.size(); i += 256) m.process(L2.data() + i, R2.data() + i, 256, LowMonoSettings {});
        check(L2 == L && R2 == R, "OFF: TIGHT LOW and LOW MONO leave the signal bit-exact");
    }
    // 2. on, AMOUNT 0: flat at every frequency (the LR4 bands add up to an allpass)
    {
        double worst = 0.0;
        for (double f : { 40.0, 90.0, 150.0, 180.0, 220.0, 400.0, 1000.0, 5000.0 })
        {
            std::vector<double> L(96000), R(96000);
            for (size_t i = 0; i < L.size(); ++i) L[i] = R[i] = 0.5 * std::sin(2.0 * kPi * f * i / sr);
            TightLow t;
            t.prepare(sr);
            TightLowSettings s;
            s.on = true;
            s.amountDb = 0.0f;
            run(t, L, R, s);
            worst = std::max(worst, std::abs(toneDb(L, f, 48000, 96000) - 20.0 * std::log10(0.5)));
        }
        check(worst < 0.05, "FLAT: on with AMOUNT 0, 40 Hz .. 5 kHz within " + std::to_string(worst) + " dB");
    }
    // 3. palm mutes (a loud low chug, 160 ms on / 90 ms off) and an open chord (the low string quieter, the mids loud)
    auto chug = [](double lowAmp, double midAmp, double secs) {
        std::vector<double> x((size_t) (secs * sr));
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double t = i / sr, ph = std::fmod(t, 0.25);
            const double envl = ph < 0.16 ? 1.0 : 0.0;
            x[i] = envl * lowAmp * std::sin(2.0 * kPi * 82.4 * t) + midAmp * (std::sin(2.0 * kPi * 660.0 * t) + std::sin(2.0 * kPi * 1320.0 * t));
        }
        return x;
    };
    {
        // the steady part of each chug (from 40 ms on, after the attack) compared before / after
        auto lowDrop = [&](const std::vector<double>& in, const std::vector<double>& out) {
            double sum = 0.0;
            int k = 0;
            for (double t0 = 1.0; t0 + 0.16 < in.size() / sr; t0 += 0.25, ++k)
            {
                const size_t a = (size_t) ((t0 + 0.06) * sr), b = (size_t) ((t0 + 0.15) * sr);
                sum += toneDb(out, 82.4, a, b) - toneDb(in, 82.4, a, b);
            }
            return sum / std::max(1, k);
        };
        const auto palm = chug(0.6, 0.03, 4.0), open = chug(0.04, 0.2, 4.0);
        for (float amount : { 3.0f, 6.0f })
        {
            TightLowSettings s;
            s.on = true;
            s.amountDb = amount;
            auto L = palm, R = palm;
            TightLow t;
            t.prepare(sr);
            run(t, L, R, s);
            const double d = lowDrop(palm, L);
            const double mid = toneDb(L, 1320.0, 48000, 190000) - toneDb(palm, 1320.0, 48000, 190000);
            check(std::abs(d + amount) < 0.5 && std::abs(mid) < 0.1, "PALM MUTES: the low band " + std::to_string(d) + " dB (AMOUNT "
                                                                         + std::to_string((int) amount) + "), the highs " + std::to_string(mid) + " dB");
        }
        {
            TightLowSettings s;
            s.on = true;
            auto L = open, R = open;
            TightLow t;
            t.prepare(sr);
            run(t, L, R, s);
            const double d = lowDrop(open, L);
            check(std::abs(d) < 0.5, "OPEN CHORD: the low band " + std::to_string(d) + " dB (at most 0.5)");
        }
        // no clicks: the output never jumps more than the input does (while acting and while switched on / off)
        {
            auto L = palm, R = palm;
            TightLow t;
            t.prepare(sr);
            TightLowSettings s;
            s.amountDb = 6.0f;
            double worstIn = 0.0, worstOut = 0.0;
            for (size_t i = 0; i < L.size(); i += 256)
            {
                s.on = (i / 9600) % 2 == 0; // on / off every 0.2 s
                t.process(L.data() + i, R.data() + i, (int) std::min<size_t>(256, L.size() - i), s);
            }
            for (size_t i = 1; i < L.size(); ++i)
            {
                worstIn = std::max(worstIn, std::abs(palm[i] - palm[i - 1]));
                worstOut = std::max(worstOut, std::abs(L[i] - L[i - 1]));
            }
            check(worstOut < 1.2 * worstIn, "NO CLICKS: biggest step " + std::to_string(worstOut) + " (input " + std::to_string(worstIn)
                                                + "), switched on / off every 0.2 s");
        }
        // CPU
        {
            std::vector<double> L(48000 * 10), R(48000 * 10);
            for (size_t i = 0; i < L.size(); ++i) L[i] = R[i] = palm[i % palm.size()];
            TightLow t;
            t.prepare(sr);
            TightLowSettings s;
            s.on = true;
            const auto t0 = std::chrono::steady_clock::now();
            run(t, L, R, s);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            check(ms < 500.0, "CPU: 10 s stereo in " + std::to_string(ms) + " ms (" + std::to_string(ms / 100.0) + " % of one core)");
        }
    }
    // 4. LOW MONO: a 40 Hz tone on the left only -> both sides; 3 kHz on the left stays left; centred = flat
    {
        std::vector<double> L(96000), R(96000, 0.0);
        for (size_t i = 0; i < L.size(); ++i) L[i] = 0.5 * std::sin(2.0 * kPi * 40.0 * i / sr) + 0.3 * std::sin(2.0 * kPi * 3000.0 * i / sr);
        const auto in = L;
        LowMono m;
        m.prepare(sr);
        LowMonoSettings s;
        s.on = true;
        for (size_t i = 0; i < L.size(); i += 256) m.process(L.data() + i, R.data() + i, 256, s);
        const double l60 = toneDb(L, 40.0, 48000, 96000), r60 = toneDb(R, 40.0, 48000, 96000);
        const double l3k = toneDb(L, 3000.0, 48000, 96000), r3k = toneDb(R, 3000.0, 48000, 96000), in3k = toneDb(in, 3000.0, 48000, 96000);
        check(std::abs(l60 - r60) < 0.3 && std::abs(l60 - (20.0 * std::log10(0.25))) < 0.6, "LOW MONO: 40 Hz (an octave and a half under FREQ) on the left only -> L "
                                                                                              + std::to_string(l60) + " / R " + std::to_string(r60) + " dB");
        check(std::abs(l3k - in3k) < 0.1 && r3k < in3k - 40.0, "LOW MONO: 3 kHz stays on the left (" + std::to_string(l3k - in3k) + " dB, right "
                                                                   + std::to_string(r3k - in3k) + " dB)");
        double worst = 0.0;
        for (double f : { 40.0, 100.0, 120.0, 150.0, 1000.0 })
        {
            std::vector<double> a(96000), b(96000);
            for (size_t i = 0; i < a.size(); ++i) a[i] = b[i] = 0.5 * std::sin(2.0 * kPi * f * i / sr);
            LowMono mm;
            mm.prepare(sr);
            for (size_t i = 0; i < a.size(); i += 256) mm.process(a.data() + i, b.data() + i, 256, s);
            worst = std::max(worst, std::abs(toneDb(a, f, 48000, 96000) - 20.0 * std::log10(0.5)));
        }
        check(worst < 0.05, "LOW MONO: centred sound flat within " + std::to_string(worst) + " dB");
    }
    // 5. reverb LOW CUT: an 80 Hz tone gets (almost) no reverb with the default 150 Hz, a 1 kHz tone the same as at 50 Hz;
    //    the default decay is 1.5 s (metal reverbs mostly under 1.5 s)
    {
        auto wet = [](double f, float lowCut) {
            Reverb rv;
            rv.prepare(sr);
            ReverbSettings s;
            s.on = true;
            s.level = 1.0f;
            s.lowCutHz = lowCut;
            std::vector<double> inL(96000), inR(96000), outL(96000, 0.0), outR(96000, 0.0);
            for (size_t i = 0; i < inL.size(); ++i) inL[i] = inR[i] = 0.3 * std::sin(2.0 * kPi * f * i / sr);
            for (size_t i = 0; i < inL.size(); i += 256) rv.process(inL.data() + i, inR.data() + i, outL.data() + i, outR.data() + i, 256, s);
            return toneDb(outL, f, 48000, 96000);
        };
        const double low150 = wet(80.0, 150.0f), low50 = wet(80.0, 50.0f), mid150 = wet(1000.0, 150.0f), mid50 = wet(1000.0, 50.0f);
        check(low150 < low50 - 4.0 && std::abs(mid150 - mid50) < 0.5 && ReverbSettings {}.decaySeconds <= 1.5f && ReverbSettings {}.lowCutHz == 150.0f,
              "REVERB LOW CUT 150 Hz: 80 Hz reverb " + std::to_string(low150 - low50) + " dB against 50 Hz, 1 kHz " + std::to_string(mid150 - mid50)
                  + " dB; default decay " + std::to_string(ReverbSettings {}.decaySeconds) + " s");
    }
    std::printf(failures == 0 ? "ALL PASS\n" : "%d FAILURE(S)\n", failures);
    return failures == 0 ? 0 : 1;
}
